
#include "psi/test/psi_mock.h"

#include "psi/thread/PostponeLoop.h"
#include "psi/thread/ThreadPool.h"
#include "psi/thread/ThreadPoolQueued.h"

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>

using namespace psi::thread;
using namespace psi::test;

// ---------------------------------------------------------------------------
// PostponeLoop
// ---------------------------------------------------------------------------

TEST(PostponeLoop_Tests, isRunning_true_initially)
{
    PostponeLoop loop;
    EXPECT_TRUE(loop.isRunning());
}

TEST(PostponeLoop_Tests, interrupt_stops_loop)
{
    PostponeLoop loop;
    EXPECT_TRUE(loop.isRunning());
    loop.interrupt();
    EXPECT_FALSE(loop.isRunning());
}

TEST(PostponeLoop_Tests, invoke_executes_task_after_delay)
{
    PostponeLoop loop;

    auto cb = MockedFn<std::function<void()>>::create();
    EXPECT_CALL(cb, 1);

    auto tp = std::chrono::high_resolution_clock::now() + std::chrono::milliseconds(100);
    loop.invoke(cb->fn(), tp);

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
}

TEST(PostponeLoop_Tests, invoke_interrupted_before_delay)
{
    PostponeLoop loop;

    auto cb = MockedFn<std::function<void()>>::create();
    EXPECT_CALL(cb, 0);

    auto tp = std::chrono::high_resolution_clock::now() + std::chrono::milliseconds(2000);
    loop.invoke(cb->fn(), tp);

    loop.interrupt();
    EXPECT_FALSE(loop.isRunning());
}

TEST(PostponeLoop_Tests, invoke_multiple_tasks_same_timepoint)
{
    PostponeLoop loop;

    auto cb1 = MockedFn<std::function<void()>>::create();
    auto cb2 = MockedFn<std::function<void()>>::create();
    EXPECT_CALL(cb1, 1);
    EXPECT_CALL(cb2, 1);

    auto tp = std::chrono::high_resolution_clock::now() + std::chrono::milliseconds(100);
    loop.invoke(cb1->fn(), tp);
    loop.invoke(cb2->fn(), tp);

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
}

TEST(PostponeLoop_Tests, invoke_multiple_tasks_ordered)
{
    PostponeLoop loop;

    auto cb1 = MockedFn<std::function<void()>>::create();
    auto cb2 = MockedFn<std::function<void()>>::create();
    EXPECT_CALL(cb1, 1);
    EXPECT_CALL(cb2, 1);

    auto now = std::chrono::high_resolution_clock::now();
    loop.invoke(cb1->fn(), now + std::chrono::milliseconds(100));
    loop.invoke(cb2->fn(), now + std::chrono::milliseconds(200));

    std::this_thread::sleep_for(std::chrono::milliseconds(350));
}

// ---------------------------------------------------------------------------
// ThreadPool
// ---------------------------------------------------------------------------

TEST(ThreadPool_Tests, isRunning_false_before_run)
{
    ThreadPool pool(2);
    EXPECT_FALSE(pool.isRunning());
}

TEST(ThreadPool_Tests, isRunning_true_after_run)
{
    ThreadPool pool(2);
    pool.run();
    EXPECT_TRUE(pool.isRunning());
}

TEST(ThreadPool_Tests, interrupt_stops_pool)
{
    ThreadPool pool(2);
    pool.run();
    EXPECT_TRUE(pool.isRunning());
    pool.interrupt();
    EXPECT_FALSE(pool.isRunning());
}

TEST(ThreadPool_Tests, invoke_executes_task)
{
    ThreadPool pool(2);
    pool.run();

    std::atomic<int> count{0};
    pool.invoke([&count]() { ++count; });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    pool.interrupt();

    EXPECT_EQ(count.load(), 1);
}

