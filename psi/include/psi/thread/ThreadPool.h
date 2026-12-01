#pragma once

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "ILoop.h"
#include "psi/comm/Subscription.h"

namespace psi::thread {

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

private:
    /// @brief Run one queued task; @c false if there was none (after waiting while active).
    bool trigger();
    void onThreadUpdate();

private:
    mutable std::mutex m_mutex;
    std::condition_variable m_condition;
    std::vector<std::thread> m_threads;
    std::queue<Func> m_queue;
    std::atomic<bool> m_isActive;
    std::atomic<bool> m_interruptImmediately;
    uint8_t m_maxNumberOfThreads;
    std::atomic<uint8_t> m_aliveThreads = 0;
    std::map<std::thread::id, comm::Subscription> m_onCrashSubs;
};

} // namespace psi::thread
