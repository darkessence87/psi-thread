
#include "psi/test/psi_mock.h"

#include "psi/thread/Timer.h"
#include "psi/thread/TimerLoop.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace psi::thread;
using namespace psi::test;

struct TimerTests {
    using TimerCallback = std::function<void()>;

    TimerTests()
    {
        m_timerLoop = std::make_shared<TimerLoop>();

        m_timer1 = std::make_shared<Timer>(++m_timerCounter, *m_timerLoop);
        m_timer2 = std::make_shared<Timer>(++m_timerCounter, *m_timerLoop);
        m_timer3 = std::make_shared<Timer>(++m_timerCounter, *m_timerLoop);
        m_timer4 = std::make_shared<Timer>(++m_timerCounter, *m_timerLoop);
        m_timer5 = std::make_shared<Timer>(++m_timerCounter, *m_timerLoop);

        m_timer1Cb = MockedFn<TimerCallback>::create();
        m_timer2Cb = MockedFn<TimerCallback>::create();
        m_timer3Cb = MockedFn<TimerCallback>::create();
        m_timer4Cb = MockedFn<TimerCallback>::create();
        m_timer5Cb = MockedFn<TimerCallback>::create();
    }

    std::shared_ptr<TimerLoop> m_timerLoop;
    std::atomic<size_t> m_timerCounter;

    std::shared_ptr<Timer> m_timer1;
    std::shared_ptr<Timer> m_timer2;
    std::shared_ptr<Timer> m_timer3;
    std::shared_ptr<Timer> m_timer4;
    std::shared_ptr<Timer> m_timer5;

    std::shared_ptr<MockedFn<TimerCallback>> m_timer1Cb;
    std::shared_ptr<MockedFn<TimerCallback>> m_timer2Cb;
    std::shared_ptr<MockedFn<TimerCallback>> m_timer3Cb;
    std::shared_ptr<MockedFn<TimerCallback>> m_timer4Cb;
    std::shared_ptr<MockedFn<TimerCallback>> m_timer5Cb;
};

// Actions: start(1), stop(2), restart(3), finished(4), running(5)
// Possible 13 cases:
// 1111
// 1f23     = start -> finished -> stop -> restart
// 1r23     = start -> running -> stop -> restart
// 1f3f2    = start -> finished -> restart -> finished -> stop
// 1f3r2    = start -> finished -> restart -> running -> stop
// 1r3f2    = start -> running -> restart -> finished -> stop
// 1r3r2    = start -> running -> restart -> running -> stop
// 21f3     = stop -> start -> finished -> restart
// 21r3     = stop -> start -> running -> restart
// 23_1     = stop -> restart -> finished/running -> start
// 3_1f2    = restart -> finished/running -> start -> finished -> stop
// 3_1r2    = restart -> finished/running -> start -> running -> stop
// 3_21     = restart -> finished/running -> stop -> start

TEST(Timer_Tests, SingleTimer_StartSpam)
{
    TimerTests test;
    // InSequence dummy;

    EXPECT_CALL(test.m_timer1Cb, 1);

    // start spam
    for (int i = 0; i < 100; ++i) {
        test.m_timer1->start(100, test.m_timer1Cb->fn());
        EXPECT_TRUE(test.m_timer1->isRunning());
    }
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StartFinishedStopRestart)
{
    TimerTests test;
    // InSequence dummy;

    // start
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
    // restart
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->restart();
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StartRunningStopRestart)
{
    TimerTests test;
    // InSequence dummy;

    // start
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
    // restart
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->restart();
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StartFinishedRestartFinishedStop)
{
    TimerTests test;
    // InSequence dummy;

    // start
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());

    TestLib::verify_and_clear_expectations();

    // restart
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->restart();
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StartFinishedRestartRunningStop)
{
    TimerTests test;
    // InSequence dummy;

    // start
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
    // restart
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->restart();
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StartRunningRestartFinishedStop)
{
    TimerTests test;
    // InSequence dummy;

    // start
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());

    TestLib::verify_and_clear_expectations();

    // restart
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->restart();
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StartRunningRestartRunningStop)
{
    TimerTests test;
    // InSequence dummy;

    // start
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // restart
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->restart();
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StopStartFinishedRestart)
{
    TimerTests test;
    // InSequence dummy;

    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
    // start
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());

    TestLib::verify_and_clear_expectations();

    // restart
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->restart();
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StopStartRunningRestart)
{
    TimerTests test;
    // InSequence dummy;

    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
    // start
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());

    TestLib::verify_and_clear_expectations();
    
    // restart
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->restart();
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_StopRestartStart)
{
    TimerTests test;
    // InSequence dummy;

    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
    // restart
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->restart();
    EXPECT_FALSE(test.m_timer1->isRunning());

    TestLib::verify_and_clear_expectations();

    // start
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_RestartStartFinishedStop)
{
    TimerTests test;
    // InSequence dummy;

    // restart
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->restart();
    EXPECT_FALSE(test.m_timer1->isRunning());

    TestLib::verify_and_clear_expectations();
    
    // start
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_RestartStartRunningStop)
{
    TimerTests test;
    // InSequence dummy;

    // restart
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->restart();
    EXPECT_FALSE(test.m_timer1->isRunning());
    // start
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, SingleTimer_RestartStopStart)
{
    TimerTests test;
    // InSequence dummy;

    // restart
    EXPECT_CALL(test.m_timer1Cb, 0);
    test.m_timer1->restart();
    EXPECT_FALSE(test.m_timer1->isRunning());

    TestLib::verify_and_clear_expectations();
    
    // stop
    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());
    // start
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    // running
    EXPECT_TRUE(test.m_timer1->isRunning());
    // finished
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_FALSE(test.m_timer1->isRunning());
}

