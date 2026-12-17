#!/usr/bin/env python3
"""Packs multiple compiled SPIR-V binaries into a single zero-overhead C++ header."""

import struct
import sys
from pathlib import Path


def read_u32_words(path: Path) -> list[int]:
    data = path.read_bytes()
    if len(data) == 0 or (len(data) % 4) != 0:
        raise SystemExit(f"Invalid SPIR-V binary size for {path}: {len(data)} bytes")
    return list(struct.unpack(f"<{len(data) // 4}I", data))


def format_array(name: str, words: list[int]) -> str:
    lines = [f"static constexpr unsigned int {name}[] = {{"]
    for i in range(0, len(words), 8):
        chunk = ", ".join(f"0x{w:08X}u" for w in words[i : i + 8])
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def main() -> None:
    if len(sys.argv) < 4 or ((len(sys.argv) - 2) % 2) != 0:
        raise SystemExit("Usage: embed_spv.py <out_header.h> <SymbolName1> <file1.spv> [<SymbolName2> <file2.spv> ...]")

    out_path = Path(sys.argv[1])
    pairs = [(sys.argv[i], Path(sys.argv[i + 1])) for i in range(2, len(sys.argv), 2)]

    parts = [
        "#pragma once",
        "// Auto-generated from shaders/m1_christmas.slang by tools/embed_spv.py",
        "",
        "namespace cd {",
    ]
    total = 0
    summary = []
    for sym, path in pairs:
        words = read_u32_words(path)
        parts.append(format_array(sym, words))
        parts.append("")
        total += len(words) * 4
        summary.append(f"{sym}={len(words)*4} B")

    parts.append("}  // namespace cd")
    parts.append("")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(parts), encoding="utf-8")
    print(f"Embedded SPIR-V shaders -> {out_path} ({', '.join(summary)}, Total={total} B)")


if __name__ == "__main__":
    main()
