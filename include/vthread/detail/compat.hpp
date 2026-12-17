#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_COMPAT_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_COMPAT_HPP

/* C++98 依赖统一适配头：把本库用到的标准设施切到
 * <cxx14/...> 的等效实现，并集中处理 C++98 语言差异。
 *
 * 口径（见 docs/CXX14_INTEGRATION.md）：
 *   * 本库覆盖的设施（chrono/thread/mutex/cv/atomic/future/promise/
 *     exception_ptr/smart_ptr/function/invoke/result_of/容器/算法）一律用
 *     cxx14::；宿主 std 仅保留本库不提供的 C 类缺口（string/iostream/
 *     std::logic_error 等）。
 *   * cxx14::atomic 只提供 bool/整型/指针特化且没有 memory_order API
 *     （统一 seq_cst）；priority 以 int 存取转换。
 *   * C++98 没有变参模板/完美转发：post/try_post 提供 0~4 元固定重载，
 *     move-only callable 支持 0 元、move-only 实参支持 1 元（tag 形态）。
 */

#include "vthread/priority.hpp"

#include <cxx14/cxx14.hpp>
#include <cxx14/functional/invoke.hpp>
#include <cxx14/functional/result_of.hpp>
#include <cxx14/version.hpp>

#if CXX14_VERSION < 10100
#error "vthread requires cxx14-on-cxx98 >= 1.1.0"
#endif

#include <stdexcept>

namespace vth {
namespace detail {

typedef cxx14::size_t size_t;
typedef cxx14::chrono::milliseconds milliseconds;

/* C++98 chrono has an int64 nanosecond carrier.  Convert a positive
   millisecond interval without signed overflow; saturate at time_point::max
   for intervals beyond the representable horizon. */
inline cxx14::chrono::steady_clock::time_point
safe_deadline(milliseconds d)
{
    const cxx14::chrono::steady_clock::time_point now =
        cxx14::chrono::steady_clock::now();
    const cxx14::chrono::steady_clock::time_point limit =
        cxx14::chrono::steady_clock::time_point::max();
    const milliseconds room =
        cxx14::chrono::duration_cast<milliseconds>(limit - now);
    if (d >= room) {
        return limit;
    }
    return now + cxx14::chrono::duration_cast<
                      cxx14::chrono::steady_clock::duration>(d);
}

/* priority::value 与 cxx14::atomic<int> 之间的存取转换。 */
inline int priority_to_int(priority::value p)
{
    return static_cast<int>(p);
}

inline priority::value int_to_priority(int value)
{
    return static_cast<priority::value>(value);
}

/* C++98 的 explicit operator bool 等价：隐式 bool 转换（仅用于
 * try_post_result 的“是否接受”判定）。 */

} // namespace detail
} // namespace vth

#endif
