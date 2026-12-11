#ifndef VTHREAD_INCLUDE_VTHREAD_VTHREAD_HPP
#define VTHREAD_INCLUDE_VTHREAD_VTHREAD_HPP

/**
 * \file vthread.hpp
 * \brief 基于隐藏线程池的逻辑执行上下文。
 */

#include <atomic>
#include <cstddef>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

#include "vthread/detail/invoke.hpp"
#include "vthread/detail/runtime.hpp"
#include "vthread/detail/state.hpp"
#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {

/**
 * \brief vthread::try_post() 的返回结果。
 *
 * \tparam R 引用归一化之后的任务结果类型。
 */
template <class R>
struct try_post_result {
    post_status status;    /**< 提交结果。 */
    std::future<R> future; /**< 仅在 status 为 accepted 时有效。 */

    /**
     * \brief 任务被接受时返回 true。
     */
    explicit operator bool() const noexcept
    {
        return status == post_status::accepted;
    }
};

/**
 * \brief vthread::post() 产生的 future 类型。
 *
 * \tparam F 可调用对象类型。
 * \tparam Args 参数类型。
 */
template <class F, class... Args>
using future_t = std::future<
    detail::future_result_t<detail::invoke_result_t<F, Args...>>>;

/**
 * \brief vthread::try_post() 产生的返回类型。
 *
 * \tparam F 可调用对象类型。
 * \tparam Args 参数类型。
 */
template <class F, class... Args>
using try_future_t = try_post_result<
    detail::future_result_t<detail::invoke_result_t<F, Args...>>>;

/**
 * \brief 逻辑执行上下文基类。
 *
 * vthread 不是线程，而是向隐藏线程池提交工作的调度上下文。任务可以返回
 * 值或抛出异常，二者都通过返回的 std::future 传递。
 *
 * \note 所有公开成员函数都是线程安全的；对象本身不能与成员函数调用并发
 * 析构。
 */
class vthread {
public:
    /**
     * \brief 销毁上下文。
     *
     * 依次调用 close()、cancel()，然后等待正在执行的任务结束。
     */
    virtual ~vthread();

    vthread(const vthread&) = delete;
    vthread& operator=(const vthread&) = delete;

    /**
     * \brief 返回当前逻辑优先级。
     */
    priority get_priority() const noexcept
    {
        return s_->prio.load(std::memory_order_acquire);
    }

    /**
     * \brief 修改后续提交使用的优先级。
     *
     * 已经进入线程池的任务保持原来的队列位置。
     */
    void set_priority(priority p) noexcept
    {
        s_->prio.store(p, std::memory_order_release);
    }

    /**
     * \brief 安全提交任务。
     *
     * 上下文达到 capacity 时阻塞。返回的 future 持有任务结果及可调用对象
     * 抛出的异常。
     *
     * \tparam F 可调用对象类型。
     * \tparam Args 参数类型。
     * \param f 可调用对象。
     * \param args 复制或移动到任务中的参数。
     * \return 任务结果的 future。
     * \throws std::logic_error 上下文已关闭，或 once_vthread 已经使用。
     * \throws 分配或入队过程中抛出的异常。
     * \note 参数按 decay-copy 保存；引用使用 std::ref()，move-only 参数
     * 使用 std::move()。
     */
    template <class F, class... Args>
    auto post(F&& f, Args&&... args) -> future_t<F, Args...>
    {
        using result_type =
            detail::future_result_t<detail::invoke_result_t<F, Args...>>;

        const post_status status = reserve(true);
        if (status != post_status::accepted) {
            throw std::logic_error(
                status == post_status::rejected_used
                    ? "once_vthread 已经提交过"
                    : "vthread 已关闭");
        }

        pending_guard guard(*this);

        auto bound = detail::bind_callable(
            std::forward<F>(f), std::forward<Args>(args)...);
        std::packaged_task<result_type()> packaged(std::move(bound));
        auto future = packaged.get_future();

        detail::task t([packaged = std::move(packaged)]() mutable {
            packaged();
        });

        guard.dismiss();
        if (!submit_task(std::move(t))) {
            throw std::logic_error("vthread 已关闭");
        }
        return future;
    }

    /**
     * \brief 尝试提交任务，不等待容量。
     *
     * 拒绝发生在移动可调用对象和参数之前，因此被拒绝的调用不会改变它们。
     *
     * \tparam F 可调用对象类型。
     * \tparam Args 参数类型。
     * \param f 可调用对象。
     * \param args 复制或移动到任务中的参数。
     * \return 提交状态；成功时包含 future。
     * \throws 分配或入队过程中抛出的异常。
     */
    template <class F, class... Args>
    auto try_post(F&& f, Args&&... args) -> try_future_t<F, Args...>
    {
        using result_type =
            detail::future_result_t<detail::invoke_result_t<F, Args...>>;

        const post_status status = reserve(false);
        if (status != post_status::accepted) {
            return try_post_result<result_type>{status, {}};
        }

        pending_guard guard(*this);

        auto bound = detail::bind_callable(
            std::forward<F>(f), std::forward<Args>(args)...);
        std::packaged_task<result_type()> packaged(std::move(bound));
        auto future = packaged.get_future();

        detail::task t([packaged = std::move(packaged)]() mutable {
            packaged();
        });

        guard.dismiss();
        if (!submit_task(std::move(t))) {
            return try_post_result<result_type>{
                post_status::rejected_closed, {}};
        }
        return try_post_result<result_type>{
            post_status::accepted, std::move(future)};
    }

