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
        (40, 60),    # vthread 构造函数
        (62, 71),    # ~vthread
        (130, 135),  # close
        (137, 149),  # cancel
        (151, 157),  # wait
        (159, 163),  # capacity
        (165, 169),  # try_watermark
        (171, 175),  # pending
        (177, 187),  # sync_vthread 构造函数
        (383, 387),  # async_vthread 构造函数
        (404, 407),  # once_vthread 构造函数
        (482, 486),  # is_submitted
        (488, 492),  # is_completed
    ],
    "src/timer.cpp": [
        (113, 121),  # timer 构造函数
        (123, 131),  # ~timer
        (133, 162),  # set_interval
        (164, 168),  # interval
        (170, 173),  # set_priority
        (175, 178),  # get_priority
        (180, 195),  # start
        (197, 215),  # start(duration)
        (217, 222),  # stop
        (224, 232),  # is_active
        (234, 253),  # remaining
        (272, 277),  # sync_timer 构造函数
        (279, 282),  # async_timer 构造函数
        (284, 287),  # once_timer 构造函数
    ],
    "src/runtime.cpp": [
        (213, 216),  # init
        (218, 221),  # shutdown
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
        header_path = repo / header
        header_lines = (header_path.read_text(encoding="utf-8").splitlines()
                        if header_path.exists() else [])
        for number, executed in sorted(lines.get(header, {}).items()):
            text = header_lines[number - 1].strip() \
                if 0 < number <= len(header_lines) else ""
            # 结构行（单独的花括号/空行）不计入公开 API 行覆盖统计。
            if text in ("", "{", "}", "};"):
                continue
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
