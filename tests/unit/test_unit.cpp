#include <vthread/detail/task.hpp>
#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

int failures = 0;
std::atomic<int> global_errors{0};

#define CHECK(expr)                                                         \
    do {                                                                    \
        if (!(expr)) {                                                      \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "       \
                      << #expr << std::endl;                                \
            ++failures;                                                     \
        }                                                                   \
    } while (false)

using namespace std::chrono;

struct foo {
    int bar(int value) const { return value + 1; }
};

struct throwing_callable {
    throwing_callable() = default;
    throwing_callable(const throwing_callable&)
    {
        throw std::runtime_error("copy failure");
    }
    throwing_callable(throwing_callable&&)
    {
        throw std::runtime_error("move failure");
    }
    void operator()() const {}
};

template <class Predicate>
bool wait_for(Predicate predicate, milliseconds timeout = milliseconds(2000))
{
    const auto deadline = steady_clock::now() + timeout;
    while (steady_clock::now() < deadline) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(milliseconds(5));
    }
    return predicate();
}

void test_try_post_result_and_priority()
{
    vth::sync_vthread vt(vth::priority::low, 2, 1);
    CHECK(vt.get_priority() == vth::priority::low);
    vt.set_priority(vth::priority::high);
    CHECK(vt.get_priority() == vth::priority::high);
    CHECK(vt.capacity() == 2);
    CHECK(vt.try_watermark() == 1);
    CHECK(vt.pending() == 0);

    auto accepted = vt.try_post([] { return 1; });
    CHECK(static_cast<bool>(accepted));
    CHECK(accepted.future.get() == 1);
    vt.wait();

    std::promise<void> gate;
    std::future<void> gate_future = gate.get_future();
    vt.post([&gate_future] { gate_future.wait(); });

    auto rejected = vt.try_post([] {});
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

    auto void_future = vt.post([] {});
    void_future.get();

    auto int_future = vt.post([] { return 42; });
    CHECK(int_future.get() == 42);

    auto string_future = vt.post([] { return std::string("text"); });
    CHECK(string_future.get() == "text");

    int referenced = 0;
    auto ref_future = vt.post([&]() -> int& { return referenced; });
    ref_future.get() = 3;
    CHECK(referenced == 3);

    int argument = 0;
    auto ref_argument = vt.post([](int& value) { value = 5; },
                                std::ref(argument));
    ref_argument.get();
    CHECK(argument == 5);

    auto moved_argument = vt.post(
        [](std::unique_ptr<int> value) { return *value; },
        std::unique_ptr<int>(new int(7)));
    CHECK(moved_argument.get() == 7);

    foo object;
    auto member = vt.post(&foo::bar, &object, 9);
    CHECK(member.get() == 10);

    auto throwing = vt.post([]() -> int {
        throw std::runtime_error("expected");
    });
    bool caught = false;
    try {
        (void)throwing.get();
    } catch (const std::runtime_error&) {
        caught = true;
    }
    CHECK(caught);

    vt.wait();
}


class failing_vthread : public vth::vthread {
public:
    failing_vthread() : vth::vthread(vth::priority::normal, 1, 1) {}

protected:
    bool enqueue(vth::detail::task) override { return false; }
};

class throwing_vthread : public vth::vthread {
public:
    throwing_vthread() : vth::vthread(vth::priority::normal, 1, 1) {}

protected:
    bool enqueue(vth::detail::task) override
    {
        throw std::runtime_error("enqueue failure");
    }
};

void test_enqueue_failures()
{
    failing_vthread failing;
    bool threw = false;
    try {
        failing.post([] {});
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
    failing.wait();

    auto rejected = failing.try_post([] {});
    CHECK(rejected.status == vth::post_status::rejected_closed);
    CHECK(!rejected.future.valid());
    failing.wait();

    throwing_vthread throwing;
    threw = false;
    try {
        throwing.post([] {});
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    throwing.wait();

    threw = false;
    try {
        (void)throwing.try_post([] {});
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

    auto retry = once.post([] { return 5; });
    CHECK(retry.get() == 5);
    once.wait();
    CHECK(once.is_submitted());
    CHECK(once.is_completed());
}

void test_sync_cancel()
{
    vth::sync_vthread vt(vth::priority::normal, 2, 2);

    std::promise<void> gate;
    std::future<void> gate_future = gate.get_future();
    std::promise<void> started;
    std::future<void> started_future = started.get_future();

    auto running = vt.post([&started, &gate_future] {
        started.set_value();
        gate_future.wait();
        return 1;
    });
    started_future.wait();
    auto queued = vt.post([] { return 2; });

    vt.cancel();
    gate.set_value();

    CHECK(running.get() == 1);
    bool broken = false;
    try {
        (void)queued.get();
    } catch (const std::future_error&) {
        broken = true;
    }
    CHECK(broken);

    bool threw = false;
    try {
        vt.post([] {});
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);

    auto rejected = vt.try_post([] {});
    CHECK(rejected.status == vth::post_status::rejected_closed);
    vt.wait();
}

void test_async_cancel()
{
    vth::async_vthread first;
    vth::async_vthread second;
    std::promise<void> gate1;
    std::promise<void> gate2;
    std::future<void> gate1_future = gate1.get_future();
    std::future<void> gate2_future = gate2.get_future();
    std::promise<void> started1;
    std::promise<void> started2;
    std::future<void> started1_future = started1.get_future();
    std::future<void> started2_future = started2.get_future();

    first.post([&started1, &gate1_future] {
        started1.set_value();
        gate1_future.wait();
    });
    second.post([&started2, &gate2_future] {
        started2.set_value();
        gate2_future.wait();
    });
    started1_future.wait();
    started2_future.wait();

    vth::async_vthread victim;
    auto cancelled = victim.post([] { return 3; });
    victim.cancel();

    gate1.set_value();
    gate2.set_value();
    first.wait();
    second.wait();
    victim.wait();

    bool broken = false;
    try {
        (void)cancelled.get();
    } catch (const std::future_error&) {
        broken = true;
    }
    CHECK(broken);

    auto rejected = victim.try_post([] {});
    CHECK(rejected.status == vth::post_status::rejected_closed);

    vth::async_vthread closed;
    closed.close();
    auto closed_result = closed.try_post([] {});
    CHECK(closed_result.status == vth::post_status::rejected_closed);
    bool threw = false;
    try {
        closed.post([] {});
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

    auto future = once.post([] { return 11; });
    CHECK(once.is_submitted());
    CHECK(future.get() == 11);
    once.wait();
    CHECK(once.is_completed());

    bool threw = false;
    try {
        once.post([] {});
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);

    auto rejected = once.try_post([] {});
    CHECK(rejected.status == vth::post_status::rejected_used);

    vth::async_vthread blocker1;
    vth::async_vthread blocker2;
    std::promise<void> gate1;
    std::promise<void> gate2;
    std::future<void> gate1_future = gate1.get_future();
    std::future<void> gate2_future = gate2.get_future();
    std::promise<void> started1;
    std::promise<void> started2;
    std::future<void> started1_future = started1.get_future();
    std::future<void> started2_future = started2.get_future();

    blocker1.post([&started1, &gate1_future] {
        started1.set_value();
        gate1_future.wait();
    });
    blocker2.post([&started2, &gate2_future] {
        started2.set_value();
        gate2_future.wait();
    });
    started1_future.wait();
    started2_future.wait();

    vth::once_vthread cancelled;
    auto cancelled_future = cancelled.post([] { return 13; });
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
    } catch (const std::future_error&) {
        broken = true;
    }
    CHECK(broken);

    vth::once_vthread closed_once;
    closed_once.close();
    auto closed_result = closed_once.try_post([] {});
    CHECK(closed_result.status == vth::post_status::rejected_closed);
    closed_once.wait();

    vth::once_vthread canceled_once;
    canceled_once.cancel();
    auto canceled_result = canceled_once.try_post([] {});
    CHECK(canceled_result.status == vth::post_status::rejected_closed);
    canceled_once.wait();
}

void test_timer_validation_and_control()
{
    bool threw = false;
    try {
        vth::sync_loop_timer invalid(milliseconds(0), [] {});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    threw = false;
    try {
        vth::async_loop_timer invalid(milliseconds(0), [] {});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    threw = false;
    try {
        vth::once_loop_timer invalid(milliseconds(0), [] {});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    std::atomic<int> ticks{0};
    vth::sync_loop_timer timer(milliseconds(100),
                               [&ticks] { ticks.fetch_add(1); });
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

    std::this_thread::sleep_for(milliseconds(60));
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
    CHECK(wait_for([&ticks] { return ticks.load() >= 2; }));
    timer.stop();
    timer.set_interval(milliseconds(20));
    CHECK(timer.interval() == milliseconds(20));
    timer.start();
    CHECK(timer.is_active());
    timer.stop();
}

void test_once_and_async_timers()
{
    std::atomic<int> once_ticks{0};
    {
        vth::once_loop_timer timer(milliseconds(10),
                                   [&once_ticks] { once_ticks.fetch_add(1); });
        timer.start();
        CHECK(wait_for([&once_ticks] { return once_ticks.load() >= 1; }));
        CHECK(!timer.is_active());
        timer.start();
        CHECK(wait_for([&once_ticks] { return once_ticks.load() >= 2; }));
        timer.stop();
    }

    std::atomic<int> async_ticks{0};
    {
        vth::async_loop_timer timer(milliseconds(10),
                                    [&async_ticks] { async_ticks.fetch_add(1); });
        timer.start();
        CHECK(wait_for([&async_ticks] { return async_ticks.load() >= 2; }));
        timer.stop();
    }
}

void test_move_only_timer_callback()
{
    std::atomic<int> ticks{0};
    auto value = std::unique_ptr<int>(new int(1));
    {
        vth::sync_loop_timer timer(
            milliseconds(10),
            [value = std::move(value), &ticks] {
                ticks.fetch_add(*value);
            });
        timer.start();
        CHECK(wait_for([&ticks] { return ticks.load() >= 1; }));
        timer.stop();
    }
}

void test_on_error()
{
    const int before = global_errors.load();
    vth::sync_loop_timer timer(milliseconds(5), [] {
        throw std::runtime_error("timer failure");
    });
    timer.start();
    CHECK(wait_for([before] { return global_errors.load() > before; }));
    timer.stop();
}

void test_shutdown_branches()
{
    vth::sync_loop_timer late_timer(milliseconds(1000), [] {});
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

    auto rejected = late_vthread.try_post([] {});
    CHECK(rejected.status == vth::post_status::rejected_closed);

    bool threw = false;
    try {
        late_vthread.post([] {});
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
    late_vthread.wait();

    vth::once_vthread late_once;
    auto late_once_result = late_once.try_post([] {});
    CHECK(late_once_result.status == vth::post_status::rejected_closed);
    late_once.wait();

    vth::shutdown();

    threw = false;
    try {
        vth::init(vth::runtime_options{});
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
    options.on_error = [](std::exception_ptr) {
        global_errors.fetch_add(1);
    };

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
