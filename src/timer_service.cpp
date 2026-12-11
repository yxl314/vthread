#include "vthread/detail/timer_service.hpp"

#include <exception>
#include <utility>

#include "vthread/detail/runtime.hpp"

namespace vth {
namespace detail {

timer_service::timer_service()
{
    thread_ = std::thread([this] { run(); });
}

timer_service::~timer_service()
{
    shutdown();
}

void timer_service::schedule(std::shared_ptr<timer_state> state)
{
    if (!state) {
        return;
    }

    entry item;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        item.when = state->deadline;
        item.state = state;
        item.generation = state->generation;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_) {
            return;
        }

        if (heap_.size() > 1024) {
            std::vector<entry> valid;
            valid.reserve(heap_.size());
            while (!heap_.empty()) {
                entry candidate = heap_.top();
                heap_.pop();

                std::shared_ptr<timer_state> live =
                    candidate.state.lock();
                if (!live) {
                    continue;
                }
                std::lock_guard<std::mutex> state_lock(live->mutex);
                if (live->active &&
                    live->generation == candidate.generation) {
                    valid.push_back(std::move(candidate));
                }
            }
            for (entry& candidate : valid) {
                heap_.push(std::move(candidate));
            }
        }

        heap_.push(std::move(item));
    }
    cv_.notify_one();
}

void timer_service::shutdown()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_) {
            return;
        }
        stopped_ = true;
    }

    cv_.notify_all();

    if (thread_.joinable()) {
        thread_.join();
    }

    std::lock_guard<std::mutex> lock(mutex_);
    while (!heap_.empty()) {
        heap_.pop();
    }
}

void timer_service::run()
{
    for (;;) {
        std::vector<std::pair<std::shared_ptr<timer_state>, std::uint64_t>>
            due;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] {
                return stopped_ || !heap_.empty();
            });

            if (stopped_) {
                return;
            }

            const auto when = heap_.top().when;
            if (cv_.wait_until(lock, when) != std::cv_status::timeout) {
                continue;
            }

            const auto now = std::chrono::steady_clock::now();
            while (!heap_.empty() && heap_.top().when <= now) {
                entry item = heap_.top();
                heap_.pop();

                std::shared_ptr<timer_state> state = item.state.lock();
                if (!state) {
                    continue;
                }

                std::lock_guard<std::mutex> state_lock(state->mutex);
                if (state->active && state->generation == item.generation) {
                    due.emplace_back(std::move(state), item.generation);
                }
            }
        }

        for (auto& item : due) {
            std::shared_ptr<timer_state> state = item.first;
            const std::uint64_t generation = item.second;

            bool fire = false;
            bool repeating = false;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (!state->active ||
                    state->generation != generation) {
                    continue;
                }

                repeating = state->repeating;
                if (repeating) {
                    state->deadline =
                        std::chrono::steady_clock::now() + state->interval;
                } else {
                    state->active = false;
                }
                fire = true;
            }

            if (!fire) {
                continue;
            }

            if (repeating) {
                schedule(state);
            }

            if (state->fire) {
                try {
                    state->fire(state, generation);
                } catch (...) {
                    report_exception(std::current_exception());
                }
            }
        }
    }
}

} // namespace detail
} // namespace vth
