#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_INVOKE_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_INVOKE_HPP

/* C++98 detail/invoke.hpp：本实现的定长 invoke/apply/bind_callable
 * 在 C++98 无法表达（变参模板/完美转发/index_sequence 均不可用）。
 *
 * 本库内部已改用 detail/bound.hpp 的固定元数 binder（0~4 元）直接构造任务；
 * 这里只保留给内部/扩展代码使用的等价设施：
 *   * invoke(f, args...)：0~4 元，转调 cxx14::invoke（C++98 需 callable 提供
 *     result_type 或使用函数/成员函数指针）；
 *   * future_result<R>：future 结果类型归一（C++98 无 R&& 形态，恒等）。
 * 变参 apply/bind_callable 属 C++98 语言边界，不再提供。
 */

#include "vthread/detail/compat.hpp"

#include <cxx14/functional/functional.hpp>

namespace vth {
namespace detail {

template <class F>
inline typename cxx14::result_of<F()>::type invoke(F f)
{
    return cxx14::invoke(f);
}

template <class F, class A1>
inline typename cxx14::result_of<F(A1&)>::type invoke(F f, A1& a1)
{
    return cxx14::invoke(f, a1);
}

template <class F, class A1, class A2>
inline typename cxx14::result_of<F(A1&, A2&)>::type
invoke(F f, A1& a1, A2& a2)
{
    return cxx14::invoke(f, a1, a2);
}

template <class F, class A1, class A2, class A3>
inline typename cxx14::result_of<F(A1&, A2&, A3&)>::type
invoke(F f, A1& a1, A2& a2, A3& a3)
{
    return cxx14::invoke(f, a1, a2, a3);
}

template <class F, class A1, class A2, class A3, class A4>
inline typename cxx14::result_of<F(A1&, A2&, A3&, A4&)>::type
invoke(F f, A1& a1, A2& a2, A3& a3, A4& a4)
{
    return cxx14::invoke(f, a1, a2, a3, a4);
}

template <class R>
struct future_result
{
    typedef R type;
};

template <class R>
struct future_result<R&>
{
    typedef R& type;
};

template <class R>
struct future_result<const R&>
{
    typedef const R& type;
};

template <class R>
struct future_result_t
{
    typedef typename future_result<R>::type type;
};

} // namespace detail
} // namespace vth

#endif