    /**
     * \brief 停止接收新任务。
     *
     * 已经排队的任务继续执行。
     */
    virtual void close();

    /**
     * \brief 停止接收任务，并丢弃尚未开始的任务。
     *
     * 正在执行的任务继续；被丢弃任务的 future 收到
     * std::future_errc::broken_promise。
     */
    virtual void cancel();

    /**
     * \brief 等待 pending() 变为 0。
     *
     * 这不是并发提交的屏障：wait() 返回后可以立即接受新任务。
     */
    virtual void wait();

    /** \brief 返回配置的容量。 */
    std::size_t capacity() const;

    /** \brief 返回 try_post() 实际使用的水位线。 */
    std::size_t try_watermark() const;

    /** \brief 返回已接受但未完成任务的快照。 */
    std::size_t pending() const;

protected:
    /**
     * \brief 构造上下文。
     *
     * \param p 初始优先级。
     * \param capacity 最大 pending 任务数，必须至少为 1。
     * \param try_watermark try_post() 的水位线；0 表示 capacity。
     * \throws std::invalid_argument capacity 或水位线非法。
     */
    vthread(priority p, std::size_t capacity, std::size_t try_watermark);

    /**
     * \brief 将已预留的任务交给具体入队路径。
     *
     * 失败时调用 on_enqueue_failed() 并 release()。
     *
     * \param t 待入队任务。
     * \return 成功时返回 true。
     */
    bool submit_task(detail::task t);

    /**
     * \brief 构造失败时自动释放预留槽位的 RAII 守卫。
     */
    class pending_guard {
    public:
        explicit pending_guard(vthread& owner) noexcept : owner_(&owner) {}

        ~pending_guard()
        {
            if (owner_) {
                owner_->on_enqueue_failed();
                owner_->release();
            }
        }

        pending_guard(const pending_guard&) = delete;
        pending_guard& operator=(const pending_guard&) = delete;

        void dismiss() noexcept { owner_ = nullptr; }

    private:
        vthread* owner_;
    };

    /**
     * \brief 预留一个 pending 槽位。
     *
     * \param blocking 是否等待容量。
     * \return 预留结果。
     */
    virtual post_status reserve(bool blocking);

    /**
     * \brief 将已预留任务入队。
     *
     * \param t 待入队任务。
     * \return 上下文已关闭时返回 false。
     */
    virtual bool enqueue(detail::task t) = 0;

    /**
     * \brief 释放一个 pending 槽位。
     */
    void release();

    /** \brief 入队成功后调用。 */
    virtual void on_enqueued() noexcept {}

    /** \brief 入队失败或任务构造失败后调用。 */
    virtual void on_enqueue_failed() noexcept {}

    std::shared_ptr<detail::vthread_state> s_; /**< 共享上下文状态。 */
};

/**
 * \brief 串行 FIFO 执行上下文。
 *
 * 任务由隐藏池 worker 逐个执行。任务内部可以继续向同一上下文提交任务，
 * 当前 drain 循环会继续处理。
 */
class sync_vthread : public vthread {
public:
    /**
     * \brief 构造串行上下文。
     *
     * \param p 初始优先级。
     * \param capacity 最大 pending 任务数。
     * \param try_watermark try_post() 的水位线；0 表示 capacity。
     */
    explicit sync_vthread(priority p = priority::normal,
                          std::size_t capacity = 1024,
                          std::size_t try_watermark = 0);
    ~sync_vthread() override = default;

protected:
    bool enqueue(detail::task t) override;

private:
    friend class sync_timer;

    bool try_post_if_idle(detail::task t);
    static void drain(const std::shared_ptr<detail::vthread_state>& state);
};

/**
 * \brief 并行执行上下文。
 *
 * 每个任务直接提交到隐藏线程池，没有上下文内部队列。capacity 仍然限制
 * 已接受但未完成的任务数。
 */
class async_vthread : public vthread {
public:
    /**
     * \brief 构造并行上下文。
     *
     * \param p 初始优先级。
     * \param capacity 最大 pending 任务数。
     * \param try_watermark try_post() 的水位线；0 表示 capacity。
     */
    explicit async_vthread(priority p = priority::normal,
                           std::size_t capacity = 1024,
                           std::size_t try_watermark = 0);
    ~async_vthread() override = default;

protected:
    bool enqueue(detail::task t) override;
};

/**
 * \brief 只允许成功提交一次的串行上下文。
 */
class once_vthread final : public sync_vthread {
public:
    /** \brief 构造容量为 1 的一次性上下文。 */
    once_vthread();
    ~once_vthread() override = default;

    /**
     * \brief 首次提交成功入队后返回 true。
     *
     * 任务之后被取消或已经完成，仍然返回 true。
     */
    bool is_submitted() const;

    /**
     * \brief 已提交任务执行完成后返回 true。
     *
     * 被取消或析构前尚未开始的任务保持未完成状态。
     */
    bool is_completed() const noexcept;

protected:
    post_status reserve(bool blocking) override;
    bool enqueue(detail::task t) override;
    void on_enqueued() noexcept override;
    void on_enqueue_failed() noexcept override;

private:
    enum class once_state {
        unused,
        reserved,
        submitted
    };

    once_state state_ = once_state::unused;
};

} // 命名空间 vth

#endif
