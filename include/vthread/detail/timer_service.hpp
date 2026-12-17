#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_TIMER_SERVICE_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_TIMER_SERVICE_HPP

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/condition_variable.hpp>
#include <cxx14/concurrency/mutex.hpp>
#include <cxx14/concurrency/thread.hpp>
#include <cxx14/container/priority_queue.hpp>
#include <cxx14/container/vector.hpp>
#include <cxx14/functional/function.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>

#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {
namespace detail {

struct timer_state
{
    cxx14::mutex mutex;
    cxx14::condition_variable cv;

    cxx14::chrono::steady_clock::time_point deadline;
    cxx14::chrono::milliseconds interval;
    cxx14::uint64_t generation;

    bool active;
    bool repeating;
    cxx14::atomic<int> prio;
    cxx14::size_t running;

    cxx14::shared_ptr<detail::task> callback;
    cxx14::function<void(cxx14::shared_ptr<timer_state>, cxx14::uint64_t)> fire;

    timer_state()
        : deadline(), interval(0), generation(0), active(false),
          repeating(true), prio(static_cast<int>(priority::normal)), running(0)
    {
    }
};

class timer_service
{
public:
    timer_service();
    ~timer_service();

    void schedule(cxx14::shared_ptr<timer_state> state,
                  cxx14::uint64_t generation,
                  const cxx14::chrono::steady_clock::time_point& when);
    void shutdown();

private:
    timer_service(const timer_service&);
    timer_service& operator=(const timer_service&);

    struct entry
    {
        cxx14::chrono::steady_clock::time_point when;
        cxx14::weak_ptr<timer_state> state;
        cxx14::uint64_t generation;
    };

    struct entry_cmp
    {
        bool operator()(const entry& a, const entry& b) const
        {
            return a.when > b.when;
        }
    };

    struct runner
    {
        timer_service* service;
        explicit runner(timer_service* s) : service(s) {}
        void operator()() const { service->run(); }
    };

    void run();
    void schedule_locked(const cxx14::shared_ptr<timer_state>& state);

    cxx14::mutex mutex_;
    cxx14::condition_variable cv_;
    cxx14::priority_queue<entry, cxx14::vector<entry>, entry_cmp> heap_;
    bool stopped_;
    cxx14::thread thread_;
};

} // namespace detail
} // namespace vth

#endif
