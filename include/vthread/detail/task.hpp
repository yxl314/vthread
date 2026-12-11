#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_TASK_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_TASK_HPP

#include <memory>
#include <type_traits>
#include <utility>

namespace vth {
namespace detail {

class task {
public:
    task() noexcept = default;
    task(task&&) noexcept = default;
    task& operator=(task&&) noexcept = default;

    task(const task&) = delete;
    task& operator=(const task&) = delete;

    template <class F>
    explicit task(F&& f)
        : p_(new impl<typename std::decay<F>::type>(
                 std::forward<F>(f)))
    {
    }

    void operator()()
    {
        if (p_) {
            p_->run();
        }
    }

    explicit operator bool() const noexcept
    {
        return static_cast<bool>(p_);
    }

private:
    struct base {
        virtual ~base() = default;
        virtual void run() = 0;
    };

    template <class F>
    struct impl : base {
        template <class G>
        explicit impl(G&& g) : f(std::forward<G>(g)) {}

        void run() override
        {
            f();
        }

        F f;
    };

    std::unique_ptr<base> p_;
};

} // namespace detail
} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_DETAIL_TASK_HPP
