#ifndef VTHREAD_INCLUDE_VTHREAD_DETAIL_RUNTIME_HPP
#define VTHREAD_INCLUDE_VTHREAD_DETAIL_RUNTIME_HPP

#include <cxx14/error/exception.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>

#include "vthread/detail/state.hpp"
#include "vthread/detail/thread_pool.hpp"
#include "vthread/detail/timer_service.hpp"
#include "vthread/runtime.hpp"

namespace vth {
namespace detail {

void init_runtime(const runtime_options& opts);
void shutdown_runtime();
void ensure_started();
bool shutting_down();

thread_pool& pool();
timer_service& timers();

void register_vthread(const cxx14::weak_ptr<vthread_state>& state);

void report_exception(cxx14::exception_ptr error);

} // namespace detail
} // namespace vth

#endif
