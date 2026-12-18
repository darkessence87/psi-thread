#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "psi/comm/Subscription.h"
#include "psi/thread/Timer.h"

namespace psi::thread {

namespace detail {
class TimedWaiter;
}

/**
 * @brief The thread that fires the timers (Timer) given to it.
 *
 * All callbacks run on this one thread, one after another: a callback that takes long delays
 * every other timer of the loop. A timer fires well under a millisecond after its time, on
 * Windows too.
 */
class TimerLoop
{
    using Func = std::function<void()>;
    // Monotonic: libstdc++ high_resolution_clock is the system clock, which jumps with clock changes.
    using TimePoint = std::chrono::time_point<std::chrono::steady_clock>;

public:
    TimerLoop();
    virtual ~TimerLoop();

    void addTimer(std::shared_ptr<Timer>, int);
    void restartTimer(size_t);
    void removeTimer(size_t);

    void interrupt();
    bool isRunning();

private:
    void trigger();
    void onThreadUpdate();
    /// @brief Plan @p timer for @p tp (with m_mutex held).
    void plan(std::shared_ptr<Timer> timer, TimePoint tp);
    /// @brief Plan the next tick of a periodic timer that was due at @p due.
    void addNextTick(std::shared_ptr<Timer> timer, TimePoint due, int milliseconds);

private:
    std::map<TimePoint, std::vector<std::shared_ptr<Timer>>> m_queue;
    std::map<size_t, TimePoint> m_timersPlan;

    std::atomic<bool> m_isActive;
    std::mutex m_mutex;
    /// The sleep of the thread. Before m_thread: the thread uses it from its first moment.
    std::unique_ptr<detail::TimedWaiter> m_waiter;
    std::thread m_thread;

    psi::comm::Subscription m_crashSub;

    friend class Timer;
};

} // namespace psi::thread
