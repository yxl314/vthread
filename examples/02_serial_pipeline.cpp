// 示例：有界容量、可优雅关闭的串行事件流水线（C++98 版）。
#include <vthread/vthread.hpp>

#include <cxx14/container/vector.hpp>

#include <iostream>

namespace {

struct empty_call
{
    typedef void result_type;
    void operator()() const {}
};

struct noop_error
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const {}
};

struct push_value
{
    typedef void result_type;
    cxx14::vector<int>* events;
    int value;
    void operator()() const { events->push_back(value); }
};

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    options.on_error = noop_error();
    vth::init(options);

    {
        vth::sync_vthread pipeline(vth::priority::normal, 4, 4);
        cxx14::vector<int> events;
        events.reserve(16);

        for (int event = 0; event < 10; ++event) {
            push_value body;
            body.events = &events;
            body.value = event;
            pipeline.post(body);
        }
        pipeline.wait();

        std::cout << "serial events:";
        for (cxx14::size_t i = 0; i < events.size(); ++i) {
            std::cout << ' ' << events[i];
        }
        std::cout << '\n';

        push_value optional_body;
        optional_body.events = &events;
        optional_body.value = 99;
        vth::try_post_result<void> optional =
            pipeline.try_post(optional_body);
        std::cout << "optional event accepted? "
                  << (optional ? "yes" : "no") << '\n';
        if (optional) {
            optional.future.get();
        }
        pipeline.wait();

        pipeline.close();
        vth::try_post_result<void> closed = pipeline.try_post(empty_call());
        std::cout << "after close, rejected_closed? "
                  << (closed.status == vth::post_status::rejected_closed
                          ? "yes"
                          : "no")
                  << '\n';
    }

    vth::shutdown();
    return 0;
}