TEST(Timer_Tests, MultipleTimers_OrderByFastest)
{
    TimerTests test;
    // InSequence dummy;

    EXPECT_CALL(test.m_timer1Cb, 1);
    EXPECT_CALL(test.m_timer2Cb, 1);
    EXPECT_CALL(test.m_timer3Cb, 1);
    EXPECT_CALL(test.m_timer4Cb, 1);
    EXPECT_CALL(test.m_timer5Cb, 1);

    // start in order by fastest timer
    test.m_timer1->start(100, test.m_timer1Cb->fn());
    test.m_timer2->start(110, test.m_timer2Cb->fn());
    test.m_timer3->start(120, test.m_timer3Cb->fn());
    test.m_timer4->start(130, test.m_timer4Cb->fn());
    test.m_timer5->start(140, test.m_timer5Cb->fn());

    EXPECT_TRUE(test.m_timer1->isRunning());
    EXPECT_TRUE(test.m_timer2->isRunning());
    EXPECT_TRUE(test.m_timer3->isRunning());
    EXPECT_TRUE(test.m_timer4->isRunning());
    EXPECT_TRUE(test.m_timer5->isRunning());

    // finished all
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_FALSE(test.m_timer1->isRunning());
    EXPECT_FALSE(test.m_timer2->isRunning());
    EXPECT_FALSE(test.m_timer3->isRunning());
    EXPECT_FALSE(test.m_timer4->isRunning());
    EXPECT_FALSE(test.m_timer5->isRunning());
}

TEST(Timer_Tests, MultipleTimers_OrderBySlowest)
{
    TimerTests test;
    // InSequence dummy;

    EXPECT_CALL(test.m_timer5Cb, 1);
    EXPECT_CALL(test.m_timer4Cb, 1);
    EXPECT_CALL(test.m_timer3Cb, 1);
    EXPECT_CALL(test.m_timer2Cb, 1);
    EXPECT_CALL(test.m_timer1Cb, 1);

    // start in order by fastest timer
    test.m_timer1->start(140, test.m_timer1Cb->fn());
    test.m_timer2->start(130, test.m_timer2Cb->fn());
    test.m_timer3->start(120, test.m_timer3Cb->fn());
    test.m_timer4->start(110, test.m_timer4Cb->fn());
    test.m_timer5->start(100, test.m_timer5Cb->fn());

    EXPECT_TRUE(test.m_timer1->isRunning());
    EXPECT_TRUE(test.m_timer2->isRunning());
    EXPECT_TRUE(test.m_timer3->isRunning());
    EXPECT_TRUE(test.m_timer4->isRunning());
    EXPECT_TRUE(test.m_timer5->isRunning());

    // finished all
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_FALSE(test.m_timer1->isRunning());
    EXPECT_FALSE(test.m_timer2->isRunning());
    EXPECT_FALSE(test.m_timer3->isRunning());
    EXPECT_FALSE(test.m_timer4->isRunning());
    EXPECT_FALSE(test.m_timer5->isRunning());
}

