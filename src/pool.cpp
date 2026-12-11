#include "vthread/detail/thread_pool.hpp"

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

#include "vthread/detail/runtime.hpp"

namespace vth {
namespace detail {

thread_pool::thread_pool(unsigned worker_count,
                         priority_policy policy,
                         std::chrono::milliseconds aging_threshold)
    : policy_(policy),
      aging_threshold_(aging_threshold)
{
    if (worker_count == 0) {
        worker_count = std::thread::hardware_concurrency();
        if (worker_count == 0) {
            worker_count = 4;
        }
    }

    try {
        workers_.reserve(worker_count);
        for (unsigned i = 0; i < worker_count; ++i) {
            workers_.emplace_back([this] { worker_loop(); });
        }
    } catch (...) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopped_ = true;
        }
        cv_.notify_all();
        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
        throw;
    }
}

thread_pool::~thread_pool()
{
    shutdown();
}

bool thread_pool::post(priority prio, detail::task t)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopped_) {
        return false;
    }

    queues_[index_of(prio)].push_back(
        queued_task{std::move(t), std::chrono::steady_clock::now()});
    cv_.notify_one();
    return true;
}

void thread_pool::shutdown()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_) {
            return;
        }
        stopped_ = true;
    }

    cv_.notify_all();

    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& queue : queues_) {
        queue.clear();
    }
}

void thread_pool::worker_loop()
{
    for (;;) {
        queued_task item{detail::task(),
                         std::chrono::steady_clock::time_point{}};

        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] {
                return stopped_ || !all_empty_locked();
            });

            if (stopped_) {
                return;
            }

            const std::size_t index = select_index_locked();
            if (index >= queues_.size()) {
                continue;
            }

            item = std::move(queues_[index].front());
            queues_[index].pop_front();
        }

        try {
            item.task();
        } catch (...) {
            detail::report_exception(std::current_exception());
        }
    }
}

bool thread_pool::all_empty_locked() const
{
    for (const auto& queue : queues_) {
        if (!queue.empty()) {
            return false;
        }
    }
    return true;
}

std::size_t thread_pool::index_of(priority p) noexcept
{
    switch (p) {
    case priority::high:
        return 0;
    case priority::normal:
        return 1;
    case priority::low:
    default:
        return 2;
    }
}

std::size_t thread_pool::select_index_locked()
{
    if (all_empty_locked()) {
        return queues_.size();
    }

    if (policy_ == priority_policy::strict) {
        for (std::size_t i = 0; i < queues_.size(); ++i) {
            if (!queues_[i].empty()) {
                return i;
            }
        }
        return queues_.size();
    }

    if (policy_ == priority_policy::weighted) {
        static const std::size_t pattern[13] = {
            0, 0, 0, 0, 0, 0, 0, 0,
            1, 1, 1, 1,
            2
        };

        for (std::size_t i = 0; i < 13; ++i) {
            const std::size_t index =
                pattern[weighted_cursor_ % 13];
            ++weighted_cursor_;
            if (!queues_[index].empty()) {
                return index;
            }
        }

        return queues_.size();
    }

    const auto now = std::chrono::steady_clock::now();
    std::size_t candidate = queues_.size();
    std::chrono::steady_clock::time_point oldest{};

    for (std::size_t index : {std::size_t{1}, std::size_t{2}}) {
        if (queues_[index].empty()) {
            continue;
        }
        const auto age = now - queues_[index].front().enqueued_at;
        if (age >= aging_threshold_ &&
            (candidate == queues_.size() ||
             queues_[index].front().enqueued_at < oldest)) {
            candidate = index;
            oldest = queues_[index].front().enqueued_at;
        }
    }

    if (candidate != queues_.size()) {
        return candidate;
    }

    for (std::size_t i = 0; i < queues_.size(); ++i) {
        if (!queues_[i].empty()) {
            return i;
        }
    }
    return queues_.size();
}

} // namespace detail
} // namespace vth
