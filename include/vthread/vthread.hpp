#ifndef VTHREAD_INCLUDE_VTHREAD_VTHREAD_HPP
#define VTHREAD_INCLUDE_VTHREAD_VTHREAD_HPP

/** \file vthread.hpp  \brief 基于隐藏线程池的逻辑执行上下文（C++98 实现）。 */

#include "vthread/detail/bound.hpp"
#include "vthread/detail/compat.hpp"
#include "vthread/detail/runtime.hpp"
#include "vthread/detail/state.hpp"
#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"

namespace vth {

/** \brief vthread::try_post() 的返回结果。 */
template <class R>
struct try_post_result
{
    post_status::value status;
    cxx14::future<R> future;

    explicit try_post_result(post_status::value s) : status(s), future() {}

    try_post_result(post_status::value s, const cxx14::future<R>& f)
        : status(s), future(f)
    {
    }

    /* C++98 tag move, matching cxx14::future's transfer form. */
    try_post_result(const cxx14::tag<try_post_result>& other)
        : status(other.get().status),
          future(cxx14::move(other.get().future))
    {
    }

    try_post_result& operator=(const cxx14::tag<try_post_result>& other)
    {
        status = other.get().status;
        future = cxx14::move(other.get().future);
        return *this;
    }

    operator bool() const { return status == post_status::accepted; }
};

/** \brief 逻辑执行上下文基类。 */
class vthread
{
public:
    virtual ~vthread();

    priority::value get_priority() const
    {
        return detail::int_to_priority(s_->prio.load());
    }

    void set_priority(priority::value p)
    {
        s_->prio.store(detail::priority_to_int(p));
    }

    /* post：0~4 元固定重载；move-only callable（0 元）与 move-only 实参
       （1 元）走 tag 形态。 */
    template <class F>
    cxx14::future<typename cxx14::result_of<F()>::type> post(F f)
    {
        typedef typename cxx14::result_of<F()>::type R;
        return post_bound<R>(detail::bound0<F>(f));
    }

    template <class F>
    cxx14::future<typename F::result_type> post(const cxx14::tag<F>& f)
    {
        typedef typename F::result_type R;
        detail::bound0_move<F> b(f);
        return post_bound_move<R>(cxx14::move(b));
    }

    template <class F, class A1>
    cxx14::future<typename cxx14::result_of<F(A1)>::type> post(F f, A1 a1)
    {
        typedef typename cxx14::result_of<F(A1)>::type R;
        return post_bound<R>(detail::bound1<F, A1>(f, a1));
    }

    template <class F, class A1>
    cxx14::future<typename F::result_type>
    post(F f, const cxx14::tag<A1>& a1)
    {
        typedef typename F::result_type R;
        detail::bound1_move<F, A1> b(f, a1);
        return post_bound_move<R>(cxx14::move(b));
    }

    template <class F, class A1, class A2>
    cxx14::future<typename cxx14::result_of<F(A1, A2)>::type>
    post(F f, A1 a1, A2 a2)
    {
        typedef typename cxx14::result_of<F(A1, A2)>::type R;
        return post_bound<R>(detail::bound2<F, A1, A2>(f, a1, a2));
    }

    template <class F, class A1, class A2, class A3>
    cxx14::future<typename cxx14::result_of<F(A1, A2, A3)>::type>
    post(F f, A1 a1, A2 a2, A3 a3)
    {
        typedef typename cxx14::result_of<F(A1, A2, A3)>::type R;
        return post_bound<R>(detail::bound3<F, A1, A2, A3>(f, a1, a2, a3));
    }

    template <class F, class A1, class A2, class A3, class A4>
    cxx14::future<typename cxx14::result_of<F(A1, A2, A3, A4)>::type>
    post(F f, A1 a1, A2 a2, A3 a3, A4 a4)
    {
        typedef typename cxx14::result_of<F(A1, A2, A3, A4)>::type R;
        return post_bound<R>(
            detail::bound4<F, A1, A2, A3, A4>(f, a1, a2, a3, a4));
    }

