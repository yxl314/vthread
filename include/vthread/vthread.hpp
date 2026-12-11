#ifndef VTHREAD_INCLUDE_VTHREAD_VTHREAD_HPP
#define VTHREAD_INCLUDE_VTHREAD_VTHREAD_HPP

/**
 * \file vthread.hpp
 * \brief Logical execution contexts backed by a hidden thread pool.
 */

#include <atomic>
#include <cstddef>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

#include "vthread/detail/invoke.hpp"
#include "vthread/detail/runtime.hpp"
#include "vthread/detail/state.hpp"
#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {

/**
 * \brief Result of vthread::try_post().
 *
 * \tparam R Task result type after reference normalization.
 */
template <class R>
struct try_post_result {
    post_status status;   /**< Submission result. */
    std::future<R> future;/**< Valid only when status is accepted. */

    /**
     * \brief Returns true when the task was accepted.
     */
    explicit operator bool() const noexcept
    {
        return status == post_status::accepted;
    }
};

/**
 * \brief Future type produced by vthread::post().
 *
 * \tparam F Callable type.
 * \tparam Args Argument types.
 */
template <class F, class... Args>
using future_t = std::future<
    detail::future_result_t<detail::invoke_result_t<F, Args...>>>;

/**
 * \brief Result type produced by vthread::try_post().
 *
 * \tparam F Callable type.
 * \tparam Args Argument types.
 */
template <class F, class... Args>
using try_future_t = try_post_result<
    detail::future_result_t<detail::invoke_result_t<F, Args...>>>;

/**
 * \brief Base class for logical execution contexts.
 *
 * A vthread is not a thread. It is a scheduling context that submits work to a
 * hidden pool. Tasks may return values or throw; both are delivered through the
 * returned std::future.
 *
 * \note All public member functions are thread-safe. The object itself must not
 * be destroyed concurrently with calls to its member functions.
 */
class vthread {
public:
    /**
     * \brief Destroys the context.
     *
     * Calls close() and cancel(), then waits for currently running tasks.
     */
    virtual ~vthread();

    vthread(const vthread&) = delete;
    vthread& operator=(const vthread&) = delete;

    /**
     * \brief Returns the current logical priority.
     */
    priority get_priority() const noexcept
    {
        return s_->prio.load(std::memory_order_acquire);
    }

    /**
     * \brief Changes the priority used by subsequent submissions.
     *
     * Jobs that already entered the pool keep their original queue position.
     */
    void set_priority(priority p) noexcept
    {
        s_->prio.store(p, std::memory_order_release);
    }

    /**
     * \brief Safely submits a task.
     *
     * Blocks while the context is at capacity. The returned future owns the
     * task result and any exception thrown by the callable.
     *
     * \tparam F Callable type.
     * \tparam Args Argument types.
     * \param f Callable object.
     * \param args Arguments copied or moved into the task.
     * \return Future for the task result.
     * \throws std::logic_error if the context is closed or the once_vthread
     * was already used.
     * \throws Any exception thrown while allocating or enqueueing the task.
     * \note Arguments are decay-copied. Use std::ref() for references and
     * std::move() for move-only arguments.
     */
    template <class F, class... Args>
    auto post(F&& f, Args&&... args) -> future_t<F, Args...>
    {
        using result_type =
            detail::future_result_t<detail::invoke_result_t<F, Args...>>;

        const post_status status = reserve(true);
        if (status != post_status::accepted) {
            throw std::logic_error(
                status == post_status::rejected_used
                    ? "once_vthread already used"
                    : "vthread is closed");
        }

        pending_guard guard(*this);

        auto bound = detail::bind_callable(
            std::forward<F>(f), std::forward<Args>(args)...);
        std::packaged_task<result_type()> packaged(std::move(bound));
        auto future = packaged.get_future();

        detail::task t([packaged = std::move(packaged)]() mutable {
            packaged();
        });

        guard.dismiss();
        if (!submit_task(std::move(t))) {
            throw std::logic_error("vthread is closed");
        }
        return future;
    }

    /**
     * \brief Attempts to submit a task without waiting for capacity.
     *
     * Rejection happens before the callable or arguments are moved, so a
     * rejected call leaves them untouched.
     *
     * \tparam F Callable type.
     * \tparam Args Argument types.
     * \param f Callable object.
     * \param args Arguments copied or moved into the task.
     * \return Submission status and, on success, a future.
     * \throws Any exception thrown while allocating or enqueueing the task.
     */
    template <class F, class... Args>
    auto try_post(F&& f, Args&&... args) -> try_future_t<F, Args...>
    {
        using result_type =
            detail::future_result_t<detail::invoke_result_t<F, Args...>>;

        const post_status status = reserve(false);
        if (status != post_status::accepted) {
            return try_post_result<result_type>{status, {}};
        }

        pending_guard guard(*this);

        auto bound = detail::bind_callable(
            std::forward<F>(f), std::forward<Args>(args)...);
        std::packaged_task<result_type()> packaged(std::move(bound));
        auto future = packaged.get_future();

        detail::task t([packaged = std::move(packaged)]() mutable {
            packaged();
        });

        guard.dismiss();
        if (!submit_task(std::move(t))) {
            return try_post_result<result_type>{
                post_status::rejected_closed, {}};
        }
        return try_post_result<result_type>{
            post_status::accepted, std::move(future)};
    }

