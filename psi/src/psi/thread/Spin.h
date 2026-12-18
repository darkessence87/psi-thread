#pragma once

#include <chrono>
#include <cstdint>
#include <thread>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

namespace psi::thread::detail {

/// How long an idle pool thread looks for work before it sleeps (see ThreadPool::setIdleSpin).
constexpr int64_t DEFAULT_IDLE_SPIN_US = 50;

inline void cpuRelax()
{
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
    _mm_pause();
#else
    std::this_thread::yield();
#endif
}

/// Busy-waits until @p done returns true, at most @p microseconds.
template <typename Pred>
void spinUntil(Pred &&done, int64_t microseconds)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(microseconds);
    for (;;) {
        for (int i = 0; i < 64; ++i) {
            if (done()) {
                return;
            }
            cpuRelax();
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return;
        }
    }
}

} // namespace psi::thread::detail
