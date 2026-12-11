#!/usr/bin/env python3
"""检查公开 API 的行覆盖率是否为 100%。

只统计公开头文件和公开成员函数/构造函数的实现行，不统计 detail 内部实现。
运行前需要先使用 VTHREAD_ENABLE_COVERAGE=ON 构建并运行测试。
"""

import gzip
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

PUBLIC_HEADERS = {
    "include/vthread/priority.hpp",
    "include/vthread/runtime.hpp",
    "include/vthread/vthread.hpp",
    "include/vthread/timer.hpp",
}

# 公开成员函数/构造函数的源码行范围（含首尾）。
PUBLIC_SOURCE_RANGES = {
    "src/vthread.cpp": [
        (28, 35),    # ~vthread
        (94, 99),    # close
        (101, 113),  # cancel
        (115, 121),  # wait
        (123, 127),  # capacity
        (129, 133),  # try_watermark
        (135, 139),  # pending
        (141, 146),  # sync_vthread 构造函数
        (267, 272),  # async_vthread 构造函数
        (332, 335),  # once_vthread 构造函数
        (387, 391),  # is_submitted
        (393, 396),  # is_completed
    ],
    "src/timer.cpp": [
        (79, 87),    # timer 构造函数
        (89, 95),    # ~timer
        (97, 125),   # set_interval
        (127, 131),  # interval
        (133, 136),  # set_priority
        (138, 141),  # get_priority
        (143, 158),  # start
        (160, 178),  # start(duration)
        (180, 185),  # stop
        (187, 195),  # is_active
        (197, 212),  # remaining
        (232, 242),  # sync_timer 构造函数
        (244, 244),  # ~sync_timer
        (246, 254),  # async_timer 构造函数
        (256, 256),  # ~async_timer
        (258, 262),  # once_timer 构造函数
        (264, 264),  # ~once_timer
    ],
    "src/runtime.cpp": [
        (198, 201),  # init
        (203, 206),  # shutdown
    ],
}


def fail(message: str) -> int:
    print(message, file=sys.stderr)
    return 1


def main() -> int:
    repo = Path(__file__).resolve().parent.parent
    build = Path(sys.argv[1]) if len(sys.argv) > 1 else repo / "build-cov"
    if not build.is_absolute():
        build = (Path.cwd() / build).resolve()

    gcda = sorted(build.rglob("*.gcda"))
    if not gcda:
        return fail(f"在 {build} 下找不到 .gcda，请先运行覆盖率测试")

    gcov = shutil.which("gcov")
    if not gcov:
        return fail("找不到 gcov")

    with tempfile.TemporaryDirectory(prefix="vthread-gcov-") as tmp:
        subprocess.run(
            [gcov, "-j", "-b", "-c", *map(str, gcda)],
            cwd=tmp,
            check=True,
            stdout=subprocess.DEVNULL,
        )

        lines = {}
        for report in Path(tmp).glob("*.gcov.json.gz"):
            with gzip.open(report, "rt", encoding="utf-8") as stream:
                data = json.load(stream)
            for source in data.get("files", []):
                name = source.get("file", "")
                if not name.startswith(str(repo)):
                    continue
                relative = name[len(str(repo)) + 1 :]
                if relative not in PUBLIC_HEADERS and \
                        relative not in PUBLIC_SOURCE_RANGES:
                    continue
                entry = lines.setdefault(relative, {})
                for line in source.get("lines", []):
                    number = int(line["line_number"])
                    entry[number] = entry.get(number, False) or \
                        line.get("count", 0) > 0

    missing = []
    total = 0
    covered = 0
    for header in PUBLIC_HEADERS:
        for number, executed in sorted(lines.get(header, {}).items()):
            total += 1
            if executed:
                covered += 1
            else:
                missing.append(f"{header}:{number}")

    for source, ranges in PUBLIC_SOURCE_RANGES.items():
        source_lines = lines.get(source, {})
        for low, high in ranges:
            for number in range(low, high + 1):
                if number not in source_lines:
                    continue
                total += 1
                if source_lines[number]:
                    covered += 1
                else:
                    missing.append(f"{source}:{number}")

    if total == 0:
        return fail("没有找到公开 API 的覆盖率数据")
    if missing:
        print("公开 API 未覆盖行：", file=sys.stderr)
        for item in missing:
            print(f"  {item}", file=sys.stderr)
        return fail(f"公开 API 行覆盖率不是 100%：{covered}/{total}")

    print(f"公开 API 行覆盖率：{covered}/{total} (100.00%)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
