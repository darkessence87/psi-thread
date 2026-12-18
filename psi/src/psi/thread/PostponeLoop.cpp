
#include "psi/thread/PostponeLoop.h"
#include "psi/thread/CrashHandler.h"

#include "TimedWaiter.h"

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
#endif

namespace psi::thread {

PostponeLoop::PostponeLoop()
    : m_isActive(true)
    , m_waiter(std::make_unique<detail::TimedWaiter>())
    , m_thread(std::bind(&PostponeLoop::onThreadUpdate, this))
{
}

PostponeLoop::~PostponeLoop()
{
    interrupt();
}

void PostponeLoop::onThreadUpdate()
{
    LOG_INFO("Start postpone thread:" << std::this_thread::get_id());

    psi::thread::CrashHandler ch;
    m_crashSub = ch.crashEvent().subscribe([this](const auto &error, const auto &) {
        LOG_ERROR("Crash in postpone thread: " << std::this_thread::get_id() << ", error: " << error);
    });
    ch.invoke([this]() {
        while (m_isActive) {
            trigger();
        }
    });

    m_isActive = false;
    m_crashSub.reset();

    LOG_INFO("Exit postpone thread:" << std::this_thread::get_id());
}

void PostponeLoop::interrupt()
{
    if (m_isActive) {
        // Under the lock, so the worker between its check and its wait cannot miss it.
        std::lock_guard<std::mutex> lock(m_mutex);
        m_isActive = false;
        m_waiter->notify();
    }

    if (m_thread.joinable()) {
        m_thread.join();
    }
}

bool PostponeLoop::isRunning()
{
    return m_isActive;
}

void PostponeLoop::invoke(Func &&fn, const TimePoint &tp)
{
    if (!isRunning()) {
        return;
    }

    // On the monotonic clock: high_resolution_clock is the system clock in libstdc++, and a
    // change of the system time used to move every postponed call with it.
    const auto when = std::chrono::steady_clock::now()
                      + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                          tp - std::chrono::high_resolution_clock::now());

    std::unique_lock<std::mutex> lock(m_mutex);

    // The thread sleeps until the head of the queue: only an earlier call changes its plan.
    const bool isNewHead = m_queue.empty() || when < m_queue.begin()->first;
    m_queue[when].emplace_back(std::move(fn));
    if (isNewHead) {
        m_waiter->notify();
    }
}

void PostponeLoop::trigger()
{
    std::unique_lock<std::mutex> lock(m_mutex);

    if (!m_isActive) {
        return;
    }

    if (m_queue.empty()) {
        m_waiter->wait(lock);
        return; // look again: the plan has changed
    }

    auto itr = m_queue.begin();
    if (std::chrono::steady_clock::now() < itr->first) {
        m_waiter->waitUntil(lock, itr->first);
        return; // look again: it is time, or the plan has changed
    }

    auto calls = std::move(itr->second);
    m_queue.erase(itr);

    lock.unlock();

    for (auto &fn : calls) {
        fn();
    }
}

} // namespace psi::thread
