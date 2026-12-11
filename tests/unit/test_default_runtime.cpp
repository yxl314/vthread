#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/thread.hpp>

#include <iostream>

namespace {

struct return_one
{
    typedef int result_type;
    int operator()() const { return 1; }
};

struct increment_ticks
{
    typedef void result_type;
    cxx14::atomic<int>* ticks;
    void operator()() const { ticks->fetch_add(1); }
};

} // namespace

int main()
{
    vth::sync_vthread vt;
    cxx14::future<int> future = vt.post(return_one());
    bool ok = (future.get() == 1);

    cxx14::atomic<int> ticks(0);
    increment_ticks tick;
    tick.ticks = &ticks;
    {
        vth::sync_loop_timer timer(cxx14::chrono::milliseconds(10), tick);
        timer.start();
        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(40));
        timer.stop();
    }

    vt.wait();
    vth::shutdown();

    ok = ok && ticks.load() > 0;
    if (!ok) {
        std::cerr << "default runtime test failed" << std::endl;
        return 1;
    }

    std::cout << "default runtime test passed" << std::endl;
    return 0;
}
