#include "vthread/vthread.hpp"

#include <algorithm>

namespace vth {

vthread::vthread(priority p, std::size_t capacity, std::size_t try_watermark)
    : s_(std::make_shared<detail::vthread_state>())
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
    s_->prio.store(p, std::memory_order_release);

    detail::ensure_started();
    detail::register_vthread(s_);
}

vthread::~vthread()
{
    close();
    cancel();

    std::unique_lock<std::mutex> lock(s_->mutex);
    s_->run_cv.wait(lock, [this] { return s_->running == 0; });
}

bool vthread::submit_task(detail::task t)
{
    try {
        if (!enqueue(std::move(t))) {
            on_enqueue_failed();
            release();
            return false;
        }
        on_enqueued();
        return true;
    } catch (...) {
        on_enqueue_failed();
        release();
        throw;
    }
}

post_status vthread::reserve(bool blocking)
{
    if (detail::shutting_down()) {
        return post_status::rejected_closed;
    }

    std::unique_lock<std::mutex> lock(s_->mutex);
    if (s_->closed || s_->canceled) {
        return post_status::rejected_closed;
    }

    if (blocking) {
        s_->space_cv.wait(lock, [this] {
            return s_->closed || s_->canceled ||
                   s_->pending < s_->capacity ||
                   detail::shutting_down();
        });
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
        std::lock_guard<std::mutex> lock(s_->mutex);
        // shutdown 可能把 queued 部分提前合并掉，这里保护并发失败路径。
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
    std::lock_guard<std::mutex> lock(s_->mutex);
    s_->closed = true;
    s_->space_cv.notify_all();
}

void vthread::cancel()
{
    std::lock_guard<std::mutex> lock(s_->mutex);
    s_->canceled = true;

    const std::size_t queued = s_->queue.size();
    s_->queue.clear();
    s_->pending -= queued;

    s_->space_cv.notify_all();
    s_->idle_cv.notify_all();
    s_->run_cv.notify_all();
}

void vthread::wait()
{
    std::unique_lock<std::mutex> lock(s_->mutex);
    s_->idle_cv.wait(lock, [this] {
        return s_->pending == 0 || detail::shutting_down();
    });
}

std::size_t vthread::capacity() const
{
    std::lock_guard<std::mutex> lock(s_->mutex);
    return s_->capacity;
}

std::size_t vthread::try_watermark() const
{
    std::lock_guard<std::mutex> lock(s_->mutex);
    return s_->try_watermark;
}

std::size_t vthread::pending() const
{
    std::lock_guard<std::mutex> lock(s_->mutex);
    return s_->pending;
}

sync_vthread::sync_vthread(priority p,
                           std::size_t capacity,
                           std::size_t try_watermark)
    : vthread(p, capacity, try_watermark)
{
}

bool sync_vthread::enqueue(detail::task t)
{
    std::lock_guard<std::mutex> lock(s_->mutex);
    if (s_->closed || s_->canceled) {
        return false;
    }

    s_->queue.push_back(std::move(t));

    if (!s_->draining) {
        s_->draining = true;
        try {
            const bool accepted = detail::pool().post(
                s_->prio.load(std::memory_order_acquire),
                detail::task([state = s_] { drain(state); }));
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

bool sync_vthread::try_post_if_idle(detail::task t)
{
    {
        std::lock_guard<std::mutex> lock(s_->mutex);
        if (s_->closed || s_->canceled || s_->pending != 0) {
            return false;
        }
        ++s_->pending;
    }

    bool accepted = false;
    try {
        accepted = enqueue(std::move(t));
    } catch (...) {
        release();
        throw;
    }

    if (!accepted) {
        release();
    }
    return accepted;
}

void sync_vthread::drain(const std::shared_ptr<detail::vthread_state>& state)
{
    for (int budget = 0; budget < 64; ++budget) {
        detail::task t;

        {
            std::lock_guard<std::mutex> lock(state->mutex);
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

            t = std::move(state->queue.front());
            state->queue.pop_front();
            ++state->running;
        }

        try {
            t();
        } catch (...) {
            detail::report_exception(std::current_exception());
        }

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            --state->running;
            --state->pending;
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
        accepted = detail::pool().post(
            state->prio.load(std::memory_order_acquire),
            detail::task([state] { drain(state); }));
    } catch (...) {
        accepted = false;
    }

    if (!accepted) {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->canceled = true;
        const std::size_t queued = state->queue.size();
        state->queue.clear();
        state->pending -= queued;
        state->draining = false;
        state->space_cv.notify_all();
        state->idle_cv.notify_all();
        state->run_cv.notify_all();
    }
}

async_vthread::async_vthread(priority p,
                             std::size_t capacity,
                             std::size_t try_watermark)
    : vthread(p, capacity, try_watermark)
{
}

bool async_vthread::enqueue(detail::task t)
{
    {
        std::lock_guard<std::mutex> lock(s_->mutex);
        if (s_->closed || s_->canceled) {
            return false;
        }
    }

    auto state = s_;
    detail::task wrapper(
        [state, task = std::move(t)]() mutable {
            bool run = false;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (!state->canceled) {
                    ++state->running;
                    run = true;
                } else {
                    // runtime shutdown 可能已经把 queued 计数合并到 running。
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

            try {
                task();
            } catch (...) {
                detail::report_exception(std::current_exception());
            }

            {
                std::lock_guard<std::mutex> lock(state->mutex);
                --state->running;
                // shutdown 期间 pending 可能已被收敛到 running。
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
        });

    return detail::pool().post(
        s_->prio.load(std::memory_order_acquire), std::move(wrapper));
}

once_vthread::once_vthread()
    : sync_vthread(priority::normal, 1, 1)
{
}

post_status once_vthread::reserve(bool blocking)
{
    (void)blocking;
    if (detail::shutting_down()) {
        return post_status::rejected_closed;
    }

    std::lock_guard<std::mutex> lock(s_->mutex);
    if (s_->closed || s_->canceled) {
        return post_status::rejected_closed;
    }
    if (state_ != once_state::unused) {
        return post_status::rejected_used;
    }

    state_ = once_state::reserved;
    ++s_->pending;
    return post_status::accepted;
}

void once_vthread::on_enqueued() noexcept
{
    std::lock_guard<std::mutex> lock(s_->mutex);
    state_ = once_state::submitted;
}

void once_vthread::on_enqueue_failed() noexcept
{
    std::lock_guard<std::mutex> lock(s_->mutex);
    if (state_ == once_state::reserved) {
        state_ = once_state::unused;
    }
}

bool once_vthread::enqueue(detail::task t)
{
    auto state = s_;
    detail::task wrapped(
        [state, task = std::move(t)]() mutable {
            try {
                task();
            } catch (...) {
                detail::report_exception(std::current_exception());
            }
            state->completed.store(true, std::memory_order_release);
        });

    return sync_vthread::enqueue(std::move(wrapped));
}

bool once_vthread::is_submitted() const
{
    std::lock_guard<std::mutex> lock(s_->mutex);
    return state_ == once_state::submitted;
}

bool once_vthread::is_completed() const noexcept
{
    return s_->completed.load(std::memory_order_acquire);
}

} // 命名空间 vth
