#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

if ! command -v taskset >/dev/null 2>&1; then
    echo "需要 taskset 将测试固定到单核运行" >&2
    exit 1
fi

cmake -S . -B build-cov \
    -DCMAKE_BUILD_TYPE=Debug \
    -DVTHREAD_ENABLE_COVERAGE=ON
cmake --build build-cov

# 只使用 1 个 CPU 核心，并且串行执行测试，禁止测试并行。
taskset -c 0 ctest --test-dir build-cov -j1 --output-on-failure

python3 tools/check_public_api_coverage.py build-cov
