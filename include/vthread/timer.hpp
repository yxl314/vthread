#ifndef VTHREAD_INCLUDE_VTHREAD_TIMER_HPP
#define VTHREAD_INCLUDE_VTHREAD_TIMER_HPP

/**
 * \file timer.hpp
 * \brief Repeating, asynchronous, and one-shot timers.
 */

#include <chrono>
#include <memory>
#include <type_traits>
#include <utility>

#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"
#include "vthread/vthread.hpp"

namespace vth {

/**
 * \brief Base class for timers driven by the hidden timer service.
 *
 * A timer owns a single callable. All scheduling state is hidden; user code is
 * always dispatched through the hidden pool and never runs on the timer
 * service thread.
 *
 * \note Timer operations are thread-safe. The object itself must not be
 * destroyed concurrently with calls to its member functions.
 */
class timer {
public:
    /** \brief Supported interval type. */
    using duration = std::chrono::milliseconds;

    /**
     * \brief Stops the timer and waits for running callbacks.
     */
    virtual ~timer();

    timer(const timer&) = delete;
    timer& operator=(const timer&) = delete;

    /**
     * \brief Changes the interval.
     *
     * If the timer is active, it is restarted with the new interval.
     *
     * \param d New positive interval.
     * \throws std::invalid_argument if d is not positive.
     */
    void set_interval(duration d);

    /** \brief Returns the configured interval. */
    duration interval() const;

    /**
     * \brief Changes the priority used for future timer ticks.
     *
     * A callback already dispatched keeps the priority it was dispatched with.
     */
    void set_priority(priority p) noexcept;

    /** \brief Returns the timer priority. */
    priority get_priority() const noexcept;

    /**
     * \brief Starts or restarts the timer using the configured interval.
     *
     * If the timer is already active, its phase is reset. After shutdown this
     * call is a no-op.
     */
    void start();

    /**
     * \brief Sets the interval and starts or restarts the timer.
     *
     * \param d New positive interval.
     * \throws std::invalid_argument if d is not positive.
     */
    void start(duration d);

    /** \brief Deactivates the timer without waiting for a running callback. */
    void stop();

    /** \brief Returns true while the timer is armed and the runtime is live. */
    bool is_active() const;

    /** \brief Returns the approximate time until the next tick, or zero. */
    duration remaining() const;

protected:
    /**
     * \brief Constructs a timer.
     *
     * \param d Initial interval; must be positive.
     * \param p Initial priority.
     * \throws std::invalid_argument if d is not positive.
     */
    timer(duration d, priority p);

    /**
     * \brief Installs the callable used by tick callbacks.
     *
     * \param callback Shared callable wrapper.
     */
    void set_callback(std::shared_ptr<detail::task> callback);

    std::shared_ptr<detail::timer_state> state_; /**< Shared timer state. */
};

/**
 * \brief Serial timer policy: a tick is skipped while the previous callback
 * is still running.
 *
 * This is a policy base used by loop_timer; it is not instantiated directly.
 */
class sync_timer : public timer {
public:
    /**
     * \brief Constructs a serial timer.
     *
     * \param d Initial interval.
     * \param p Initial priority.
     */
    explicit sync_timer(duration d, priority p = priority::normal);
    ~sync_timer() override;

protected:
    std::shared_ptr<sync_vthread> worker_; /**< Serial dispatch context. */
};

/**
 * \brief Timer policy that allows callbacks to overlap.
 *
 * This is a policy base used by loop_timer; it is not instantiated directly.
 */
class async_timer : public timer {
public:
    /**
     * \brief Constructs an asynchronous timer.
     *
     * \param d Initial interval.
     * \param p Initial priority.
     */
    explicit async_timer(duration d, priority p = priority::normal);
    ~async_timer() override;
};

/**
 * \brief One-shot timer policy.
 *
 * Every start() arms one tick. A tick is skipped if the previous callback is
 * still running.
 */
class once_timer : public sync_timer {
public:
    /**
     * \brief Constructs a one-shot timer.
     *
     * \param d Initial interval.
     * \param p Initial priority.
     */
    explicit once_timer(duration d, priority p = priority::normal);
    ~once_timer() override;
};

/**
 * \brief Concrete timer that binds one callable to a policy.
 *
 * \tparam Policy sync_timer, async_timer, or once_timer.
 */
template <class Policy>
class loop_timer : public Policy {
public:
    /**
     * \brief Binds a callable and constructs the timer.
     *
     * \tparam F Callable type; may be move-only.
     * \param d Initial interval.
     * \param f Callable invoked on every tick.
     */
    template <class F>
    loop_timer(std::chrono::milliseconds d, F&& f)
        : Policy(d)
    {
        using fn_type = typename std::decay<F>::type;
        auto callback = std::make_shared<detail::task>(
            [fn = fn_type(std::forward<F>(f))]() mutable { fn(); });
        this->set_callback(std::move(callback));
    }
};

/** \brief Serial repeating timer. */
using sync_loop_timer = loop_timer<sync_timer>;
/** \brief Repeating timer with overlapping callbacks. */
using async_loop_timer = loop_timer<async_timer>;
/** \brief One-shot timer. */
using once_loop_timer = loop_timer<once_timer>;

} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_TIMER_HPP
