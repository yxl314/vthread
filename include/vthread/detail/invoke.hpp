#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_INVOKE_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_INVOKE_HPP

#include <functional>
#include <tuple>
#include <type_traits>
#include <utility>

namespace vth {
namespace detail {

template <class F, class... Args>
auto invoke(F&& f, Args&&... args)
    -> typename std::enable_if<
           !std::is_member_pointer<typename std::decay<F>::type>::value,
           decltype(std::forward<F>(f)(std::forward<Args>(args)...))>::type
{
    return std::forward<F>(f)(std::forward<Args>(args)...);
}

template <class F, class... Args>
auto invoke(F&& f, Args&&... args)
    -> typename std::enable_if<
           std::is_member_pointer<typename std::decay<F>::type>::value,
           decltype(std::mem_fn(std::forward<F>(f))(
               std::forward<Args>(args)...))>::type
{
    return std::mem_fn(std::forward<F>(f))(std::forward<Args>(args)...);
}

template <class F, class... Args>
using invoke_result_t = decltype(detail::invoke(
    std::declval<typename std::decay<F>::type&>(),
    std::declval<typename std::decay<Args>::type>()...));

template <class R>
struct future_result {
    using type = R;
};

template <class R>
struct future_result<R&&> {
    using type = typename std::decay<R>::type;
};

template <class R>
using future_result_t = typename future_result<R>::type;

template <class F, class Tuple, std::size_t... I>
auto apply_impl(F&& f, Tuple&& t, std::index_sequence<I...>)
    -> decltype(detail::invoke(
           std::forward<F>(f),
           std::get<I>(std::forward<Tuple>(t))...))
{
    return detail::invoke(
        std::forward<F>(f),
        std::get<I>(std::forward<Tuple>(t))...);
}

template <class F, class Tuple>
auto apply(F&& f, Tuple&& t)
    -> decltype(apply_impl(
           std::forward<F>(f),
           std::forward<Tuple>(t),
           std::make_index_sequence<
               std::tuple_size<
                   typename std::decay<Tuple>::type>::value>{}))
{
    return apply_impl(
        std::forward<F>(f),
        std::forward<Tuple>(t),
        std::make_index_sequence<
            std::tuple_size<
                typename std::decay<Tuple>::type>::value>{});
}

template <class F, class... Args>
auto bind_callable(F&& f, Args&&... args)
{
    using result_type = detail::future_result_t<
        detail::invoke_result_t<F, Args...>>;

    return [
        f = typename std::decay<F>::type(std::forward<F>(f)),
        args = std::make_tuple(std::forward<Args>(args)...)
    ]() mutable -> result_type {
        return detail::apply(f, std::move(args));
    };
}

} // namespace detail
} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_DETAIL_INVOKE_HPP
