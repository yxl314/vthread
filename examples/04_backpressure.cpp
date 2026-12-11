// Example: safe post blocks at capacity, try_post rejects at the watermark.
#include <vthread/vthread.hpp>

#include <atomic>
#include <chrono>
#include <exception>
#include <future>
#include <iostream>
#include <thread>

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.on_error = [](std::exception_ptr) {};
    vth::init(options);

    {
        vth::sync_vthread worker(vth::priority::normal, 1, 1);

        std::promise<void> gate;
        std::future<void> gate_future = gate.get_future();
        std::promise<void> started;
        std::future<void> started_future = started.get_future();

        worker.post([&started, &gate_future] {
            started.set_value();
            gate_future.wait();
        });
        started_future.wait();

        auto rejected = worker.try_post([] {});
        std::cout << "try_post at watermark: "
                  << (rejected.status == vth::post_status::rejected_full
                          ? "rejected_full"
                          : "accepted")
                  << '\n';

        std::atomic<bool> second_done{false};
        std::thread producer([&worker, &second_done] {
            worker.post([&second_done] { second_done.store(true); });
        });

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::cout << "safe post blocked at capacity? "
                  << (second_done.load() ? "no" : "yes") << '\n';

        gate.set_value();
        producer.join();
        worker.wait();
        std::cout << "second task completed? "
                  << (second_done.load() ? "yes" : "no") << '\n';
    }

    vth::shutdown();
    return 0;
}
