
#include "psi/thread/ThreadPoolQueued.h"
#include "psi/thread/CrashHandler.h"

#include "Spin.h"

#ifdef PSI_LOGGER
#include "psi/logger/Logger.h"
#else
#include <iostream>
#include <sstream>
#define LOG_INFO(x)                                                                                                    \
    do {                                                                                                               \
        std::ostringstream os;                                                                                         \
        os << x;                                                                                                       \
        std::cout << os.str() << std::endl;                                                                            \
    } while (0)
#define LOG_ERROR(x) LOG_INFO(x)
#endif

namespace psi::thread {

ThreadPoolQueued::SimpleThread::SimpleThread(ThreadPoolQueued &pool, size_t index)
    : m_pool(pool)
    , m_index(index)
    , m_isActive(false)
    , m_interruptImmediately(false)
{
}

ThreadPoolQueued::SimpleThread::~SimpleThread()
{
    interrupt();
}

void ThreadPoolQueued::SimpleThread::run()
{
    if (m_isActive) {
        return;
    }

    m_interruptImmediately = false;
    m_isActive = true;

    m_thread = std::thread(std::bind(&ThreadPoolQueued::SimpleThread::onThreadUpdate, this));
}

void ThreadPoolQueued::SimpleThread::signalStop(bool immediately)
{
    if (immediately) {
        m_interruptImmediately = true;
    }
    if (m_isActive) {
        {
            // Under the lock, so the worker between its predicate check and its wait cannot miss it.
            std::lock_guard<std::mutex> lock(m_mutex);
            m_isActive = false;
        }
        m_condition.notify_all();
    }
}

void ThreadPoolQueued::SimpleThread::interrupt()
{
    signalStop(false);
    join();
}

void ThreadPoolQueued::SimpleThread::interruptImmediately()
{
    signalStop(true);
    join();
}

void ThreadPoolQueued::SimpleThread::join()
{
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

bool ThreadPoolQueued::SimpleThread::isRunning()
{
    return m_isActive;
}

size_t ThreadPoolQueued::SimpleThread::getWorkload() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_queue.size();
}

void ThreadPoolQueued::SimpleThread::invoke(Func &&fn)
{
    if (!isRunning()) {
        return;
    }

    bool wake;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.emplace(std::move(fn));
        m_load.fetch_add(1, std::memory_order_relaxed);
        // A thread that is awake finds the task by itself; waking it is a system call.
        wake = m_sleeping;
    }
    // Outside the lock: the woken worker does not have to wait for it.
    if (wake) {
        m_condition.notify_one();
    }
}

void ThreadPoolQueued::SimpleThread::onThreadUpdate()
{
    LOG_INFO("Start pool queued thread: " << std::this_thread::get_id());

    psi::thread::CrashHandler ch;
    auto crashSub = ch.crashEvent().subscribe([this](const auto &error, const auto &stacktrace) {
        m_isActive = false;
        m_onCrashEvent.notify(error, stacktrace);
    });
    ch.invoke([this]() {
        while (m_isActive) {
            trigger();
        }

        // Drain what is left (trigger() checks the queue under the lock).
        while (!m_interruptImmediately && trigger()) {
        }
    });

    m_isActive = false;

    LOG_INFO("Exit pool queued thread: " << std::this_thread::get_id());
}

ThreadPoolQueued::SimpleThread::OnCrashEvent::Interface &ThreadPoolQueued::SimpleThread::onCrashEvent()
{
    return m_onCrashEvent;
}

void ThreadPoolQueued::SimpleThread::execute(Func &fn)
{
    // The task counts in m_load until it has returned, also when it throws.
    struct Done {
        std::atomic<size_t> &load;
        ~Done()
        {
            load.fetch_sub(1, std::memory_order_relaxed);
        }
    } done {m_load};

    fn();
}

bool ThreadPoolQueued::SimpleThread::trigger()
{
    Func fn;
    {
        std::unique_lock<std::mutex> lock(m_mutex);

        if (m_queue.empty() && m_isActive) {
            lock.unlock();

            // Nothing of its own: take over a task that waits behind a running one elsewhere.
            if (m_pool.steal(m_index, fn)) {
                m_load.fetch_add(1, std::memory_order_relaxed);
                execute(fn);
                return true;
            }

            // Look for work awake for a moment: the next task then needs no wake-up.
            const int64_t spin = m_pool.m_idleSpinUs.load(std::memory_order_relaxed);
            if (spin > 0) {
                detail::spinUntil(
                    [this]() { return m_load.load(std::memory_order_relaxed) > 0 || !m_isActive.load(std::memory_order_relaxed); },
                    spin);
            }

            lock.lock();
            if (m_queue.empty() && m_isActive) {
                m_sleeping = true;
                m_condition.wait(lock, [this]() { return !m_queue.empty() || !m_isActive; });
                m_sleeping = false;
            }
        }

        if (m_queue.empty()) {
            return false;
        }

        fn = std::move(m_queue.front());
        m_queue.pop();
    }

    execute(fn);
    return true;
}

