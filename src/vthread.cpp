#include "vthread/vthread.hpp"

#include <cxx14/algorithm/algorithm.hpp>
#include <cxx14/container/vector.hpp>
#include <cxx14/concurrency/mutex.hpp>
#include <cxx14/concurrency/thread.hpp>
#include <cxx14/move/move.hpp>

#include <exception>
#include <stdexcept>
#include <utility>

namespace vth {
namespace {

struct canceled_pred
{
    const detail::vthread_state* state;
    bool operator()() const
    {
        return state->closed || state->canceled ||
               state->pending < state->capacity || detail::shutting_down();
    }
};

struct idle_pred
{
    const detail::vthread_state* state;
    bool operator()() const
    {
        return state->pending == 0 || detail::shutting_down();
    }
};

struct running_pred
{
    const detail::vthread_state* state;
    bool operator()() const { return state->running == 0; }
};

/* Tracks the vthread task currently running on each thread so a destructor
   invoked from inside its own task does not wait on itself. */
struct task_record
{
    cxx14::thread::id thread;
    const detail::vthread_state* state;
};

struct task_registry
{
    cxx14::mutex mutex;
    cxx14::vector<task_record> stack;
};

task_registry& running_tasks()
{
    static task_registry* instance = new task_registry();
    return *instance;
}

void enter_task(const detail::vthread_state* state)
{
    task_registry& reg = running_tasks();
    cxx14::lock_guard<cxx14::mutex> lock(reg.mutex);
    task_record record;
    record.thread = cxx14::this_thread::get_id();
    record.state = state;
    reg.stack.push_back(record);
}

void leave_task()
{
    task_registry& reg = running_tasks();
    cxx14::lock_guard<cxx14::mutex> lock(reg.mutex);
    if (!reg.stack.empty()) {
        reg.stack.pop_back();
    }
}

bool in_task(const detail::vthread_state* state)
{
    task_registry& reg = running_tasks();
    cxx14::lock_guard<cxx14::mutex> lock(reg.mutex);
    const cxx14::thread::id self = cxx14::this_thread::get_id();
    for (cxx14::size_t i = reg.stack.size(); i > 0; --i) {
        const task_record& record = reg.stack[i - 1];
        if (record.thread == self && record.state == state) {
            return true;
        }
    }
    return false;
}

} // namespace

vthread::vthread(priority::value p, cxx14::size_t capacity,
                 cxx14::size_t try_watermark)
    : s_(cxx14::make_shared<detail::vthread_state>())
{
    if (capacity < 1) {
        throw std::invalid_argument("vthread capacity must be >= 1");
    }
    if (try_watermark == 0) {
        try_watermark = capacity;
    }
    if (try_watermark > capacity) {
        throw std::invalid_argument("invalid vthread try_watermark");
    }

    s_->capacity = capacity;
    s_->try_watermark = try_watermark;
    s_->prio.store(detail::priority_to_int(p));

    /* Runtime starts lazily on first use, not at object construction.
       This permits constructing vthread/timer objects before init(). */
    detail::register_vthread(s_);
}

vthread::~vthread()
{
    close();
    cancel();

    if (in_task(s_.get())) {
        /* Destroying a vthread from its own task cannot wait on itself. */
        return;
    }

    cxx14::unique_lock<cxx14::mutex> lock(s_->mutex);
    running_pred pred;
    pred.state = s_.get();
    s_->run_cv.wait(lock, pred);
}

bool vthread::submit_task(detail::task& t)
{
    bool enqueued = false;
    try {
        enqueued = enqueue(t);
    } catch (...) {
        on_enqueue_failed();
        release();
        throw;
    }

    if (!enqueued) {
        on_enqueue_failed();
        release();
        return false;
    }

    /* Ownership has transferred at this point.  A hook exception must not
       release the reservation or roll back once_vthread state. */
    on_enqueued();
    return true;
}

post_status::value vthread::reserve(bool blocking)
{
    if (detail::shutting_down()) {
        return post_status::rejected_closed;
    }

    cxx14::unique_lock<cxx14::mutex> lock(s_->mutex);
    if (s_->closed || s_->canceled) {
        return post_status::rejected_closed;
    }

    if (blocking) {
        canceled_pred pred;
        pred.state = s_.get();
        s_->space_cv.wait(lock, pred);
        if (s_->closed || s_->canceled || detail::shutting_down()) {
            return post_status::rejected_closed;
        }
    } else if (s_->pending >= s_->try_watermark) {
        return post_status::rejected_full;
    }

    ++s_->pending;
    return post_status::accepted;
}

void vthread::release()
{
    {
        cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
        if (s_->pending > 0) {
            --s_->pending;
        }
        s_->space_cv.notify_one();
        if (s_->pending == 0) {
            s_->idle_cv.notify_all();
        }
    }
}

void vthread::close()
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    s_->closed = true;
    s_->space_cv.notify_all();
}

