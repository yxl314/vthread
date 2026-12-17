# vthread（C++98 实现）

C++98 的逻辑执行上下文与定时器组件，线程池完全隐藏在实现内部。

本仓库以 **C++98 为基础实现**：不使用 C++11 及以上的语言特性，标准设施使用
`cxx14-on-cxx98` **1.1.0** 的纯 C++98 等效实现（`<cxx14/...>`）。
依赖集成、版本约束与 API 边界见 [docs/CXX14_INTEGRATION.md](docs/CXX14_INTEGRATION.md)。

## 依赖

- C++98 编译器（GCC/Clang；严格档 `-std=c++98 -pedantic-errors ...` 已验证）。
- `cxx14-on-cxx98` **>= 1.1.0** 头文件库（默认取同级目录
  `../cxx14-on-cxx98/include`，也可用 `-DVTHREAD_CXX14_INCLUDE_DIR=...` 指定）。
- `Threads::Threads`（POSIX 线程）。

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j1
ctest --test-dir build -j1 --output-on-failure
```

严格告警和 C++98 标准已由 CMake 强制开启（`CXX_STANDARD 98` + 项目 warning 集
+ `-Werror`；cxx14 头以 `-isystem` 引入）。诊断构建：

```bash
# AddressSanitizer + UndefinedBehaviorSanitizer
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DVTHREAD_SANITIZE_ADDRESS=ON
cmake --build build-asan -j1
ASAN_OPTIONS=verify_asan_link_order=0 ctest --test-dir build-asan -j1 --output-on-failure

# ThreadSanitizer
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DVTHREAD_SANITIZE_THREAD=ON
cmake --build build-tsan -j1
ctest --test-dir build-tsan -j1 --output-on-failure

# gcov（单核串行）
bash tools/run_coverage_single_core.sh
```

> 本机环境注入了预加载库，ASan 需 `ASAN_OPTIONS=verify_asan_link_order=0`；
> 这是环境限制，不影响被测代码。

## 快速使用（C++98）

C++98 没有 lambda，回调写成带 `result_type` 的 functor；`post` 支持 0~4 元
实参；move-only 回调/实参使用 `cxx14::tag` 形态。

```cpp
#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <cxx14/chrono/chrono.hpp>
#include <iostream>

struct return_42
{
    typedef int result_type;
    int operator()() const { return 42; }
};

struct on_error
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const {}
};

struct tick
{
    typedef void result_type;
    cxx14::atomic<int>* count;
    void operator()() const { count->fetch_add(1); }
};

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    options.on_error = on_error();
    vth::init(options);

    {
        vth::sync_vthread worker;
        cxx14::future<int> future = worker.post(return_42());
        std::cout << future.get() << std::endl;

        cxx14::atomic<int> ticks(0);
        tick body;
        body.count = &ticks;
        vth::sync_loop_timer timer(
            cxx14::chrono::milliseconds(100), body);
        timer.start();
        // timer 仍在作用域内，析构时会等待正在执行的回调
    }

    vth::shutdown();
}
```

## 示例

`examples/` 提供四个可运行的教学示例：

```bash
./build/examples/vthread_example_futures
./build/examples/vthread_example_pipeline
./build/examples/vthread_example_timers
./build/examples/vthread_example_backpressure
```

详见 [examples/README.md](examples/README.md)。

## 测试

测试分为 `unit` 和 `integration` 两组：

```bash
ctest --test-dir build -j1 --output-on-failure -L unit
ctest --test-dir build -j1 --output-on-failure -L integration
```

每个测试都设置了 `PROCESSORS 1` 和 `PROCESSOR_AFFINITY TRUE`；配合 `-j1`
保证测试串行执行并只使用一个 CPU 核心。

单元测试覆盖公开接口的提交、拒绝、关闭、取消、一次性状态、定时器控制、
错误回调、构造失败回滚、move-only 形态与默认运行时；集成测试覆盖串行/并行执行、
背压、关闭/取消唤醒阻塞生产者、三种优先级策略、周期/单次/异步定时器、
重叠回调、timer 析构等待和关停。

## 公开 API 行覆盖率

公开 API 行覆盖率由脚本检查，统计范围是公开头文件和公开成员函数/构造函数
的源码行，不统计 detail 内部实现。脚本用 `taskset` 固定单核并串行运行测试。

```text
公开 API 行覆盖率：298/298 (100.00%)
```

## 要点

- `vthread`：`sync_vthread` 串行 FIFO，`async_vthread` 直接投递线程池，`once_vthread` 只成功提交一次。
- `post` 是安全提交，达到 `capacity` 会阻塞；`try_post` 达到 `try_watermark` 立即返回拒绝状态。
- 任务结果和异常通过 `cxx14::future` 返回；丢弃 future 等于丢弃结果和异常。
- `sync_timer` 忙则丢拍，`async_timer` 允许重叠，`once_timer` 每次 `start()` 触发一次。
- 优先级是 vthread/timer 的属性，支持 `strict`、`weighted`、`aging` 三种池级策略。
- 实现只使用 C++98 与本仓 cxx14 等效件，不依赖 POSIX、GNU 或其他平台扩展；
  线程/同步/chrono/智能指针等均来自 cxx14。
- 所有 vthread/timer 共享一个隐藏线程池；runtime 在首次实际使用时惰性启动，允许先构造对象再 `init()`。
- `shutdown` 是终止性操作，所有并发调用者都会等待线程退出；不要在池 worker、timer 回调或正在等待的任务里调用它，运行时会以 `logic_error` 拒绝这种自关闭。
- 不要在池 worker、timer 回调或已满的同一 `sync_vthread` 内安全 `post` 自身，避免阻塞死锁。

## 已知边界

- `wait_for` 提供等待超时；全局 `shutdown` 仍是终止性操作，不提供超时。
- `async_timer` 允许回调重叠，慢回调下没有内建 in-flight 上限。
- 普通任务异常由 future 承载；丢弃 future 即丢弃异常，`on_error` 只覆盖 timer/scheduler 异常。
- vthread/timer 句柄不可移动；需要共享时使用堆分配 + 智能指针。
- `sync_timer`/`async_timer`/`once_timer` 构造受保护，请直接使用 `sync_loop_timer`/`async_loop_timer`/`once_loop_timer`。

## 目录

```text
include/vthread/   公开头文件
src/               实现
tests/             单元测试与集成测试
examples/          教学示例
docs/              设计文档与 cxx14 集成说明
```
