#include "vthread/timer.hpp"

#include <cxx14/algorithm/algorithm.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/move/move.hpp>
#include <cxx14/utility/utility.hpp>

#include <exception>
#include <stdexcept>

#include "vthread/detail/runtime.hpp"

namespace vth {
namespace {

struct timer_body
{
    cxx14::weak_ptr<detail::timer_state> weak_state;
    cxx14::uint64_t generation;

    timer_body(const cxx14::weak_ptr<detail::timer_state>& s,
               cxx14::uint64_t g)
        : weak_state(s), generation(g)
    {
    }

    void operator()()
    {
        cxx14::shared_ptr<detail::timer_state> state = weak_state.lock();
        if (!state) {
            return;
        }

        {
            cxx14::unique_lock<cxx14::mutex> lock(state->mutex);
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
            detail::report_exception(cxx14::current_exception());
        }

        {
            cxx14::lock_guard<cxx14::mutex> lock(state->mutex);
            --state->running;
            state->cv.notify_all();
        }
    }
};

void dispatch_async(cxx14::shared_ptr<detail::timer_state> state,
                    cxx14::uint64_t generation)
{
    try {
        const priority::value prio =
            detail::int_to_priority(state->prio.load());
        timer_body body(cxx14::weak_ptr<detail::timer_state>(state),
                        generation);
        detail::task t(body);
        detail::pool().post(prio, t);
    } catch (...) {
        detail::report_exception(cxx14::current_exception());
    }
}

struct async_fire
{
    void operator()(cxx14::shared_ptr<detail::timer_state> state,
                    cxx14::uint64_t generation) const
    {
        dispatch_async(state, generation);
    }
};

} // namespace

struct sync_timer::fire_body
{
    cxx14::shared_ptr<sync_vthread> worker;

    explicit fire_body(const cxx14::shared_ptr<sync_vthread>& w) : worker(w) {}

    void operator()(cxx14::shared_ptr<detail::timer_state> state,
                    cxx14::uint64_t generation) const
    {
        sync_timer::dispatch(worker, state, generation);
    }
};

void sync_timer::dispatch(cxx14::shared_ptr<sync_vthread> worker,
                          cxx14::shared_ptr<detail::timer_state> state,
                          cxx14::uint64_t generation)
{
    try {
        worker->set_priority(
            detail::int_to_priority(state->prio.load()));
        timer_body body(cxx14::weak_ptr<detail::timer_state>(state),
                        generation);
        detail::task t(body);
        worker->try_post_if_idle(t);
    } catch (...) {
        detail::report_exception(cxx14::current_exception());
    }
}

timer::timer(duration d, priority::value p)
    : state_(cxx14::make_shared<detail::timer_state>())
{
    if (d.count() <= 0) {
        throw std::invalid_argument("timer interval must be > 0");
    }
    state_->interval = d;
    state_->prio.store(detail::priority_to_int(p));
}

timer::~timer()
{
    stop();

    cxx14::unique_lock<cxx14::mutex> lock(state_->mutex);
    while (state_->running != 0) {
        state_->cv.wait(lock);
    }
}

void timer::set_interval(duration d)
{
    if (d.count() <= 0) {
        throw std::invalid_argument("timer interval must be > 0");
    }

    if (detail::shutting_down()) {
        cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
        state_->interval = d;
        state_->active = false;
        ++state_->generation;
        return;
    }

    bool restart = false;
    cxx14::uint64_t generation = 0;
    cxx14::chrono::steady_clock::time_point when;
    {
        cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
        state_->interval = d;
        if (state_->active) {
            ++state_->generation;
            state_->deadline = detail::safe_deadline(d);
            generation = state_->generation;
            when = state_->deadline;
            restart = true;
        }
    }

    if (restart) {
        schedule_state(generation, when);
    }
}

timer::duration timer::interval() const
{
    cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
    return state_->interval;
}

void timer::set_priority(priority::value p)
{
    state_->prio.store(detail::priority_to_int(p));
}

priority::value timer::get_priority() const
{
    return detail::int_to_priority(state_->prio.load());
}

void timer::start()
{
    if (detail::shutting_down()) {
        return;
    }

    cxx14::uint64_t generation = 0;
    cxx14::chrono::steady_clock::time_point when;
    {
        cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
        ++state_->generation;
        state_->active = true;
        state_->deadline = detail::safe_deadline(state_->interval);
        generation = state_->generation;
        when = state_->deadline;
    }

    schedule_state(generation, when);
}

void timer::start(duration d)
{
    if (d.count() <= 0) {
        throw std::invalid_argument("timer interval must be > 0");
    }
    if (detail::shutting_down()) {
        return;
    }

    cxx14::uint64_t generation = 0;
    cxx14::chrono::steady_clock::time_point when;
    {
        cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
        state_->interval = d;
        ++state_->generation;
        state_->active = true;
        state_->deadline = detail::safe_deadline(d);
        generation = state_->generation;
        when = state_->deadline;
    }

    schedule_state(generation, when);
}

void timer::stop()
{
    cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
    state_->active = false;
    ++state_->generation;
}

bool timer::is_active() const
{
    if (detail::shutting_down()) {
        return false;
    }

    cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
    return state_->active;
}

timer::duration timer::remaining() const
{
    if (detail::shutting_down()) {
        return duration(0);
    }

    cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
    if (!state_->active) {
        return duration(0);
    }

    const cxx14::chrono::steady_clock::time_point now =
        cxx14::chrono::steady_clock::now();
    const duration left = cxx14::chrono::duration_cast<duration>(
        state_->deadline - now);
    return cxx14::max(duration(0), left);
}

void timer::set_callback(cxx14::shared_ptr<detail::task> callback)
{
    cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
    state_->callback = callback;
}

void timer::schedule_state(
    cxx14::uint64_t generation,
    const cxx14::chrono::steady_clock::time_point& when)
{
    try {
        detail::timers().schedule(state_, generation, when);
    } catch (...) {
        cxx14::lock_guard<cxx14::mutex> lock(state_->mutex);
        state_->active = false;
        throw;
    }
}

sync_timer::sync_timer(duration d, priority::value p)
    : timer(d, p),
      worker_(cxx14::make_shared<sync_vthread>(p, 1, 1))
{
    state_->fire = fire_body(worker_);
}

async_timer::async_timer(duration d, priority::value p) : timer(d, p)
{
    state_->fire = async_fire();
}

once_timer::once_timer(duration d, priority::value p) : sync_timer(d, p)
{
    state_->repeating = false;
}

} // namespace vth
