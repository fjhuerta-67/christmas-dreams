#!/usr/bin/env python3
"""Packs compiled SPIR-V binaries into a tiny zero-overhead C++ header."""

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
    if len(sys.argv) != 4:
        raise SystemExit("Usage: embed_spv.py <vs.spv> <fs.spv> <out_header.h>")

    vs_path = Path(sys.argv[1])
    fs_path = Path(sys.argv[2])
    out_path = Path(sys.argv[3])

    vs_words = read_u32_words(vs_path)
    fs_words = read_u32_words(fs_path)

    header = "\n".join([
        "#pragma once",
        "// Auto-generated from shaders/m0_greybox.slang by tools/embed_spv.py",
        "",
        "namespace cd {",
        format_array("kM0GreyboxVsSpv", vs_words),
        "",
        format_array("kM0GreyboxFsSpv", fs_words),
        "}  // namespace cd",
        "",
    ])
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(header, encoding="utf-8")
    total = (len(vs_words) + len(fs_words)) * 4
    print(f"Embedded SPIR-V shaders -> {out_path} (VS={len(vs_words)*4} B, FS={len(fs_words)*4} B, Total={total} B)")


if __name__ == "__main__":
    main()
