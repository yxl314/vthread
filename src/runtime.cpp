#include "vthread/detail/runtime.hpp"

#include <cxx14/algorithm/algorithm.hpp>
#include <cxx14/atomic/atomic.hpp>
#include <cxx14/concurrency/condition_variable.hpp>
#include <cxx14/concurrency/mutex.hpp>
#include <cxx14/concurrency/thread.hpp>
#include <cxx14/move/move.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>
#include <cxx14/utility/utility.hpp>

#include <exception>
#include <stdexcept>

namespace vth {
namespace detail {
namespace {

struct weak_expired
{
    bool operator()(const cxx14::weak_ptr<vthread_state>& item) const
    {
        return item.expired();
    }
};

struct runtime_impl
{
    cxx14::mutex mutex;
    bool initialized;
    bool started;
    cxx14::atomic<bool> shutting;
    bool shutdown_done;
    cxx14::mutex shutdown_mutex;
    cxx14::condition_variable shutdown_cv;

    runtime_options options;
    cxx14::function<void(cxx14::exception_ptr)> error_handler;

    cxx14::unique_ptr<thread_pool> pool;
    cxx14::unique_ptr<timer_service> timers;
    cxx14::vector<cxx14::weak_ptr<vthread_state> > vthreads;

    runtime_impl()
        : initialized(false), started(false), shutting(false),
          shutdown_done(false)
    {
    }
};

runtime_impl& runtime()
{
    static runtime_impl* instance = new runtime_impl();
    return *instance;
}

void default_error_handler(cxx14::exception_ptr)
{
    std::terminate();
}

} // namespace

static bool is_runtime_thread()
{
    runtime_impl& rt = runtime();
    cxx14::lock_guard<cxx14::mutex> lock(rt.mutex);
    if (rt.pool && rt.pool->is_worker_thread()) {
        return true;
    }
    /* Timer-service thread never invokes user callbacks; callbacks are
       dispatched to the pool.  Checking it here is unnecessary and its
       thread id is not stable enough for this guard. */
    return false;
}

static void mark_shutdown_done(runtime_impl& rt)
{
    cxx14::lock_guard<cxx14::mutex> lock(rt.shutdown_mutex);
    rt.shutdown_done = true;
    rt.shutdown_cv.notify_all();
}

struct shutdown_done_guard
{
    runtime_impl* rt;
    explicit shutdown_done_guard(runtime_impl& value) : rt(&value) {}
    ~shutdown_done_guard()
    {
        if (rt) {
            mark_shutdown_done(*rt);
        }
    }
};

void init_runtime(const runtime_options& opts)
{
    runtime_impl& rt = runtime();
    cxx14::lock_guard<cxx14::mutex> lock(rt.mutex);

    if (rt.initialized || rt.started) {
        throw std::logic_error("vthread runtime already initialized");
    }
    if (rt.shutting.load()) {
        throw std::logic_error("vthread runtime already shut down");
    }

    rt.options = opts;
    if (opts.on_error) {
        rt.error_handler = opts.on_error;
    } else {
        rt.error_handler =
            cxx14::function<void(cxx14::exception_ptr)>(
                default_error_handler);
    }
    rt.initialized = true;
}

void ensure_started()
{
    runtime_impl& rt = runtime();

    cxx14::lock_guard<cxx14::mutex> lock(rt.mutex);
    if (rt.started || rt.shutting.load()) {
        return;
    }

    if (!rt.error_handler) {
        rt.error_handler =
            cxx14::function<void(cxx14::exception_ptr)>(
                default_error_handler);
    }

    rt.pool.reset(new thread_pool(
        rt.options.worker_count, rt.options.policy,
        rt.options.aging_threshold));
    rt.timers.reset(new timer_service());
    rt.started = true;
}

bool shutting_down()
{
    return runtime().shutting.load();
}

thread_pool& pool()
{
    runtime_impl& rt = runtime();
    ensure_started();

    cxx14::lock_guard<cxx14::mutex> lock(rt.mutex);
    if (!rt.pool) {
        throw std::logic_error("vthread runtime is not available");
    }
    return *rt.pool;
}

timer_service& timers()
{
    runtime_impl& rt = runtime();
    ensure_started();

    cxx14::lock_guard<cxx14::mutex> lock(rt.mutex);
    if (!rt.timers) {
        throw std::logic_error("vthread timer runtime is not available");
    }
    return *rt.timers;
}

void register_vthread(const cxx14::weak_ptr<vthread_state>& state)
{
    runtime_impl& rt = runtime();
    cxx14::lock_guard<cxx14::mutex> lock(rt.mutex);

    rt.vthreads.erase(
        cxx14::remove_if(rt.vthreads.begin(), rt.vthreads.end(),
                         weak_expired()),
        rt.vthreads.end());

    rt.vthreads.push_back(state);
}

void shutdown_runtime()
{
    runtime_impl& rt = runtime();

    /* Never start a shutdown from inside a pool/timer callback: joining the
       current thread is undefined and leaves a half-shut runtime. */
    if (is_runtime_thread()) {
        throw std::logic_error(
            "vthread shutdown cannot be called from a runtime thread");
    }

    {
        cxx14::unique_lock<cxx14::mutex> lock(rt.shutdown_mutex);
        if (rt.shutting.load()) {
            while (!rt.shutdown_done) {
                rt.shutdown_cv.wait(lock);
            }
            return;
        }
        rt.shutting.store(true);
    }

    shutdown_done_guard finish(rt);

    cxx14::vector<cxx14::weak_ptr<vthread_state> > states;
    timer_service* timers_ptr = static_cast<timer_service*>(0);
    thread_pool* pool_ptr = static_cast<thread_pool*>(0);

    {
        cxx14::lock_guard<cxx14::mutex> lock(rt.mutex);
        states.swap(rt.vthreads);
        timers_ptr = rt.timers.get();
        pool_ptr = rt.pool.get();
    }

    if (timers_ptr) {
        timers_ptr->shutdown();
    }

    for (cxx14::size_t i = 0; i < states.size(); ++i) {
        cxx14::shared_ptr<vthread_state> state = states[i].lock();
        if (!state) {
            continue;
        }

        cxx14::lock_guard<cxx14::mutex> lock(state->mutex);
        state->closed = true;
        state->canceled = true;
        state->queue.clear();
        state->pending = state->running;
        state->space_cv.notify_all();
        state->idle_cv.notify_all();
        state->run_cv.notify_all();
    }

    if (pool_ptr) {
        pool_ptr->shutdown();
    }
}

void report_exception(cxx14::exception_ptr error)
{
    runtime_impl& rt = runtime();

    cxx14::function<void(cxx14::exception_ptr)> handler;
    {
        cxx14::lock_guard<cxx14::mutex> lock(rt.mutex);
        handler = rt.error_handler;
    }

    if (!handler) {
        std::terminate();
    }

    try {
        handler(error);
    } catch (...) {
        std::terminate();
    }
}

} // namespace detail
} // namespace vth

namespace vth {

void init(const runtime_options& opts)
{
    detail::init_runtime(opts);
}

void shutdown()
{
    detail::shutdown_runtime();
}

} // namespace vth
