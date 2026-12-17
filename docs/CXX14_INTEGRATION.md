# cxx14-on-cxx98 1.1.0 集成说明

> 本项目以 **C++98 为基础实现**，不使用 C++11/14 语言特性。
> 标准设施由 `cxx14-on-cxx98` **1.1.0** 提供；本文说明依赖接入、可用设施与 C++98 边界。

## 1. 依赖与构建

- 编译器：GCC/Clang 的 `-std=c++98 -pedantic-errors`，项目 warning 集 + `-Werror`。
- cxx14 头目录：默认同级 `../cxx14-on-cxx98/include`，可用
  `-DVTHREAD_CXX14_INCLUDE_DIR=...` 覆盖，以 `-isystem` 引入。
- 最低版本：`CXX14_VERSION >= 10100`；`detail/compat.hpp` 中编译期检查，旧版本直接报错。
- CMake：`CMAKE_CXX_STANDARD 98`、`Threads::Threads`。
- 测试按单核串行执行：构建 `-j1`、`ctest -j1`；测试注册 `PROCESSORS 1` 和 CPU affinity。

## 2. 使用的 cxx14 设施

| 设施 | 本实现使用 |
|---|---|
| 时间 | `cxx14::chrono` 的 `steady_clock`、`milliseconds`、`duration_cast`、`time_point` |
| 线程 | `cxx14::thread`、`this_thread::sleep_for`、`hardware_concurrency` |
| 同步 | `cxx14::mutex`、`recursive_mutex`、`unique_lock`、`lock_guard`、`condition_variable` |
| 原子 | `cxx14::atomic<int/bool>`，统一 `seq_cst` |
| future/promise | `cxx14::future`、`promise`、`future_error`、`future_status` |
| 异常 | `cxx14::exception_ptr`、`current_exception`、`rethrow_exception` |
| 智能指针 | `cxx14::shared_ptr`、`weak_ptr`、`unique_ptr`、`make_shared` |
| 函数对象 | `cxx14::function`、`invoke`、`result_of`、`mem_fn`、`ref` |
| 容器/算法 | `cxx14::deque`、`vector`、`array`、`priority_queue`、`remove_if`、`max` |
| 定宽类型 | `cxx14::size_t`、`cxx14::uint64_t` |

宿主 `std` 仅保留 cxx14 不提供的 C 类设施：`std::string`、iostream、
`std::logic_error` / `invalid_argument` / `runtime_error`、`std::terminate`、
`<cstdlib>` / `<stdexcept>`。

## 3. C++98 API 边界

1. **参数元数**：`post` / `try_post` 提供 0~4 元固定重载；不支持无限变参。
2. **callable 约束**：C++98 无 `decltype`，`cxx14::result_of` 要求 callable 提供
   `result_type`；函数指针/成员指针不受此限制。
3. **move-only 支持面**：支持 0 元 move-only callable 和 1 元 move-only 实参
   （`cxx14::tag` 形态）；其余组合要求可复制。
4. **future 移动**：`cxx14::future` 拷贝赋值被封印；从 `get_future()` 取出后必须
   先落命名变量，再 tag 移动：
   ```cpp
   cxx14::future<R> tmp = pr->get_future();
   fut = cxx14::move(tmp);
   ```
   不能对临时量直接 `cxx14::move(...)`。
5. **future 容器**：`cxx14::vector<cxx14::future<R> >` 的插入同样需要命名临时量：
   ```cpp
   cxx14::future<R> tmp = vt.post(f);
   results.push_back(cxx14::move(tmp));
   ```
6. **原子语义**：统一 `seq_cst`，无 memory_order 参数。
7. **move-only 返回值**：`future<move-only>` 未提供；任务结果需可复制或返回引用。
8. **异常类型**：库抛宿主 `std::logic_error` / `invalid_argument` / `runtime_error`；
   future 取消产生 `cxx14::future_error`。

## 4. 验证

- GCC 15.2 / Clang 22.1；`-std=c++98 -pedantic-errors` + 项目 warning 集 + `-Werror`：
  库、9 个测试、4 个示例 0 error / 0 warning。
- `ctest -j1`：**9/9 通过**。
- 4 个示例运行通过。
- ASan+UBSan：9/9 通过（本机需 `ASAN_OPTIONS=verify_asan_link_order=0`）。

## 5. 构建命令

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DVTHREAD_CXX14_INCLUDE_DIR=../cxx14-on-cxx98/include
cmake --build build -j1
ctest --test-dir build -j1 --output-on-failure
```
