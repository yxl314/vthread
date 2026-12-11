#include <vthread/detail/task.hpp>
#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <cxx14/atomic/atomic.hpp>
#include <cxx14/chrono/chrono.hpp>
#include <cxx14/concurrency/future.hpp>
#include <cxx14/concurrency/thread.hpp>
#include <cxx14/functional/reference_wrapper.hpp>
#include <cxx14/smart_ptr/smart_ptr.hpp>

#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;
cxx14::atomic<int> global_errors(0);

#define CHECK(expr)                                                         \
    do {                                                                    \
        if (!(expr)) {                                                      \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "       \
                      << #expr << std::endl;                                \
            ++failures;                                                     \
        }                                                                   \
    } while (false)

using cxx14::chrono::milliseconds;
using cxx14::chrono::steady_clock;

struct foo
{
    int bar(int value) const { return value + 1; }
};

struct throwing_callable
{
    typedef void result_type;
    throwing_callable() {}
    throwing_callable(const throwing_callable&)
    {
        throw std::runtime_error("copy failure");
    }
    void operator()() const {}
};

struct return_one
{
    typedef int result_type;
    int operator()() const { return 1; }
};

struct return_42
{
    typedef int result_type;
    int operator()() const { return 42; }
};

struct return_text
{
    typedef std::string result_type;
    std::string operator()() const { return std::string("text"); }
};

struct return_five
{
    typedef int result_type;
    int operator()() const { return 5; }
};

struct return_eleven
{
    typedef int result_type;
    int operator()() const { return 11; }
};

struct return_thirteen
{
    typedef int result_type;
    int operator()() const { return 13; }
};

struct return_seventeen
{
    typedef int result_type;
    int operator()() const { return 17; }
};

struct return_two
{
    typedef int result_type;
    int operator()() const { return 2; }
};

struct return_three
{
    typedef int result_type;
    int operator()() const { return 3; }
};

struct return_ref
{
    typedef int& result_type;
    int* p;
    int& operator()() const { return *p; }
};

struct set_int_five
{
    typedef void result_type;
    void operator()(int& value) const { value = 5; }
};

struct set_int_thirteen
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

struct throw_runtime
{
    typedef int result_type;
    int operator()() const
    {
        throw std::runtime_error("expected");
    }
};

struct empty_call
{
    typedef void result_type;
    void operator()() const {}
};

struct increment_ticks
{
    typedef void result_type;
    cxx14::atomic<int>* ticks;
    void operator()() const { ticks->fetch_add(1); }
};

struct increment_once_ticks
{
    typedef void result_type;
    cxx14::atomic<int>* ticks;
    void operator()() const { ticks->fetch_add(1); }
};

struct global_error_counter
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const
    {
        global_errors.fetch_add(1);
    }
};

struct add3
{
    typedef int result_type;
    int operator()(int a, int b, int c) const { return a + b + c; }
};

struct add4
{
    typedef int result_type;
    int operator()(int a, int b, int c, int d) const
    {
        return a + b + c + d;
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

struct copy_throw_third
{
    typedef void result_type;
    static int copies;
    copy_throw_third() {}
    copy_throw_third(const copy_throw_third&)
    {
        ++copies;
        if (copies >= 3) {
            throw std::runtime_error("third copy failure");
        }
    }
    void operator()() const {}
};
int copy_throw_third::copies = 0;

struct throw_timer_error
{
    typedef void result_type;
    void operator()() const
    {
        throw std::runtime_error("timer failure");
    }
};

template <class Predicate>
bool wait_for(Predicate predicate,
              milliseconds timeout = milliseconds(2000))
{
    const steady_clock::time_point deadline = steady_clock::now() + timeout;
    while (steady_clock::now() < deadline) {
        if (predicate()) {
            return true;
        }
        cxx14::this_thread::sleep_for(milliseconds(5));
    }
    return predicate();
}

struct ticks_at_least
{
    cxx14::atomic<int>* ticks;
    int value;
    bool operator()() const { return ticks->load() >= value; }
};

struct errors_above
{
    int value;
    bool operator()() const { return global_errors.load() > value; }
};

struct gate_setter
{
    typedef void result_type;
    cxx14::promise<void>* gate;
    void operator()() const { gate->set_value(); }
};

struct gate_waiter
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

struct set_started
{
    typedef void result_type;
    cxx14::promise<void>* started;
    void operator()() const { started->set_value(); }
};

void test_try_post_result_and_priority()
{
    vth::sync_vthread vt(vth::priority::low, 2, 1);
    CHECK(vt.get_priority() == vth::priority::low);
    vt.set_priority(vth::priority::high);
    CHECK(vt.get_priority() == vth::priority::high);
    CHECK(vt.capacity() == 2);
    CHECK(vt.try_watermark() == 1);
    CHECK(vt.pending() == 0);

    vth::try_post_result<int> accepted = vt.try_post(return_one());
    CHECK(static_cast<bool>(accepted));
    CHECK(accepted.future.get() == 1);
    vt.wait();

    cxx14::promise<void> gate;
    cxx14::future<void> gate_future = gate.get_future();
    gate_waiter waiter;
    waiter.gate = &gate_future;
    vt.post(waiter);

    vth::try_post_result<void> rejected = vt.try_post(empty_call());
    CHECK(!rejected);
    CHECK(!static_cast<bool>(rejected));
    CHECK(rejected.status == vth::post_status::rejected_full);

    gate.set_value();
    vt.wait();
}

void test_invalid_construction()
{
    bool threw = false;
    try {
        vth::sync_vthread invalid(vth::priority::normal, 0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    threw = false;
    try {
        vth::sync_vthread invalid(vth::priority::normal, 2, 3);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    threw = false;
    try {
        vth::async_vthread invalid(vth::priority::normal, 0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    vth::sync_vthread defaulted;
    CHECK(defaulted.try_watermark() == defaulted.capacity());
}

void test_vthread_submission()
{
    vth::sync_vthread vt;

    cxx14::future<void> void_future = vt.post(empty_call());
    void_future.get();

    cxx14::future<int> int_future = vt.post(return_42());
    CHECK(int_future.get() == 42);

    cxx14::future<std::string> string_future = vt.post(return_text());
    CHECK(string_future.get() == "text");

    int referenced = 0;
    return_ref ref_callable;
    ref_callable.p = &referenced;
    cxx14::future<int&> ref_future = vt.post(ref_callable);
    ref_future.get() = 3;
    CHECK(referenced == 3);

    int argument = 0;
    cxx14::future<void> ref_argument =
        vt.post(set_int_five(), cxx14::ref(argument));
    ref_argument.get();
    CHECK(argument == 5);

    cxx14::unique_ptr<int> moved_value(new int(7));
    cxx14::future<int> moved_argument =
        vt.post(deref_move(), cxx14::move(moved_value));
    CHECK(moved_argument.get() == 7);

    foo object;
    cxx14::future<int> member = vt.post(&foo::bar, &object, 9);
    CHECK(member.get() == 10);

    cxx14::future<int> throwing = vt.post(throw_runtime());
    bool caught = false;
    try {
        (void)throwing.get();
    } catch (const std::runtime_error&) {
        caught = true;
    }
    CHECK(caught);

    vt.wait();
}

class failing_vthread : public vth::vthread
{
public:
    failing_vthread() : vth::vthread(vth::priority::normal, 1, 1) {}

protected:
    bool enqueue(vth::detail::task&) { return false; }
};

class throwing_vthread : public vth::vthread
{
public:
    throwing_vthread() : vth::vthread(vth::priority::normal, 1, 1) {}

protected:
    bool enqueue(vth::detail::task&)
    {
        throw std::runtime_error("enqueue failure");
    }
};

void test_extra_arities_and_guard()
{
    vth::sync_vthread vt;

    CHECK(vt.post(add3(), 1, 2, 3).get() == 6);
    CHECK(vt.post(add4(), 1, 2, 3, 4).get() == 10);
    CHECK(vt.try_post(add3(), 1, 2, 3).future.get() == 6);
    CHECK(vt.try_post(add4(), 1, 2, 3, 4).future.get() == 10);
    int ref_arg = 0;
    vth::try_post_result<void> ref_result =
        vt.try_post(set_int_thirteen(), cxx14::ref(ref_arg));
    CHECK(ref_result.status == vth::post_status::accepted);
    ref_result.future.get();
    CHECK(ref_arg == 13);

    cxx14::unique_ptr<int> moved_value(new int(4));
    vth::try_post_result<int> move_arg =
        vt.try_post(deref_move(), cxx14::move(moved_value));
    CHECK(move_arg &&
          move_arg.future.get() == 4);

    move_only_value callable(8);
    vth::try_post_result<int> move_call =
        vt.try_post(cxx14::move(callable));
    CHECK(move_call && move_call.future.get() == 8);

    copy_throw_third::copies = 0;
    copy_throw_third throwing;
    bool threw = false;
    try {
        vt.post(throwing);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    vt.wait();
    CHECK(vt.pending() == 0);
}

void test_enqueue_failures()
{
    failing_vthread failing;
    bool threw = false;
    try {
        failing.post(empty_call());
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
    failing.wait();

    vth::try_post_result<void> rejected = failing.try_post(empty_call());
    CHECK(rejected.status == vth::post_status::rejected_closed);
    CHECK(!rejected.future.valid());
    failing.wait();

    vth::sync_vthread closed;
    closed.close();
    move_only_value closed_value(1);
    threw = false;
    try {
        closed.post(cxx14::move(closed_value));
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
    move_only_value closed_value2(2);
    vth::try_post_result<int> closed_move =
        closed.try_post(cxx14::move(closed_value2));
    CHECK(closed_move.status == vth::post_status::rejected_closed);

    move_only_value failing_value(3);
    threw = false;
    try {
        failing.post(cxx14::move(failing_value));
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
    move_only_value failing_value2(4);
    vth::try_post_result<int> failing_move =
        failing.try_post(cxx14::move(failing_value2));
    CHECK(failing_move.status == vth::post_status::rejected_closed);

    throwing_vthread throwing;
    threw = false;
    try {
        throwing.post(empty_call());
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    throwing.wait();

    threw = false;
    try {
        (void)throwing.try_post(empty_call());
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    throwing.wait();
}

void test_construction_failures()
{
    vth::sync_vthread vt;
    throwing_callable callable;

    bool threw = false;
    try {
        vt.post(callable);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(vt.pending() == 0);
    vt.wait();

    threw = false;
    try {
        (void)vt.try_post(callable);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(vt.pending() == 0);
    vt.wait();

    vth::once_vthread once;
    threw = false;
    try {
        once.post(callable);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(!once.is_submitted());
    CHECK(once.pending() == 0);

    cxx14::future<int> retry = once.post(return_five());
    CHECK(retry.get() == 5);
    once.wait();
    CHECK(once.is_submitted());
    CHECK(once.is_completed());
}

void test_sync_cancel()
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
    cxx14::future<int> queued = vt.post(return_two());

    vt.cancel();
    gate.set_value();

    CHECK(running.get() == 1);
    bool broken = false;
    try {
        (void)queued.get();
    } catch (const cxx14::future_error&) {
        broken = true;
    }
    CHECK(broken);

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

void test_async_cancel()
{
    vth::async_vthread first;
    vth::async_vthread second;
    cxx14::promise<void> gate1;
    cxx14::promise<void> gate2;
    cxx14::future<void> gate1_future = gate1.get_future();
    cxx14::future<void> gate2_future = gate2.get_future();
    cxx14::promise<void> started1;
    cxx14::promise<void> started2;
    cxx14::future<void> started1_future = started1.get_future();
    cxx14::future<void> started2_future = started2.get_future();

    started_and_wait body1;
    body1.started = &started1;
    body1.gate = &gate1_future;
    started_and_wait body2;
    body2.started = &started2;
    body2.gate = &gate2_future;
    first.post(body1);
    second.post(body2);
    started1_future.wait();
    started2_future.wait();

    vth::async_vthread victim;
    cxx14::future<int> cancelled = victim.post(return_three());
    victim.cancel();

    gate1.set_value();
    gate2.set_value();
    first.wait();
    second.wait();
    victim.wait();

    bool broken = false;
    try {
        (void)cancelled.get();
    } catch (const cxx14::future_error&) {
        broken = true;
    }
    CHECK(broken);

    vth::try_post_result<void> rejected = victim.try_post(empty_call());
    CHECK(rejected.status == vth::post_status::rejected_closed);

    vth::async_vthread closed;
    closed.close();
    vth::try_post_result<void> closed_result = closed.try_post(empty_call());
    CHECK(closed_result.status == vth::post_status::rejected_closed);
    bool threw = false;
    try {
        closed.post(empty_call());
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
    closed.wait();
}

void test_once()
{
    vth::once_vthread once;
    CHECK(!once.is_submitted());
    CHECK(!once.is_completed());

    cxx14::future<int> future = once.post(return_eleven());
    CHECK(once.is_submitted());
    CHECK(future.get() == 11);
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
    CHECK(rejected.status == vth::post_status::rejected_used);

    vth::async_vthread blocker1;
    vth::async_vthread blocker2;
    cxx14::promise<void> gate1;
    cxx14::promise<void> gate2;
    cxx14::future<void> gate1_future = gate1.get_future();
    cxx14::future<void> gate2_future = gate2.get_future();
    cxx14::promise<void> started1;
    cxx14::promise<void> started2;
    cxx14::future<void> started1_future = started1.get_future();
    cxx14::future<void> started2_future = started2.get_future();

    started_and_wait body1;
    body1.started = &started1;
    body1.gate = &gate1_future;
    started_and_wait body2;
    body2.started = &started2;
    body2.gate = &gate2_future;
    blocker1.post(body1);
    blocker2.post(body2);
    started1_future.wait();
    started2_future.wait();

    vth::once_vthread cancelled;
    cxx14::future<int> cancelled_future = cancelled.post(return_thirteen());
    cancelled.cancel();
    CHECK(cancelled.is_submitted());
    CHECK(!cancelled.is_completed());

    gate1.set_value();
    gate2.set_value();
    blocker1.wait();
    blocker2.wait();
    cancelled.wait();

    bool broken = false;
    try {
        (void)cancelled_future.get();
    } catch (const cxx14::future_error&) {
        broken = true;
    }
    CHECK(broken);

    vth::once_vthread closed_once;
    closed_once.close();
    vth::try_post_result<void> closed_result =
        closed_once.try_post(empty_call());
    CHECK(closed_result.status == vth::post_status::rejected_closed);
    closed_once.wait();

    vth::once_vthread canceled_once;
    canceled_once.cancel();
    vth::try_post_result<void> canceled_result =
        canceled_once.try_post(empty_call());
    CHECK(canceled_result.status == vth::post_status::rejected_closed);
    canceled_once.wait();
}

void test_timer_validation_and_control()
{
    bool threw = false;
    try {
        vth::sync_loop_timer invalid(milliseconds(0), empty_call());
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    threw = false;
    try {
        vth::async_loop_timer invalid(milliseconds(0), empty_call());
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    threw = false;
    try {
        vth::once_loop_timer invalid(milliseconds(0), empty_call());
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    cxx14::atomic<int> ticks(0);
    increment_ticks tick;
    tick.ticks = &ticks;
    vth::sync_loop_timer timer(milliseconds(100), tick);
    CHECK(timer.interval() == milliseconds(100));
    timer.set_priority(vth::priority::high);
    CHECK(timer.get_priority() == vth::priority::high);
    CHECK(!timer.is_active());
    CHECK(timer.remaining() == milliseconds(0));

    timer.start();
    CHECK(timer.is_active());
    CHECK(timer.remaining().count() <= 100);

    timer.set_interval(milliseconds(10));
    CHECK(timer.interval() == milliseconds(10));
    CHECK(timer.is_active());

    cxx14::this_thread::sleep_for(milliseconds(60));
    timer.stop();
    CHECK(!timer.is_active());
    CHECK(timer.remaining() == milliseconds(0));

    threw = false;
    try {
        timer.set_interval(milliseconds(0));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    threw = false;
    try {
        timer.start(milliseconds(0));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    timer.start(milliseconds(10));
    CHECK(timer.is_active());
    ticks_at_least two;
    two.ticks = &ticks;
    two.value = 2;
    CHECK(wait_for(two));
    timer.stop();
    timer.set_interval(milliseconds(20));
    CHECK(timer.interval() == milliseconds(20));
    timer.start();
    CHECK(timer.is_active());
    timer.stop();
}

void test_once_and_async_timers()
{
    cxx14::atomic<int> once_ticks(0);
    {
        increment_once_ticks tick;
        tick.ticks = &once_ticks;
        vth::once_loop_timer timer(milliseconds(10), tick);
        timer.start();
        ticks_at_least one;
        one.ticks = &once_ticks;
        one.value = 1;
        CHECK(wait_for(one));
        CHECK(!timer.is_active());
        timer.start();
        one.value = 2;
        CHECK(wait_for(one));
        timer.stop();
    }

    cxx14::atomic<int> async_ticks(0);
    {
        increment_ticks tick;
        tick.ticks = &async_ticks;
        vth::async_loop_timer timer(milliseconds(10), tick);
        timer.start();
        ticks_at_least two;
        two.ticks = &async_ticks;
        two.value = 2;
        CHECK(wait_for(two));
        timer.stop();
    }
}

struct move_only_tick
{
    typedef void result_type;
    cxx14::unique_ptr<int> value;
    cxx14::atomic<int>* ticks;

    move_only_tick(int v, cxx14::atomic<int>* t) : value(new int(v)), ticks(t)
    {
    }

    move_only_tick(const cxx14::tag<move_only_tick>& other)
        : value(cxx14::move(other.get().value)), ticks(other.get().ticks)
    {
    }

    void operator()() const { ticks->fetch_add(*value); }

private:
    move_only_tick(const move_only_tick&);
    move_only_tick& operator=(const move_only_tick&);
};

void test_move_only_timer_callback()
{
    cxx14::atomic<int> ticks(0);
    move_only_tick tick(1, &ticks);
    {
        vth::sync_loop_timer timer(milliseconds(10), cxx14::move(tick));
        timer.start();
        ticks_at_least one;
        one.ticks = &ticks;
        one.value = 1;
        CHECK(wait_for(one));
        timer.stop();
    }
}

void test_on_error()
{
    const int before = global_errors.load();
    vth::sync_loop_timer timer(milliseconds(5), throw_timer_error());
    timer.start();
    errors_above above;
    above.value = before;
    CHECK(wait_for(above));
    timer.stop();
}

void test_shutdown_branches()
{
    vth::sync_loop_timer late_timer(milliseconds(1000), empty_call());
    vth::sync_vthread late_vthread;

    vth::shutdown();

    CHECK(!late_timer.is_active());
    CHECK(late_timer.remaining() == milliseconds(0));
    late_timer.start();
    CHECK(!late_timer.is_active());
    late_timer.start(milliseconds(10));
    CHECK(!late_timer.is_active());
    late_timer.set_interval(milliseconds(10));
    CHECK(!late_timer.is_active());
    late_timer.stop();

    vth::try_post_result<void> rejected = late_vthread.try_post(empty_call());
    CHECK(rejected.status == vth::post_status::rejected_closed);

    bool threw = false;
    try {
        late_vthread.post(empty_call());
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
    late_vthread.wait();

    vth::once_vthread late_once;
    vth::try_post_result<void> late_once_result =
        late_once.try_post(empty_call());
    CHECK(late_once_result.status == vth::post_status::rejected_closed);
    late_once.wait();

    vth::shutdown();

    threw = false;
    try {
        vth::init(vth::runtime_options());
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
}

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    global_error_counter on_error;
    options.on_error = on_error;

    vth::init(options);
    bool threw = false;
    try {
        vth::init(options);
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);

    test_try_post_result_and_priority();
    test_invalid_construction();
    test_vthread_submission();
    test_extra_arities_and_guard();
    test_enqueue_failures();
    test_construction_failures();
    test_sync_cancel();
    test_async_cancel();
    test_once();
    test_timer_validation_and_control();
    test_once_and_async_timers();
    test_move_only_timer_callback();
    test_on_error();
    test_shutdown_branches();

    if (failures != 0) {
        std::cerr << failures << " unit checks failed" << std::endl;
        return 1;
    }

    std::cout << "unit tests passed" << std::endl;
    return 0;
}
