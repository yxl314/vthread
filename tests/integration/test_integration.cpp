#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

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

struct foo {
    int bar(int value) const
    {
        return value + 1;
    }
};

void test_futures()
{
    vth::sync_vthread vt;

    auto void_future = vt.post([] {});
    void_future.get();

    auto int_future = vt.post([] { return 42; });
    CHECK(int_future.get() == 42);

    auto string_future = vt.post([] { return std::string("hello"); });
    CHECK(string_future.get() == "hello");

    int referenced = 0;
    auto ref_future = vt.post([&]() -> int& { return referenced; });
    ref_future.get() = 7;
    CHECK(referenced == 7);

    auto move_future = vt.post([] {
        return std::unique_ptr<int>(new int(9));
    });
    CHECK(*move_future.get() == 9);

    auto moved_arg = vt.post(
        [](std::unique_ptr<int> value) { return *value; },
        std::unique_ptr<int>(new int(11)));
    CHECK(moved_arg.get() == 11);

    int referenced_arg = 0;
    auto ref_arg = vt.post([](int& value) { value = 13; },
                           std::ref(referenced_arg));
    ref_arg.get();
    CHECK(referenced_arg == 13);

    foo object;
    auto member = vt.post(&foo::bar, &object, 20);
    CHECK(member.get() == 21);

    vt.wait();
}

void test_sync_fifo()
{
    vth::sync_vthread vt;
    std::vector<int> order;

    for (int i = 0; i < 100; ++i) {
        vt.post([&order, i] { order.push_back(i); });
    }
    vt.wait();

    CHECK(order.size() == 100);
    for (int i = 0; i < 100; ++i) {
        CHECK(order[static_cast<std::size_t>(i)] == i);
    }
}

void test_try_watermark()
{
    vth::sync_vthread vt(vth::priority::normal, 2, 1);

    std::promise<void> gate;
    std::future<void> gate_future = gate.get_future();
    vt.post([&gate_future] { gate_future.wait(); });
    CHECK(vt.pending() == 1);

    auto rejected = vt.try_post([] {});
    CHECK(!rejected);
    CHECK(rejected.status == vth::post_status::rejected_full);
    CHECK(!rejected.future.valid());

    gate.set_value();
    vt.wait();

    auto accepted = vt.try_post([] { return 3; });
    CHECK(static_cast<bool>(accepted));
    CHECK(accepted.future.get() == 3);
    vt.wait();
}

void test_once()
{
    vth::once_vthread once;

    auto future = once.post([] { return 17; });
    CHECK(once.is_submitted());
    CHECK(future.get() == 17);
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
    CHECK(!rejected);
    CHECK(rejected.status == vth::post_status::rejected_used);
}


void test_move_only_callable()
{
    vth::sync_vthread vt;
    auto value = std::unique_ptr<int>(new int(21));
    auto future = vt.post([value = std::move(value)] { return *value; });
    CHECK(future.get() == 21);
    vt.wait();
}

void test_backpressure()
{
    vth::sync_vthread vt(vth::priority::normal, 1, 1);

    std::promise<void> gate;
    std::future<void> gate_future = gate.get_future();
    vt.post([&gate_future] { gate_future.wait(); });

    std::atomic<bool> second_started{false};
    std::thread producer([&vt, &second_started] {
        vt.post([&second_started] { second_started.store(true); });
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(!second_started.load());

    gate.set_value();
    producer.join();
    vt.wait();
    CHECK(second_started.load());
}

void test_cancel_pending()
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
        queued.get();
    } catch (const std::future_error&) {
        broken = true;
    }
    CHECK(broken);

    bool rejected = false;
    auto result = vt.try_post([] {});
    CHECK(result.status == vth::post_status::rejected_closed);
    rejected = !result;
    CHECK(rejected);

    vt.wait();
}

void test_async_timer()
{
    std::atomic<int> ticks{0};

    {
        vth::async_loop_timer timer(
            std::chrono::milliseconds(10),
            [&ticks] { ticks.fetch_add(1); });
        timer.start();
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        timer.stop();
    }

    CHECK(ticks.load() >= 2);
}

void test_priority_strict()
{
    std::promise<void> gate;
    std::future<void> gate_future = gate.get_future();

    std::promise<void> blocker_started;
    std::future<void> blocker_started_future = blocker_started.get_future();

    vth::async_vthread blocker;
    blocker.post([&blocker_started, &gate_future] {
        blocker_started.set_value();
        gate_future.wait();
    });
    blocker_started_future.wait();

    std::vector<int> order;
    vth::async_vthread low(vth::priority::low);
    vth::async_vthread normal(vth::priority::normal);
    vth::async_vthread high(vth::priority::high);

    low.post([&order] { order.push_back(0); });
    normal.post([&order] { order.push_back(1); });
    high.post([&order] { order.push_back(2); });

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


void test_close()
{
    vth::sync_vthread vt;
    vt.close();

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

void test_timer_start_interval()
{
    std::atomic<int> ticks{0};

    {
        vth::sync_loop_timer timer(
            std::chrono::seconds(10),
            [&ticks] { ticks.fetch_add(1); });
        timer.start(std::chrono::milliseconds(10));
        CHECK(timer.is_active());
        CHECK(timer.remaining().count() > 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        timer.stop();
        CHECK(!timer.is_active());
    }

    CHECK(ticks.load() >= 2);
}

void test_async()
{
    vth::async_vthread vt;
    std::atomic<int> count{0};

    for (int i = 0; i < 100; ++i) {
        vt.post([&count] { count.fetch_add(1); });
    }
    vt.wait();
    CHECK(count.load() == 100);
}

void test_sync_timer()
{
    std::atomic<int> ticks{0};

    {
        vth::sync_loop_timer timer(
            std::chrono::milliseconds(10),
            [&ticks] { ticks.fetch_add(1); });
        timer.start();
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        timer.stop();
    }

    CHECK(ticks.load() >= 2);
}

void test_once_timer()
{
    std::atomic<int> ticks{0};

    {
        vth::once_loop_timer timer(
            std::chrono::milliseconds(10),
            [&ticks] { ticks.fetch_add(1); });
        timer.start();
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        CHECK(ticks.load() == 1);
        CHECK(!timer.is_active());
    }
}

void test_timer_restart()
{
    std::atomic<int> ticks{0};

    {
        vth::sync_loop_timer timer(
            std::chrono::milliseconds(100),
            [&ticks] { ticks.fetch_add(1); });
        timer.start();
        timer.set_interval(std::chrono::milliseconds(10));
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        timer.stop();
    }

    CHECK(ticks.load() >= 2);
}

} // namespace

int main()
{
    vth::runtime_options options;
    options.worker_count = 1;
    options.policy = vth::priority_policy::strict;
    options.on_error = [](std::exception_ptr) {};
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
