#ifndef VTHREAD_INCLUDE_VTHREAD_TIMER_HPP
#define VTHREAD_INCLUDE_VTHREAD_TIMER_HPP

/** \file timer.hpp  \brief 周期、异步和一次性定时器（C++98 实现）。 */

#include "vthread/detail/compat.hpp"
#include "vthread/detail/task.hpp"
#include "vthread/priority.hpp"
#include "vthread/vthread.hpp"

namespace vth {

/** \brief 由隐藏 timer 服务驱动的定时器基类。 */
class timer
{
public:
    typedef cxx14::chrono::milliseconds duration;

    virtual ~timer();

    void set_interval(duration d);
    duration interval() const;
    void set_priority(priority::value p);
    priority::value get_priority() const;
    void start();
    void start(duration d);
    void stop();
    bool is_active() const;
    duration remaining() const;

protected:
    timer(duration d, priority::value p);
    void set_callback(cxx14::shared_ptr<detail::task> callback);

    cxx14::shared_ptr<detail::timer_state> state_;

private:
    timer(const timer&);
    timer& operator=(const timer&);

    void schedule_state(cxx14::uint64_t generation,
                        const cxx14::chrono::steady_clock::time_point& when);
};

class sync_timer : public timer
{
public:
    virtual ~sync_timer() {}

protected:
    explicit sync_timer(duration d, priority::value p = priority::normal);

protected:
    cxx14::shared_ptr<sync_vthread> worker_;

private:
    static void dispatch(cxx14::shared_ptr<sync_vthread> worker,
                         cxx14::shared_ptr<detail::timer_state> state,
                         cxx14::uint64_t generation);

    struct fire_body;
};

class async_timer : public timer
{
public:
    virtual ~async_timer() {}

protected:
    explicit async_timer(duration d, priority::value p = priority::normal);
};

class once_timer : public sync_timer
{
public:
    virtual ~once_timer() {}

protected:
    explicit once_timer(duration d, priority::value p = priority::normal);
};

template <class Policy>
class loop_timer : public Policy
{
public:
    /* 可复制 callable。 */
    template <class F>
    loop_timer(cxx14::chrono::milliseconds d, F f) : Policy(d)
    {
        cxx14::shared_ptr<detail::task> callback(
            new detail::task(f));
        this->set_callback(callback);
    }

    /* move-only callable：以 tag 形态接收（要求 F 有 tag 构造）。 */
    template <class F>
    loop_timer(cxx14::chrono::milliseconds d, const cxx14::tag<F>& f)
        : Policy(d)
    {
        detail::task t(f);
        cxx14::shared_ptr<detail::task> callback(
            new detail::task(cxx14::move(t)));
        this->set_callback(callback);
    }
};

typedef loop_timer<sync_timer> sync_loop_timer;
typedef loop_timer<async_timer> async_loop_timer;
typedef loop_timer<once_timer> once_loop_timer;

} // namespace vth

#endif
