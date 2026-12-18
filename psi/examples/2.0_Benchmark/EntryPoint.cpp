// Benchmark of psi-thread: throughput and latency of the pools, precision and cost of the timers.
//
//   PSI_EXAMPLE_2.0_Benchmark [pools] [scaling] [blocking] [handoff] [timers] [timercost]
//
// Without arguments every part runs.

#include "psi/thread/PostponeLoop.h"
#include "psi/thread/ThreadPool.h"
#include "psi/thread/ThreadPoolQueued.h"
#include "psi/thread/Timer.h"
#include "psi/thread/TimerLoop.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace psi::thread;
using Clock = std::chrono::steady_clock;

#if defined(__clang__)
// printf with literal formats and the argv of main.
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-libc-call"
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage"
#endif

namespace {

double secondsSince(Clock::time_point t)
{
    return std::chrono::duration<double>(Clock::now() - t).count();
}

int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
}

struct Percentiles {
    double p50 = 0, p99 = 0, max = 0;
};

Percentiles percentiles(std::vector<int64_t> ns)
{
    Percentiles p;
    if (ns.empty()) {
        return p;
    }
    std::sort(ns.begin(), ns.end());
    p.p50 = static_cast<double>(ns[ns.size() / 2]) / 1000.0;
    p.p99 = static_cast<double>(ns[(std::min)(ns.size() - 1, ns.size() * 99 / 100)]) / 1000.0;
    p.max = static_cast<double>(ns.back()) / 1000.0;
    return p;
}

std::unique_ptr<ILoop> makePool(bool queued, uint8_t workers)
{
    if (queued) {
        return std::make_unique<ThreadPoolQueued>(workers);
    }
    return std::make_unique<ThreadPool>(workers);
}

const char *poolName(bool queued)
{
    return queued ? "ThreadPoolQueued" : "ThreadPool      ";
}

