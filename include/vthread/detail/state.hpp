#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_STATE_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_STATE_HPP

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>

#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {
namespace detail {

struct vthread_state {
    std::mutex mutex;
    std::condition_variable space_cv;
    std::condition_variable idle_cv;
    std::condition_variable run_cv;

    std::deque<task> queue;
    bool draining = false;

    std::size_t capacity = 1024;
    std::size_t try_watermark = 1024;
    std::size_t pending = 0;
    std::size_t running = 0;

    bool closed = false;
    bool canceled = false;
    std::atomic<priority> prio{priority::normal};
    std::atomic<bool> completed{false};
};

} // namespace detail
} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_DETAIL_STATE_HPP
