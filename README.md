# vthread

C++14 的逻辑执行上下文与定时器组件，线程池完全隐藏在实现内部。

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build -j1 --output-on-failure
```

严格告警和 C++14 已由 CMake 强制开启。诊断构建：

```bash
# AddressSanitizer + UndefinedBehaviorSanitizer
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DVTHREAD_SANITIZE_ADDRESS=ON
cmake --build build-asan -j
ctest --test-dir build-asan -j1 --output-on-failure

# ThreadSanitizer
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DVTHREAD_SANITIZE_THREAD=ON
cmake --build build-tsan -j
ctest --test-dir build-tsan -j1 --output-on-failure

# gcov
cmake -S . -B build-cov -DCMAKE_BUILD_TYPE=Debug -DVTHREAD_ENABLE_COVERAGE=ON
cmake --build build-cov -j
ctest --test-dir build-cov -j1 --output-on-failure
```

## 快速使用

```cpp
#include <vthread/timer.hpp>
#include <vthread/vthread.hpp>

#include <chrono>
#include <iostream>

int main()
{
    vth::runtime_options options;
    options.worker_count = 2;
    options.on_error = [](std::exception_ptr) {
        // 记录异常；默认是 std::terminate
    };
    vth::init(options);

    {
        vth::sync_vthread worker;
        auto future = worker.post([] { return 42; });
        std::cout << future.get() << std::endl;

        vth::sync_loop_timer timer(
            std::chrono::milliseconds(100),
            [] { /* 周期任务 */ });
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
错误回调、构造失败回滚和默认运行时；集成测试覆盖串行/并行执行、背压、
关闭/取消唤醒阻塞生产者、三种优先级策略、周期/单次/异步定时器、重叠回调、
timer 析构等待和关停。

## 公开 API 行覆盖率

公开 API 行覆盖率由脚本检查，统计范围是公开头文件和公开成员函数/构造函数
的源码行，不统计 detail 内部实现。

```bash
bash tools/run_coverage_single_core.sh
```

脚本会：

1. 使用 `VTHREAD_ENABLE_COVERAGE=ON` 构建；
2. 通过 `taskset -c 0` 固定单核；
3. 使用 `ctest -j1` 串行运行测试；
4. 执行 `gcov` 并检查公开 API 行覆盖率必须为 100%。

当前结果：

```text
公开 API 行覆盖率：223/223 (100.00%)
```

## 文档

```bash
doxygen Doxyfile
# 输出 docs/doxygen/index.html
```

## 要点

- `vthread`：`sync_vthread` 串行 FIFO，`async_vthread` 直接投递线程池，`once_vthread` 只成功提交一次。
- `post` 是安全提交，达到 `capacity` 会阻塞；`try_post` 达到 `try_watermark` 立即返回拒绝状态。
- 任务结果和异常通过 `std::future` 返回；丢弃 future 等于丢弃结果和异常。
- `sync_timer` 忙则丢拍，`async_timer` 允许重叠，`once_timer` 每次 `start()` 触发一次。
- 优先级是 vthread/timer 的属性，支持 `strict`、`weighted`、`aging` 三种池级策略。
- 实现只使用 C++14 标准库，不依赖 POSIX、GNU 或其他平台扩展。
- 所有 vthread/timer 共享一个隐藏线程池；销毁对象或 `shutdown` 前不要并发提交。
- `shutdown` 是终止性操作，会等待线程退出；不要在池 worker、timer 回调或正在等待的任务里调用它。
- 不要在池 worker、timer 回调或已满的同一 `sync_vthread` 内安全 `post` 自身，避免阻塞死锁。

## 目录

```text
include/vthread/   公开头文件
src/               实现
tests/             单元测试与集成测试
examples/          教学示例
docs/              设计文档
```
