#!/usr/bin/env python3
"""
EmbeddedKit (ek_platform) Kconfig menuconfig 启动器与 ek_conf.h 生成器

基于 esp-idf-kconfig（ESP-IDF 新版 Textual esp_menuconfig）：
  1. 以 KCONFIG_CONFIG 指定目标 .config 路径并启动 esp_menuconfig 交互界面
  2. 退出后校验约束关系，并按 ek_platform 既有格式渲染输出 ek_conf.h
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys


def _import_kconfig_cls():
    """加载 esp-idf-kconfig 提供的 Kconfig 解析器类。"""
    try:
        from esp_kconfiglib.core import Kconfig

        return Kconfig
    except ImportError:
        try:
            import kconfiglib

            return kconfiglib.Kconfig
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


def _sym_str(kconf, name: str) -> str:
    sym = kconf.syms.get(name)
    return "" if sym is None else sym.str_value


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

    if _sym_bool(kconf, "EKCFG_HEAP_TLSF") and _sym_bool(kconf, "EKCFG_KCONF_TLSF_ADVANCED"):
        heap_sz = _sym_int(kconf, "EKCFG_HEAP_SIZE", 4096)
        max_pool = _sym_int(kconf, "EKCFG_HEAP_MAX_POOL_SIZE", heap_sz)
        fl_max = _sym_int(kconf, "EKCFG_TLSF_FL_INDEX_MAX", 12)
        if max_pool < heap_sz:
            errors.append(
                f"EKCFG_HEAP_MAX_POOL_SIZE ({max_pool}) must be >= EKCFG_HEAP_SIZE ({heap_sz})"
            )
        if (1 << fl_max) < max_pool:
            errors.append(
                f"(1 << EKCFG_TLSF_FL_INDEX_MAX) ({1 << fl_max}) must cover EKCFG_HEAP_MAX_POOL_SIZE ({max_pool})"
            )

    return errors


def _emit_tristate_macro(lines: list[str], kconf, macro: str, prefix: str) -> None:
    if _sym_bool(kconf, f"{prefix}_ON"):
        lines.append(f"#define {macro} (1)")
    elif _sym_bool(kconf, f"{prefix}_OFF"):
        lines.append(f"#define {macro} (0)")


def _emit_bool(lines: list[str], kconf, name: str) -> None:
    lines.append(f"#define {name} ({1 if _sym_bool(kconf, name) else 0})")


def _emit_int(lines: list[str], kconf, name: str) -> None:
    lines.append(f"#define {name} ({_sym_int(kconf, name)})")


def _emit_str(lines: list[str], kconf, name: str) -> None:
    lines.append(f'#define {name} "{_c_escape(_sym_str(kconf, name))}"')


def render_ek_conf_h(kconf, config_name: str) -> str:
    """将已加载的 Kconfig 状态渲染为标准 ek_conf.h 文本。"""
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
        "/* ========================================================================",
        " * 平台 / 运行环境",
        " * ======================================================================== */",
        "",
    ]

    _emit_bool(lines, kconf, "EKCFG_MINIMAL")
    _emit_bool(lines, kconf, "EKCFG_NEWLIB")
    _emit_bool(lines, kconf, "EKCFG_IO_LWPRTF")
    _emit_bool(lines, kconf, "EKCFG_STATIC_ALLOC")
    if _sym_bool(kconf, "EKCFG_VFS"):
        console_path = _sym_str(kconf, "EKCFG_IO_CONSOLE_PATH")
        if console_path:
            _emit_str(lines, kconf, "EKCFG_IO_CONSOLE_PATH")

    lines.extend([
        "",
        "/* ========================================================================",
        " * Arch 架构模块",
        " * ======================================================================== */",
        "",
    ])
    _emit_bool(lines, kconf, "EKCFG_ARCH")
    if _sym_bool(kconf, "EKCFG_ARCH"):
        _emit_bool(lines, kconf, "EKCFG_ARCH_RAM_VECTOR")
        irq_count = _sym_int(kconf, "EKCFG_ARCH_IRQ_COUNT")
        if irq_count > 0:
            _emit_int(lines, kconf, "EKCFG_ARCH_IRQ_COUNT")

    lines.extend([
        "",
        "/* ========================================================================",
        " * Export / Assert / Log 核心服务",
        " * ======================================================================== */",
        "",
    ])
    _emit_bool(lines, kconf, "EKCFG_EXPORT")
    _emit_bool(lines, kconf, "EKCFG_ERR_NAME")
    _emit_tristate_macro(lines, kconf, "EKCFG_ASSERT", "EKCFG_KCONF_ASSERT")
    if not _sym_bool(kconf, "EKCFG_KCONF_ASSERT_OFF"):
        _emit_tristate_macro(lines, kconf, "EKCFG_ASSERT_TINY", "EKCFG_KCONF_ASSERT_TINY")
        _emit_tristate_macro(lines, kconf, "EKCFG_ASSERT_LOG", "EKCFG_KCONF_ASSERT_LOG")

    _emit_bool(lines, kconf, "EKCFG_LOG")
    if _sym_bool(kconf, "EKCFG_LOG"):
        _emit_tristate_macro(lines, kconf, "EKCFG_LOG_DEBUG", "EKCFG_KCONF_LOG_DEBUG")
        _emit_bool(lines, kconf, "EKCFG_LOG_COLOR")
        _emit_int(lines, kconf, "EKCFG_LOG_BUF_SIZE")

    lines.extend([
        "",
        "/* ========================================================================",
        " * Heap 内存堆模块",
        " * ======================================================================== */",
        "",
    ])
    _emit_bool(lines, kconf, "EKCFG_HEAP_TLSF")
    if _sym_bool(kconf, "EKCFG_HEAP_TLSF"):
        heap_section = _sym_str(kconf, "EKCFG_HEAP_SECTION")
        if heap_section:
            _emit_str(lines, kconf, "EKCFG_HEAP_SECTION")
        _emit_int(lines, kconf, "EKCFG_HEAP_SIZE")
        if _sym_bool(kconf, "EKCFG_KCONF_TLSF_ADVANCED"):
            _emit_int(lines, kconf, "EKCFG_HEAP_MAX_POOL_SIZE")
            _emit_int(lines, kconf, "EKCFG_TLSF_FL_INDEX_MAX")
            _emit_int(lines, kconf, "EKCFG_TLSF_SL_INDEX_COUNT_LOG2")

    lines.extend([
        "",
        "/* ========================================================================",
        " * 容器与工具模块",
        " * ======================================================================== */",
        "",
    ])
    for container in (
        "EKCFG_STR",
        "EKCFG_STR_VIEW",
        "EKCFG_LIST",
        "EKCFG_VEC",
        "EKCFG_RINGBUF",
        "EKCFG_RINGBUF_SPSC",
        "EKCFG_STREAMBUF",
        "EKCFG_STACK",
        "EKCFG_BITSTREAM",
        "EKCFG_SNAPSHOT",
        "EKCFG_SHARED_PTR",
    ):
        _emit_bool(lines, kconf, container)

    lines.extend([
        "",
        "/* ========================================================================",
        " * 调度器与微线程",
        " * ======================================================================== */",
        "",
    ])
    _emit_bool(lines, kconf, "EKCFG_EVOKE")
    if _sym_bool(kconf, "EKCFG_EVOKE"):
        _emit_int(lines, kconf, "EKCFG_EVOKE_MIN_DEEPSLEEP_TICK")

    _emit_bool(lines, kconf, "EKCFG_PICOTHREAD")
    if _sym_bool(kconf, "EKCFG_PICOTHREAD"):
        _emit_bool(lines, kconf, "EKCFG_PICOTHREAD_SEM")
        _emit_bool(lines, kconf, "EKCFG_PICOTHREAD_MSG")
        _emit_int(lines, kconf, "EKCFG_PT_PRIO_LOWEST")

    _emit_bool(lines, kconf, "EKCFG_OS")
    if _sym_bool(kconf, "EKCFG_OS"):
        _emit_int(lines, kconf, "EKCFG_OS_KERNEL_TIMEBASE_HZ")
        _emit_int(lines, kconf, "EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK")
        _emit_bool(lines, kconf, "EKCFG_OS_KERNEL_TIMESLICE")
        if _sym_bool(kconf, "EKCFG_OS_KERNEL_TIMESLICE"):
            _emit_int(lines, kconf, "EKCFG_OS_KERNEL_TIMESLICE_MS")
            _emit_int(lines, kconf, "EKCFG_OS_KERNEL_TIMESLICE_PRIO")
        _emit_int(lines, kconf, "EKCFG_OS_THREAD_NAME_LEN")
        _emit_int(lines, kconf, "EKCFG_OS_THREADS_MAX")
        _emit_int(lines, kconf, "EKCFG_OS_THREAD_MIN_STACK")
        _emit_int(lines, kconf, "EKCFG_OS_THREAD_MIN_PRIO")
        _emit_int(lines, kconf, "EKCFG_OS_IDLE_THREAD_STACK")
        _emit_bool(lines, kconf, "EKCFG_OS_ISR_WORKQ")
        if _sym_bool(kconf, "EKCFG_OS_ISR_WORKQ"):
            _emit_int(lines, kconf, "EKCFG_OS_ISR_WORKQ_PRIO")
            _emit_int(lines, kconf, "EKCFG_OS_ISR_WORKQ_STACK")

    lines.extend([
        "",
        "/* ========================================================================",
        " * 设备与总线框架 (dev)",
        " * ======================================================================== */",
        "",
    ])
    _emit_bool(lines, kconf, "EKCFG_DEV")

    lines.extend([
        "",
        "/* ========================================================================",
        " * VFS 虚拟文件系统",
        " * ======================================================================== */",
        "",
    ])
    _emit_bool(lines, kconf, "EKCFG_VFS")
    if _sym_bool(kconf, "EKCFG_VFS"):
        _emit_int(lines, kconf, "EKCFG_VFS_MAX_FDS")
        _emit_int(lines, kconf, "EKCFG_VFS_MAX_NODES")
        _emit_int(lines, kconf, "EKCFG_VFS_NAME_LEN")
        _emit_bool(lines, kconf, "EKCFG_VFS_TREE_DUMP_UTF8")

    lines.extend([
        "",
        "/* ========================================================================",
        " * Shell 模块",
        " * ======================================================================== */",
        "",
    ])
    _emit_bool(lines, kconf, "EKCFG_SHELL")
    if _sym_bool(kconf, "EKCFG_SHELL"):
        _emit_int(lines, kconf, "EKCFG_SHELL_BUF_SIZE")
        _emit_str(lines, kconf, "EKCFG_SHELL_PROMPT")
        _emit_int(lines, kconf, "EKCFG_SHELL_CMD_MAX_ARGS")
        _emit_bool(lines, kconf, "EKCFG_SHELL_UTF8")
        _emit_bool(lines, kconf, "EKCFG_SHELL_BUILTIN_CMDS")
        if _sym_bool(kconf, "EKCFG_OS"):
            _emit_bool(lines, kconf, "EKCFG_SHELL_CMD_THREAD")
            if _sym_bool(kconf, "EKCFG_SHELL_CMD_THREAD"):
                _emit_bool(lines, kconf, "EKCFG_SHELL_CMD_THREAD_DYNAMIC")
                _emit_int(lines, kconf, "EKCFG_SHELL_CMD_THREAD_STACK")

    lines.extend([
        "",
        "/* ========================================================================",
        " * Bootloader",
        " * ======================================================================== */",
        "",
    ])
    _emit_bool(lines, kconf, "EKCFG_BOOT")
    if _sym_bool(kconf, "EKCFG_BOOT"):
        _emit_int(lines, kconf, "EKCFG_BOOT_ROLE")
        _emit_int(lines, kconf, "EKCFG_BOOT_PROG_ALIGN")
        _emit_int(lines, kconf, "EKCFG_BOOT_XFER_BUF_SIZE")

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

    kconfig_cls = _import_kconfig_cls()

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

    kconf = kconfig_cls(str(kconfig_path), warn=True, warn_to_stderr=True)
    if config_path.exists():
        kconf.load_config(str(config_path))

    errors = validate_config(kconf)
    if errors:
        for err in errors:
            sys.stderr.write(f"[ek_menuconfig] 配置校验失败: {err}\n")
        return 1

    rendered = render_ek_conf_h(kconf, args.config.name)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    if out_path.exists() and out_path.read_text(encoding="utf-8") == rendered:
        print(f"[ek_menuconfig] {out_path} 无变化")
        return 0

    out_path.write_text(rendered, encoding="utf-8")
    print(f"[ek_menuconfig] 已生成 {out_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
