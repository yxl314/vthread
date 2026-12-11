#ifndef VTHREAD_INCLUDE_VTHREAD_PRIORITY_HPP
#define VTHREAD_INCLUDE_VTHREAD_PRIORITY_HPP

/** \file priority.hpp  \brief 优先级与提交状态类型（C++98 版：枚举作用域模拟）。 */

namespace vth {

/** \brief vthread 或 timer 的逻辑优先级（`priority::low` 等用法保持不变）。 */
struct priority
{
    enum value { low, normal, high };
};

/** \brief 线程池级调度策略。 */
struct priority_policy
{
    enum value { strict, weighted, aging };
};

/** \brief try_post 的提交结果。 */
struct post_status
{
    enum value {
        accepted,
        rejected_full,
        rejected_closed,
        rejected_used
    };
};

} // namespace vth

#endif
