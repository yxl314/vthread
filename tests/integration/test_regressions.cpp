#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/future.hpp>
#include <cxx14/concurrency/thread.hpp>

#include <iostream>
#include <limits>

namespace {

struct noop_error
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const {}
};

struct return_seven
{
    typedef int result_type;
    int operator()() const { return 7; }
};

struct count_body
{
    typedef void result_type;
    cxx14::atomic<int>* count;
    void operator()() const { count->fetch_add(1); }
};

struct blocked_body
{
    typedef void result_type;
    cxx14::atomic<bool>* entered;
    cxx14::atomic<bool>* release;
    void operator()() const
    {
        entered->store(true);
        while (!release->load()) {
            cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(1));
        }
    }
};

struct self_delete_body
{
    typedef void result_type;
    vth::sync_loop_timer** slot;
    cxx14::atomic<bool>* done;
    void operator()() const
    {
        vth::sync_loop_timer* timer = *slot;
        *slot = static_cast<vth::sync_loop_timer*>(0);
        delete timer;
        done->store(true);
    }
};

struct shutdown_body
{
    typedef void result_type;
    cxx14::atomic<bool>* done;
    void operator()() const
    {
        vth::shutdown();
        done->store(true);
    }
};

} // namespace

int main()
{
    /* Construct before init: the runtime must start lazily. */
    vth::sync_vthread before_init;
    vth::runtime_options options;
    options.worker_count = 1;
    options.on_error = noop_error();
    vth::init(options);

    cxx14::future<int> first = before_init.post(return_seven());
    if (first.get() != 7) {
        std::cerr << "pre-init construction/post failed" << std::endl;
        return 1;
    }
    before_init.wait();

    /* try_post_result must be transferable with the cxx14 tag form. */
    vth::try_post_result<int> result = before_init.try_post(return_seven());
    if (!result) {
        std::cerr << "try_post unexpectedly rejected" << std::endl;
        return 1;
    }
    vth::try_post_result<int> moved(cxx14::move(result));
    if (moved.future.get() != 7) {
        std::cerr << "try_post_result tag move failed" << std::endl;
        return 1;
    }

    /* A huge interval must saturate, not overflow into an immediate tick. */
    cxx14::atomic<int> ticks(0);
    count_body counter;
    counter.count = &ticks;
    vth::sync_loop_timer huge(
        cxx14::chrono::milliseconds(
            std::numeric_limits<cxx14::int64_t>::max()),
        counter);
    huge.start();
    if (huge.remaining().count() <= 0) {
        std::cerr << "huge timer unexpectedly expired" << std::endl;
        return 1;
    }
    cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(30));
    if (ticks.load() != 0) {
        std::cerr << "huge timer fired immediately" << std::endl;
        return 1;
    }
    huge.stop();

    /* A timer may delete itself from its own callback without deadlocking. */
    cxx14::atomic<bool> self_deleted(false);
    vth::sync_loop_timer* self_timer = static_cast<vth::sync_loop_timer*>(0);
    self_delete_body self_body;
    self_body.slot = &self_timer;
    self_body.done = &self_deleted;
    self_timer = new vth::sync_loop_timer(
        cxx14::chrono::milliseconds(5), self_body);
    self_timer->start();
    for (int i = 0; i < 500 && !self_deleted.load(); ++i) {
        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(1));
    }
    if (!self_deleted.load() || self_timer != static_cast<vth::sync_loop_timer*>(0)) {
        std::cerr << "timer self-delete failed" << std::endl;
        return 1;
    }

    /* Concurrent shutdown callers must both wait for the worker to drain. */
    cxx14::atomic<bool> entered(false);
    cxx14::atomic<bool> release(false);
    blocked_body blocker;
    blocker.entered = &entered;
    blocker.release = &release;
    vth::sync_vthread worker(vth::priority::normal, 1, 1);
    worker.post(blocker);
    for (int i = 0; i < 500 && !entered.load(); ++i) {
        cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(1));
    }
    if (!entered.load()) {
        std::cerr << "blocked worker did not start" << std::endl;
        return 1;
    }

    cxx14::atomic<bool> a_done(false);
    cxx14::atomic<bool> b_done(false);
    shutdown_body a_body;
    a_body.done = &a_done;
    shutdown_body b_body;
    b_body.done = &b_done;
    cxx14::thread a(a_body);
    cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(50));
    cxx14::thread b(b_body);
    cxx14::this_thread::sleep_for(cxx14::chrono::milliseconds(50));

    if (a_done.load() || b_done.load()) {
        std::cerr << "shutdown returned before worker release" << std::endl;
        release.store(true);
        a.join();
        b.join();
        return 1;
    }

    release.store(true);
    a.join();
    b.join();
    if (!a_done.load() || !b_done.load()) {
        std::cerr << "concurrent shutdown did not complete" << std::endl;
        return 1;
    }

    std::cout << "regression tests passed" << std::endl;
    return 0;
}