TEST(Timer_Tests, MultipleTimers_OrderByFastestRestartToNonEqualTime)
{
    TimerTests test;
    // InSequence dummy;

    EXPECT_CALL(test.m_timer2Cb, 1);
    EXPECT_CALL(test.m_timer1Cb, 1);
    EXPECT_CALL(test.m_timer4Cb, 1);
    EXPECT_CALL(test.m_timer3Cb, 1);
    EXPECT_CALL(test.m_timer5Cb, 1);

    // start in order by fastest timer
    test.m_timer1->start(1000, test.m_timer1Cb->fn());
    test.m_timer2->start(1500, test.m_timer2Cb->fn());
    test.m_timer3->start(2000, test.m_timer3Cb->fn());
    test.m_timer4->start(2500, test.m_timer4Cb->fn());
    test.m_timer5->start(3000, test.m_timer5Cb->fn());

    EXPECT_TRUE(test.m_timer1->isRunning());
    EXPECT_TRUE(test.m_timer2->isRunning());
    EXPECT_TRUE(test.m_timer3->isRunning());
    EXPECT_TRUE(test.m_timer4->isRunning());
    EXPECT_TRUE(test.m_timer5->isRunning());

    std::this_thread::sleep_for(std::chrono::milliseconds(750));
    test.m_timer1->restart(); // 1750
                         // 1500
    test.m_timer3->restart(); // 2750
                         // 2500
    test.m_timer5->restart(); // 3750

    // finished all
    std::this_thread::sleep_for(std::chrono::milliseconds(3500));
    EXPECT_FALSE(test.m_timer1->isRunning());
    EXPECT_FALSE(test.m_timer2->isRunning());
    EXPECT_FALSE(test.m_timer3->isRunning());
    EXPECT_FALSE(test.m_timer4->isRunning());
    EXPECT_FALSE(test.m_timer5->isRunning());
}

TEST(Timer_Tests, MultipleTimers_OrderByFastestRestartToEqualTime)
{
    TimerTests test;
    // InSequence dummy;

    EXPECT_CALL(test.m_timer2Cb, 1);
    EXPECT_CALL(test.m_timer1Cb, 1);
    EXPECT_CALL(test.m_timer4Cb, 1);
    EXPECT_CALL(test.m_timer3Cb, 1);
    EXPECT_CALL(test.m_timer5Cb, 1);

    // start in order by fastest timer
    test.m_timer1->start(1000, test.m_timer1Cb->fn());
    test.m_timer2->start(1500, test.m_timer2Cb->fn());
    test.m_timer3->start(2000, test.m_timer3Cb->fn());
    test.m_timer4->start(2500, test.m_timer4Cb->fn());
    test.m_timer5->start(3000, test.m_timer5Cb->fn());

    EXPECT_TRUE(test.m_timer1->isRunning());
    EXPECT_TRUE(test.m_timer2->isRunning());
    EXPECT_TRUE(test.m_timer3->isRunning());
    EXPECT_TRUE(test.m_timer4->isRunning());
    EXPECT_TRUE(test.m_timer5->isRunning());

    // sleep 50 ms -> restart
    std::this_thread::sleep_for(std::chrono::milliseconds(510));
    test.m_timer1->restart(); // 1510
                         // 1500
    test.m_timer3->restart(); // 2510
                         // 2500
    test.m_timer5->restart(); // 3510

    // finished all
    std::this_thread::sleep_for(std::chrono::milliseconds(3500));
    EXPECT_FALSE(test.m_timer1->isRunning());
    EXPECT_FALSE(test.m_timer2->isRunning());
    EXPECT_FALSE(test.m_timer3->isRunning());
    EXPECT_FALSE(test.m_timer4->isRunning());
    EXPECT_FALSE(test.m_timer5->isRunning());
}

