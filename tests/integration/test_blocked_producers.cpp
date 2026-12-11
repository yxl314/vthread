#include <vthread/vthread.hpp>

#include <atomic>
#include <chrono>
#include <exception>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

bool wait_until(const std::atomic<bool>& flag)
{
    for (int i = 0; i < 200; ++i) {
        if (flag.load()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return flag.load();
}

} // 匿名命名空间

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.on_error = [](std::exception_ptr) {};
    vth::init(options);

    bool ok = true;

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

        std::atomic<bool> woke{false};
        std::thread producer([&worker, &woke] {
            try {
                worker.post([] {});
            } catch (const std::logic_error&) {
                woke.store(true);
            }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        worker.close();
        ok = ok && wait_until(woke);
        gate.set_value();
        producer.join();
        worker.wait();
    }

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

        std::atomic<bool> woke{false};
        std::thread producer([&worker, &woke] {
            try {
                worker.post([] {});
            } catch (const std::logic_error&) {
                woke.store(true);
            }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        worker.cancel();
        ok = ok && wait_until(woke);
        gate.set_value();
        producer.join();
        worker.wait();
    }

    vth::shutdown();

    if (!ok) {
        std::cerr << "blocked producer test failed" << std::endl;
        return 1;
    }

    std::cout << "blocked producer test passed" << std::endl;
    return 0;
}
