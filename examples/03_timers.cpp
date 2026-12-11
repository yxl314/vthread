// 示例：周期采样、异步处理和一次性超时（C++98 版）。
#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/thread.hpp>

#include <iostream>

namespace {

struct empty_call
{
    typedef void result_type;
    void operator()() const {}
};

struct noop_error
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const {}
};

struct sample_tick
{
    typedef void result_type;
    cxx14::atomic<int>* samples;
    void operator()() const { samples->fetch_add(1); }
};

struct process_tick
{
    typedef void result_type;
    cxx14::atomic<int>* samples;
    cxx14::atomic<int>* processed;
    void operator()() const
    {
        processed->fetch_add(samples->load());
        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(120));
    }
};

struct timeout_tick
{
    typedef void result_type;
    cxx14::atomic<int>* fired;
    void operator()() const { fired->fetch_add(1); }
};

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 4;
    options.on_error = noop_error();
    vth::init(options);

    cxx14::atomic<int> samples(0);
    cxx14::atomic<int> processed(0);
    cxx14::atomic<int> timeout_fired(0);

    {
        sample_tick sampler_body;
        sampler_body.samples = &samples;
        vth::sync_loop_timer sampler(cxx14::chrono::milliseconds(100),
                                     sampler_body);

        process_tick processor_body;
        processor_body.samples = &samples;
        processor_body.processed = &processed;
        vth::async_loop_timer processor(cxx14::chrono::milliseconds(50),
                                        processor_body);

        timeout_tick timeout_body;
        timeout_body.fired = &timeout_fired;
        vth::once_loop_timer timeout(cxx14::chrono::milliseconds(300),
                                     timeout_body);

        sampler.start();
        processor.start();
        timeout.start();

        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(700));

        sampler.stop();
        processor.stop();

        std::cout << "samples = " << samples.load() << '\n';
        std::cout << "processed units = " << processed.load() << '\n';
        std::cout << "timeout fired = " << timeout_fired.load() << '\n';
        std::cout << "one-shot still active? "
                  << (timeout.is_active() ? "yes" : "no") << '\n';
    }

    vth::shutdown();
    return 0;
}
