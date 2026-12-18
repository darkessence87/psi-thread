#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "psi/comm/Subscription.h"

namespace psi::thread {

namespace detail {
class TimedWaiter;
}

/**
 * @brief A thread that calls functions at the time they were given for.
 *
 * All of them run on this one thread, one after another: a function that takes long delays the
 * others. A function is called well under a millisecond after its time, on Windows too. The
 * time is taken as "that long from now": a change of the system clock does not move it.
 */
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
    using SteadyTimePoint = std::chrono::steady_clock::time_point;
    std::map<SteadyTimePoint, std::vector<Func>> m_queue;

    std::atomic<bool> m_isActive;
    std::mutex m_mutex;
    /// The sleep of the thread. Before m_thread: the thread uses it from its first moment.
    std::unique_ptr<detail::TimedWaiter> m_waiter;
    std::thread m_thread;

    psi::comm::Subscription m_crashSub;
};

} // namespace psi::thread
