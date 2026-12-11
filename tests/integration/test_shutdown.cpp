#include <vthread/vthread.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.on_error = [](std::exception_ptr) {};
    vth::init(options);

    vth::sync_vthread vt(vth::priority::normal, 1, 1);

    std::promise<void> gate;
    std::future<void> gate_future = gate.get_future();
    std::promise<void> started;
    std::future<void> started_future = started.get_future();

    vt.post([&started, &gate_future] {
        started.set_value();
        gate_future.wait();
    });
    started_future.wait();

    std::atomic<bool> woke{false};
    std::thread producer([&vt, &woke] {
        try {
            vt.post([] {});
        } catch (const std::logic_error&) {
            woke.store(true);
        }
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    std::thread stopper([] { vth::shutdown(); });

    for (int i = 0; i < 200 && !woke.load(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const bool woke_while_stopping = woke.load();

    gate.set_value();
    stopper.join();
    producer.join();

    bool ok = woke.load() && woke_while_stopping;

    auto rejected = vt.try_post([] {});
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
