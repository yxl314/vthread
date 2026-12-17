#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_THREAD_POOL_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_THREAD_POOL_HPP

#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/condition_variable.hpp>
#include <cxx14/concurrency/mutex.hpp>
#include <cxx14/concurrency/thread.hpp>
#include <cxx14/container/array.hpp>
#include <cxx14/container/deque.hpp>
#include <cxx14/container/vector.hpp>
#include <cxx14/move/move.hpp>

#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {
namespace detail {

struct queued_task
{
    detail::task task;
    cxx14::chrono::steady_clock::time_point enqueued_at;

    queued_task() {}

    queued_task(const cxx14::tag<detail::task>& t,
                const cxx14::chrono::steady_clock::time_point& at)
        : task(t), enqueued_at(at)
    {
    }

    queued_task(const cxx14::tag<queued_task>& other)
        : task(cxx14::move(other.get().task)),
          enqueued_at(other.get().enqueued_at)
    {
    }

    queued_task& operator=(const cxx14::tag<queued_task>& other)
    {
        task = cxx14::move(other.get().task);
        enqueued_at = other.get().enqueued_at;
        return *this;
    }

private:
    queued_task(const queued_task&);
    queued_task& operator=(const queued_task&);
};

class thread_pool
{
public:
    thread_pool(unsigned worker_count,
                priority_policy::value policy,
                cxx14::chrono::milliseconds aging_threshold);
    ~thread_pool();

    bool post(priority::value prio, detail::task& t);
    void shutdown();
    bool is_worker_thread() const;

private:
    thread_pool(const thread_pool&);
    thread_pool& operator=(const thread_pool&);

    struct worker_body;
    void worker_loop();
    cxx14::size_t select_index_locked();
    bool all_empty_locked() const;
    static cxx14::size_t index_of(priority::value p);

    cxx14::array<cxx14::deque<queued_task>, 3> queues_;
    cxx14::mutex mutex_;
    cxx14::condition_variable cv_;
    cxx14::vector<cxx14::thread> workers_;
    mutable cxx14::mutex ids_mutex_;
    cxx14::vector<cxx14::thread::id> worker_ids_;
    priority_policy::value policy_;
    cxx14::chrono::milliseconds aging_threshold_;
    cxx14::size_t weighted_cursor_;
    bool stopped_;
};

} // namespace detail
} // namespace vth

#endif