// A fixed amount of work that the compiler cannot remove.
std::atomic<uint64_t> g_sink {0};
void spin(uint32_t rounds)
{
    uint64_t x = 88172645463325252ull;
    for (uint32_t i = 0; i < rounds; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    g_sink.fetch_add(x, std::memory_order_relaxed);
}

uint32_t roundsFor(double microseconds)
{
    const uint32_t probe = 20'000'000;
    const auto t = Clock::now();
    spin(probe);
    const double nsPerRound = secondsSince(t) * 1e9 / probe;
    return static_cast<uint32_t>(microseconds * 1000.0 / nsPerRound);
}

/// Submit @p total tasks from @p producers threads and wait for all of them; returns tasks per second.
double runTasks(ILoop &pool, uint32_t producers, uint32_t total, uint32_t workRounds)
{
    std::atomic<uint32_t> done {0};
    const uint32_t perProducer = total / producers;
    const uint32_t all = perProducer * producers;

    const auto start = Clock::now();
    std::vector<std::thread> threads;
    for (uint32_t p = 0; p < producers; ++p) {
        threads.emplace_back([&pool, &done, perProducer, workRounds]() {
            for (uint32_t i = 0; i < perProducer; ++i) {
                pool.invoke([&done, workRounds]() {
                    if (workRounds) {
                        spin(workRounds);
                    }
                    done.fetch_add(1, std::memory_order_relaxed);
                });
            }
        });
    }
    for (auto &t : threads) {
        t.join();
    }
    while (done.load(std::memory_order_relaxed) < all) {
        std::this_thread::yield();
    }
    return all / secondsSince(start);
}

void benchPools()
{
    std::printf("\n== Empty tasks: tasks per second (1 000 000 tasks) ==\n");
    std::printf("%-17s %8s %10s %14s\n", "pool", "workers", "producers", "tasks/s");
    for (bool queued : {false, true}) {
        for (uint32_t producers : {1u, 4u}) {
            for (uint8_t workers : {uint8_t(1), uint8_t(2), uint8_t(4), uint8_t(8), uint8_t(16)}) {
                auto pool = makePool(queued, workers);
                pool->run();
                const double rate = runTasks(*pool, producers, 1'000'000, 0);
                pool->interrupt();
                std::printf("%-17s %8u %10u %14.0f\n", poolName(queued), workers, producers, rate);
                std::fflush(stdout);
            }
        }
    }
}

void benchScaling()
{
    const uint32_t rounds = roundsFor(10.0);
    std::printf("\n== Tasks of about 10 us: tasks per second, and the share of the ideal (workers x 100 000) ==\n");
    std::printf("%-17s %8s %14s %8s\n", "pool", "workers", "tasks/s", "ideal");
    for (bool queued : {false, true}) {
        double one = 0;
        for (uint8_t workers : {uint8_t(1), uint8_t(2), uint8_t(4), uint8_t(8), uint8_t(16)}) {
            auto pool = makePool(queued, workers);
            pool->run();
            const double rate = runTasks(*pool, 1, 100'000u * (std::min)(workers, uint8_t(4)), rounds);
            pool->interrupt();
            if (workers == 1) {
                one = rate;
            }
            std::printf("%-17s %8u %14.0f %7.0f%%\n", poolName(queued), workers, rate, 100.0 * rate / (one * workers));
            std::fflush(stdout);
        }
    }
}

void benchBlocking()
{
    std::printf("\n== One task of 200 ms, then 400 short tasks, 4 workers: how long the short ones wait ==\n");
    std::printf("%-17s %12s %12s %12s %16s\n", "pool", "p50 ms", "p99 ms", "max ms", "over 50 ms");
    for (bool queued : {false, true}) {
        auto pool = makePool(queued, 4);
        pool->run();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

        const uint32_t n = 400;
        std::vector<int64_t> waited(n, 0);
        std::atomic<uint32_t> done {0};
        pool->invoke([]() { std::this_thread::sleep_for(std::chrono::milliseconds(200)); });
        const int64_t start = nowNs();
        for (uint32_t i = 0; i < n; ++i) {
            pool->invoke([&waited, &done, start, i]() {
                waited[i] = nowNs() - start;
                done.fetch_add(1, std::memory_order_relaxed);
            });
        }
        while (done.load() < n) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        pool->interrupt();

        const auto late = std::count_if(waited.begin(), waited.end(), [](int64_t w) { return w > 50'000'000; });
        const auto p = percentiles(waited);
        std::printf("%-17s %12.2f %12.2f %12.2f %10d of %u\n", poolName(queued), p.p50 / 1000, p.p99 / 1000,
                    p.max / 1000, static_cast<int>(late), n);
        std::fflush(stdout);
    }
}

void benchHandoff()
{
    std::printf("\n== One task into an idle pool (1 ms between tasks): time until it starts ==\n");
    std::printf("%-17s %8s %12s %12s %12s\n", "pool", "workers", "p50 us", "p99 us", "max us");
    for (bool queued : {false, true}) {
        for (uint8_t workers : {uint8_t(1), uint8_t(4)}) {
            auto pool = makePool(queued, workers);
            pool->run();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));

            const uint32_t n = 2000;
            std::vector<int64_t> waited(n, 0);
            std::atomic<uint32_t> done {0};
            for (uint32_t i = 0; i < n; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                const int64_t start = nowNs();
                pool->invoke([&waited, &done, start, i]() {
                    waited[i] = nowNs() - start;
                    done.fetch_add(1, std::memory_order_release);
                });
                while (done.load(std::memory_order_acquire) <= i) {
                    std::this_thread::yield();
                }
            }
            pool->interrupt();

            const auto p = percentiles(waited);
            std::printf("%-17s %8u %12.1f %12.1f %12.1f\n", poolName(queued), workers, p.p50, p.p99, p.max);
            std::fflush(stdout);
        }
    }
}

