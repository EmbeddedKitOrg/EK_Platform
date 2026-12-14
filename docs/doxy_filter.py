#!/usr/bin/env python3
"""Doxygen INPUT_FILTER: 自动将 include/ek/<mod>/<name>.h 的内容归入对应子模块组。

完全零侵入头文件源码：在 include guard (#define EK_..._H) 之后注入
`/** @addtogroup ek_<mod>_<name> @{ */`，并在最后一个 `#endif` 之前注入
`/** @} */`，使文件中的所有结构体、宏、枚举和函数自动按模块分级展示。
"""

import os
import re
import sys

INCLUDE_GUARD_DEF_RE = re.compile(r"^\s*#\s*define\s+EK_[A-Z0-9_]+_H\b")
ENDIF_RE = re.compile(r"^\s*#\s*endif\b")


def filter_header(path: str) -> None:
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        lines = f.readlines()

    norm = path.replace("\\", "/")
    marker = "/include/ek/"
    idx = norm.find(marker)
    if idx < 0 or not norm.endswith(".h"):
        sys.stdout.writelines(lines)
        return

    rel = norm[idx + len(marker) :]
    parts = rel[:-2].split("/")
    if len(parts) != 2:
        sys.stdout.writelines(lines)
        return

    group_id = f"ek_{parts[0]}_{parts[1]}"

    def_idx = -1
    for i, line in enumerate(lines):
        if INCLUDE_GUARD_DEF_RE.match(line):
            def_idx = i
            break

    endif_idx = -1
    for i in range(len(lines) - 1, -1, -1):
        if ENDIF_RE.match(lines[i]):
            endif_idx = i
            break

    if def_idx < 0 or endif_idx <= def_idx:
        sys.stdout.writelines(lines)
        return

    out = []
    for i, line in enumerate(lines):
        if i == endif_idx:
            out.append("/** @} */\n")
        out.append(line)
        if i == def_idx:
            out.append(f"/** @addtogroup {group_id}\n *  @{{\n */\n")

    sys.stdout.writelines(out)


if __name__ == "__main__":
    if len(sys.argv) >= 2 and os.path.isfile(sys.argv[1]):
        filter_header(sys.argv[1])
