# C++98 移植说明（port/cxx98）

本分支把 vthread 从 C++14 移植为 **C++98**，并使用同仓 `cxx14-on-cxx98`
（`<cxx14/...>`）的等效实现替代标准设施。原 C++14 实现保留在 `main`。

## 1. 依赖与构建

- 编译器：GCC/Clang 的 `-std=c++98`；严格档验证使用
  `-std=c++98 -pedantic-errors` + 项目 warning 集 + `-Werror`。
- cxx14 头目录：`-DVTHREAD_CXX14_INCLUDE_DIR=...`，默认
  `../cxx14-on-cxx98/include`；以 `-isystem` 引入。
- CMake：`CMAKE_CXX_STANDARD 98`；`Threads::Threads`。
- 单核约束：构建 `-j1`、`ctest -j1`（测试仍保留 `PROCESSORS 1`/affinity）。

## 2. 设施映射

| 原 C++14 | 移植后 C++98 |
|---|---|
| `std::chrono`（steady_clock/milliseconds/duration_cast/time_point） | `cxx14::chrono` |
| `std::thread` / `this_thread::sleep_for` / `hardware_concurrency` | `cxx14::thread` / `cxx14::this_thread` |
| `std::mutex` / `recursive` / `unique_lock` / `lock_guard` | `cxx14::` 同名 |
| `std::condition_variable`（wait(pred)/wait_until） | `cxx14::condition_variable` |
| `std::atomic<T>` + memory_order | `cxx14::atomic<int/bool>`（统一 seq_cst，无 memory_order 参数） |
| `std::future/promise/future_error/future_status` | `cxx14::` 同名 |
| `std::exception_ptr/current_exception/rethrow_exception` | `cxx14::` 同名 |
| `std::shared_ptr/weak_ptr/unique_ptr/make_shared` | `cxx14::` 同名（unique_ptr/shared_ptr 用 tag 移动） |
| `std::function` | `cxx14::function` |
| `std::invoke/result_of/mem_fn/ref` | `cxx14::` 同名 |
| `std::deque/vector/array/priority_queue`、`std::remove_if/max` | `cxx14::` 同名 |
| `std::size_t/uint64_t` | `cxx14::size_t/cxx14::uint64_t`（`<cxx14/cstddef.hpp>`/`<cxx14/cstdint.hpp>`） |
| `std::string`、iostream、`std::logic_error/invalid_argument/runtime_error`、`std::terminate`、`<cstdlib>/<stdexcept>` | **保留宿主 std**（C 类缺口，本库不提供等效件） |

## 3. 语言特性替换

| C++14 | C++98 方案 |
|---|---|
| `enum class priority/priority_policy/post_status` | `struct priority { enum value {...}; };` 等；`vth::priority::low` 调用写法不变，类型写作 `priority::value` |
| lambda（含引用/move 捕获） | 具名 functor：引用捕获→指针/引用成员；move-only 捕获→`cxx14::unique_ptr` + `tag` 构造 |
| 变参模板 `post(F&&, Args&&...)` | **0~4 元固定重载**（copy 全组合 + move-only callable 0 元 + move-only 实参 1 元） |
| 完美转发 `std::forward` | 复制重载 / `const cxx14::tag<T>&` 重载 |
| `std::packaged_task` + `tuple/index_sequence/apply` | `shared_ptr<promise<R>>` + `runner`/`promise_setter`（`void`/引用/值分别处理） |
| `std::decay_t`/`invoke_result_t`/`decltype` | `cxx14::result_of<F(A1...)>`（C++98 TR1 口径：functor 必须提供 `result_type`） |
| range-for、`auto`、`nullptr`、`=delete/=default`、`override/final`、`noexcept` | 下标循环、显式类型、`static_cast<...*>(0)`、private 声明、无异常规格；枚举作用域模拟 |
| `std::array`、初始化列表 | `cxx14::array`、构造式初始化 |

## 4. API 形态与已登记差异

1. **元数上限**：`post/try_post` 支持 0~4 元（原变参无限）；超出元数属 C++98 语言边界。
2. **move-only 支持面**：0 元 move-only callable 与 1 元 move-only 实参（tag 形态）
   支持；其余组合要求可复制。move 实参的 callable 需提供 `result_type`，并以
   `const cxx14::tag<A1>&` 接收实参。
3. **functor 约束**：C++98 无 `decltype`，`cxx14::result_of` 要求 callable 提供
   `result_type`（函数指针/成员指针由类型推导，不受此限）。
4. **复制时机**：按值传参使 callable/实参在 `reserve` 前完成复制；因此
   `try_post` 的“拒绝前不复制”语义弱化为“拒绝前可能已复制一次”，属 B 类边界
   （见单元测试 `test_construction_failures`）。
5. **原子语义**：cxx14 atomic 统一 seq_cst，无 memory_order 参数；原 acquire/release
   使用点按更强语义处理。
6. **move-only 返回值**：`future<move-only>` 未提供（promise 的 `set_value` 需
   const&/tag 形态）；任务结果需可复制或返回引用。原 `test_futures` 的
   `unique_ptr` 返回值用例改为引用/可复制结果，见测试差异说明。
7. **移动任务**：`detail::task` 用 `unique_ptr<base>` + `tag` 移动/赋值；不可复制。
8. **异常类型**：库继续抛宿主 `std::logic_error/invalid_argument/runtime_error`；
   future 取消产生 `cxx14::future_error`（测试相应调整 catch 类型）。

## 5. 验证证据（本机，单核串行）

- 编译器：GCC 15.2 / Clang 22.1；`-std=c++98 -pedantic-errors` + 项目完整
  warning 集 + `-Werror`：库、9 个测试、4 个示例 **0 error / 0 warning**。
- `ctest -j1`：**9/9 通过**（unit 2 + integration 7）。
- 4 个示例：输出与原语义一致（sum=204、事件流水线、定时器采样、背压）。
- ASan+UBSan：9/9 通过（本机需 `ASAN_OPTIONS=verify_asan_link_order=0`）。
- 公开 API 行覆盖率：**298/298 (100.00%)**（`tools/check_public_api_coverage.py`）。
- 原 C++14 `main` 分支保持不变，便于对照回归。

## 6. 复现命令

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DVTHREAD_CXX14_INCLUDE_DIR=../cxx14-on-cxx98/include
cmake --build build -j1
ctest --test-dir build -j1 --output-on-failure
bash tools/run_coverage_single_core.sh
```
