#include <vthread/vthread.hpp>

#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/future.hpp>
#include <cxx14/container/vector.hpp>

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

struct push_value
{
    typedef void result_type;
    cxx14::vector<int>* order;
    int value;
    void operator()() const { order->push_back(value); }
};

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.policy = vth::priority_policy::weighted;
    options.on_error = noop_error();
    vth::init(options);

    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();
    cxx14::promise<void> started;
    cxx14::future<void> started_future = started.get_future();

    vth::async_vthread blocker(vth::priority::low);
    started_and_wait body;
    body.started = &started;
    body.gate = &gate_future;
    blocker.post(body);
    started_future.wait();

    cxx14::vector<int> order;
    vth::async_vthread low(vth::priority::low);
    vth::async_vthread normal(vth::priority::normal);
    vth::async_vthread high(vth::priority::high);

    push_value p0;
    p0.order = &order;
    p0.value = 0;
    push_value p1;
    p1.order = &order;
    p1.value = 1;
    push_value p2;
    p2.order = &order;
    p2.value = 2;
    low.post(p0);
    normal.post(p1);
    high.post(p2);

    gate.set_value();
    blocker.wait();
    low.wait();
    normal.wait();
    high.wait();

    vth::shutdown();

    if (order.size() != 3 || order[0] != 2 || order[1] != 1 ||
        order[2] != 0) {
        std::cerr << "weighted order test failed:";
        for (cxx14::size_t i = 0; i < order.size(); ++i) {
            std::cerr << " " << order[i];
        }
        std::cerr << std::endl;
        return 1;
    }

    std::cout << "weighted order test passed" << std::endl;
    return 0;
}
