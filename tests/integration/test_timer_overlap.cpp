#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    options.on_error = [](std::exception_ptr) {};
    vth::init(options);

    std::atomic<int> active{0};
    std::atomic<int> maximum{0};
    std::atomic<int> calls{0};

    {
        vth::async_loop_timer timer(
            std::chrono::milliseconds(5),
            [&active, &maximum, &calls] {
                calls.fetch_add(1);
                const int now = active.fetch_add(1) + 1;
                int observed = maximum.load();
                while (observed < now &&
                       !maximum.compare_exchange_weak(observed, now)) {
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                active.fetch_sub(1);
            });

        timer.start();
        for (int i = 0; i < 200 && maximum.load() < 2; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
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
