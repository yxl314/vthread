#ifndef VTHREAD_INCLUDE_VTHREAD_PRIORITY_HPP
#define VTHREAD_INCLUDE_VTHREAD_PRIORITY_HPP

/**
 * \file priority.hpp
 * \brief 优先级与提交状态类型。
 */

namespace vth {

/**
 * \brief vthread 或 timer 的逻辑优先级。
 */
enum class priority {
    low,    /**< 低优先级。 */
    normal, /**< 普通优先级。 */
    high    /**< 高优先级。 */
};

/**
 * \brief 线程池级调度策略。
 */
enum class priority_policy {
    strict,  /**< 永远优先高、再普通、最后低。 */
    weighted,/**< 确定性的 8:4:1 轮转。 */
    aging    /**< 普通/低优先级等待超时后提升。 */
};

/**
 * \brief try_post 的提交结果。
 */
enum class post_status {
    accepted,        /**< 任务已被接受。 */
    rejected_full,   /**< 已达到 try 水位线。 */
    rejected_closed, /**< vthread 或 runtime 已关闭。 */
    rejected_used    /**< once_vthread 已经提交过。 */
};

} // 命名空间 vth

#endif
