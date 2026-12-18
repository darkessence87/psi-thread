#include "psi/thread/ThreadPool.h"

#include "psi/thread/CrashHandler.h"

#include "Spin.h"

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

ThreadPool::ThreadPool(uint8_t numberOfThreads)
    : m_idleSpinUs(detail::DEFAULT_IDLE_SPIN_US)
    , m_isActive(false)
    , m_interruptImmediately(false)
    , m_maxNumberOfThreads(numberOfThreads)
{
}

ThreadPool::~ThreadPool()
{
    interrupt();
}

void ThreadPool::run()
{
    if (m_isActive) {
        return;
    }

    m_isActive = true;

    for (uint8_t i = 0; i < m_maxNumberOfThreads; ++i) {
        m_threads.emplace_back(std::thread(std::bind(&ThreadPool::onThreadUpdate, this)));
    }

    while (m_aliveThreads < m_maxNumberOfThreads) {
        std::this_thread::sleep_for(std::chrono::microseconds(1));
    }
}

void ThreadPool::join()
{
    for (auto &thread : m_threads) {
        if (thread.joinable()) {
            thread.join();
        }
    }
}

void ThreadPool::interrupt()
{
    if (m_isActive) {
        {
            // Under the lock, so a worker between its predicate check and its wait cannot miss it.
            std::lock_guard<std::mutex> lock(m_mutex);
            m_isActive = false;
        }
        m_condition.notify_all();
    }

    join();

    m_threads.clear();
}

void ThreadPool::interruptImmediately()
{
    m_interruptImmediately = true;
    interrupt();
}

void ThreadPool::onThreadUpdate()
{
    const auto threadId = std::this_thread::get_id();
    LOG_INFO("Start pool thread: " << threadId);

    auto runThread = [this]() {
        ++m_aliveThreads;

        while (m_isActive) {
            trigger();
        }

        // Drain what is left (trigger() checks the queue under the lock).
        while (!m_interruptImmediately && trigger()) {
        }
    };

    CrashHandler ch;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_onCrashSubs[threadId] = ch.crashEvent().subscribe([this](const auto &error, const auto &stacktrace) {
            LOG_ERROR("Crash in pool thread: " << std::this_thread::get_id() << ", error: [" << error << "]");
            LOG_ERROR(stacktrace);
        });
    }

    ch.invoke(runThread);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_onCrashSubs.erase(m_onCrashSubs.find(threadId));
    }

    --m_aliveThreads;

    LOG_INFO("Exit pool thread: " << threadId);
}

size_t ThreadPool::getWorkload() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_queue.size();
}

void ThreadPool::invoke(Func &&fn)
{
    if (!isRunning()) {
        return;
    }

    bool wake;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.emplace(std::move(fn));
        m_pending.fetch_add(1, std::memory_order_relaxed);
        // A thread that looks for work awake takes the task without being woken; waking a
        // sleeping one is a system call, which used to be paid for every task.
        wake = m_sleepers > 0 && m_spinners == 0;
    }
    // Outside the lock: the woken worker does not have to wait for it.
    if (wake) {
        m_condition.notify_one();
    }
}

void ThreadPool::setIdleSpin(std::chrono::microseconds spin)
{
    m_idleSpinUs.store(spin.count() > 0 ? spin.count() : 0);
}

bool ThreadPool::isRunning()
{
    return m_isActive;
}

bool ThreadPool::trigger()
{
    std::unique_lock<std::mutex> lock(m_mutex);

    if (m_queue.empty() && m_isActive) {
        // Look for work awake for a moment: the next task then needs no wake-up.
        const int64_t spin = m_idleSpinUs.load(std::memory_order_relaxed);
        if (spin > 0) {
            ++m_spinners;
            lock.unlock();
            detail::spinUntil(
                [this]() { return m_pending.load(std::memory_order_relaxed) > 0 || !m_isActive.load(std::memory_order_relaxed); },
                spin);
            lock.lock();
            --m_spinners;
        }
        if (m_queue.empty() && m_isActive) {
            ++m_sleepers;
            m_condition.wait(lock, [this]() { return !m_queue.empty() || !m_isActive; });
            --m_sleepers;
        }
    }

    if (m_queue.empty()) {
        return false;
    }

    auto fn = std::move(m_queue.front());
    m_queue.pop();
    m_pending.fetch_sub(1, std::memory_order_relaxed);
    // More tasks than awake threads: pass the wake-up on, so no task waits behind this one.
    const bool wakeNext = !m_queue.empty() && m_sleepers > 0 && m_spinners == 0;

    lock.unlock();
    if (wakeNext) {
        m_condition.notify_one();
    }

    fn();
    return true;
}

} // namespace psi::thread
