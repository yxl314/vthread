// 示例：提交 CPU 任务、收集 future，并在串行上下文中聚合结果（C++98 版）。
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/container/vector.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>

#include <exception>
#include <iostream>

namespace {

long square(long value)
{
    return value * value;
}

struct error_sink
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr error) const
    {
        try {
            cxx14::rethrow_exception(error);
        } catch (const std::exception& exception) {
            std::cerr << "internal error: " << exception.what() << '\n';
        } catch (...) {
            std::cerr << "internal error: unknown exception\n";
        }
    }
};

struct add_total
{
    typedef void result_type;
    cxx14::atomic<int>* total;
    int value;
    void operator()() const { total->fetch_add(value); }
};

struct read_total
{
    typedef int result_type;
    cxx14::atomic<int>* total;
    int operator()() const { return total->load(); }
};

struct return_zero
{
    typedef int result_type;
    int operator()() const { return 0; }
};

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 4;
    options.on_error = error_sink();
    vth::init(options);

    {
        vth::async_vthread compute(vth::priority::high);
        vth::sync_vthread aggregate(vth::priority::normal);

        cxx14::vector<cxx14::future<long> > results;
        results.reserve(8);
        for (long value = 1; value <= 8; ++value) {
            cxx14::future<long> result = compute.post(square, value);
            results.push_back(cxx14::move(result));
        }

        cxx14::atomic<int> total(0);
        for (cxx14::size_t i = 0; i < results.size(); ++i) {
            const long value = results[i].get();
            add_total body;
            body.total = &total;
            body.value = static_cast<int>(value);
            aggregate.post(body);
        }
        aggregate.wait();

        std::cout << "sum of squares 1..8 = " << total.load() << '\n';

        vth::once_vthread summary;
        read_total read;
        read.total = &total;
        cxx14::future<int> summary_future = summary.post(read);
        std::cout << "once summary = " << summary_future.get() << '\n';
        summary.wait();

        vth::try_post_result<int> rejected =
            summary.try_post(return_zero());
        std::cout << "second once submission accepted? "
                  << (rejected ? "yes" : "no") << '\n';
    }

    vth::shutdown();
    return 0;
}
