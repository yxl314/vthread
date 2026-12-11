#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_STATE_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_STATE_HPP

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/concurrency/condition_variable.hpp>
#include <cxx14/concurrency/mutex.hpp>
#include <cxx14/container/deque.hpp>

#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {
namespace detail {

struct vthread_state
{
    cxx14::mutex mutex;
    cxx14::condition_variable space_cv;
    cxx14::condition_variable idle_cv;
    cxx14::condition_variable run_cv;

    cxx14::deque<task> queue;
    bool draining;

    cxx14::size_t capacity;
    cxx14::size_t try_watermark;
    cxx14::size_t pending;
    cxx14::size_t running;

    bool closed;
    bool canceled;
    cxx14::atomic<int> prio;
    cxx14::atomic<bool> completed;

    vthread_state()
        : draining(false), capacity(1024), try_watermark(1024), pending(0),
          running(0), closed(false), canceled(false),
          prio(static_cast<int>(priority::normal)), completed(false)
    {
    }
};

} // namespace detail
} // namespace vth

#endif
