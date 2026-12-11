#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/future.hpp>
#include <cxx14/concurrency/thread.hpp>
#include <cxx14/container/vector.hpp>
#include <cxx14/functional/reference_wrapper.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

int failures = 0;

#define CHECK(expr)                                                         \
    do {                                                                    \
        if (!(expr)) {                                                      \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "       \
                      << #expr << std::endl;                                \
            ++failures;                                                     \
        }                                                                   \
    } while (false)

using cxx14::chrono::milliseconds;
using cxx14::chrono::seconds;

struct foo
{
    int bar(int value) const { return value + 1; }
};

struct noop_error
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const {}
};

struct empty_call
{
    typedef void result_type;
    void operator()() const {}
};

struct return_42
{
    typedef int result_type;
    int operator()() const { return 42; }
};

struct return_text
{
    typedef std::string result_type;
    std::string operator()() const { return std::string("hello"); }
};

struct return_seven
{
    typedef int result_type;
    int operator()() const { return 7; }
};

struct return_three
{
    typedef int result_type;
    int operator()() const { return 3; }
};

struct return_seventeen
{
    typedef int result_type;
    int operator()() const { return 17; }
};

struct return_ref
{
    typedef int& result_type;
    int* p;
    int& operator()() const { return *p; }
};

struct set_thirteen
{
    typedef void result_type;
    void operator()(int& value) const { value = 13; }
};

struct deref_move
{
    typedef int result_type;
    int operator()(const cxx14::tag<cxx14::unique_ptr<int> >& t) const
    {
        cxx14::unique_ptr<int> value(t);
        return *value;
    }
};

struct move_only_value
{
    typedef int result_type;
    cxx14::unique_ptr<int> value;
    explicit move_only_value(int v) : value(new int(v)) {}
    move_only_value(const cxx14::tag<move_only_value>& other)
        : value(cxx14::move(other.get().value))
    {
    }
    int operator()() const { return *value; }

private:
    move_only_value(const move_only_value&);
    move_only_value& operator=(const move_only_value&);
};

struct push_value
{
    typedef void result_type;
    cxx14::vector<int>* order;
    int value;
    void operator()() const { order->push_back(value); }
};

struct set_true
{
    typedef void result_type;
    cxx14::atomic<bool>* flag;
    void operator()() const { flag->store(true); }
};

struct increment
{
    typedef void result_type;
    cxx14::atomic<int>* count;
    void operator()() const { count->fetch_add(1); }
};

struct increment_ticks
{
    typedef void result_type;
    cxx14::atomic<int>* ticks;
    void operator()() const { ticks->fetch_add(1); }
};

struct wait_gate
{
    typedef void result_type;
    cxx14::future<void>* gate;
    void operator()() const { gate->wait(); }
};

struct started_and_wait
{
    typedef int result_type;
    cxx14::promise<void>* started;
    cxx14::future<void>* gate;
    int operator()() const
    {
        started->set_value();
        gate->wait();
        return 1;
    }
};

struct producer_post
{
    typedef void result_type;
    vth::sync_vthread* vt;
    empty_call body;
    void operator()() const { vt->post(empty_call()); }
};

struct producer_set
{
    typedef void result_type;
    vth::sync_vthread* vt;
    cxx14::atomic<bool>* started_flag;
    void operator()() const
    {
        set_true setter;
        setter.flag = started_flag;
        vt->post(setter);
    }
};

void test_futures()
{
    vth::sync_vthread vt;

    cxx14::future<void> void_future = vt.post(empty_call());
    void_future.get();

    cxx14::future<int> int_future = vt.post(return_42());
    CHECK(int_future.get() == 42);

    cxx14::future<std::string> string_future = vt.post(return_text());
    CHECK(string_future.get() == "hello");

    int referenced = 0;
    return_ref ref_callable;
    ref_callable.p = &referenced;
    cxx14::future<int&> ref_future = vt.post(ref_callable);
    ref_future.get() = 7;
    CHECK(referenced == 7);

    int referenced_arg = 0;
    cxx14::future<void> ref_arg =
        vt.post(set_thirteen(), cxx14::ref(referenced_arg));
    ref_arg.get();
    CHECK(referenced_arg == 13);

    cxx14::unique_ptr<int> moved_value(new int(11));
    cxx14::future<int> moved_arg =
        vt.post(deref_move(), cxx14::move(moved_value));
    CHECK(moved_arg.get() == 11);

    foo object;
    cxx14::future<int> member = vt.post(&foo::bar, &object, 20);
    CHECK(member.get() == 21);

    vt.wait();
}

void test_sync_fifo()
{
    vth::sync_vthread vt;
    cxx14::vector<int> order;

    for (int i = 0; i < 100; ++i) {
        push_value body;
        body.order = &order;
        body.value = i;
        vt.post(body);
    }
    vt.wait();

    CHECK(order.size() == 100);
    for (int i = 0; i < 100; ++i) {
        CHECK(order[static_cast<cxx14::size_t>(i)] == i);
    }
}

void test_try_watermark()
{
    vth::sync_vthread vt(vth::priority::normal, 2, 1);

    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();
    wait_gate waiter;
    waiter.gate = &gate_future;
    vt.post(waiter);
    CHECK(vt.pending() == 1);

    vth::try_post_result<void> rejected = vt.try_post(empty_call());
    CHECK(!rejected);
    CHECK(rejected.status == vth::post_status::rejected_full);
    CHECK(!rejected.future.valid());

    gate.set_value();
    vt.wait();

    vth::try_post_result<int> accepted = vt.try_post(return_three());
    CHECK(static_cast<bool>(accepted));
    CHECK(accepted.future.get() == 3);
    vt.wait();
}

void test_once()
{
    vth::once_vthread once;

    cxx14::future<int> future = once.post(return_seventeen());
    CHECK(once.is_submitted());
    CHECK(future.get() == 17);
    once.wait();
    CHECK(once.is_completed());

    bool threw = false;
    try {
        once.post(empty_call());
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);

    vth::try_post_result<void> rejected = once.try_post(empty_call());
    CHECK(!rejected);
    CHECK(rejected.status == vth::post_status::rejected_used);
}

void test_close()
{
    vth::sync_vthread vt;
    vt.close();

    bool threw = false;
    try {
        vt.post(empty_call());
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);

    vth::try_post_result<void> rejected = vt.try_post(empty_call());
    CHECK(rejected.status == vth::post_status::rejected_closed);
    vt.wait();
}

void test_move_only_callable()
{
    vth::sync_vthread vt;
    move_only_value callable(21);
    cxx14::future<int> future = vt.post(cxx14::move(callable));
    CHECK(future.get() == 21);
    vt.wait();
}

void test_backpressure()
{
    vth::sync_vthread vt(vth::priority::normal, 1, 1);

    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();
    wait_gate waiter;
    waiter.gate = &gate_future;
    vt.post(waiter);

    cxx14::atomic<bool> second_started(false);
    producer_set producer;
    producer.vt = &vt;
    producer.started_flag = &second_started;
    cxx14::thread producer_thread(producer);

    cxx14::this_thread::sleep_for(milliseconds(30));
    CHECK(!second_started.load());

    gate.set_value();
    producer_thread.join();
    vt.wait();
    CHECK(second_started.load());
}

void test_cancel_pending()
{
    vth::sync_vthread vt(vth::priority::normal, 2, 2);

    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();
    cxx14::promise<void> started;
    cxx14::future<void> started_future = started.get_future();
    started_and_wait body;
    body.started = &started;
    body.gate = &gate_future;
    cxx14::future<int> running = vt.post(body);
    started_future.wait();
    cxx14::future<int> queued = vt.post(return_three());

    vt.cancel();
    gate.set_value();

    CHECK(running.get() == 1);
    bool broken = false;
    try {
        queued.get();
    } catch (const cxx14::future_error&) {
        broken = true;
    }
    CHECK(broken);

    vth::try_post_result<void> result = vt.try_post(empty_call());
    CHECK(result.status == vth::post_status::rejected_closed);
    CHECK(!result);

    vt.wait();
}

void test_async()
{
    vth::async_vthread vt;
    cxx14::atomic<int> count(0);

    for (int i = 0; i < 100; ++i) {
        increment body;
        body.count = &count;
        vt.post(body);
    }
    vt.wait();
    CHECK(count.load() == 100);
}

void test_sync_timer()
{
    cxx14::atomic<int> ticks(0);
    {
        increment_ticks tick;
        tick.ticks = &ticks;
        vth::sync_loop_timer timer(milliseconds(10), tick);
        timer.start();
        cxx14::this_thread::sleep_for(milliseconds(80));
        timer.stop();
    }
    CHECK(ticks.load() >= 2);
}

void test_once_timer()
{
    cxx14::atomic<int> ticks(0);
    {
        increment_ticks tick;
        tick.ticks = &ticks;
        vth::once_loop_timer timer(milliseconds(10), tick);
        timer.start();
        cxx14::this_thread::sleep_for(milliseconds(80));
        CHECK(ticks.load() == 1);
        CHECK(!timer.is_active());
    }
}

void test_timer_restart()
{
    cxx14::atomic<int> ticks(0);
    {
        increment_ticks tick;
        tick.ticks = &ticks;
        vth::sync_loop_timer timer(milliseconds(100), tick);
        timer.start();
        timer.set_interval(milliseconds(10));
        cxx14::this_thread::sleep_for(milliseconds(80));
        timer.stop();
    }
    CHECK(ticks.load() >= 2);
}

void test_timer_start_interval()
{
    cxx14::atomic<int> ticks(0);
    {
        increment_ticks tick;
        tick.ticks = &ticks;
        vth::sync_loop_timer timer(seconds(10), tick);
        timer.start(milliseconds(500));
        CHECK(timer.is_active());
        CHECK(timer.remaining().count() > 0);
        timer.set_interval(milliseconds(10));
        cxx14::this_thread::sleep_for(milliseconds(80));
        timer.stop();
        CHECK(!timer.is_active());
    }
    CHECK(ticks.load() >= 2);
}

void test_async_timer()
{
    cxx14::atomic<int> ticks(0);
    {
        increment_ticks tick;
        tick.ticks = &ticks;
        vth::async_loop_timer timer(milliseconds(10), tick);
        timer.start();
        cxx14::this_thread::sleep_for(milliseconds(80));
        timer.stop();
    }
    CHECK(ticks.load() >= 2);
}

void test_priority_strict()
{
    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();
    cxx14::promise<void> blocker_started;
    cxx14::future<void> blocker_started_future = blocker_started.get_future();

    vth::async_vthread blocker;
    started_and_wait body;
    body.started = &blocker_started;
    body.gate = &gate_future;
    blocker.post(body);
    blocker_started_future.wait();

    cxx14::vector<int> order;
    vth::async_vthread low(vth::priority::low);
    vth::async_vthread normal(vth::priority::normal);
    vth::async_vthread high(vth::priority::high);

    push_value p0;
    p0.order = &order;
    p0.value = 0;
    push_value p1;
    p1.order = &order;
    p1.value = 1;
    push_value p2;
    p2.order = &order;
    p2.value = 2;
    low.post(p0);
    normal.post(p1);
    high.post(p2);

    gate.set_value();
    blocker.wait();
    low.wait();
    normal.wait();
    high.wait();

    CHECK(order.size() == 3);
    CHECK(order[0] == 2);
    CHECK(order[1] == 1);
    CHECK(order[2] == 0);
}

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.policy = vth::priority_policy::strict;
    options.on_error = noop_error();
    vth::init(options);

    test_futures();
    test_sync_fifo();
    test_try_watermark();
    test_once();
    test_close();
    test_move_only_callable();
    test_backpressure();
    test_cancel_pending();
    test_async();
    test_sync_timer();
    test_once_timer();
    test_timer_restart();
    test_timer_start_interval();
    test_async_timer();
    test_priority_strict();

    vth::shutdown();

    if (failures != 0) {
        std::cerr << failures << " checks failed" << std::endl;
        return 1;
    }

    std::cout << "all tests passed" << std::endl;
    return 0;
}