void benchTimers()
{
    std::printf("\n== Timers: how late they fire (fired - asked) ==\n");
    std::printf("%-14s %10s %8s %12s %12s %12s\n", "what", "asked ms", "samples", "p50 ms", "p99 ms", "max ms");

    {
        TimerLoop loop;
        for (int ms : {1, 5, 20, 100}) {
            const uint32_t n = ms >= 100 ? 20 : 100;
            std::vector<int64_t> late;
            for (uint32_t i = 0; i < n; ++i) {
                auto timer = std::make_shared<Timer>(i + 1, loop);
                std::atomic<int64_t> fired {0};
                const int64_t start = nowNs();
                timer->start(ms, [&fired]() { fired.store(nowNs()); });
                while (!fired.load()) {
                    std::this_thread::sleep_for(std::chrono::microseconds(200));
                }
                late.push_back(fired.load() - start - int64_t(ms) * 1'000'000);
                timer->stop();
            }
            const auto p = percentiles(late);
            std::printf("%-14s %10d %8u %12.3f %12.3f %12.3f\n", "Timer", ms, n, p.p50 / 1000, p.p99 / 1000,
                        p.max / 1000);
            std::fflush(stdout);
        }

        // Periodic: 200 ticks of 10 ms should take 2000 ms.
        auto timer = std::make_shared<Timer>(1000, loop);
        std::atomic<uint32_t> ticks {0};
        std::atomic<int64_t> last {0};
        const int64_t start = nowNs();
        timer->startPeriodic(10, [&ticks, &last]() {
            last.store(nowNs());
            ticks.fetch_add(1);
        });
        while (ticks.load() < 200) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const uint32_t counted = ticks.load();
        const double total = static_cast<double>(last.load() - start) / 1e6;
        timer->stop();
        std::printf("%-14s %10d %8u   took %.1f ms instead of %u ms: %.3f ms late per tick\n", "Timer periodic", 10,
                    counted, total, counted * 10, (total - counted * 10.0) / counted);
        std::fflush(stdout);
        loop.interrupt();
    }

    {
        PostponeLoop loop;
        for (int ms : {1, 5, 20}) {
            const uint32_t n = 100;
            std::vector<int64_t> late;
            for (uint32_t i = 0; i < n; ++i) {
                std::atomic<int64_t> fired {0};
                const int64_t start = nowNs();
                loop.invoke([&fired]() { fired.store(nowNs()); },
                            std::chrono::high_resolution_clock::now() + std::chrono::milliseconds(ms));
                while (!fired.load()) {
                    std::this_thread::sleep_for(std::chrono::microseconds(200));
                }
                late.push_back(fired.load() - start - int64_t(ms) * 1'000'000);
            }
            const auto p = percentiles(late);
            std::printf("%-14s %10d %8u %12.3f %12.3f %12.3f\n", "PostponeLoop", ms, n, p.p50 / 1000, p.p99 / 1000,
                        p.max / 1000);
            std::fflush(stdout);
        }
        loop.interrupt();
    }
}

void benchTimerCost()
{
    std::printf("\n== Timers: cost of the calls ==\n");
    TimerLoop loop;
    for (uint32_t count : {100u, 10'000u, 100'000u}) {
        std::vector<std::shared_ptr<Timer>> timers;
        timers.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            timers.push_back(std::make_shared<Timer>(i + 1, loop));
        }
        auto t = Clock::now();
        for (uint32_t i = 0; i < count; ++i) {
            timers[i]->start(60'000 + static_cast<int>(i % 1000), []() {});
        }
        const double startNs = secondsSince(t) * 1e9 / count;
        t = Clock::now();
        for (uint32_t i = 0; i < count; ++i) {
            timers[i]->restart();
        }
        const double restartNs = secondsSince(t) * 1e9 / count;
        t = Clock::now();
        for (uint32_t i = 0; i < count; ++i) {
            timers[i]->stop();
        }
        const double stopNs = secondsSince(t) * 1e9 / count;
        std::printf("%7u timers: start %6.0f ns, restart %6.0f ns, stop %6.0f ns\n", count, startNs, restartNs,
                    stopNs);
        std::fflush(stdout);
    }

    // Many periodic timers of 1 ms on the one thread of the loop.
    for (uint32_t count : {100u, 1000u, 5000u}) {
        std::vector<std::shared_ptr<Timer>> timers;
        std::atomic<uint64_t> ticks {0};
        for (uint32_t i = 0; i < count; ++i) {
            timers.push_back(std::make_shared<Timer>(1'000'000 + i, loop));
            timers.back()->startPeriodic(1, [&ticks]() { ticks.fetch_add(1, std::memory_order_relaxed); });
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const uint64_t before = ticks.load();
        const auto t = Clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        const double rate = static_cast<double>(ticks.load() - before) / secondsSince(t);
        for (auto &timer : timers) {
            timer->stop();
        }
        std::printf("%7u periodic timers of 1 ms: %9.0f ticks/s, asked %u (%.0f%%)\n", count, rate, count * 1000,
                    100.0 * rate / (count * 1000.0));
        std::fflush(stdout);
    }
    loop.interrupt();
}

} // namespace

int main(int argc, char **argv)
{
    std::vector<std::string> parts(argv + 1, argv + argc);
    auto wanted = [&parts](const char *name) {
        return parts.empty() || std::find(parts.begin(), parts.end(), name) != parts.end();
    };

    std::printf("hardware threads: %u\n", std::thread::hardware_concurrency());

    if (wanted("pools")) {
        benchPools();
    }
    if (wanted("scaling")) {
        benchScaling();
    }
    if (wanted("blocking")) {
        benchBlocking();
    }
    if (wanted("handoff")) {
        benchHandoff();
    }
    if (wanted("timers")) {
        benchTimers();
    }
    if (wanted("timercost")) {
        benchTimerCost();
    }
    return 0;
}
