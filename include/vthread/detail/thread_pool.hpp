#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_THREAD_POOL_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_THREAD_POOL_HPP

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {
namespace detail {

struct queued_task {
    detail::task task;
    std::chrono::steady_clock::time_point enqueued_at;
};

class thread_pool {
public:
    thread_pool(unsigned worker_count,
                priority_policy policy,
                std::chrono::milliseconds aging_threshold);
    ~thread_pool();

    thread_pool(const thread_pool&) = delete;
    thread_pool& operator=(const thread_pool&) = delete;

    bool post(priority prio, detail::task t);
    void shutdown();

private:
    void worker_loop();
    std::size_t select_index_locked();
    bool all_empty_locked() const;
    static std::size_t index_of(priority p) noexcept;

    std::array<std::deque<queued_task>, 3> queues_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<std::thread> workers_;
    priority_policy policy_;
    std::chrono::milliseconds aging_threshold_;
    std::size_t weighted_cursor_ = 0;
    bool stopped_ = false;
};

} // namespace detail
} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_DETAIL_THREAD_POOL_HPP
