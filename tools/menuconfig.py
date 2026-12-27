#!/usr/bin/env python3
"""
EmbeddedKit (ek_platform) Kconfig menuconfig 启动器与 ek_conf.h 生成器

基于 esp-idf-kconfig（ESP-IDF 新版 Textual esp_menuconfig）：
  1. 以 KCONFIG_CONFIG 指定目标 .config 路径并启动 esp_menuconfig 交互界面
  2. 退出后校验跨字段约束，并自动遍历 Kconfig 树按 ek_platform 格式渲染 ek_conf.h

渲染约定（新增 Kconfig 选项时无需修改本脚本）：
  - 仅导出以 EKCFG_ 开头且不含 _KCONF_ 的符号（含 _KCONF_ 的均为菜单内部选择项）
  - 依赖条件（if / depends on）未满足的符号自动省略
  - bool 输出 (1)/(0)；int/hex 非空输出 (<val>)，空值自动省略；string 非空输出 "<val>"
  - 如需某整数项在值为 0 时省略宏定义，将其加入 OMIT_IF_ZERO 即可
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys

# 值为 0 时不输出 #define 的极少数整数配置项
OMIT_IF_ZERO: frozenset[str] = frozenset({"EKCFG_ARCH_IRQ_COUNT"})


def _import_kconfig_mod():
    """加载 esp-idf-kconfig（或标准 kconfiglib）核心模块。"""
    try:
        from esp_kconfiglib import core as kmod

        return kmod
    except ImportError:
        try:
            import kconfiglib as kmod

            return kmod
        except ImportError as exc:
            sys.stderr.write(
                "错误：未找到 esp-idf-kconfig。\n"
                "请先安装，或使用 uv 运行：\n"
                "  pip install esp-idf-kconfig\n"
                "  uv run --with esp-idf-kconfig python3 "
                f"{Path(__file__).as_posix()}\n"
            )
            raise SystemExit(1) from exc


def _sym_bool(kconf, name: str) -> bool:
    sym = kconf.syms.get(name)
    return bool(sym is not None and sym.str_value == "y")


def _sym_int(kconf, name: str, default: int = 0) -> int:
    sym = kconf.syms.get(name)
    if sym is None or not sym.str_value:
        return default
    return int(sym.str_value, 0)


def _c_escape(val: str) -> str:
    return val.replace("\\", "\\\\").replace('"', '\\"')


def validate_config(kconf) -> list[str]:
    """校验 Kconfig 无法在菜单输入阶段直接拦截的跨字段约束。"""
    errors: list[str] = []

    if _sym_bool(kconf, "EKCFG_VFS"):
        name_len = _sym_int(kconf, "EKCFG_VFS_NAME_LEN")
        if name_len % 4 != 0:
            errors.append(f"EKCFG_VFS_NAME_LEN must be a multiple of 4 (got {name_len})")

    if _sym_bool(kconf, "EKCFG_BOOT"):
        align = _sym_int(kconf, "EKCFG_BOOT_PROG_ALIGN", 4)
        xfer = _sym_int(kconf, "EKCFG_BOOT_XFER_BUF_SIZE", 128)
        if xfer < align or (xfer % align) != 0 or (xfer % 4) != 0:
            errors.append(
                f"EKCFG_BOOT_XFER_BUF_SIZE ({xfer}) must be >= EKCFG_BOOT_PROG_ALIGN ({align}) "
                "and a multiple of both EKCFG_BOOT_PROG_ALIGN and 4"
            )

    if _sym_bool(kconf, "EKCFG_OS") and _sym_bool(kconf, "EKCFG_OS_KERNEL_TIMESLICE"):
        min_prio = _sym_int(kconf, "EKCFG_OS_THREAD_MIN_PRIO", 31)
        ts_ms = _sym_int(kconf, "EKCFG_OS_KERNEL_TIMESLICE_MS", 1)
        ts_prio = _sym_int(kconf, "EKCFG_OS_KERNEL_TIMESLICE_PRIO", 0)
        if ts_ms < 1:
            errors.append(f"EKCFG_OS_KERNEL_TIMESLICE_MS ({ts_ms}) must be >= 1")
        if ts_prio > min_prio:
            errors.append(
                f"EKCFG_OS_KERNEL_TIMESLICE_PRIO ({ts_prio}) must be <= EKCFG_OS_THREAD_MIN_PRIO ({min_prio})"
            )

    if _sym_bool(kconf, "EKCFG_OS") and _sym_bool(kconf, "EKCFG_OS_ISR_WORKQ"):
        min_prio = _sym_int(kconf, "EKCFG_OS_THREAD_MIN_PRIO", 31)
        workq_prio = _sym_int(kconf, "EKCFG_OS_ISR_WORKQ_PRIO", 0)
        min_stack = _sym_int(kconf, "EKCFG_OS_THREAD_MIN_STACK", 256)
        workq_stack = _sym_int(kconf, "EKCFG_OS_ISR_WORKQ_STACK", 1024)
        if workq_prio > min_prio:
            errors.append(
                f"EKCFG_OS_ISR_WORKQ_PRIO ({workq_prio}) must be <= EKCFG_OS_THREAD_MIN_PRIO ({min_prio})"
            )
        if workq_stack < min_stack:
            errors.append(
                f"EKCFG_OS_ISR_WORKQ_STACK ({workq_stack}) must be >= EKCFG_OS_THREAD_MIN_STACK ({min_stack})"
            )

    if _sym_bool(kconf, "EKCFG_SHELL") and _sym_bool(kconf, "EKCFG_OS") and _sym_bool(kconf, "EKCFG_SHELL_CMD_THREAD"):
        min_stack = _sym_int(kconf, "EKCFG_OS_THREAD_MIN_STACK", 256)
        cmd_stack = _sym_int(kconf, "EKCFG_SHELL_CMD_THREAD_STACK", 2048)
        if cmd_stack < min_stack:
            errors.append(
                f"EKCFG_SHELL_CMD_THREAD_STACK ({cmd_stack}) must be >= EKCFG_OS_THREAD_MIN_STACK ({min_stack})"
            )

    return errors


def _format_symbol(kmod, sym) -> str | None:
    """将单个 Kconfig 符号格式化为 #define 行；需省略时返回 None。"""
    name = sym.name
    if not name.startswith("EKCFG_") or "_KCONF_" in name:
        return None

    val = sym.str_value
    if sym.type == kmod.BOOL:
        return f"#define {name} ({1 if val == 'y' else 0})"

    if sym.type in (kmod.INT, kmod.HEX):
        if not val:
            return None
        if name in OMIT_IF_ZERO and int(val, 0) == 0:
            return None
        return f"#define {name} ({val})"

    if sym.type == kmod.STRING:
        if not val:
            return None
        return f'#define {name} "{_c_escape(val)}"'

    return None