    /* try_post：同上重载集合。 */
    template <class F>
    try_post_result<typename cxx14::result_of<F()>::type> try_post(F f)
    {
        typedef typename cxx14::result_of<F()>::type R;
        return try_post_bound<R>(detail::bound0<F>(f));
    }

    template <class F>
    try_post_result<typename F::result_type>
    try_post(const cxx14::tag<F>& f)
    {
        typedef typename F::result_type R;
        detail::bound0_move<F> b(f);
        return try_post_bound_move<R>(cxx14::move(b));
    }

    template <class F, class A1>
    try_post_result<typename cxx14::result_of<F(A1)>::type>
    try_post(F f, A1 a1)
    {
        typedef typename cxx14::result_of<F(A1)>::type R;
        return try_post_bound<R>(detail::bound1<F, A1>(f, a1));
    }

    template <class F, class A1>
    try_post_result<typename F::result_type>
    try_post(F f, const cxx14::tag<A1>& a1)
    {
        typedef typename F::result_type R;
        detail::bound1_move<F, A1> b(f, a1);
        return try_post_bound_move<R>(cxx14::move(b));
    }

    template <class F, class A1, class A2>
    try_post_result<typename cxx14::result_of<F(A1, A2)>::type>
    try_post(F f, A1 a1, A2 a2)
    {
        typedef typename cxx14::result_of<F(A1, A2)>::type R;
        return try_post_bound<R>(detail::bound2<F, A1, A2>(f, a1, a2));
    }

    template <class F, class A1, class A2, class A3>
    try_post_result<typename cxx14::result_of<F(A1, A2, A3)>::type>
    try_post(F f, A1 a1, A2 a2, A3 a3)
    {
        typedef typename cxx14::result_of<F(A1, A2, A3)>::type R;
        return try_post_bound<R>(
            detail::bound3<F, A1, A2, A3>(f, a1, a2, a3));
    }

    template <class F, class A1, class A2, class A3, class A4>
    try_post_result<typename cxx14::result_of<F(A1, A2, A3, A4)>::type>
    try_post(F f, A1 a1, A2 a2, A3 a3, A4 a4)
    {
        typedef typename cxx14::result_of<F(A1, A2, A3, A4)>::type R;
        return try_post_bound<R>(
            detail::bound4<F, A1, A2, A3, A4>(f, a1, a2, a3, a4));
    }

    virtual void close();
    virtual void cancel();
    virtual void wait();
    bool wait_for(cxx14::chrono::milliseconds timeout);

    cxx14::size_t capacity() const;
    cxx14::size_t try_watermark() const;
    cxx14::size_t pending() const;

protected:
    vthread(priority::value p, cxx14::size_t capacity,
            cxx14::size_t try_watermark);

    bool submit_task(detail::task& t);

    class pending_guard
    {
    public:
        explicit pending_guard(vthread& owner) : owner_(&owner) {}

        ~pending_guard()
        {
            if (owner_ != static_cast<vthread*>(0)) {
                owner_->on_enqueue_failed();
                owner_->release();
            }
        }

        void dismiss() { owner_ = static_cast<vthread*>(0); }

    private:
        pending_guard(const pending_guard&);
        pending_guard& operator=(const pending_guard&);
        vthread* owner_;
    };

    virtual post_status::value reserve(bool blocking);
    virtual bool enqueue(detail::task& t) = 0;
    void release();

    virtual void on_enqueued() {}
    virtual void on_enqueue_failed() {}

    cxx14::shared_ptr<detail::vthread_state> s_;

private:
    vthread();
    vthread(const vthread&);
    vthread& operator=(const vthread&);

    template <class R>
    cxx14::shared_ptr<cxx14::promise<R> > new_promise(cxx14::future<R>& fut)
    {
        cxx14::shared_ptr<cxx14::promise<R> > pr =
            cxx14::make_shared<cxx14::promise<R> >();
        cxx14::future<R> transferred = pr->get_future();
        fut = cxx14::move(transferred);
        return pr;
    }

