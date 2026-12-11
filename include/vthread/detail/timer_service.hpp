#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_TIMER_SERVICE_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_TIMER_SERVICE_HPP

#include <chrono>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {
namespace detail {

struct timer_state {
    std::mutex mutex;
    std::condition_variable cv;

    std::chrono::steady_clock::time_point deadline;
    std::chrono::milliseconds interval{0};
    std::uint64_t generation = 0;

    bool active = false;
    bool repeating = true;
    std::atomic<priority> prio{priority::normal};
    std::size_t running = 0;

    std::shared_ptr<detail::task> callback;
    std::function<void(std::shared_ptr<timer_state>, std::uint64_t)> fire;
};

class timer_service {
public:
    timer_service();
    ~timer_service();

    timer_service(const timer_service&) = delete;
    timer_service& operator=(const timer_service&) = delete;

    void schedule(std::shared_ptr<timer_state> state);
    void shutdown();

private:
    struct entry {
        std::chrono::steady_clock::time_point when;
        std::weak_ptr<timer_state> state;
        std::uint64_t generation;
    };

    struct entry_cmp {
        bool operator()(const entry& a, const entry& b) const
        {
            return a.when > b.when;
        }
    };

    void run();
    void schedule_locked(const std::shared_ptr<timer_state>& state);

    std::mutex mutex_;
    std::condition_variable cv_;
    std::priority_queue<entry, std::vector<entry>, entry_cmp> heap_;
    bool stopped_ = false;
    std::thread thread_;
};

} // namespace detail
} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_DETAIL_TIMER_SERVICE_HPP
