#include "TimedWaiter.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

namespace psi::thread::detail {

#ifdef _WIN32

TimedWaiter::TimedWaiter()
{
    m_event = CreateEventW(nullptr, FALSE /*auto reset*/, FALSE, nullptr);
    // Windows 10 1803 and later; without it the wait falls back to the precision of the tick.
    m_timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!m_timer) {
        m_timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    }
}

TimedWaiter::~TimedWaiter()
{
    if (m_timer) {
        CloseHandle(m_timer);
    }
    if (m_event) {
        CloseHandle(m_event);
    }
}

void TimedWaiter::notify()
{
    m_notified = true;
    SetEvent(m_event);
}

void TimedWaiter::wait(std::unique_lock<std::mutex> &lock)
{
    if (!m_notified) {
        lock.unlock();
        WaitForSingleObject(m_event, INFINITE);
        lock.lock();
    }
    m_notified = false;
}

void TimedWaiter::waitUntil(std::unique_lock<std::mutex> &lock, TimePoint until)
{
    if (!m_notified) {
        const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(until - std::chrono::steady_clock::now());
        if (left.count() > 0) {
            LARGE_INTEGER due;
            due.QuadPart = -((left.count() + 99) / 100); // relative, in units of 100 ns
            if (m_timer && SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE)) {
                HANDLE handles[2] = {m_event, m_timer};
                lock.unlock();
                WaitForMultipleObjects(2, handles, FALSE, INFINITE);
                lock.lock();
            } else {
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(left).count() + 1;
                lock.unlock();
                WaitForSingleObject(m_event, static_cast<DWORD>(ms > 0x7fffffff ? 0x7fffffff : ms));
                lock.lock();
            }
        }
    }
    m_notified = false;
}

#else

TimedWaiter::TimedWaiter() = default;
TimedWaiter::~TimedWaiter() = default;

void TimedWaiter::notify()
{
    m_notified = true;
    m_condition.notify_one();
}

void TimedWaiter::wait(std::unique_lock<std::mutex> &lock)
{
    m_condition.wait(lock, [this]() { return m_notified; });
    m_notified = false;
}

void TimedWaiter::waitUntil(std::unique_lock<std::mutex> &lock, TimePoint until)
{
    m_condition.wait_until(lock, until, [this]() { return m_notified; });
    m_notified = false;
}

#endif

} // namespace psi::thread::detail
