#ifndef VTHREAD_INCLUDE_VTHREAD_TIMER_HPP
#define VTHREAD_INCLUDE_VTHREAD_TIMER_HPP

/**
 * \file timer.hpp
 * \brief 周期、异步和一次性定时器。
 */

#include <chrono>
#include <memory>
#include <type_traits>
#include <utility>

#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"
#include "vthread/vthread.hpp"

namespace vth {

/**
 * \brief 由隐藏 timer 服务驱动的定时器基类。
 *
 * 定时器拥有一个可调用对象。所有调度状态都被隐藏，用户代码始终通过隐藏
 * 线程池派发，绝不在 timer 服务线程上执行。
 *
 * \note timer 操作是线程安全的；对象本身不能与成员函数调用并发析构。
 */
class timer {
public:
    /** \brief 支持的间隔类型。 */
    using duration = std::chrono::milliseconds;

    /**
     * \brief 停止定时器并等待正在执行的回调。
     */
    virtual ~timer();

    timer(const timer&) = delete;
    timer& operator=(const timer&) = delete;

    /**
     * \brief 修改间隔。
     *
     * 如果定时器处于激活状态，则用新间隔重新启动。
     *
     * \param d 新的正间隔。
     * \throws std::invalid_argument d 不是正数。
     */
    void set_interval(duration d);

    /** \brief 返回配置的间隔。 */
    duration interval() const;

    /**
     * \brief 修改后续 timer tick 使用的优先级。
     *
     * 已经派发的回调保持派发时的优先级。
     */
    void set_priority(priority p) noexcept;

    /** \brief 返回定时器优先级。 */
    priority get_priority() const noexcept;

    /**
     * \brief 使用配置的间隔启动或重启定时器。
     *
     * 已激活时重置相位；shutdown 之后调用不产生效果。
     */
    void start();

    /**
     * \brief 设置间隔并启动或重启定时器。
     *
     * \param d 新的正间隔。
     * \throws std::invalid_argument d 不是正数。
     */
    void start(duration d);

    /** \brief 停用定时器，不等待正在执行的回调。 */
    void stop();

    /** \brief 定时器已武装且运行时仍存活时返回 true。 */
    bool is_active() const;

    /** \brief 返回距离下一次 tick 的近似时间；无剩余时间时返回 0。 */
    duration remaining() const;

protected:
    /**
     * \brief 构造定时器。
     *
     * \param d 初始间隔，必须为正数。
     * \param p 初始优先级。
     * \throws std::invalid_argument d 不是正数。
     */
    timer(duration d, priority p);

    /**
     * \brief 安装 tick 回调使用的可调用对象。
     *
     * \param callback 共享的可调用对象包装。
     */
    void set_callback(std::shared_ptr<detail::task> callback);

    std::shared_ptr<detail::timer_state> state_; /**< 共享定时器状态。 */

private:
    void schedule_state();
};

/**
 * \brief 串行 timer 策略：上一次回调未完成时跳过当前 tick。
 *
 * 这是 loop_timer 使用的策略基类，不直接实例化。
 */
class sync_timer : public timer {
public:
    /**
     * \brief 构造串行定时器。
     *
     * \param d 初始间隔。
     * \param p 初始优先级。
     */
    explicit sync_timer(duration d, priority p = priority::normal);
    ~sync_timer() override;

protected:
    std::shared_ptr<sync_vthread> worker_; /**< 串行派发上下文。 */

private:
    static void dispatch(std::shared_ptr<sync_vthread> worker,
                         std::shared_ptr<detail::timer_state> state,
                         std::uint64_t generation);
};

/**
 * \brief 允许回调重叠的 timer 策略。
 *
 * 这是 loop_timer 使用的策略基类，不直接实例化。
 */
class async_timer : public timer {
public:
    /**
     * \brief 构造异步定时器。
     *
     * \param d 初始间隔。
     * \param p 初始优先级。
     */
    explicit async_timer(duration d, priority p = priority::normal);
    ~async_timer() override;
};

/**
 * \brief 一次性 timer 策略。
 *
 * 每次 start() 武装一次 tick；如果上一次回调仍在执行，则跳过该 tick。
 */
class once_timer : public sync_timer {
public:
    /**
     * \brief 构造一次性定时器。
     *
     * \param d 初始间隔。
     * \param p 初始优先级。
     */
    explicit once_timer(duration d, priority p = priority::normal);
    ~once_timer() override;
};

/**
 * \brief 将一个可调用对象绑定到策略上的具体定时器。
 *
 * \tparam Policy sync_timer、async_timer 或 once_timer。
 */
template <class Policy>
class loop_timer : public Policy {
public:
    /**
     * \brief 绑定可调用对象并构造定时器。
     *
     * \tparam F 可调用对象类型，允许 move-only。
     * \param d 初始间隔。
     * \param f 每个 tick 调用的可调用对象。
     */
    template <class F>
    loop_timer(std::chrono::milliseconds d, F&& f)
        : Policy(d)
    {
        using fn_type = typename std::decay<F>::type;
        auto callback = std::make_shared<detail::task>(
            [fn = fn_type(std::forward<F>(f))]() mutable { fn(); });
        this->set_callback(std::move(callback));
    }
};

/** \brief 串行周期定时器。 */
using sync_loop_timer = loop_timer<sync_timer>;
/** \brief 允许回调重叠的周期定时器。 */
using async_loop_timer = loop_timer<async_timer>;
/** \brief 一次性定时器。 */
using once_loop_timer = loop_timer<once_timer>;

} // 命名空间 vth

#endif
