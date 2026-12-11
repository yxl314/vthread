// Example: a serial event pipeline with bounded capacity and graceful close.
#include <vthread/vthread.hpp>

#include <exception>
#include <iostream>
#include <vector>

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    options.on_error = [](std::exception_ptr) {};
    vth::init(options);

    {
        vth::sync_vthread pipeline(vth::priority::normal, 4, 4);
        std::vector<int> events;
        events.reserve(16);

        for (int event = 0; event < 10; ++event) {
            pipeline.post([&events, event] {
                events.push_back(event);
            });
        }
        pipeline.wait();

        std::cout << "serial events:";
        for (int event : events) {
            std::cout << ' ' << event;
        }
        std::cout << '\n';

        auto optional = pipeline.try_post([&events] {
            events.push_back(99);
        });
        std::cout << "optional event accepted? "
                  << (optional ? "yes" : "no") << '\n';
        if (optional) {
            optional.future.get();
        }
        pipeline.wait();

        pipeline.close();
        auto closed = pipeline.try_post([] {});
        std::cout << "after close, rejected_closed? "
                  << (closed.status == vth::post_status::rejected_closed
                          ? "yes"
                          : "no")
                  << '\n';
    }

    vth::shutdown();
    return 0;
}
