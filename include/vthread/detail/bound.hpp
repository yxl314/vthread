#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_BOUND_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_BOUND_HPP

/* C++98 固定元数调用绑定 + promise 结果回填。
 *
 * 本实现用 0~4 元固定重载 + 绑定器；不使用变参模板/tuple/index_sequence/packaged_task；
 * 改为 0~4 元 binder（结果类型用 cxx14::result_of 计算），并用
 * shared_ptr<promise<R>> + runner 把“调用结果/异常”写回 future。
 * move-only callable（0 元）与 move-only 实参（1 元）走 tag 形态，
 * 要求 callable 暴露 `result_type` 且以 `const tag<T>&` 接收 move 实参。
 */

#include "vthread/detail/compat.hpp"

namespace vth {
namespace detail {

template <class R>
struct promise_setter
{
    template <class B>
    static void set(cxx14::promise<R>& p, B& b)
    {
        p.set_value(b());
    }
};

template <>
struct promise_setter<void>
{
    template <class B>
    static void set(cxx14::promise<void>& p, B& b)
    {
        b();
        p.set_value();
    }
};

/* copy 版 runner：binder 可复制（递归持有 promise 共享指针）。 */
template <class R, class B>
struct runner_copy
{
    cxx14::shared_ptr<cxx14::promise<R> > pr;
    B b;

    runner_copy(const cxx14::shared_ptr<cxx14::promise<R> >& p, const B& value)
        : pr(p), b(value)
    {
    }

    void operator()()
    {
        try {
            promise_setter<R>::set(*pr, b);
        } catch (...) {
            pr->set_exception(cxx14::current_exception());
        }
    }
};

/* move 版 runner：binder 通过 tag 移动（仅供 move-only binder 使用）。 */
template <class R, class B>
struct runner_move
{
    cxx14::shared_ptr<cxx14::promise<R> > pr;
    B b;

    runner_move(const cxx14::shared_ptr<cxx14::promise<R> >& p,
                const cxx14::tag<B>& value)
        : pr(p), b(value)
    {
    }

    runner_move(const cxx14::tag<runner_move>& other)
        : pr(other.get().pr), b(cxx14::move(other.get().b))
    {
    }

    void operator()()
    {
        try {
            promise_setter<R>::set(*pr, b);
        } catch (...) {
            pr->set_exception(cxx14::current_exception());
        }
    }
};

template <class F>
struct bound0
{
    typedef typename cxx14::result_of<F()>::type result_type;

    F f;

    explicit bound0(const F& value) : f(value) {}

    bound0(const cxx14::tag<bound0>& other) : f(other.get().f) {}

    result_type operator()() { return cxx14::invoke(f); }
};

/* move-only callable（0 元）：要求 F 提供 result_type 与 tag 构造。 */
template <class F>
struct bound0_move
{
    typedef typename F::result_type result_type;

    F f;

    explicit bound0_move(const cxx14::tag<F>& value) : f(value) {}

    bound0_move(const cxx14::tag<bound0_move>& other)
        : f(cxx14::move(other.get().f))
    {
    }

    result_type operator()() { return cxx14::invoke(f); }
};

template <class F, class A1>
struct bound1
{
    typedef typename cxx14::result_of<F(A1)>::type result_type;

    F f;
    A1 a1;

    bound1(const F& fn, const A1& arg) : f(fn), a1(arg) {}

    bound1(const cxx14::tag<bound1>& other)
        : f(other.get().f), a1(other.get().a1)
    {
    }

    result_type operator()() { return cxx14::invoke(f, a1); }
};

/* move-only 实参（1 元）：callable 以 const tag<A1>& 接收并自行落成对象。 */
template <class F, class A1>
struct bound1_move
{
    typedef typename F::result_type result_type;

    F f;
    A1 a1;

    bound1_move(const F& fn, const cxx14::tag<A1>& arg) : f(fn), a1(arg) {}

    bound1_move(const cxx14::tag<bound1_move>& other)
        : f(other.get().f), a1(cxx14::move(other.get().a1))
    {
    }

    result_type operator()() { return f(cxx14::move(a1)); }
};

template <class F, class A1, class A2>
struct bound2
{
    typedef typename cxx14::result_of<F(A1, A2)>::type result_type;

    F f;
    A1 a1;
    A2 a2;

    bound2(const F& fn, const A1& x1, const A2& x2) : f(fn), a1(x1), a2(x2) {}

    bound2(const cxx14::tag<bound2>& other)
        : f(other.get().f), a1(other.get().a1), a2(other.get().a2)
    {
    }

    result_type operator()() { return cxx14::invoke(f, a1, a2); }
};

template <class F, class A1, class A2, class A3>
struct bound3
{
    typedef typename cxx14::result_of<F(A1, A2, A3)>::type result_type;

    F f;
    A1 a1;
    A2 a2;
    A3 a3;

    bound3(const F& fn, const A1& x1, const A2& x2, const A3& x3)
        : f(fn), a1(x1), a2(x2), a3(x3)
    {
    }

    bound3(const cxx14::tag<bound3>& other)
        : f(other.get().f), a1(other.get().a1), a2(other.get().a2),
          a3(other.get().a3)
    {
    }

    result_type operator()() { return cxx14::invoke(f, a1, a2, a3); }
};

template <class F, class A1, class A2, class A3, class A4>
struct bound4
{
    typedef typename cxx14::result_of<F(A1, A2, A3, A4)>::type result_type;

    F f;
    A1 a1;
    A2 a2;
    A3 a3;
    A4 a4;

    bound4(const F& fn, const A1& x1, const A2& x2, const A3& x3,
           const A4& x4)
        : f(fn), a1(x1), a2(x2), a3(x3), a4(x4)
    {
    }

    bound4(const cxx14::tag<bound4>& other)
        : f(other.get().f), a1(other.get().a1), a2(other.get().a2),
          a3(other.get().a3), a4(other.get().a4)
    {
    }

    result_type operator()() { return cxx14::invoke(f, a1, a2, a3, a4); }
};

} // namespace detail
} // namespace vth

#endif
