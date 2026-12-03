
#include "psi/thread/TimerLoop.h"
#include "psi/thread/CrashHandler.h"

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
#define LOG_TRACE(x)                                                                                                   \
    do {                                                                                                               \
    } while (0)
#endif

namespace psi::thread {

TimerLoop::TimerLoop()
    : m_isActive(true)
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
        {
            // The timer thread reads these under the lock; the flag too, so its wait cannot miss it.
            std::lock_guard<std::mutex> lock(m_mutex);
            m_timersPlan.clear();
            m_queue.clear();
            m_isActive = false;
        }
        m_condition.notify_all();
    }

    if (m_thread.joinable()) {
        m_thread.join();
    }
}

bool TimerLoop::isRunning()
{
    return m_isActive;
}

void TimerLoop::addTimer(std::shared_ptr<Timer> timer, int milliseconds)
{
    std::unique_lock<std::mutex> lock(m_mutex);

    if (!timer) {
        return;
    }

    auto tp = std::chrono::steady_clock::now();
    tp += std::chrono::milliseconds(milliseconds);

    // Compare with the head *before* inserting: after the insert begin() is never later than tp,
    // so an earlier timer never woke the loop and fired only when the old head came due.
    const bool wasEmpty = m_queue.empty();
    const bool isNewHead = wasEmpty || tp < m_queue.begin()->first;

    m_queue[tp].emplace_back(timer);
    m_timersPlan[timer->m_timerId] = tp;

    if (isNewHead) {
        if (wasEmpty) {
            m_tempExecutionTime = tp.max();
            m_nextExecutionTime = tp;
        } else {
            m_tempExecutionTime = m_queue.begin()->first;
            m_nextExecutionTime = tp.max();
        }

        m_condition.notify_one();
    }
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
    m_queue[newTp].emplace_back(timer);

    itr->second = newTp;

    if (m_nextExecutionTime == tp) {
        m_tempExecutionTime = m_queue.begin()->first;
        m_nextExecutionTime = tp.max();

        m_condition.notify_one();
    }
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

    if (m_queue.empty()) {
        m_tempExecutionTime = tp.min();
        m_nextExecutionTime = tp.max();

        m_condition.notify_one();
    } else if (m_nextExecutionTime == tp) {
        m_tempExecutionTime = m_queue.begin()->first;
        m_nextExecutionTime = tp.max();

        m_condition.notify_one();
    }
}

void TimerLoop::trigger()
{
    std::unique_lock<std::mutex> lock(m_mutex);

    if (m_queue.empty()) {
        m_condition.wait(lock, [this]() { return !m_queue.empty() || !m_isActive; });
    } else {
        m_condition.wait_until(lock, m_nextExecutionTime, [this]() {
            return m_tempExecutionTime < m_nextExecutionTime || !m_isActive;
        });
        if (m_tempExecutionTime < m_nextExecutionTime) {
            m_nextExecutionTime = m_tempExecutionTime;
            m_tempExecutionTime = m_tempExecutionTime.max();
        }
    }

    if (m_queue.empty()) {
        return;
    }

    auto curTime = std::chrono::steady_clock::now();
    if (curTime < m_nextExecutionTime) {
        return;
    }

    auto itr = m_queue.begin();
    LOG_TRACE("[" << itr->first.time_since_epoch().count() << "] timers.size():" << itr->second.size());
    auto timers = std::move(itr->second);
    m_queue.erase(itr);
    if (!m_queue.empty()) {
        itr = m_queue.begin();
        m_nextExecutionTime = itr->first;
    }

    lock.unlock();

    for (auto &timer : timers) {
        timer->invoke();
    }
}

} // namespace psi::thread
