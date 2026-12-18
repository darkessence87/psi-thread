#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "ILoop.h"
#include "psi/comm/Subscription.h"

namespace psi::thread {

/**
 * @brief Threads that take tasks from one queue: a task runs on whichever thread is free first.
 *
 * See ILoop for what run(), invoke(), interrupt(), interruptImmediately() and join() promise.
 */
class ThreadPool : public ILoop
{
public:
    ThreadPool(uint8_t numberOfThreads);
    virtual ~ThreadPool() override;

public: /// implements ILoop
    void run() override;
    void invoke(Func &&) override;
    void interrupt() override;
    void interruptImmediately() override;
    bool isRunning() override;
    size_t getWorkload() const override;
    void join() override;

    /**
     * @brief How long a thread without work stays awake and looks for a task before it sleeps.
     *
     * Default: 50 microseconds. While tasks keep coming at least that often, they are handed
     * over without the system calls of sleeping and waking, at the price of a busy core for that
     * long after the last task. 0 = sleep at once. An idle pool sleeps in either case.
     */
    void setIdleSpin(std::chrono::microseconds spin);

private:
    /// @brief Run one queued task; @c false if there was none (after waiting while active).
    bool trigger();
    void onThreadUpdate();

private:
    mutable std::mutex m_mutex;
    std::condition_variable m_condition;
    std::vector<std::thread> m_threads;
    std::queue<Func> m_queue;
    /// The size of m_queue, for the threads that look for work without the lock.
    std::atomic<size_t> m_pending = 0;
    /// Threads that sleep in m_condition, and threads that look for work awake (under m_mutex).
    size_t m_sleepers = 0;
    size_t m_spinners = 0;
    std::atomic<int64_t> m_idleSpinUs;
    std::atomic<bool> m_isActive;
    std::atomic<bool> m_interruptImmediately;
    uint8_t m_maxNumberOfThreads;
    std::atomic<uint8_t> m_aliveThreads = 0;
    std::map<std::thread::id, comm::Subscription> m_onCrashSubs;
};

} // namespace psi::thread
