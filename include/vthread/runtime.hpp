#ifndef VTHREAD_INCLUDE_VTHREAD_RUNTIME_HPP
#define VTHREAD_INCLUDE_VTHREAD_RUNTIME_HPP

/**
 * \file runtime.hpp
 * \brief 全局运行时配置。
 */

#include <chrono>
#include <cstddef>
#include <exception>
#include <functional>

#include "vthread/priority.hpp"

namespace vth {

/**
 * \brief 进程级运行时选项。
 *
 * 这些选项由 init() 读取；如果未调用 init()，运行时会使用下面的默认值
 * 懒启动。
 */
struct runtime_options {
    /** 线程池 worker 数量；0 表示由平台决定。 */
    unsigned worker_count = 0;

    /** 线程池级调度策略。 */
    priority_policy policy = priority_policy::aging;

    /** aging 策略下普通/低优先级任务的提升阈值。 */
    std::chrono::milliseconds aging_threshold{100};

    /**
     * \brief 内部错误、timer 错误和 detached 错误的处理函数。
     *
     * 用户任务异常存放在对应的 future 中，不会进入此处理器。为空时
     * 使用 std::terminate。
     */
    std::function<void(std::exception_ptr)> on_error;
};

/**
 * \brief 在首次使用前初始化全局运行时。
 *
 * \param opts 运行时选项。
 * \throws std::logic_error 运行时已经初始化或已经启动。
 * \note 本函数与库的首次使用不是线程安全的；应在创建 vthread 或 timer
 * 之前于启动阶段调用。
 */
void init(const runtime_options& opts);

/**
 * \brief 停止 timer 服务和线程池，并拒绝新任务。
 *
 * 已开始的任务允许完成；等待中的生产者会被唤醒并收到拒绝；调用后运行时
 * 进入终止状态。
 *
 * \warning 不要在池 worker、timer 回调或被 shutdown 等待的任务中调用，
 * 否则可能死锁。
 */
void shutdown();

} // 命名空间 vth

#endif
