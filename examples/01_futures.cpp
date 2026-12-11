// Example: submit CPU work, collect futures, aggregate on a serial context.
#include <vthread/vthread.hpp>

#include <atomic>
#include <exception>
#include <future>
#include <iostream>
#include <vector>

namespace {

long long square(long long value)
{
    return value * value;
}

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 4;
    options.on_error = [](std::exception_ptr error) {
        try {
            std::rethrow_exception(error);
        } catch (const std::exception& exception) {
            std::cerr << "internal error: " << exception.what() << '\n';
        } catch (...) {
            std::cerr << "internal error: unknown exception\n";
        }
    };
    vth::init(options);

    {
        vth::async_vthread compute(vth::priority::high);
        vth::sync_vthread aggregate(vth::priority::normal);

        std::vector<std::future<long long>> results;
        results.reserve(8);
        for (long long value = 1; value <= 8; ++value) {
            results.push_back(compute.post(square, value));
        }

        std::atomic<long long> total{0};
        for (auto& result : results) {
            const long long value = result.get();
            aggregate.post([&total, value] {
                total.fetch_add(value);
            });
        }
        aggregate.wait();

        std::cout << "sum of squares 1..8 = " << total.load() << '\n';

        vth::once_vthread summary;
        auto summary_future = summary.post([&total] {
            return total.load();
        });
        std::cout << "once summary = " << summary_future.get() << '\n';
        summary.wait();

        auto rejected = summary.try_post([] { return 0; });
        std::cout << "second once submission accepted? "
                  << (rejected ? "yes" : "no") << '\n';
    }

    vth::shutdown();
    return 0;
}