TEST(ThreadPool_Tests, invoke_multiple_tasks_all_executed)
{
    ThreadPool pool(4);
    pool.run();

    std::atomic<int> count{0};
    for (int i = 0; i < 20; ++i) {
        pool.invoke([&count]() { ++count; });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    pool.interrupt();

    EXPECT_EQ(count.load(), 20);
}

TEST(ThreadPool_Tests, interruptImmediately_stops_pool)
{
    ThreadPool pool(2);
    pool.run();
    EXPECT_TRUE(pool.isRunning());
    pool.interruptImmediately();
    EXPECT_FALSE(pool.isRunning());
}

// ---------------------------------------------------------------------------
// ThreadPoolQueued
// ---------------------------------------------------------------------------

TEST(ThreadPoolQueued_Tests, isRunning_false_before_run)
{
    ThreadPoolQueued pool(2);
    EXPECT_FALSE(pool.isRunning());
}

TEST(ThreadPoolQueued_Tests, isRunning_true_after_run)
{
    ThreadPoolQueued pool(2);
    pool.run();
    EXPECT_TRUE(pool.isRunning());
}

TEST(ThreadPoolQueued_Tests, interrupt_stops_pool)
{
    ThreadPoolQueued pool(2);
    pool.run();
    EXPECT_TRUE(pool.isRunning());
    pool.interrupt();
    EXPECT_FALSE(pool.isRunning());
}

TEST(ThreadPoolQueued_Tests, invoke_executes_task)
{
    ThreadPoolQueued pool(2);
    pool.run();

    std::atomic<int> count{0};
    pool.invoke([&count]() { ++count; });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    pool.interrupt();

    EXPECT_EQ(count.load(), 1);
}

TEST(ThreadPoolQueued_Tests, invoke_multiple_tasks_all_executed)
{
    ThreadPoolQueued pool(4);
    pool.run();

    std::atomic<int> count{0};
    for (int i = 0; i < 20; ++i) {
        pool.invoke([&count]() { ++count; });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    pool.interrupt();

    EXPECT_EQ(count.load(), 20);
}

TEST(ThreadPoolQueued_Tests, interruptImmediately_stops_pool)
{
    ThreadPoolQueued pool(2);
    pool.run();
    EXPECT_TRUE(pool.isRunning());
    pool.interruptImmediately();
    EXPECT_FALSE(pool.isRunning());
}

// ---------------------------------------------------------------------------
// Paths not covered above: calls on a pool that is not running, workload,
// join, and a task that crashes a pool thread.
// ---------------------------------------------------------------------------

TEST(ThreadPool_Tests, run_twice_starts_the_threads_once)
{
    ThreadPool pool(2);
    pool.run();
    pool.run(); // no second set of threads, no hang
    EXPECT_TRUE(pool.isRunning());

    std::atomic<int> count{0};
    pool.invoke([&count]() { ++count; });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    pool.interrupt();
    EXPECT_EQ(count.load(), 1);
}

TEST(ThreadPool_Tests, invoke_before_run_is_dropped)
{
    ThreadPool pool(2);
    std::atomic<int> count{0};
    pool.invoke([&count]() { ++count; }); // not running: dropped, not queued
    EXPECT_EQ(pool.getWorkload(), size_t(0));

    pool.run();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    pool.interrupt();
    EXPECT_EQ(count.load(), 0);
}

TEST(ThreadPool_Tests, getWorkload_counts_queued_tasks)
{
    ThreadPool pool(1);
    pool.run();

    std::atomic<bool> release{false};
    pool.invoke([&release]() {
        while (!release) {
            std::this_thread::yield();
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // the blocker is running now
    pool.invoke([]() {});
    pool.invoke([]() {});
    EXPECT_EQ(pool.getWorkload(), size_t(2));

    release = true;
    pool.interrupt();
    EXPECT_EQ(pool.getWorkload(), size_t(0)); // drained before the threads exited
}

TEST(ThreadPool_Tests, crashing_task_is_reported_and_the_pool_keeps_working)
{
    ThreadPool pool(2);
    pool.run();

    std::atomic<int> count{0};
    pool.invoke([]() { throw std::runtime_error("pool task boom"); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // the crash left the pool thread (CrashHandler reports it); the other thread still works
    pool.invoke([&count]() { ++count; });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    pool.interrupt();
    EXPECT_EQ(count.load(), 1);
}

TEST(ThreadPoolQueued_Tests, run_twice_starts_the_threads_once)
{
    ThreadPoolQueued pool(2);
    pool.run();
    pool.run();
    EXPECT_TRUE(pool.isRunning());
    pool.interrupt();
    EXPECT_FALSE(pool.isRunning());
}

TEST(ThreadPoolQueued_Tests, invoke_after_interrupt_is_dropped)
{
    ThreadPoolQueued pool(2);
    pool.run();
    pool.interrupt();

    std::atomic<int> count{0};
    pool.invoke([&count]() { ++count; }); // no running thread: dropped
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_EQ(count.load(), 0);
}

TEST(ThreadPoolQueued_Tests, getWorkload_sums_the_threads_queues)
{
    ThreadPoolQueued pool(2);
    pool.run();

    std::atomic<bool> release{false};
    auto blocker = [&release]() {
        while (!release) {
            std::this_thread::yield();
        }
    };
    pool.invoke(blocker); // thread 0
    pool.invoke(blocker); // thread 1
    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // both blockers are running now
    pool.invoke([]() {}); // queued on thread 0
    pool.invoke([]() {}); // queued on thread 1
    pool.invoke([]() {}); // queued on thread 0
    EXPECT_EQ(pool.getWorkload(), size_t(3));

    release = true;
    pool.interrupt();
    EXPECT_EQ(pool.getWorkload(), size_t(0));
}

TEST(ThreadPoolQueued_Tests, join_returns_after_interrupt)
{
    ThreadPoolQueued pool(2);
    pool.run();
    pool.interrupt();
    pool.join(); // threads are already joined by interrupt(): must not hang or throw
    EXPECT_FALSE(pool.isRunning());
}

TEST(ThreadPoolQueued_Tests, crashing_thread_hands_its_queue_to_the_others)
{
    ThreadPoolQueued pool(2);
    pool.run();

    std::atomic<bool> release{false};
    std::atomic<int> count{0};

    // thread 0: a task that crashes; thread 1: a blocker, so that what we queue next on thread 0
    // is still waiting there when it crashes
    pool.invoke([&release]() {
        while (!release) {
            std::this_thread::yield();
        }
        throw std::runtime_error("queued thread boom");
    });
    pool.invoke([&release]() {
        while (!release) {
            std::this_thread::yield();
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // both blockers are running now
    pool.invoke([&count]() { ++count; }); // thread 0, behind the crashing task
    pool.invoke([&count]() { ++count; }); // thread 1, behind the blocker
    pool.invoke([&count]() { ++count; }); // thread 0, behind the crashing task
    EXPECT_EQ(pool.getWorkload(), size_t(3));

    release = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // thread 0 crashed: its two remaining tasks were redirected to thread 1 and ran there
    EXPECT_EQ(count.load(), 3);
    EXPECT_TRUE(pool.isRunning()); // thread 1 is still alive
    pool.interrupt();
}

TEST(ThreadPoolQueued_Tests, last_thread_crashing_leaves_nothing_to_redirect_to)
{
    ThreadPoolQueued pool(1);
    pool.run();

    std::atomic<int> count{0};
    pool.invoke([]() { throw std::runtime_error("only thread boom"); });
    pool.invoke([&count]() { ++count; }); // queued behind the crash; no other thread to take it
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    EXPECT_FALSE(pool.isRunning());
    EXPECT_EQ(count.load(), 0);
}

// ---------------------------------------------------------------------------
// PostponeLoop: calls on a stopped loop
// ---------------------------------------------------------------------------

TEST(PostponeLoop_Tests, invoke_after_interrupt_is_dropped)
{
    PostponeLoop loop;
    loop.interrupt();

    auto cb = MockedFn<std::function<void()>>::create();
    EXPECT_CALL(cb, 0);
    loop.invoke(cb->fn(), std::chrono::high_resolution_clock::now());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

TEST(PostponeLoop_Tests, crashing_task_stops_the_loop_without_taking_the_process_down)
{
    PostponeLoop loop;
    loop.invoke([]() { throw std::runtime_error("postponed boom"); }, std::chrono::high_resolution_clock::now());
    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    // the crash is reported by the loop's CrashHandler and ends its thread
    EXPECT_FALSE(loop.isRunning());
    loop.interrupt(); // joins the finished thread; must not hang
}