void vthread::cancel()
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    s_->canceled = true;

    const cxx14::size_t queued = s_->queue.size();
    s_->queue.clear();
    if (s_->pending >= queued) {
        s_->pending -= queued;
    } else {
        s_->pending = 0;
    }

    s_->space_cv.notify_all();
    s_->idle_cv.notify_all();
    s_->run_cv.notify_all();
}

void vthread::wait()
{
    cxx14::unique_lock<cxx14::mutex> lock(s_->mutex);
    idle_pred pred;
    pred.state = s_.get();
    s_->idle_cv.wait(lock, pred);
}

bool vthread::wait_for(cxx14::chrono::milliseconds timeout)
{
    cxx14::unique_lock<cxx14::mutex> lock(s_->mutex);
    idle_pred pred;
    pred.state = s_.get();
    return s_->idle_cv.wait_for(lock, timeout, pred);
}

cxx14::size_t vthread::capacity() const
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    return s_->capacity;
}

cxx14::size_t vthread::try_watermark() const
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    return s_->try_watermark;
}

cxx14::size_t vthread::pending() const
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    return s_->pending;
}

sync_vthread::sync_vthread(priority::value p, cxx14::size_t capacity,
                           cxx14::size_t try_watermark)
    : vthread(p, capacity, try_watermark)
{
}

struct sync_vthread::drain_body
{
    cxx14::shared_ptr<detail::vthread_state> state;
    void operator()() const { sync_vthread::drain(state); }
};

bool sync_vthread::enqueue(detail::task& t)
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    if (s_->closed || s_->canceled) {
        return false;
    }

    s_->queue.push_back(cxx14::move(t));

    if (!s_->draining) {
        s_->draining = true;
        try {
            drain_body body;
            body.state = s_;
            detail::task next(body);
            const bool accepted = detail::pool().post(
                detail::int_to_priority(s_->prio.load()), next);
            if (!accepted) {
                s_->queue.pop_back();
                s_->draining = false;
                return false;
            }
        } catch (...) {
            s_->queue.pop_back();
            s_->draining = false;
            throw;
        }
    }

    return true;
}

bool sync_vthread::try_post_if_idle(detail::task& t)
{
    {
        cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
        if (s_->closed || s_->canceled || s_->pending != 0) {
            return false;
        }
        ++s_->pending;
    }

    bool accepted = false;
    try {
        accepted = enqueue(t);
    } catch (...) {
        release();
        throw;
    }

    if (!accepted) {
        release();
    }
    return accepted;
}

void sync_vthread::drain(
    const cxx14::shared_ptr<detail::vthread_state>& state)
{
    for (int budget = 0; budget < 64; ++budget) {
        detail::task t;

        {
            cxx14::lock_guard<cxx14::mutex> lock(state->mutex);
            if (state->canceled || state->queue.empty()) {
                state->draining = false;
                if (state->pending == 0) {
                    state->idle_cv.notify_all();
                }
                if (state->running == 0) {
                    state->run_cv.notify_all();
                }
                return;
            }

            t = cxx14::move(state->queue.front());
            state->queue.pop_front();
            ++state->running;
        }

        enter_task(state.get());
        try {
            t();
        } catch (...) {
            detail::report_exception(cxx14::current_exception());
        }
        leave_task();

        {
            cxx14::lock_guard<cxx14::mutex> lock(state->mutex);
            --state->running;
            /* shutdown may have already folded the queued tasks into
               `running`; never let the completion path underflow. */
            if (state->pending > 0) {
                --state->pending;
            }
            state->space_cv.notify_one();
            if (state->pending == 0) {
                state->idle_cv.notify_all();
            }
            if (state->running == 0) {
                state->run_cv.notify_all();
            }
        }
    }

    bool accepted = false;
    try {
        drain_body body;
        body.state = state;
        detail::task next(body);
        accepted = detail::pool().post(
            detail::int_to_priority(state->prio.load()), next);
    } catch (...) {
        accepted = false;
    }

    if (!accepted) {
        cxx14::lock_guard<cxx14::mutex> lock(state->mutex);
        state->canceled = true;
        const cxx14::size_t queued = state->queue.size();
        state->queue.clear();
        if (state->pending >= queued) {
            state->pending -= queued;
        } else {
            state->pending = 0;
        }
        state->draining = false;
        state->space_cv.notify_all();
        state->idle_cv.notify_all();
        state->run_cv.notify_all();
    }
}