    static void throw_reserve_error(post_status::value st)
    {
        throw std::logic_error(st == post_status::rejected_used
                                   ? "once_vthread 已经提交过"
                                   : "vthread 已关闭");
    }

    template <class R, class B>
    cxx14::future<R> post_bound(const B& b)
    {
        post_status::value st = reserve(true);
        if (st != post_status::accepted) {
            throw_reserve_error(st);
        }
        pending_guard guard(*this);
        cxx14::future<R> fut;
        cxx14::shared_ptr<cxx14::promise<R> > pr = new_promise(fut);
        detail::runner_copy<R, B> runner(pr, b);
        detail::task t(runner);
        guard.dismiss();
        if (!submit_task(t)) {
            throw std::logic_error("vthread 已关闭");
        }
        return fut;
    }

    template <class R, class B>
    cxx14::future<R> post_bound_move(const cxx14::tag<B>& b)
    {
        post_status::value st = reserve(true);
        if (st != post_status::accepted) {
            throw_reserve_error(st);
        }
        pending_guard guard(*this);
        cxx14::future<R> fut;
        cxx14::shared_ptr<cxx14::promise<R> > pr = new_promise(fut);
        detail::runner_move<R, B> runner(pr, b);
        detail::task t(cxx14::move(runner));
        guard.dismiss();
        if (!submit_task(t)) {
            throw std::logic_error("vthread 已关闭");
        }
        return fut;
    }

    template <class R, class B>
    try_post_result<R> try_post_bound(const B& b)
    {
        post_status::value st = reserve(false);
        if (st != post_status::accepted) {
            return try_post_result<R>(st);
        }
        pending_guard guard(*this);
        cxx14::future<R> fut;
        cxx14::shared_ptr<cxx14::promise<R> > pr = new_promise(fut);
        detail::runner_copy<R, B> runner(pr, b);
        detail::task t(runner);
        guard.dismiss();
        if (!submit_task(t)) {
            return try_post_result<R>(post_status::rejected_closed);
        }
        return try_post_result<R>(post_status::accepted, fut);
    }

    template <class R, class B>
    try_post_result<R> try_post_bound_move(const cxx14::tag<B>& b)
    {
        post_status::value st = reserve(false);
        if (st != post_status::accepted) {
            return try_post_result<R>(st);
        }
        pending_guard guard(*this);
        cxx14::future<R> fut;
        cxx14::shared_ptr<cxx14::promise<R> > pr = new_promise(fut);
        detail::runner_move<R, B> runner(pr, b);
        detail::task t(cxx14::move(runner));
        guard.dismiss();
        if (!submit_task(t)) {
            return try_post_result<R>(post_status::rejected_closed);
        }
        return try_post_result<R>(post_status::accepted, fut);
    }
};

class sync_vthread : public vthread
{
public:
    explicit sync_vthread(priority::value p = priority::normal,
                          cxx14::size_t capacity = 1024,
                          cxx14::size_t try_watermark = 0);
    virtual ~sync_vthread() {}

protected:
    bool enqueue(detail::task& t);

private:
    friend class sync_timer;

    bool try_post_if_idle(detail::task& t);
    static void drain(const cxx14::shared_ptr<detail::vthread_state>& state);
    struct drain_body;
};

class async_vthread : public vthread
{
public:
    explicit async_vthread(priority::value p = priority::normal,
                           cxx14::size_t capacity = 1024,
                           cxx14::size_t try_watermark = 0);
    virtual ~async_vthread() {}

protected:
    bool enqueue(detail::task& t);
};

class once_vthread : public sync_vthread
{
public:
    once_vthread();
    virtual ~once_vthread() {}

    bool is_submitted() const;
    bool is_completed() const;

protected:
    post_status::value reserve(bool blocking);
    bool enqueue(detail::task& t);
    void on_enqueued();
    void on_enqueue_failed();

private:
    enum once_state { once_unused, once_reserved, once_submitted };
    once_state state_;
};

} // namespace vth

#endif
