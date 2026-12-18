
#include "psi/thread/TimerLoop.h"
#include "psi/thread/CrashHandler.h"

#include "TimedWaiter.h"

#include <algorithm>

#ifdef PSI_LOGGER
#include "psi/logger/Logger.h"
#else
#include <iostream>
#include <sstream>
#define LOG_INFO(x)                                                                                                    \
    do {                                                                                                               \
        std::ostringstream os;                                                                                         \
        os << x;                                                                                                       \
        std::cout << os.str() << std::endl;                                                                            \
    } while (0)
#define LOG_ERROR(x) LOG_INFO(x)
#define LOG_ERROR_STATIC(x) LOG_INFO(x)
#endif

namespace psi::thread {

TimerLoop::TimerLoop()
    : m_isActive(true)
    , m_waiter(std::make_unique<detail::TimedWaiter>())
    , m_thread(std::bind(&TimerLoop::onThreadUpdate, this))
{
}

TimerLoop::~TimerLoop()
{
    interrupt();
}

void TimerLoop::onThreadUpdate()
{
    LOG_INFO("Start timer thread:" << std::this_thread::get_id());

    psi::thread::CrashHandler ch;
    m_crashSub = ch.crashEvent().subscribe([](const auto &error, const auto &) {
        LOG_ERROR_STATIC("Crash in timer thread:" << std::this_thread::get_id() << ", error: " << error);
    });
    ch.invoke([this]() {
        while (m_isActive) {
            trigger();
        }
    });

    m_isActive = false;
    m_crashSub.reset();

    LOG_INFO("Exit timer thread:" << std::this_thread::get_id());
}

void TimerLoop::interrupt()
{
    if (m_isActive) {
        // The timer thread reads these under the lock; the flag too, so its wait cannot miss it.
        std::lock_guard<std::mutex> lock(m_mutex);
        m_timersPlan.clear();
        m_queue.clear();
        m_isActive = false;
        m_waiter->notify();
    }

    if (m_thread.joinable()) {
        m_thread.join();
    }
}

bool TimerLoop::isRunning()
{
    return m_isActive;
}

void TimerLoop::plan(std::shared_ptr<Timer> timer, TimePoint tp)
{
    // The thread sleeps until the head of the queue: only a timer that is due before it
    // changes when the thread has to wake.
    const bool isNewHead = m_queue.empty() || tp < m_queue.begin()->first;

    m_timersPlan[timer->m_timerId] = tp;
    m_queue[tp].emplace_back(std::move(timer));

    if (isNewHead) {
        m_waiter->notify();
    }
}

void TimerLoop::addTimer(std::shared_ptr<Timer> timer, int milliseconds)
{
    std::unique_lock<std::mutex> lock(m_mutex);

    if (!timer) {
        return;
    }

    plan(std::move(timer), std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds));
}

void TimerLoop::addNextTick(std::shared_ptr<Timer> timer, TimePoint due, int milliseconds)
{
    std::unique_lock<std::mutex> lock(m_mutex);

    if (!timer || !m_isActive) {
        return;
    }

    // From the time the tick was due, not from now: otherwise every tick adds the time it took
    // to wake up and the period drifts. A loop that fell behind does not fire the ticks it
    // missed in a burst: it goes on from now.
    const auto now = std::chrono::steady_clock::now();
    auto next = due + std::chrono::milliseconds(milliseconds);
    if (next <= now) {
        next = now + std::chrono::milliseconds(milliseconds);
    }
    plan(std::move(timer), next);
}

void TimerLoop::restartTimer(size_t id)
{
    std::unique_lock<std::mutex> lock(m_mutex);

    auto itr = m_timersPlan.find(id);
    if (itr == m_timersPlan.end()) {
        LOG_ERROR("Could not find timer: " << id);
        return;
    }

    auto tp = itr->second;
    auto itr2 = m_queue.find(tp);
    if (itr2 == m_queue.end()) {
        LOG_ERROR("Could not find time point for timer: " << id);
        m_timersPlan.erase(itr);
        return;
    }

    auto &timers = itr2->second;
    auto itr3 = std::find_if(timers.begin(), timers.end(), [id](auto &t) { return id == t->m_timerId; });
    if (itr3 == timers.end()) {
        LOG_ERROR("Could not find timer: " << id << " in queue");
        return;
    }

    auto newTp = std::chrono::steady_clock::now();
    newTp += std::chrono::milliseconds((*itr3)->m_length);

    // Move only this timer: other timers due at the same time point stay in their bucket
    // (erasing the whole bucket used to drop them silently).
    auto timer = std::move(*itr3);
    timers.erase(itr3);
    if (timers.empty()) {
        m_queue.erase(itr2);
    }

    // If it was the head, the thread wakes at the old time, finds nothing due and sleeps again.
    plan(std::move(timer), newTp);
}

void TimerLoop::removeTimer(size_t id)
{
    std::unique_lock<std::mutex> lock(m_mutex);

    auto itr = m_timersPlan.find(id);
    if (itr == m_timersPlan.end()) {
        return;
    }

    auto tp = itr->second;
    auto itr2 = m_queue.find(tp);
    if (itr2 == m_queue.end()) {
        m_timersPlan.erase(itr);
        return;
    }

    auto &timers = itr2->second;
    auto itr3 = std::find_if(timers.begin(), timers.end(), [id](auto &t) { return id == t->m_timerId; });
    if (itr3 == timers.end()) {
        LOG_ERROR("Could not find timer: " << id << " in queue");
        return;
    }

    timers.erase(itr3);
    if (timers.empty()) {
        m_queue.erase(itr2);
    }
    m_timersPlan.erase(itr);

    // No wake-up: if it was the head, the thread wakes at the old time, finds nothing due and
    // sleeps until the new head.
}

void TimerLoop::trigger()
{
    std::unique_lock<std::mutex> lock(m_mutex);

    if (!m_isActive) {
        return;
    }

    if (m_queue.empty()) {
        m_waiter->wait(lock);
        return; // look again: the plan has changed
    }

    const auto due = m_queue.begin()->first;
    if (std::chrono::steady_clock::now() < due) {
        m_waiter->waitUntil(lock, due);
        return; // look again: it is time, or the plan has changed
    }

    auto itr = m_queue.begin();
    auto timers = std::move(itr->second);
    m_queue.erase(itr);
    for (const auto &timer : timers) {
        const auto planned = m_timersPlan.find(timer->m_timerId);
        if (planned != m_timersPlan.end() && planned->second == due) {
            m_timersPlan.erase(planned);
        }
    }

    lock.unlock();

    for (auto &timer : timers) {
        timer->invoke(due);
    }
}

} // namespace psi::thread
