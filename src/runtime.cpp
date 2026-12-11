#include "vthread/detail/runtime.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vth {
namespace detail {
namespace {

struct runtime_impl {
    std::mutex mutex;
    bool initialized = false;
    bool started = false;
    std::atomic<bool> shutting{false};

    runtime_options options;
    std::function<void(std::exception_ptr)> error_handler;

    std::unique_ptr<thread_pool> pool;
    std::unique_ptr<timer_service> timers;
    std::vector<std::weak_ptr<vthread_state>> vthreads;
};

runtime_impl& runtime()
{
    static runtime_impl* instance = new runtime_impl();
    return *instance;
}

void default_error_handler(std::exception_ptr)
{
    std::terminate();
}

} // namespace

void init_runtime(const runtime_options& opts)
{
    runtime_impl& rt = runtime();
    std::lock_guard<std::mutex> lock(rt.mutex);

    if (rt.initialized || rt.started) {
        throw std::logic_error("vthread runtime already initialized");
    }

    rt.options = opts;
    rt.error_handler = opts.on_error
                           ? opts.on_error
                           : std::function<void(std::exception_ptr)>(
                                 default_error_handler);
    rt.initialized = true;
}

void ensure_started()
{
    runtime_impl& rt = runtime();

    std::lock_guard<std::mutex> lock(rt.mutex);
    if (rt.started || rt.shutting.load(std::memory_order_acquire)) {
        return;
    }

    if (!rt.error_handler) {
        rt.error_handler = default_error_handler;
    }

    rt.pool = std::unique_ptr<thread_pool>(new thread_pool(
        rt.options.worker_count,
        rt.options.policy,
        rt.options.aging_threshold));
    rt.timers = std::unique_ptr<timer_service>(new timer_service());
    rt.started = true;
}

bool shutting_down() noexcept
{
    return runtime().shutting.load(std::memory_order_acquire);
}

thread_pool& pool()
{
    runtime_impl& rt = runtime();
    ensure_started();

    std::lock_guard<std::mutex> lock(rt.mutex);
    if (!rt.pool) {
        throw std::logic_error("vthread runtime is not available");
    }
    return *rt.pool;
}

timer_service& timers()
{
    runtime_impl& rt = runtime();
    ensure_started();

    std::lock_guard<std::mutex> lock(rt.mutex);
    if (!rt.timers) {
        throw std::logic_error("vthread timer runtime is not available");
    }
    return *rt.timers;
}

void register_vthread(const std::weak_ptr<vthread_state>& state)
{
    runtime_impl& rt = runtime();
    std::lock_guard<std::mutex> lock(rt.mutex);

    rt.vthreads.erase(
        std::remove_if(
            rt.vthreads.begin(),
            rt.vthreads.end(),
            [](const std::weak_ptr<vthread_state>& item) {
                return item.expired();
            }),
        rt.vthreads.end());

    rt.vthreads.push_back(state);
}

void shutdown_runtime()
{
    runtime_impl& rt = runtime();

    bool expected = false;
    if (!rt.shutting.compare_exchange_strong(
            expected, true, std::memory_order_acq_rel)) {
        return;
    }

    std::vector<std::weak_ptr<vthread_state>> states;
    timer_service* timers = nullptr;
    thread_pool* pool = nullptr;

    {
        std::lock_guard<std::mutex> lock(rt.mutex);
        states.swap(rt.vthreads);
        timers = rt.timers.get();
        pool = rt.pool.get();
    }

    if (timers) {
        timers->shutdown();
    }

    for (const auto& weak : states) {
        std::shared_ptr<vthread_state> state = weak.lock();
        if (!state) {
            continue;
        }

        std::lock_guard<std::mutex> lock(state->mutex);
        state->closed = true;
        state->canceled = true;
        state->queue.clear();
        state->pending = state->running;
        state->space_cv.notify_all();
        state->idle_cv.notify_all();
        state->run_cv.notify_all();
    }

    if (pool) {
        pool->shutdown();
    }
}

void report_exception(std::exception_ptr error) noexcept
{
    runtime_impl& rt = runtime();

    std::function<void(std::exception_ptr)> handler;
    {
        std::lock_guard<std::mutex> lock(rt.mutex);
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