namespace {

struct async_body
{
    cxx14::shared_ptr<detail::vthread_state> state;
    detail::task task;

    async_body(const cxx14::shared_ptr<detail::vthread_state>& s,
               const cxx14::tag<detail::task>& t)
        : state(s), task(t)
    {
    }

    async_body(const cxx14::tag<async_body>& other)
        : state(other.get().state),
          task(cxx14::move(other.get().task))
    {
    }

    void operator()()
    {
        bool run = false;
        {
            cxx14::lock_guard<cxx14::mutex> lock(state->mutex);
            if (!state->canceled) {
                ++state->running;
                run = true;
            } else {
                if (state->pending > 0) {
                    --state->pending;
                }
                state->space_cv.notify_one();
                if (state->pending == 0) {
                    state->idle_cv.notify_all();
                }
                if (state->running == 0) {
                    state->run_cv.notify_all();
                }
            }
        }

        if (!run) {
            return;
        }

        enter_task(state.get());
        try {
            task();
        } catch (...) {
            detail::report_exception(cxx14::current_exception());
        }
        leave_task();

        {
            cxx14::lock_guard<cxx14::mutex> lock(state->mutex);
            --state->running;
            if (state->pending > 0) {
                --state->pending;
            }
            state->space_cv.notify_one();
            if (state->pending == 0) {
                state->idle_cv.notify_all();
            }
            if (state->running == 0) {
                state->run_cv.notify_all();
            }
        }
    }
};

} // namespace

async_vthread::async_vthread(priority::value p, cxx14::size_t capacity,
                             cxx14::size_t try_watermark)
    : vthread(p, capacity, try_watermark)
{
}

bool async_vthread::enqueue(detail::task& t)
{
    {
        cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
        if (s_->closed || s_->canceled) {
            return false;
        }
    }

    async_body body(s_, cxx14::move(t));
    detail::task wrapped(cxx14::move(body));
    return detail::pool().post(
        detail::int_to_priority(s_->prio.load()), wrapped);
}

once_vthread::once_vthread()
    : sync_vthread(priority::normal, 1, 1), state_(once_unused)
{
}

post_status::value once_vthread::reserve(bool blocking)
{
    (void)blocking;
    if (detail::shutting_down()) {
        return post_status::rejected_closed;
    }

    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    if (s_->closed || s_->canceled) {
        return post_status::rejected_closed;
    }
    if (state_ != once_unused) {
        return post_status::rejected_used;
    }

    state_ = once_reserved;
    ++s_->pending;
    return post_status::accepted;
}

void once_vthread::on_enqueued()
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    state_ = once_submitted;
}

void once_vthread::on_enqueue_failed()
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    if (state_ == once_reserved) {
        state_ = once_unused;
    }
}

namespace {

struct once_body
{
    cxx14::shared_ptr<detail::vthread_state> state;
    detail::task task;

    once_body(const cxx14::shared_ptr<detail::vthread_state>& s,
              const cxx14::tag<detail::task>& t)
        : state(s), task(t)
    {
    }

    once_body(const cxx14::tag<once_body>& other)
        : state(other.get().state),
          task(cxx14::move(other.get().task))
    {
    }

    void operator()()
    {
        try {
            task();
        } catch (...) {
            detail::report_exception(cxx14::current_exception());
        }
        state->completed.store(true);
    }
};

} // namespace

bool once_vthread::enqueue(detail::task& t)
{
    once_body body(s_, cxx14::move(t));
    detail::task wrapped(cxx14::move(body));
    return sync_vthread::enqueue(wrapped);
}

bool once_vthread::is_submitted() const
{
    cxx14::lock_guard<cxx14::mutex> lock(s_->mutex);
    /* The task may complete before on_enqueued() is called on a fast path. */
    return state_ == once_submitted || s_->completed.load();
}

bool once_vthread::is_completed() const
{
    return s_->completed.load();
}

} // namespace vth