TEST(Timer_Tests, MultipleTimers_OrderBySlowestRestartToNonEqualTime)
{
    TimerTests test;
    // InSequence dummy;

    EXPECT_CALL(test.m_timer4Cb, 1);
    EXPECT_CALL(test.m_timer5Cb, 1);
    EXPECT_CALL(test.m_timer2Cb, 1);
    EXPECT_CALL(test.m_timer3Cb, 1);
    EXPECT_CALL(test.m_timer1Cb, 1);

    // start in order by slowest timer
    test.m_timer1->start(3000, test.m_timer1Cb->fn());
    test.m_timer2->start(2500, test.m_timer2Cb->fn());
    test.m_timer3->start(2000, test.m_timer3Cb->fn());
    test.m_timer4->start(1500, test.m_timer4Cb->fn());
    test.m_timer5->start(1000, test.m_timer5Cb->fn());

    EXPECT_TRUE(test.m_timer1->isRunning());
    EXPECT_TRUE(test.m_timer2->isRunning());
    EXPECT_TRUE(test.m_timer3->isRunning());
    EXPECT_TRUE(test.m_timer4->isRunning());
    EXPECT_TRUE(test.m_timer5->isRunning());

    std::this_thread::sleep_for(std::chrono::milliseconds(750));
    test.m_timer1->restart(); // 3750
                         // 2500
    test.m_timer3->restart(); // 2750
                         // 1500
    test.m_timer5->restart(); // 1750

    // finished all
    std::this_thread::sleep_for(std::chrono::milliseconds(3500));
    EXPECT_FALSE(test.m_timer1->isRunning());
    EXPECT_FALSE(test.m_timer2->isRunning());
    EXPECT_FALSE(test.m_timer3->isRunning());
    EXPECT_FALSE(test.m_timer4->isRunning());
    EXPECT_FALSE(test.m_timer5->isRunning());
}

TEST(Timer_Tests, TimerLoop_IsRunning)
{
    auto loop = std::make_shared<TimerLoop>();
    EXPECT_TRUE(loop->isRunning());
    loop->interrupt();
    EXPECT_FALSE(loop->isRunning());
}

TEST(Timer_Tests, AddTimer_Nullptr)
{
    TimerTests test;
    test.m_timerLoop->addTimer(nullptr, 100);
}

TEST(Timer_Tests, RestartTimer_UnknownId)
{
    TimerTests test;
    test.m_timerLoop->restartTimer(99999u);
}

TEST(Timer_Tests, RemoveTimer_UnknownId)
{
    TimerTests test;
    test.m_timerLoop->removeTimer(99999u);
}

TEST(Timer_Tests, SingleTimer_StartNegativeTime_ImmediateCallback)
{
    TimerTests test;
    EXPECT_CALL(test.m_timer1Cb, 1);
    test.m_timer1->start(-1, test.m_timer1Cb->fn());
}

TEST(Timer_Tests, MultipleTimers_RemoveWhileRunning)
{
    TimerTests test;

    EXPECT_CALL(test.m_timer1Cb, 0);
    EXPECT_CALL(test.m_timer2Cb, 1);

    test.m_timer1->start(200, test.m_timer1Cb->fn());
    test.m_timer2->start(200, test.m_timer2Cb->fn());

    EXPECT_TRUE(test.m_timer1->isRunning());
    EXPECT_TRUE(test.m_timer2->isRunning());

    test.m_timer1->stop();
    EXPECT_FALSE(test.m_timer1->isRunning());

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_FALSE(test.m_timer2->isRunning());
}

TEST(Timer_Tests, PeriodicTimer_FiresRepeatedlyUntilStopped)
{
    TimerLoop loop;
    auto timer = std::make_shared<Timer>(1u, loop);

    std::atomic<int> fired{0};
    timer->startPeriodic(20, [&fired]() { ++fired; });
    std::this_thread::sleep_for(std::chrono::milliseconds(230));
    timer->stop();
    const int atStop = fired.load();

    EXPECT_TRUE(atStop >= 5);  // ~11 expected in 230 ms; a slow machine still gets a few
    EXPECT_TRUE(atStop <= 12); // not more than the period allows
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    EXPECT_EQ(fired.load(), atStop); // nothing after stop()
}

TEST(Timer_Tests, AddTimer_EarlierThanQueueHead_ReordersWakeup)
{
    TimerLoop loop;
    auto slow = std::make_shared<Timer>(1u, loop);
    auto fast = std::make_shared<Timer>(2u, loop);

    std::vector<int> order;
    std::mutex mtx;
    slow->start(300, [&]() { std::lock_guard<std::mutex> l(mtx); order.push_back(1); });
    // the loop is now waiting for the 300 ms timer; a timer due earlier must wake it up and
    // fire first
    fast->start(50, [&]() { std::lock_guard<std::mutex> l(mtx); order.push_back(2); });

    std::this_thread::sleep_for(std::chrono::milliseconds(450));
    std::lock_guard<std::mutex> l(mtx);
    EXPECT_EQ(order, (std::vector<int>{2, 1}));
}

