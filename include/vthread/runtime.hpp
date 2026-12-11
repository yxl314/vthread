#ifndef VTHREAD_INCLUDE_VTHREAD_RUNTIME_HPP
#define VTHREAD_INCLUDE_VTHREAD_RUNTIME_HPP

/**
 * \file runtime.hpp
 * \brief Global runtime configuration.
 */

#include <chrono>
#include <cstddef>
#include <exception>
#include <functional>

#include "vthread/priority.hpp"

namespace vth {

/**
 * \brief Process-wide runtime options.
 *
 * The options are consumed by init(). If init() is not called, the runtime
 * lazily starts with the defaults below.
 */
struct runtime_options {
    /** Number of pool workers; 0 selects a platform-dependent default. */
    unsigned worker_count = 0;

    /** Pool-level scheduling policy. */
    priority_policy policy = priority_policy::aging;

    /** Age at which normal/low jobs are promoted under aging. */
    std::chrono::milliseconds aging_threshold{100};

    /**
     * \brief Handler for internal, timer, and detached errors.
     *
     * User task exceptions are stored in their future and are not passed to
     * this handler. If empty, the runtime uses std::terminate.
     */
    std::function<void(std::exception_ptr)> on_error;
};

/**
 * \brief Initializes the global runtime before its first use.
 *
 * \param opts Runtime options.
 * \throws std::logic_error if the runtime was already initialized or started.
 * \note This function is not thread-safe with respect to the first use of the
 * library; call it during startup before creating vthreads or timers.
 */
void init(const runtime_options& opts);

/**
 * \brief Stops the timer service and thread pool and rejects new work.
 *
 * Running tasks are allowed to finish. Pending producers are woken and
 * rejected. The runtime is terminal after this call.
 *
 * \warning Do not call from a pool worker, a timer callback, or a task that is
 * being awaited by shutdown; doing so can deadlock.
 */
void shutdown();

} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_RUNTIME_HPP
