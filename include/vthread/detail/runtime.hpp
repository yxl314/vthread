#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_RUNTIME_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_RUNTIME_HPP

#include <exception>
#include <memory>

#include "vthread/detail/state.hpp"
#include "vthread/detail/thread_pool.hpp"
#include "vthread/detail/timer_service.hpp"
#include "vthread/runtime.hpp"

namespace vth {
namespace detail {

void init_runtime(const runtime_options& opts);
void shutdown_runtime();
void ensure_started();
bool shutting_down() noexcept;

thread_pool& pool();
timer_service& timers();

void register_vthread(const std::weak_ptr<vthread_state>& state);

void report_exception(std::exception_ptr error) noexcept;

} // namespace detail
} // namespace vth

#endif // VTHREAD_INCLUDE_VTHREAD_DETAIL_RUNTIME_HPP
