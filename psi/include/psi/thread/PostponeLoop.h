#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include "psi/comm/Subscription.h"

namespace psi::thread {

class PostponeLoop
{
    using Func = std::function<void()>;
    using TimePoint = std::chrono::time_point<std::chrono::high_resolution_clock>;

public:
    PostponeLoop();
    virtual ~PostponeLoop();

    void invoke(Func &&, const TimePoint &);
    void interrupt();
    bool isRunning();

private:
    void trigger();
    void onThreadUpdate();

private:
    TimePoint m_nextExecutionTime;
    std::map<TimePoint, std::vector<Func>> m_queue;

    std::atomic<bool> m_isActive;
    std::mutex m_mutex;
    std::condition_variable m_condition;
    std::thread m_thread;

    psi::comm::Subscription m_crashSub;
};

} // namespace psi::thread