TEST(Timer_Tests, TimerLoop_CrashingCallbackStopsTheLoop)
{
    TimerLoop loop;
    auto timer = std::make_shared<Timer>(1u, loop);
    timer->start(10, []() { throw std::runtime_error("timer boom"); });
    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    // the crash is reported by the loop's CrashHandler and ends its thread
    EXPECT_FALSE(loop.isRunning());
    loop.interrupt(); // must not hang
}

// A timer due earlier than the one the loop is waiting for must wake the loop up: it used to
// fire only when the earlier-scheduled (later) timer came due, because the wake-up was inside a
// branch that could never be taken.
TEST(Timer_Tests, AddTimer_EarlierThanQueueHead_FiresOnTime)
{
    TimerLoop loop;
    auto slow = std::make_shared<Timer>(1u, loop);
    auto fast = std::make_shared<Timer>(2u, loop);

    const auto start = std::chrono::steady_clock::now();
    std::atomic<long long> fastAtMs{-1};
    slow->start(500, []() {});
    std::this_thread::sleep_for(std::chrono::milliseconds(20)); // the loop now waits for 500 ms
    fast->start(50, [&]() {
        fastAtMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    EXPECT_TRUE(fastAtMs.load() >= 0);   // fired at all within 250 ms
    EXPECT_TRUE(fastAtMs.load() < 200);  // ~70 ms expected; the bug made it ~500 ms
    slow->stop();
}

// A timer fired up to 15 ms late on Windows: the wait was as coarse as the system tick.
TEST(Timer_Tests, Timer_FiresCloseToItsTime)
{
    TimerLoop loop;
    std::vector<double> lateMs;
    for (size_t i = 0; i < 15; ++i) {
        auto timer = std::make_shared<Timer>(i + 1, loop);
        std::atomic<int64_t> firedNs{0};
        const auto start = std::chrono::steady_clock::now();
        timer->start(20, [&firedNs, start]() {
            firedNs = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
        });
        for (int w = 0; w < 2000 && !firedNs.load(); ++w) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ASSERT_TRUE(firedNs.load() != 0);
        lateMs.push_back(static_cast<double>(firedNs.load()) / 1e6 - 20.0);
        timer->stop();
    }
    std::sort(lateMs.begin(), lateMs.end());
    EXPECT_TRUE(lateMs.front() > -0.5);           // never early
    EXPECT_TRUE(lateMs[lateMs.size() / 2] < 5.0); // the typical one: was 10 to 15 ms on Windows
}

// Every tick was planned from the time the one before was handled: the period grew by the
// wake-up time of each tick (10 ms became 15.5 ms on Windows).
TEST(Timer_Tests, PeriodicTimer_KeepsItsPeriod)
{
    TimerLoop loop;
    auto timer = std::make_shared<Timer>(1u, loop);

    std::atomic<int> ticks{0};
    std::atomic<int64_t> lastNs{0};
    const auto start = std::chrono::steady_clock::now();
    timer->startPeriodic(10, [&ticks, &lastNs, start]() {
        lastNs = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
        ++ticks;
    });
    for (int w = 0; w < 5000 && ticks.load() < 30; ++w) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const int counted = ticks.load();
    const double tookMs = static_cast<double>(lastNs.load()) / 1e6;
    timer->stop();

    ASSERT_TRUE(counted >= 30);
    // 30 ticks of 10 ms are 300 ms; the drift alone used to make it 465 ms on Windows.
    EXPECT_TRUE(tookMs / counted < 12.5);
    EXPECT_TRUE(tookMs / counted > 9.0);
}

// A timer removed or restarted while it is the head of the queue leaves the thread with a
// wake-up for nothing: the timers behind it must still fire at their own time.
TEST(Timer_Tests, RemovingTheHead_LeavesTheOthersOnTime)
{
    TimerLoop loop;
    auto head = std::make_shared<Timer>(1u, loop);
    auto next = std::make_shared<Timer>(2u, loop);

    std::atomic<int> headFired{0};
    std::atomic<int> nextFired{0};
    head->start(30, [&headFired]() { ++headFired; });
    next->start(80, [&nextFired]() { ++nextFired; });
    head->stop();

    std::this_thread::sleep_for(std::chrono::milliseconds(55));
    EXPECT_EQ(headFired.load(), 0);
    EXPECT_EQ(nextFired.load(), 0); // not at the time of the removed head
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    EXPECT_EQ(nextFired.load(), 1);
}
