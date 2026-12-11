#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_TASK_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_TASK_HPP

#include <cxx14/move/move.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>

namespace vth {
namespace detail {

/** \brief 类型擦除的可调用任务（C++98：unique_ptr 持有 + tag 移动）。
 *
 * 原 C++14 版用 `std::unique_ptr<base>` + 默认移动；C++98 无右值引用，
 * 因此提供 `task(const cxx14::tag<task>&)` 移动构造/赋值；copy 私有化。
 * 任务在队列中只移动不复制（析构未执行的任务会销毁其 promise，从而让
 * 对应 future 得到 broken_promise，保持原 cancel 语义）。
 */
class task
{
public:
    task() {}
    task(const cxx14::tag<task>& other)
        : p_(cxx14::move(other.get().p_))
    {
    }
    task& operator=(const cxx14::tag<task>& other)
    {
        p_ = cxx14::move(other.get().p_);
        return *this;
    }

    template <class F>
    explicit task(const F& f)
        : p_(new impl<F>(f))
    {
    }

    template <class F>
    explicit task(const cxx14::tag<F>& f)
        : p_(new impl<F>(f))
    {
    }

    void operator()()
    {
        if (p_) {
            p_->run();
        }
    }

    operator bool() const { return static_cast<bool>(p_); }

private:
    task(const task&);
    task& operator=(const task&);

    struct base
    {
        virtual ~base() {}
        virtual void run() = 0;
    };

    template <class F>
    struct impl : base
    {
        explicit impl(const F& value) : f(value) {}
        explicit impl(const cxx14::tag<F>& value) : f(value) {}
        void run() { f(); }
        F f;
    };

    cxx14::unique_ptr<base> p_;
};

} // namespace detail
} // namespace vth

#endif
