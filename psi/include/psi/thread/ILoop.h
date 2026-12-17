#pragma once

#include <functional>

namespace psi::thread {

/**
 * @brief Something that runs tasks on threads of its own (ThreadPool, ThreadPoolQueued).
 *
 * What is said here holds for both pools of this library.
 */
class ILoop
{
public:
    using Func = std::function<void()>;
    virtual ~ILoop() = default;

    /// @brief Start the threads. Returns at once; a second call does nothing.
    virtual void run() = 0;

    /// @brief Give a task to the loop. May be called from any thread, also from a task.
    ///        **A task given before run() or after interrupt() is dropped without a word.**
    virtual void invoke(Func &&) = 0;

    /**
     * @brief Stop the loop: no new tasks are taken, **the tasks already queued are still run**,
     *        and the call **waits** until they have all returned and the threads are gone.
     *
     * After it returns no task of the loop is running and none will run. It waits as long as the
     * queued tasks take; a task that never returns blocks it. Not to be called from a task of the
     * loop (a thread cannot wait for itself). Calling it twice is harmless. The destructors of
     * the pools call it.
     */
    virtual void interrupt() = 0;

    /**
     * @brief Like interrupt(), but **the tasks that have not started are dropped**: only the
     *        tasks that are running are waited for.
     *
     * A dropped task is destroyed without being called, so whatever it would have answered is
     * never answered. Not to be called from a task of the loop.
     */
    virtual void interruptImmediately() = 0;

    /// @return true between run() and interrupt(). A task may still be running when it turns
    ///         false: only the return of interrupt() or join() tells that the tasks are done.
    virtual bool isRunning() = 0;

    /// @return the tasks that wait in the queue; the ones that are running are not counted.
    virtual size_t getWorkload() const = 0;

    /**
     * @brief Wait until the threads of the loop have ended. **It does not stop them**: it returns
     *        when another thread calls interrupt() or interruptImmediately(), and then only after
     *        the tasks those wait for have returned.
     *
     * May be called after interrupt(): the threads are gone by then and it returns at once.
     * Meant for a main thread that has nothing else to do while the loop works. Not to be
     * called from a task of the loop.
     */
    virtual void join() = 0;
};

} // namespace psi::thread