    /**
     * \brief Stops accepting new tasks.
     *
     * Already queued tasks continue to run.
     */
    virtual void close();

    /**
     * \brief Stops accepting work and drops tasks that have not started.
     *
     * Running tasks continue. Dropped tasks receive std::future_error with
     * std::future_errc::broken_promise.
     */
    virtual void cancel();

    /**
     * \brief Waits until pending() becomes zero.
     *
     * This is not a barrier against concurrent submissions: a new task may be
     * accepted immediately after the wait returns.
     */
    virtual void wait();

    /** \brief Returns the configured capacity. */
    std::size_t capacity() const;

    /** \brief Returns the effective try_post watermark. */
    std::size_t try_watermark() const;

    /** \brief Returns a snapshot of accepted but unfinished tasks. */
    std::size_t pending() const;

protected:
    /**
     * \brief Constructs a context.
     *
     * \param p Initial priority.
     * \param capacity Maximum pending tasks; must be at least 1.
     * \param try_watermark Watermark for try_post(); 0 means capacity.
     * \throws std::invalid_argument for invalid capacity or watermark.
     */
    vthread(priority p, std::size_t capacity, std::size_t try_watermark);

    /**
     * \brief Transfers a reserved task to the concrete enqueue path.
     *
     * Calls on_enqueue_failed() and release() on failure.
     *
     * \param t Task to enqueue.
     * \return true on success.
     */
    bool submit_task(detail::task t);

    /**
     * \brief RAII guard that releases a reservation on construction failure.
     */
    class pending_guard {
    public:
        explicit pending_guard(vthread& owner) noexcept : owner_(&owner) {}

        ~pending_guard()
        {
            if (owner_) {
                owner_->on_enqueue_failed();
                owner_->release();
            }
        }

        pending_guard(const pending_guard&) = delete;
        pending_guard& operator=(const pending_guard&) = delete;

        void dismiss() noexcept { owner_ = nullptr; }

    private:
        vthread* owner_;
    };

    /**
     * \brief Reserves a pending slot.
     *
     * \param blocking Whether to wait for capacity.
     * \return Reservation status.
     */
    virtual post_status reserve(bool blocking);

    /**
     * \brief Enqueues a reserved task.
     *
     * \param t Task to enqueue.
     * \return false if the context is closed.
     */
    virtual bool enqueue(detail::task t) = 0;

    /**
     * \brief Releases one pending slot.
     */
    void release();

    /** \brief Called after successful enqueue. */
    virtual void on_enqueued() noexcept {}

    /** \brief Called after failed enqueue or task construction. */
    virtual void on_enqueue_failed() noexcept {}

    std::shared_ptr<detail::vthread_state> s_; /**< Shared context state. */
};

/**
 * \brief Serial FIFO execution context.
 *
 * Tasks are executed one at a time by a hidden pool worker. A task may submit
 * more work to the same context; the current drain loop continues with it.
 */
class sync_vthread : public vthread {
public:
    /**
     * \brief Constructs a serial context.
     *
     * \param p Initial priority.
     * \param capacity Maximum pending tasks.
     * \param try_watermark Watermark for try_post(); 0 means capacity.
     */
    explicit sync_vthread(priority p = priority::normal,
                          std::size_t capacity = 1024,
                          std::size_t try_watermark = 0);
    ~sync_vthread() override = default;

protected:
    bool enqueue(detail::task t) override;

private:
    friend class sync_timer;

    bool try_post_if_idle(detail::task t);
    static void drain(const std::shared_ptr<detail::vthread_state>& state);
};

/**
 * \brief Parallel execution context.
 *
 * Every task is submitted directly to the hidden pool; there is no per-context
 * queue. Capacity still limits accepted but unfinished tasks.
 */
class async_vthread : public vthread {
public:
    /**
     * \brief Constructs a parallel context.
     *
     * \param p Initial priority.
     * \param capacity Maximum pending tasks.
     * \param try_watermark Watermark for try_post(); 0 means capacity.
     */
    explicit async_vthread(priority p = priority::normal,
                           std::size_t capacity = 1024,
                           std::size_t try_watermark = 0);
    ~async_vthread() override = default;

protected:
    bool enqueue(detail::task t) override;
};

/**
 * \brief Serial context that accepts exactly one successful submission.
 */
class once_vthread final : public sync_vthread {
public:
    /** \brief Constructs a one-shot context with capacity 1. */
    once_vthread();
    ~once_vthread() override = default;

    /**
     * \brief Returns true after the first submission was enqueued.
     *
     * Remains true if the task was later cancelled or has completed.
     */
    bool is_submitted() const;

    /**
     * \brief Returns true after the submitted task finished.
     *
     * Cancelled or destructed-before-start tasks remain incomplete.
     */
    bool is_completed() const noexcept;

protected:
    post_status reserve(bool blocking) override;
    bool enqueue(detail::task t) override;
    void on_enqueued() noexcept override;
    void on_enqueue_failed() noexcept override;

private:
    enum class once_state {
        unused,
        reserved,
        submitted
    };

    once_state state_ = once_state::unused;
};

} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_VTHREAD_HPP
