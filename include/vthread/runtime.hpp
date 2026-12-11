#ifndef VTHREAD_INCLUDE_VTHREAD_RUNTIME_HPP
#define VTHREAD_INCLUDE_VTHREAD_RUNTIME_HPP

/** \file runtime.hpp  \brief 全局运行时配置（C++98 版）。 */

#include <cxx14/chrono/chrono.hpp>
#include <cxx14/functional/function.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>
#include <cxx14/error/exception.hpp>
#include <cxx14/cstddef.hpp>

#include "vthread/priority.hpp"

namespace vth {

/** \brief 进程级运行时选项。 */
struct runtime_options
{
    unsigned worker_count;
    priority_policy::value policy;
    cxx14::chrono::milliseconds aging_threshold;
    cxx14::function<void(cxx14::exception_ptr)> on_error;

    runtime_options()
        : worker_count(0),
          policy(priority_policy::aging),
          aging_threshold(cxx14::chrono::milliseconds(100)),
          on_error()
    {
    }
};

void init(const runtime_options& opts);
void shutdown();

} // namespace vth

#endif
