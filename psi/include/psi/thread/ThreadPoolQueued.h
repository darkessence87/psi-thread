#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "psi/comm/Event.h"
#include "psi/comm/Subscription.h"
#include "psi/thread/ILoop.h"

namespace psi::thread {

/**
 * @brief Threads with a queue each.
 *
 * A task goes to a thread that has nothing to do, if there is one, otherwise to the threads in
 * turn. A thread that runs out of work takes over tasks that wait behind a running task of
 * another thread, so no task waits for a long one while a thread is free. The order in which
 * tasks start is therefore not the order in which they were given, unless the pool has one
 * thread.
 *
 * See ILoop for what run(), invoke(), interrupt(), interruptImmediately() and join() promise.
 */
class ThreadPoolQueued : public ILoop
{
    class SimpleThread final
    {
    public:
        SimpleThread(ThreadPoolQueued &pool, size_t index);
        ~SimpleThread();

        void run();
        void invoke(Func &&);
        /// @brief Run one task, its own or one taken over; @c false if there was none (after
        ///        waiting while active).
        bool trigger();
        void interrupt();
        void interruptImmediately();
        /// @brief Tell the thread to stop, without waiting for it: with @p immediately it drops
        ///        the tasks it has not started.
        void signalStop(bool immediately);
        bool isRunning();
        size_t getWorkload() const;
        void join();

        void onThreadUpdate();

        using OnCrashEvent = comm::Event<std::string /*error*/, std::string /*stacktrace*/>;
        OnCrashEvent::Interface &onCrashEvent();

    private:
        SimpleThread(const SimpleThread &) = delete;
        SimpleThread &operator=(const SimpleThread &) = delete;

        void execute(Func &fn);

    private:
        ThreadPoolQueued &m_pool;
        const size_t m_index;
        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        std::queue<Func> m_queue;
        /// Tasks in m_queue plus the one that runs: 0 = the thread has nothing to do.
        std::atomic<size_t> m_load = 0;
        /// The thread sleeps in m_condition (under m_mutex).
        bool m_sleeping = false;
        std::atomic<bool> m_isActive;
        std::atomic<bool> m_interruptImmediately;
        std::thread m_thread;
        OnCrashEvent m_onCrashEvent;

        friend class ThreadPoolQueued;
    };

public:
    ThreadPoolQueued(uint8_t numberOfThreads = 10);
    virtual ~ThreadPoolQueued() override;

public: // ILoop implementation
    void run() override;
    void invoke(Func &&) override;
    void interrupt() override;
    void interruptImmediately() override;
    bool isRunning() override;
    size_t getWorkload() const override;
    void join() override;

    /// @copydoc ThreadPool::setIdleSpin
    void setIdleSpin(std::chrono::microseconds spin);

private:
    /// @brief Take a task that waits behind another one in the queue of a thread other than
    ///        @p thief. @return false if no task waits anywhere.
    bool steal(size_t thief, Func &fn);

private:
    std::atomic<size_t> m_threadIndex = 0;
    std::atomic<uint8_t> m_aliveThreads = 0;
    std::atomic<int64_t> m_idleSpinUs;
    /// Set while the pool stops: a thread must not take over what interruptImmediately() drops.
    std::atomic<bool> m_stopping = false;
    std::vector<std::shared_ptr<SimpleThread>> m_threads;
    std::map<uint8_t, comm::Subscription> m_onCrashSubs;
    uint8_t m_maxNumberOfThreads;
};

} // namespace psi::thread
