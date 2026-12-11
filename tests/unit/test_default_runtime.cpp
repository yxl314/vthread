#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <chrono>
#include <iostream>
#include <thread>

int main()
{
    vth::sync_vthread vt;
    auto future = vt.post([] { return 1; });
    bool ok = (future.get() == 1);

    std::atomic<int> ticks{0};
    {
        vth::sync_loop_timer timer(
            std::chrono::milliseconds(10),
            [&ticks] { ticks.fetch_add(1); });
        timer.start();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        timer.stop();
    }

    vt.wait();
    vth::shutdown();

    ok = ok && ticks.load() > 0;
    if (!ok) {
        std::cerr << "default runtime test failed" << std::endl;
        return 1;
    }

    std::cout << "default runtime test passed" << std::endl;
    return 0;
}
