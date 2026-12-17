# 示例

这些程序用于演示 vthread/timer 的典型用法，不是测试。每个示例都可以独立运行。
（以 C++98 为基础实现，标准设施由 cxx14-on-cxx98 1.1.0 提供；回调为带 `result_type` 的 functor。）

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j1
```

示例程序位于 `build/examples/`：

```bash
./build/examples/vthread_example_futures
./build/examples/vthread_example_pipeline
./build/examples/vthread_example_timers
./build/examples/vthread_example_backpressure
```

## 01_futures

演示：

- `async_vthread` 并行执行 CPU 任务；
- `post()` 返回 `cxx14::future`，用 `get()` 收集结果（C++98 回调为 functor）；
- `sync_vthread` 串行聚合结果；
- `once_vthread` 只允许一次总结提交，第二次 `try_post()` 被拒绝。

预期输出：

```text
sum of squares 1..8 = 204
once summary = 204
second once submission accepted? no
```

## 02_serial_pipeline

演示：

- `sync_vthread` 的 FIFO 串行语义；
- 有界容量和 `try_post()` 可选任务；
- `close()` 后新提交返回 `rejected_closed`；
- `wait()` 等待已接受任务完成。

预期输出：

```text
serial events: 0 1 2 3 4 5 6 7 8 9
optional event accepted? yes
after close, rejected_closed? yes
```

## 03_timers

演示：

- `sync_loop_timer` 周期采样，忙时丢拍；
- `async_loop_timer` 允许回调重叠；
- `once_loop_timer` 一次性超时；
- `stop()` 停止后检查 `is_active()`；
- timer 析构时等待正在执行的回调。

预期输出（计数会随调度略有浮动）：

```text
samples = 6
processed units = 42
timeout fired = 1
one-shot still active? no
```

## 04_backpressure

演示：

- `capacity` 满时安全 `post()` 阻塞生产者；
- `try_watermark` 处 `try_post()` 立即返回 `rejected_full`；
- 释放容量后阻塞的生产者继续执行；
- `wait()` 等待全部已接受任务完成。

预期输出：

```text
try_post at watermark: rejected_full
safe post blocked at capacity? yes
second task completed? yes
```

## 注意

- 示例在 `main()` 开头调用 `vth::init()`，结束时调用 `vth::shutdown()`。
- 所有 vthread/timer 对象都在 `shutdown()` 之前析构。
- 回调中不要销毁拥有该 scheduler 的对象，也不要在池 worker 或 timer 回调中调用 `shutdown()`。
