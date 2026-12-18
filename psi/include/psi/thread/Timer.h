
#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>

namespace psi::thread {

class TimerLoop;

/**
 * @brief A timer of a TimerLoop: calls a function once after a time, or again and again.
 *
 * The function is called on the thread of the loop. A periodic timer keeps its period: a tick
 * is planned from the time the one before was due, not from the time it was handled.
 */
class Timer final : public std::enable_shared_from_this<Timer>
{
    using Func = std::function<void()>;

public:
    Timer(size_t, TimerLoop &);
    ~Timer();

    void start(int /*milliseconds*/, const Func &);
    void startPeriodic(int /*milliseconds*/, const Func &);
    void restart();
    void stop();
    bool isRunning() const;

private:
    /// @brief Called by the loop when the timer is due; @p due is the time it was planned for.
    void invoke(std::chrono::steady_clock::time_point due);

private:
    TimerLoop &m_loop;
    const size_t m_timerId;
    Func m_function;
    int m_length;
    bool m_isPeriodic;

    std::atomic<bool> m_isActive;

    friend class TimerLoop;

private:
    Timer(const Timer &) = delete;
    Timer &operator=(const Timer &) = delete;
};

} // namespace psi::thread
