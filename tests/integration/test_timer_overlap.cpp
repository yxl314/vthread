#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/thread.hpp>

#include <iostream>

namespace {

struct noop_error
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const {}
};

struct overlap_tick
{
    typedef void result_type;
    cxx14::atomic<int>* active;
    cxx14::atomic<int>* maximum;
    cxx14::atomic<int>* calls;

    void operator()() const
    {
        calls->fetch_add(1);
        const int now = active->fetch_add(1) + 1;
        int observed = maximum->load();
        while (observed < now && !maximum->compare_exchange_weak(observed, now)) {
        }
        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(30));
        active->fetch_sub(1);
    }
};

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    options.on_error = noop_error();
    vth::init(options);

    cxx14::atomic<int> active(0);
    cxx14::atomic<int> maximum(0);
    cxx14::atomic<int> calls(0);

    {
        overlap_tick tick;
        tick.active = &active;
        tick.maximum = &maximum;
        tick.calls = &calls;
        vth::async_loop_timer timer(cxx14::chrono::milliseconds(5), tick);

        timer.start();
        for (int i = 0; i < 200 && maximum.load() < 2; ++i) {
            cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(5));
        }
        timer.stop();
    }

    vth::shutdown();

    if (calls.load() < 2 || maximum.load() < 2) {
        std::cerr << "async timer overlap test failed" << std::endl;
        return 1;
    }

    std::cout << "async timer overlap test passed" << std::endl;
    return 0;
}
