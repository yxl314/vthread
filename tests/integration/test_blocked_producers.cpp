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
    vth::sync_vthread* worker;
    cxx14::atomic<bool>* woke;
    void operator()() const
    {
        try {
            worker->post(empty_call());
        } catch (const std::logic_error&) {
            woke->store(true);
        }
    }
};

bool wait_until(const cxx14::atomic<bool>& flag)
{
    for (int i = 0; i < 200; ++i) {
        if (flag.load()) {
            return true;
        }
        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(5));
    }
    return flag.load();
}

bool run_case(bool use_cancel)
{
    vth::sync_vthread worker(vth::priority::normal, 1, 1);
    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();
    cxx14::promise<void> started;
    cxx14::future<void> started_future = started.get_future();

    started_and_wait body;
    body.started = &started;
    body.gate = &gate_future;
    worker.post(body);
    started_future.wait();

    cxx14::atomic<bool> woke(false);
    producer produce;
    produce.worker = &worker;
    produce.woke = &woke;
    cxx14::thread producer_thread(produce);
    cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(50));
    if (use_cancel) {
        worker.cancel();
    } else {
        worker.close();
    }
    const bool woke_before = wait_until(woke);
    gate.set_value();
    producer_thread.join();
    worker.wait();
    return woke_before;
}

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.on_error = noop_error();
    vth::init(options);

    const bool closed_woke = run_case(false);
    const bool canceled_woke = run_case(true);

    vth::shutdown();

    if (!closed_woke || !canceled_woke) {
        std::cerr << "blocked producer test failed" << std::endl;
        return 1;
    }

    std::cout << "blocked producer test passed" << std::endl;
    return 0;
}
