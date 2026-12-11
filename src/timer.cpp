#include "vthread/timer.hpp"

#include <exception>
#include <stdexcept>
#include <utility>

#include "vthread/detail/runtime.hpp"

namespace vth {
namespace {

detail::task make_timer_task(std::weak_ptr<detail::timer_state> weak_state,
                             std::uint64_t generation)
{
    return detail::task(
        [weak_state, generation]() mutable {
            std::shared_ptr<detail::timer_state> state = weak_state.lock();
            if (!state) {
                return;
            }

            {
                std::unique_lock<std::mutex> lock(state->mutex);
                if (state->generation != generation) {
                    return;
                }
                ++state->running;
            }

            try {
                if (state->callback) {
                    (*state->callback)();
                }
            } catch (...) {
                detail::report_exception(std::current_exception());
            }

            {
                std::lock_guard<std::mutex> lock(state->mutex);
                --state->running;
                state->cv.notify_all();
            }
        });
}

} // namespace

timer::timer(duration d, priority p)
    : state_(std::make_shared<detail::timer_state>())
{
    if (d.count() <= 0) {
        throw std::invalid_argument("timer interval must be > 0");
    }
    state_->interval = d;
    state_->prio.store(p, std::memory_order_release);
}

timer::~timer()
{
    stop();

    std::unique_lock<std::mutex> lock(state_->mutex);
    state_->cv.wait(lock, [this] { return state_->running == 0; });
}

void timer::set_interval(duration d)
{
    if (d.count() <= 0) {
        throw std::invalid_argument("timer interval must be > 0");
    }

    if (detail::shutting_down()) {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->interval = d;
        state_->active = false;
        ++state_->generation;
        return;
    }

    bool restart = false;
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->interval = d;
        if (state_->active) {
            ++state_->generation;
            state_->deadline = std::chrono::steady_clock::now() + d;
            restart = true;
        }
    }

    if (restart) {
        try {
            detail::timers().schedule(state_);
        } catch (...) {
            std::lock_guard<std::mutex> lock(state_->mutex);
            state_->active = false;
            throw;
        }
    }
}

timer::duration timer::interval() const
{
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->interval;
}

void timer::set_priority(priority p) noexcept
{
    state_->prio.store(p, std::memory_order_release);
}

priority timer::get_priority() const noexcept
{
    return state_->prio.load(std::memory_order_acquire);
}

void timer::start()
{
    if (detail::shutting_down()) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        ++state_->generation;
        state_->active = true;
        state_->deadline = std::chrono::steady_clock::now() +
                           state_->interval;
    }

    try {
        detail::timers().schedule(state_);
    } catch (...) {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->active = false;
        throw;
    }
}

void timer::start(duration d)
{
    if (d.count() <= 0) {
        throw std::invalid_argument("timer interval must be > 0");
    }
    if (detail::shutting_down()) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->interval = d;
        ++state_->generation;
        state_->active = true;
        state_->deadline = std::chrono::steady_clock::now() + d;
    }

    try {
        detail::timers().schedule(state_);
    } catch (...) {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->active = false;
        throw;
    }
}

void timer::stop()
{
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->active = false;
    ++state_->generation;
}

bool timer::is_active() const
{
    if (detail::shutting_down()) {
        return false;
    }

    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->active;
}

timer::duration timer::remaining() const
{
    if (detail::shutting_down()) {
        return duration(0);
    }

    std::lock_guard<std::mutex> lock(state_->mutex);
    if (!state_->active) {
        return duration(0);
    }

    const auto now = std::chrono::steady_clock::now();
    if (state_->deadline <= now) {
        return duration(0);
    }
    return std::chrono::duration_cast<duration>(state_->deadline - now);
}

void timer::set_callback(std::shared_ptr<detail::task> callback)
{
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->callback = std::move(callback);
}


sync_timer::sync_timer(duration d, priority p)
    : timer(d, p),
      worker_(std::make_shared<sync_vthread>(p, 1, 1))
{
    auto worker = worker_;
    state_->fire =
        [worker](std::shared_ptr<detail::timer_state> state,
                 std::uint64_t generation) {
            try {
                worker->set_priority(
                    state->prio.load(std::memory_order_acquire));
                worker->try_post_if_idle(
                    make_timer_task(std::weak_ptr<detail::timer_state>(state),
                                    generation));
            } catch (...) {
                detail::report_exception(std::current_exception());
            }
        };
}

sync_timer::~sync_timer() = default;

async_timer::async_timer(duration d, priority p)
    : timer(d, p)
{
    state_->fire =
        [](std::shared_ptr<detail::timer_state> state,
           std::uint64_t generation) {
            try {
                const priority prio =
                    state->prio.load(std::memory_order_acquire);
                detail::task callback =
                    make_timer_task(std::weak_ptr<detail::timer_state>(state),
                                    generation);
                detail::pool().post(prio, std::move(callback));
            } catch (...) {
                detail::report_exception(std::current_exception());
            }
        };
}

async_timer::~async_timer() = default;

once_timer::once_timer(duration d, priority p)
    : sync_timer(d, p)
{
    state_->repeating = false;
}

once_timer::~once_timer() = default;

} // namespace vth
