// 示例：安全 post 在容量满时阻塞，try_post 在水位线处拒绝（C++98 版）。
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/future.hpp>
#include <cxx14/concurrency/thread.hpp>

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

struct wait_gate
{
    typedef void result_type;
    cxx14::future<void>* gate;
    void operator()() const { gate->wait(); }
};

struct set_true
{
    typedef void result_type;
    cxx14::atomic<bool>* flag;
    void operator()() const { flag->store(true); }
};

struct started_body
{
    typedef void result_type;
    cxx14::promise<void>* started;
    cxx14::future<void>* gate;
    void operator()() const
    {
        started->set_value();
        gate->wait();
    }
};

struct producer
{
    typedef void result_type;
    vth::sync_vthread* worker;
    cxx14::atomic<bool>* done;
    void operator()() const
    {
        set_true body;
        body.flag = done;
        worker->post(body);
    }
};

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.on_error = noop_error();
    vth::init(options);

    {
        vth::sync_vthread worker(vth::priority::normal, 1, 1);

        cxx14::promise<void> gate;
        cxx14::future<void> gate_future = gate.get_future();
        cxx14::promise<void> started;
        cxx14::future<void> started_future = started.get_future();

        started_body body;
        body.started = &started;
        body.gate = &gate_future;
        worker.post(body);
        started_future.wait();

        vth::try_post_result<void> rejected =
            worker.try_post(empty_call());
        std::cout << "try_post at watermark: "
                  << (rejected.status == vth::post_status::rejected_full
                          ? "rejected_full"
                          : "accepted")
                  << '\n';

        cxx14::atomic<bool> second_done(false);
        producer produce;
        produce.worker = &worker;
        produce.done = &second_done;
        cxx14::thread producer_thread(produce);

        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(100));
        std::cout << "safe post blocked at capacity? "
                  << (second_done.load() ? "no" : "yes") << '\n';

        gate.set_value();
        producer_thread.join();
        worker.wait();
        std::cout << "second task completed? "
                  << (second_done.load() ? "yes" : "no") << '\n';
    }

    vth::shutdown();
    return 0;
}
