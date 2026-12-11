// Example: periodic sampling, asynchronous processing, and a one-shot timeout.
#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <atomic>
#include <chrono>
#include <exception>
#include <iostream>
#include <thread>

int main()
{
    vth::runtime_options options;
    options.worker_count = 4;
    options.on_error = [](std::exception_ptr) {};
    vth::init(options);

    std::atomic<int> samples{0};
    std::atomic<int> processed{0};
    std::atomic<int> timeout_fired{0};

    {
        vth::sync_loop_timer sampler(
            std::chrono::milliseconds(100),
            [&samples] { samples.fetch_add(1); });

        vth::async_loop_timer processor(
            std::chrono::milliseconds(50),
            [&samples, &processed] {
                processed.fetch_add(samples.load());
                std::this_thread::sleep_for(std::chrono::milliseconds(120));
            });

        vth::once_loop_timer timeout(
            std::chrono::milliseconds(300),
            [&timeout_fired] { timeout_fired.fetch_add(1); });

        sampler.start();
        processor.start();
        timeout.start();

        std::this_thread::sleep_for(std::chrono::milliseconds(700));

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
