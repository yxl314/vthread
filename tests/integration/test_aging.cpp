#include <vthread/vthread.hpp>

#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.policy = vth::priority_policy::aging;
    options.aging_threshold = std::chrono::milliseconds(0);
    options.on_error = [](std::exception_ptr) {};
    vth::init(options);

    std::promise<void> gate;
    std::future<void> gate_future = gate.get_future();
    std::promise<void> started;
    std::future<void> started_future = started.get_future();

    vth::async_vthread blocker;
    blocker.post([&started, &gate_future] {
        started.set_value();
        gate_future.wait();
    });
    started_future.wait();

    std::vector<int> order;
    vth::async_vthread low(vth::priority::low);
    vth::async_vthread normal(vth::priority::normal);
    vth::async_vthread high(vth::priority::high);

    low.post([&order] { order.push_back(0); });
    normal.post([&order] { order.push_back(1); });
    high.post([&order] { order.push_back(2); });

    gate.set_value();
    blocker.wait();
    low.wait();
    normal.wait();
    high.wait();

    vth::shutdown();

    if (order.size() != 3 || order[0] != 0 ||
        order[1] != 1 || order[2] != 2) {
        std::cerr << "aging order test failed" << std::endl;
        return 1;
    }

    std::cout << "aging order test passed" << std::endl;
    return 0;
}
