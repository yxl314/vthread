#include "vthread/detail/timer_service.hpp"

#include <cxx14/chrono/chrono.hpp>
#include <cxx14/move/move.hpp>
#include <cxx14/utility/utility.hpp>

#include <exception>

#include "vthread/detail/compat.hpp"
#include "vthread/detail/runtime.hpp"

namespace vth {
namespace detail {
namespace {

struct due_item
{
    cxx14::shared_ptr<timer_state> state;
    cxx14::uint64_t generation;

    due_item() : state(), generation(0) {}

    due_item(const cxx14::shared_ptr<timer_state>& s, cxx14::uint64_t g)
        : state(s), generation(g)
    {
    }
};

} // namespace

timer_service::timer_service() : stopped_(false), thread_(runner(this))
{
}

timer_service::~timer_service()
{
    shutdown();
}

void timer_service::schedule(
    cxx14::shared_ptr<timer_state> state,
    cxx14::uint64_t generation,
    const cxx14::chrono::steady_clock::time_point& when)
{
    if (!state) {
        return;
    }

    entry item;
    item.when = when;
    item.state = state;
    item.generation = generation;

    {
        cxx14::lock_guard<cxx14::mutex> lock(mutex_);
        if (stopped_) {
            return;
        }

        if (heap_.size() > 1024) {
            cxx14::vector<entry> valid;
            valid.reserve(heap_.size());
            while (!heap_.empty()) {
                entry candidate = heap_.top();
                heap_.pop();

                cxx14::shared_ptr<timer_state> live =
                    candidate.state.lock();
                if (!live) {
                    continue;
                }
                cxx14::lock_guard<cxx14::mutex> state_lock(live->mutex);
                if (live->active &&
                    live->generation == candidate.generation) {
                    valid.push_back(candidate);
                }
            }
            for (cxx14::size_t i = 0; i < valid.size(); ++i) {
                heap_.push(valid[i]);
            }
        }

        heap_.push(item);
    }
    cv_.notify_one();
}

void timer_service::shutdown()
{
    {
        cxx14::lock_guard<cxx14::mutex> lock(mutex_);
        if (stopped_) {
            return;
        }
        stopped_ = true;
    }

    cv_.notify_all();

    if (thread_.joinable()) {
        thread_.join();
    }

    cxx14::lock_guard<cxx14::mutex> lock(mutex_);
    while (!heap_.empty()) {
        heap_.pop();
    }
}

void timer_service::run()
{
    for (;;) {
        try {
        cxx14::vector<due_item> due;

        {
            cxx14::unique_lock<cxx14::mutex> lock(mutex_);
            while (!stopped_ && heap_.empty()) {
                cv_.wait(lock);
            }

            if (stopped_) {
                return;
            }

            const cxx14::chrono::steady_clock::time_point when =
                heap_.top().when;
            if (cv_.wait_until(lock, when) != cxx14::cv_status::timeout) {
                continue;
            }

            const cxx14::chrono::steady_clock::time_point now =
                cxx14::chrono::steady_clock::now();
            while (!heap_.empty() && heap_.top().when <= now) {
                entry item = heap_.top();
                heap_.pop();

                cxx14::shared_ptr<timer_state> state = item.state.lock();
                if (!state) {
                    continue;
                }

                cxx14::lock_guard<cxx14::mutex> state_lock(state->mutex);
                if (state->active && state->generation == item.generation) {
                    due.push_back(due_item(state, item.generation));
                }
            }
        }

        for (cxx14::size_t i = 0; i < due.size(); ++i) {
            cxx14::shared_ptr<timer_state> state = due[i].state;
            const cxx14::uint64_t generation = due[i].generation;

            bool fire = false;
            bool repeating = false;
            cxx14::chrono::steady_clock::time_point next_when;
            {
                cxx14::lock_guard<cxx14::mutex> lock(state->mutex);
                if (!state->active || state->generation != generation) {
                    continue;
                }

                repeating = state->repeating;
                if (repeating) {
                    state->deadline = detail::safe_deadline(state->interval);
                    next_when = state->deadline;
                } else {
                    state->active = false;
                }
                fire = true;
            }

            if (!fire) {
                continue;
            }

            if (repeating) {
                schedule(state, generation, next_when);
            }

            if (state->fire) {
                try {
                    state->fire(state, generation);
                } catch (...) {
                    report_exception(cxx14::current_exception());
                }
            }
        }
        } catch (...) {
            /* A scheduler thread must never let an exception escape and
               terminate the process.  Keep the service alive and report. */
            report_exception(cxx14::current_exception());
        }
    }
}

} // namespace detail
} // namespace vth