ThreadPoolQueued::ThreadPoolQueued(uint8_t numberOfThreads)
    : m_threadIndex(0)
    , m_idleSpinUs(detail::DEFAULT_IDLE_SPIN_US)
    , m_maxNumberOfThreads(numberOfThreads)
{
}

ThreadPoolQueued::~ThreadPoolQueued()
{
    interrupt();
}

void ThreadPoolQueued::run()
{
    m_stopping = false;

    if (!m_threads.empty()) {
        // Already started: SimpleThread::run() of a thread that still runs does nothing.
        for (auto &t : m_threads) {
            t->run();
        }
        return;
    }

    std::vector<std::shared_ptr<SimpleThread>> threads(m_maxNumberOfThreads);

    for (uint8_t i = 0; i < m_maxNumberOfThreads; ++i) {
        auto simpleThread = std::make_shared<SimpleThread>(*this, i);
        m_onCrashSubs[i] = simpleThread->onCrashEvent().subscribe([this, i](const auto &error, const auto &stacktrace) {
            LOG_ERROR("Crash in pool queued thread: " << std::this_thread::get_id());
            LOG_ERROR(error);
            LOG_ERROR(stacktrace);

            // redirect remaining queue
            --m_aliveThreads;
            if (!m_aliveThreads) {
                LOG_ERROR("No remaining threads!");
                return;
            }

            // Take the crashed thread's queue under its lock, then hand the tasks to the others.
            std::queue<Func> q;
            {
                auto &crashed = *m_threads[i];
                std::lock_guard<std::mutex> lock(crashed.m_mutex);
                q.swap(crashed.m_queue);
                crashed.m_load.fetch_sub(q.size(), std::memory_order_relaxed);
            }
            LOG_INFO("Redirecting remaining queue size: " << q.size());
            while (!q.empty()) {
                auto fn = std::move(q.front());
                q.pop();
                invoke(std::move(fn));
            }
        });
        threads[i] = simpleThread;

        ++m_aliveThreads;
    }

    // All of them exist before the first one starts: a thread looks into the queues of the others.
    m_threads = std::move(threads);
    for (auto &t : m_threads) {
        t->run();
    }
}

void ThreadPoolQueued::interrupt()
{
    m_stopping = true;
    // All of them are told first: the pool stops as fast as its slowest thread, and no thread
    // goes on taking tasks while another one is waited for.
    for (auto &t : m_threads) {
        t->signalStop(false);
    }
    for (auto &t : m_threads) {
        t->join();
    }
}

void ThreadPoolQueued::interruptImmediately()
{
    m_stopping = true;
    // All of them are told first: a thread that was still active while another one was waited
    // for used to run the tasks it should have dropped.
    for (auto &t : m_threads) {
        t->signalStop(true);
    }
    for (auto &t : m_threads) {
        t->join();
    }
}

bool ThreadPoolQueued::isRunning()
{
    for (auto &t : m_threads) {
        if (t->isRunning()) {
            return true;
        }
    }

    return false;
}

void ThreadPoolQueued::invoke(Func &&fn)
{
    const size_t n = m_threads.size();
    if (n == 0) {
        return; // before run(): dropped, as ILoop says (used to divide by zero)
    }

    // The next thread in turn, unless a thread has nothing to do: that one takes the task at
    // once, while behind a busy thread it would wait.
    const size_t start = m_threadIndex.fetch_add(1, std::memory_order_relaxed) % n;
    size_t chosen = n;
    for (size_t k = 0; k < n; ++k) {
        const size_t i = (start + k) % n;
        auto &t = *m_threads[i];
        if (!t.isRunning()) {
            continue; // stopped or crashed
        }
        if (chosen == n) {
            chosen = i;
        }
        if (t.m_load.load(std::memory_order_relaxed) == 0) {
            chosen = i;
            break;
        }
    }
    if (chosen == n) {
        return; // no running thread: dropped
    }

    m_threads[chosen]->invoke(std::move(fn));
}

bool ThreadPoolQueued::steal(size_t thief, Func &fn)
{
    if (m_stopping.load(std::memory_order_relaxed)) {
        return false; // every thread finishes, or drops, what is in its own queue
    }

    const size_t n = m_threads.size();
    for (size_t k = 1; k < n; ++k) {
        auto &victim = *m_threads[(thief + k) % n];
        // Fewer than two: nothing waits there behind a running task.
        if (victim.m_load.load(std::memory_order_relaxed) < 2) {
            continue;
        }

        std::lock_guard<std::mutex> lock(victim.m_mutex);
        if (victim.m_queue.empty()) {
            continue;
        }
        fn = std::move(victim.m_queue.front());
        victim.m_queue.pop();
        victim.m_load.fetch_sub(1, std::memory_order_relaxed);
        return true;
    }
    return false;
}

void ThreadPoolQueued::setIdleSpin(std::chrono::microseconds spin)
{
    m_idleSpinUs.store(spin.count() > 0 ? spin.count() : 0);
}

size_t ThreadPoolQueued::getWorkload() const
{
    size_t result = 0u;

    for (auto &t : m_threads) {
        result += t->getWorkload();
    }

    return result;
}

void ThreadPoolQueued::join()
{
    for (auto &t : m_threads) {
        t->join();
    }
}

} // namespace psi::thread
