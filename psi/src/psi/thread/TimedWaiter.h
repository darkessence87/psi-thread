#pragma once

#include <chrono>
#include <mutex>

#ifndef _WIN32
#include <condition_variable>
#endif

namespace psi::thread::detail {

/**
 * @brief The sleep of a loop thread: until a time point, or until it is told that its plan changed.
 *
 * std::condition_variable::wait_until() is as precise as the system tick, which on Windows is
 * up to 15.6 ms: a timer of 1 ms fired after 15 ms. On Windows this waits on a high-resolution
 * waitable timer instead (well under a millisecond); elsewhere it is a condition variable.
 *
 * All three calls are made with the mutex of the loop held. A wait may return early: the caller
 * looks at its plan again in either case.
 */
class TimedWaiter final
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;

    TimedWaiter();
    ~TimedWaiter();

    /// @brief End the wait that runs now, or the next one if none does.
    void notify();
    /// @brief Sleep until notify().
    void wait(std::unique_lock<std::mutex> &lock);
    /// @brief Sleep until notify() or @p until, whichever comes first.
    void waitUntil(std::unique_lock<std::mutex> &lock, TimePoint until);

private:
    TimedWaiter(const TimedWaiter &) = delete;
    TimedWaiter &operator=(const TimedWaiter &) = delete;

private:
    bool m_notified = false;
#ifdef _WIN32
    void *m_event = nullptr;
    void *m_timer = nullptr;
#else
    std::condition_variable m_condition;
#endif
};

} // namespace psi::thread::detail