def render_ek_conf_h(kmod, kconf, config_name: str) -> str:
    """自动遍历 Kconfig 树，渲染为标准 ek_conf.h 文本。"""
    lines: list[str] = [
        "// clang-format off",
        "/**",
        " * @file ek_conf.h",
        f" * @brief 由 lib/ek_platform/tools/menuconfig.py 基于 {config_name} 自动生成",
        " * @note 建议通过 menuconfig 更新配置，而非手工修改本文件。",
        " */",
        "",
        "#ifndef EK_CONF_H",
        "#define EK_CONF_H",
        "",
    ]

    seen: set[str] = set()
    pending_section: str | None = None
    has_emitted_any = False

    for node in kconf.node_iter():
        item = node.item

        # 顶层 menu 作为章节注释，延迟到真正有宏输出时再写入（避免空章节）
        if item == kmod.MENU:
            if node.parent is kconf.top_node and node.prompt:
                pending_section = node.prompt[0]
            continue

        if not isinstance(item, kmod.Symbol):
            continue

        if item.name in seen or kmod.expr_value(node.dep) == 0:
            continue

        line = _format_symbol(kmod, item)
        if line is None:
            continue

        seen.add(item.name)

        if pending_section is not None:
            if has_emitted_any:
                lines.append("")
            lines.extend([
                "/* ========================================================================",
                f" * {pending_section}",
                " * ======================================================================== */",
                "",
            ])
            pending_section = None

        lines.append(line)
        has_emitted_any = True

    lines.extend(["", "#endif /* EK_CONF_H */", "// clang-format on", ""])
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    default_kconfig = Path(__file__).resolve().parent.parent / "Kconfig"

    parser = argparse.ArgumentParser(
        description="Launch ESP-IDF Textual menuconfig and generate ek_conf.h"
    )
    parser.add_argument(
        "--kconfig",
        type=Path,
        default=default_kconfig,
        help=f"Root Kconfig path (default: {default_kconfig})",
    )
    parser.add_argument(
        "--config",
        type=Path,
        default=Path("ek.config"),
        help="Input/output .config path (default: ek.config)",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=Path("include/ek_conf.h"),
        help="Generated ek_conf.h path (default: include/ek_conf.h)",
    )
    parser.add_argument(
        "--gen-only",
        action="store_true",
        help="Skip interactive TUI and generate ek_conf.h directly",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Validate configuration constraints",
    )
    args = parser.parse_args(argv)

    kmod = _import_kconfig_mod()

    kconfig_path = args.kconfig.resolve()
    config_path = args.config.resolve()
    out_path = args.out.resolve()

    if not kconfig_path.is_file():
        sys.stderr.write(f"错误：未找到 Kconfig 文件：{kconfig_path}\n")
        return 1

    if not args.gen_only:
        config_path.parent.mkdir(parents=True, exist_ok=True)
        env = os.environ.copy()
        env["KCONFIG_CONFIG"] = str(config_path)
        proc = subprocess.run(
            [sys.executable, "-m", "esp_menuconfig", str(kconfig_path)],
            env=env,
        )
        if proc.returncode != 0:
            return proc.returncode
        if not config_path.exists():
            print(f"未保存配置文件（{config_path} 不存在），跳过生成 {out_path}")
            return 0

    kconf = kmod.Kconfig(str(kconfig_path), warn=True, warn_to_stderr=True)
    if config_path.exists():
        kconf.load_config(str(config_path))

    errors = validate_config(kconf)
    if errors:
        for err in errors:
            sys.stderr.write(f"[ek_menuconfig] 配置校验失败: {err}\n")
        return 1

    rendered = render_ek_conf_h(kmod, kconf, args.config.name)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    if out_path.exists() and out_path.read_text(encoding="utf-8") == rendered:
        print(f"[ek_menuconfig] {out_path} 无变化")
        return 0

    out_path.write_text(rendered, encoding="utf-8")
    print(f"[ek_menuconfig] 已生成 {out_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
