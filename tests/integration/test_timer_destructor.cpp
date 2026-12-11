#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/future.hpp>
#include <cxx14/concurrency/thread.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>

#include <exception>
#include <iostream>

namespace {

struct noop_error
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const {}
};

struct started_and_wait
{
    typedef void result_type;
    cxx14::promise<void>* started;
    cxx14::future<void>* gate;
    void operator()() const
    {
        started->set_value();
        gate->wait();
    }
};

struct destroy_timer
{
    typedef void result_type;
    cxx14::unique_ptr<vth::sync_loop_timer>* timer;
    cxx14::atomic<bool>* destroyed;
    void operator()() const
    {
        timer->reset(static_cast<vth::sync_loop_timer*>(0));
        destroyed->store(true);
    }
};

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    options.on_error = noop_error();
    vth::init(options);

    cxx14::promise<void> started;
    cxx14::future<void> started_future = started.get_future();
    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();

    started_and_wait body;
    body.started = &started;
    body.gate = &gate_future;
    cxx14::unique_ptr<vth::sync_loop_timer> timer(
        new vth::sync_loop_timer(cxx14::chrono::milliseconds(5), body));

    timer->start();
    started_future.wait();

    cxx14::atomic<bool> destroyed(false);
    destroy_timer destroyer;
    destroyer.timer = &timer;
    destroyer.destroyed = &destroyed;
    cxx14::thread destroy_thread(destroyer);

    cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(50));
    const bool waited_for_callback = !destroyed.load();

    gate.set_value();
    destroy_thread.join();
    vth::shutdown();

    if (!waited_for_callback || !destroyed.load()) {
        std::cerr << "timer destructor test failed" << std::endl;
        return 1;
    }

    std::cout << "timer destructor test passed" << std::endl;
    return 0;
}
