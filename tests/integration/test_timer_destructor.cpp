#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <atomic>
#include <chrono>
#include <exception>
#include <future>
#include <iostream>
#include <memory>
#include <thread>

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    options.on_error = [](std::exception_ptr) {};
    vth::init(options);

    std::promise<void> started;
    std::future<void> started_future = started.get_future();
    std::promise<void> gate;
    std::future<void> gate_future = gate.get_future();

    std::unique_ptr<vth::sync_loop_timer> timer(
        new vth::sync_loop_timer(
            std::chrono::milliseconds(5),
            [&started, &gate_future] {
                started.set_value();
                gate_future.wait();
            }));

    timer->start();
    started_future.wait();

    std::atomic<bool> destroyed{false};
    std::thread destroyer([&timer, &destroyed] {
        timer.reset();
        destroyed.store(true);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const bool waited_for_callback = !destroyed.load();

    gate.set_value();
    destroyer.join();
    vth::shutdown();

    if (!waited_for_callback || !destroyed.load()) {
        std::cerr << "timer destructor test failed" << std::endl;
        return 1;
    }

    std::cout << "timer destructor test passed" << std::endl;
    return 0;
}
