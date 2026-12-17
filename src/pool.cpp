#include "vthread/detail/thread_pool.hpp"

#include <cxx14/algorithm/algorithm.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/move/move.hpp>
#include <cxx14/error/exception.hpp>

#include <exception>

#include "vthread/detail/runtime.hpp"

namespace vth {
namespace detail {

struct thread_pool::worker_body
{
    thread_pool* pool;
    void operator()() const { pool->worker_loop(); }
};

namespace {

} // namespace

thread_pool::thread_pool(unsigned worker_count,
                         priority_policy::value policy,
                         cxx14::chrono::milliseconds aging_threshold)
    : policy_(policy),
      aging_threshold_(aging_threshold),
      weighted_cursor_(0),
      stopped_(false)
{
    if (worker_count == 0) {
        worker_count = cxx14::thread::hardware_concurrency();
        if (worker_count == 0) {
            worker_count = 4;
        }
    }

    try {
        workers_.reserve(worker_count);
        for (unsigned i = 0; i < worker_count; ++i) {
            thread_pool::worker_body body;
            body.pool = this;
            workers_.emplace_back(body);
            worker_ids_.push_back(workers_.back().get_id());
        }
    } catch (...) {
        {
            cxx14::lock_guard<cxx14::mutex> lock(mutex_);
            stopped_ = true;
        }
        cv_.notify_all();
        for (cxx14::size_t i = 0; i < workers_.size(); ++i) {
            if (workers_[i].joinable()) {
                workers_[i].join();
            }
        }
        throw;
    }
}

thread_pool::~thread_pool()
{
    shutdown();
}

bool thread_pool::post(priority::value prio, detail::task& t)
{
    cxx14::lock_guard<cxx14::mutex> lock(mutex_);
    if (stopped_) {
        return false;
    }

    queued_task item(cxx14::move(t), cxx14::chrono::steady_clock::now());
    queues_[index_of(prio)].push_back(cxx14::move(item));
    cv_.notify_one();
    return true;
}

bool thread_pool::is_worker_thread() const
{
    const cxx14::thread::id self = cxx14::this_thread::get_id();
    cxx14::lock_guard<cxx14::mutex> lock(ids_mutex_);
    for (cxx14::size_t i = 0; i < worker_ids_.size(); ++i) {
        if (worker_ids_[i] == self) {
            return true;
        }
    }
    return false;
}

void thread_pool::shutdown()
{
    {
        cxx14::lock_guard<cxx14::mutex> lock(mutex_);
        if (stopped_) {
            return;
        }
        stopped_ = true;
    }

    cv_.notify_all();

    for (cxx14::size_t i = 0; i < workers_.size(); ++i) {
        if (workers_[i].joinable()) {
            workers_[i].join();
        }
    }

    cxx14::lock_guard<cxx14::mutex> lock(mutex_);
    for (cxx14::size_t i = 0; i < queues_.size(); ++i) {
        queues_[i].clear();
    }
}

void thread_pool::worker_loop()
{
    for (;;) {
        queued_task item;

        {
            cxx14::unique_lock<cxx14::mutex> lock(mutex_);
            while (!stopped_ && all_empty_locked()) {
                cv_.wait(lock);
            }

            if (stopped_) {
                return;
            }

            const cxx14::size_t index = select_index_locked();
            if (index >= queues_.size()) {
                continue;
            }

            item = cxx14::move(queues_[index].front());
            queues_[index].pop_front();
        }

        try {
            item.task();
        } catch (...) {
            detail::report_exception(cxx14::current_exception());
        }
    }
}

bool thread_pool::all_empty_locked() const
{
    for (cxx14::size_t i = 0; i < queues_.size(); ++i) {
        if (!queues_[i].empty()) {
            return false;
        }
    }
    return true;
}

cxx14::size_t thread_pool::index_of(priority::value p)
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

cxx14::size_t thread_pool::select_index_locked()
{
    if (all_empty_locked()) {
        return queues_.size();
    }

    if (policy_ == priority_policy::strict) {
        for (cxx14::size_t i = 0; i < queues_.size(); ++i) {
            if (!queues_[i].empty()) {
                return i;
            }
        }
        return queues_.size();
    }

    if (policy_ == priority_policy::weighted) {
        static const cxx14::size_t pattern[13] = {
            0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2
        };

        for (cxx14::size_t i = 0; i < 13; ++i) {
            const cxx14::size_t index = pattern[weighted_cursor_ % 13];
            ++weighted_cursor_;
            if (!queues_[index].empty()) {
                return index;
            }
        }

        return queues_.size();
    }

    /* Aging only reorders normal/low.  High must never be overtaken by an
       aged lower-priority task; otherwise the default aging policy can
       starve high indefinitely. */
    if (!queues_[0].empty()) {
        return 0;
    }

    const cxx14::chrono::steady_clock::time_point now =
        cxx14::chrono::steady_clock::now();
    cxx14::size_t candidate = queues_.size();
    cxx14::chrono::steady_clock::time_point oldest;

    for (cxx14::size_t i = 1; i <= 2; ++i) {
        if (queues_[i].empty()) {
            continue;
        }
        const cxx14::chrono::milliseconds age =
            cxx14::chrono::duration_cast<cxx14::chrono::milliseconds>(
                now - queues_[i].front().enqueued_at);
        if (age >= aging_threshold_ &&
            (candidate == queues_.size() ||
             queues_[i].front().enqueued_at < oldest)) {
            candidate = i;
            oldest = queues_[i].front().enqueued_at;
        }
    }

    if (candidate != queues_.size()) {
        return candidate;
    }

    for (cxx14::size_t i = 0; i < queues_.size(); ++i) {
        if (!queues_[i].empty()) {
            return i;
        }
    }
    return queues_.size();
}

} // namespace detail
} // namespace vth
