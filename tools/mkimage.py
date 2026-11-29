#!/usr/bin/env python3
"""
ek_platform 固件打包工具（纯 Python 标准库，零外部依赖）

将裸固件 .bin 与 ek_boot_meta_t（32 字节小端 CRC-32 元数据）打包为：
  1. 烧录用 Intel HEX（固件位于 app_addr，元数据位于 SLOT0 末尾 slot_end - 32）
  2. 可选的紧凑 OTA 二进制包（不带中间 0xFF 填充）
  3. 可选的独立 32 字节元数据文件
"""

import argparse
import ast
import operator
import os
import re
import struct
import sys
import zlib
from typing import List, Optional, Tuple

EK_BOOT_MAGIC = 0x424F4F54
EK_BOOT_META_SIZE = 32

_BIN_OPS = {
    ast.Add: operator.add,
    ast.Sub: operator.sub,
    ast.Mult: operator.mul,
    ast.FloorDiv: operator.floordiv,
    ast.Div: operator.floordiv,
    ast.Mod: operator.mod,
    ast.LShift: operator.lshift,
    ast.RShift: operator.rshift,
    ast.BitOr: operator.or_,
    ast.BitXor: operator.xor,
    ast.BitAnd: operator.and_,
}

_UNARY_OPS = {
    ast.UAdd: operator.pos,
    ast.USub: operator.neg,
    ast.Invert: operator.invert,
}

_INT_SUFFIX_RE = re.compile(r"\b(0[xX][0-9a-fA-F]+|0[bB][01]+|\d+)[uUlL]+\b")


def parse_int_expr(expr: str) -> int:
    """安全求值 C 风格的整数常量表达式（允许 0x 前缀、U/L 后缀及四则/位运算）"""
    cleaned = _INT_SUFFIX_RE.sub(r"\1", expr.strip())
    tree = ast.parse(cleaned, mode="eval")

    def _eval(node: ast.AST) -> int:
        if isinstance(node, ast.Expression):
            return _eval(node.body)
        if isinstance(node, ast.Constant) and isinstance(node.value, int) and not isinstance(node.value, bool):
            return int(node.value)
        if isinstance(node, ast.BinOp) and type(node.op) in _BIN_OPS:
            return int(_BIN_OPS[type(node.op)](_eval(node.left), _eval(node.right)))
        if isinstance(node, ast.UnaryOp) and type(node.op) in _UNARY_OPS:
            return int(_UNARY_OPS[type(node.op)](_eval(node.operand)))
        raise ValueError(f"不支持的整数表达式: {expr!r}")

    return _eval(tree)


def parse_ld_slot0(ld_path: str) -> Tuple[int, int, int]:
    """从 ek_platform 生成的 .ld 文件解析 SLOT0 起始地址、总大小以及 App 实际起始地址"""
    with open(ld_path, "r", encoding="utf-8") as f:
        text = f.read()

    m_start = re.search(r"PROVIDE\s*\(\s*_ek_slot0_start\s*=\s*([^;]+)\)\s*;", text)
    m_end = re.search(r"PROVIDE\s*\(\s*_ek_slot0_end\s*=\s*([^;]+)\)\s*;", text)
    if not m_start or not m_end:
        raise ValueError(f"链接脚本 {ld_path} 中未找到 _ek_slot0_start / _ek_slot0_end（确认已启用 EKCFG_BOOT=1）")

    slot_start = parse_int_expr(m_start.group(1))
    slot_end = parse_int_expr(m_end.group(1))
    if slot_end <= slot_start:
        raise ValueError(f"非法的 SLOT0 地址范围: start=0x{slot_start:08X}, end=0x{slot_end:08X}")
    slot_size = slot_end - slot_start

    app_addr = slot_start
    m_mem = re.search(r"^\s*SLOT0\b[^:]*:\s*ORIGIN\s*=\s*([^,]+),\s*LENGTH\s*=\s*([^\r\n]+)", text, re.MULTILINE)
    if m_mem:
        app_addr = parse_int_expr(m_mem.group(1))

    return slot_start, slot_size, app_addr


def build_meta(image_bytes: bytes, version: int) -> Tuple[bytes, int]:
    """生成与 ek_boot_meta_t 完全一致的 32 字节小端元数据并返回 (meta_bytes, image_crc)"""
    image_size = len(image_bytes)
    image_crc = zlib.crc32(image_bytes) & 0xFFFFFFFF
    body = struct.pack("<7I", EK_BOOT_MAGIC, version & 0xFFFFFFFF, image_size, image_crc, 0, 0, 0)
    meta_crc = zlib.crc32(body) & 0xFFFFFFFF
    return body + struct.pack("<I", meta_crc), image_crc


def _ihex_record(rec_type: int, addr16: int, payload: bytes) -> str:
    length = len(payload)
    header = bytes((length, (addr16 >> 8) & 0xFF, addr16 & 0xFF, rec_type)) + payload
    checksum = (-sum(header)) & 0xFF
    return ":" + header.hex().upper() + f"{checksum:02X}"


