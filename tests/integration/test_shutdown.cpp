#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/future.hpp>
#include <cxx14/concurrency/thread.hpp>

#include <iostream>
#include <stdexcept>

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

struct empty_call
{
    typedef void result_type;
    void operator()() const {}
};

struct producer
{
    typedef void result_type;
    vth::sync_vthread* vt;
    cxx14::atomic<bool>* woke;
    void operator()() const
    {
        try {
            vt->post(empty_call());
        } catch (const std::logic_error&) {
            woke->store(true);
        }
    }
};

struct stopper
{
    typedef void result_type;
    void operator()() const { vth::shutdown(); }
};

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.on_error = noop_error();
    vth::init(options);

    vth::sync_vthread vt(vth::priority::normal, 1, 1);

    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();
    cxx14::promise<void> started;
    cxx14::future<void> started_future = started.get_future();

    started_and_wait body;
    body.started = &started;
    body.gate = &gate_future;
    vt.post(body);
    started_future.wait();

    cxx14::atomic<bool> woke(false);
    producer produce;
    produce.vt = &vt;
    produce.woke = &woke;
    cxx14::thread producer_thread(produce);

    cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(50));

    stopper stop;
    cxx14::thread stopper_thread(stop);

    for (int i = 0; i < 200 && !woke.load(); ++i) {
        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(10));
    }
    const bool woke_while_stopping = woke.load();

    gate.set_value();
    stopper_thread.join();
    producer_thread.join();

    bool ok = woke.load() && woke_while_stopping;

    vth::try_post_result<void> rejected = vt.try_post(empty_call());
    ok = ok && !rejected &&
         rejected.status == vth::post_status::rejected_closed;

    vth::shutdown();

    if (!ok) {
        std::cerr << "shutdown test failed" << std::endl;
        return 1;
    }

    std::cout << "shutdown test passed" << std::endl;
    return 0;
}