def write_ihex(segments: List[Tuple[int, bytes]], out_path: str) -> None:
    """将多段 (起始地址, 数据) 写入标准 32-bit Intel HEX 文件，自动处理跨 64KB 线性段"""
    lines: List[str] = []
    cur_hi: Optional[int] = None

    for base_addr, data in sorted(segments, key=lambda s: s[0]):
        offset = 0
        total = len(data)
        while offset < total:
            addr = base_addr + offset
            hi = (addr >> 16) & 0xFFFF
            lo = addr & 0xFFFF
            if hi != cur_hi:
                lines.append(_ihex_record(0x04, 0x0000, struct.pack(">H", hi)))
                cur_hi = hi

            # 避免单条数据记录跨越 64KB 段边界
            chunk_len = min(16, total - offset, 0x10000 - lo)
            lines.append(_ihex_record(0x00, lo, data[offset : offset + chunk_len]))
            offset += chunk_len

    lines.append(":00000001FF")

    parent = os.path.dirname(os.path.abspath(out_path))
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(out_path, "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def main() -> int:
    parser = argparse.ArgumentParser(description="ek_platform 固件 CRC-32 元数据打包工具")
    parser.add_argument("--bin", required=True, help="输入的裸二进制固件 (.bin)")
    parser.add_argument("--ld", help="生成的链接脚本 (.ld)，用于自动提取 SLOT0 地址与大小")
    parser.add_argument("--slot-start", help="手动指定 SLOT0 起始地址 (如 0x08008000)")
    parser.add_argument("--slot-size", help="手动指定 SLOT0 总长度 (字节或算术表达式)")
    parser.add_argument("--app-addr", help="手动指定 App 加载地址 (默认为 slot-start)")
    parser.add_argument("--version", default="1", help="固件版本号 (整数，默认 1)")
    parser.add_argument("--out-hex", help="输出的烧录用 Intel HEX 路径")
    parser.add_argument("--out-ota", help="输出的紧凑 OTA 包路径")
    parser.add_argument(
        "--ota-layout",
        choices=("meta-first", "meta-last"),
        default="meta-first",
        help="OTA 包内布局: meta-first ([meta][bin]) 或 meta-last ([bin][meta])",
    )
    parser.add_argument("--out-meta", help="单独输出 32 字节 ek_boot_meta_t 二进制文件")
    args = parser.parse_args()

    if not args.out_hex and not args.out_ota and not args.out_meta:
        parser.error("至少需要指定 --out-hex、--out-ota 或 --out-meta 之一")

    if not os.path.isfile(args.bin):
        raise FileNotFoundError(f"找不到输入固件: {args.bin}")

    with open(args.bin, "rb") as f:
        image_bytes = f.read()

    if len(image_bytes) == 0:
        raise ValueError(f"输入固件为空 (0 字节): {args.bin}")

    slot_start = 0
    slot_size = 0
    app_addr = 0
    has_slot_bounds = False

    if args.ld:
        slot_start, slot_size, app_addr = parse_ld_slot0(args.ld)
        has_slot_bounds = True

    if args.slot_start is not None:
        slot_start = parse_int_expr(args.slot_start)
        if not args.app_addr and not args.ld:
            app_addr = slot_start
    if args.slot_size is not None:
        slot_size = parse_int_expr(args.slot_size)
        has_slot_bounds = True
    if args.app_addr is not None:
        app_addr = parse_int_expr(args.app_addr)

    version = parse_int_expr(args.version)

    if args.out_hex and not has_slot_bounds:
        raise ValueError("生成 --out-hex 需要提供 --ld 或 (--slot-start 与 --slot-size)")

    if has_slot_bounds:
        meta_addr = slot_start + slot_size - EK_BOOT_META_SIZE
        if app_addr < slot_start or app_addr >= meta_addr:
            raise ValueError(f"非法的 App 地址 0x{app_addr:08X}，不在 [0x{slot_start:08X}, 0x{meta_addr:08X}) 内")
        max_app_size = meta_addr - app_addr
        if len(image_bytes) > max_app_size:
            raise ValueError(
                f"固件体积 {len(image_bytes)} B 超过 SLOT0 可用上限 {max_app_size} B (已扣除末尾 32 B 元数据)"
            )

    meta_bytes, image_crc = build_meta(image_bytes, version)

    if args.out_hex:
        meta_addr = slot_start + slot_size - EK_BOOT_META_SIZE
        write_ihex([(app_addr, image_bytes), (meta_addr, meta_bytes)], args.out_hex)

    if args.out_ota:
        parent = os.path.dirname(os.path.abspath(args.out_ota))
        if parent:
            os.makedirs(parent, exist_ok=True)
        ota_bytes = (meta_bytes + image_bytes) if args.ota_layout == "meta-first" else (image_bytes + meta_bytes)
        with open(args.out_ota, "wb") as f:
            f.write(ota_bytes)

    if args.out_meta:
        parent = os.path.dirname(os.path.abspath(args.out_meta))
        if parent:
            os.makedirs(parent, exist_ok=True)
        with open(args.out_meta, "wb") as f:
            f.write(meta_bytes)

    meta_info = f"meta@0x{(slot_start + slot_size - EK_BOOT_META_SIZE):08X}" if has_slot_bounds else "meta=32B"
    print(f"[ek_mkimage] ver={version} size={len(image_bytes)}B crc=0x{image_crc:08X} ({meta_info})")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        print(f"[ek_mkimage] error: {exc}", file=sys.stderr)
        sys.exit(1)
