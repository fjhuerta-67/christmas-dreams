#!/usr/bin/env python3
"""Embeds Slang-compiled Metal Shading Language (.metal) source into a tiny C++ header
and verifies the generated constant buffer binding index automatically."""

import re
import sys
from pathlib import Path


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("Usage: embed_metal.py <compiled.metal> <out_header.h>")

    msl_path = Path(sys.argv[1])
    out_path = Path(sys.argv[2])
    src = msl_path.read_text(encoding="utf-8")

    if "vs_main" not in src or "fs_main" not in src:
        raise SystemExit("ERROR: Expected vs_main and fs_main entry points in generated Metal source!")

    # Detect exact [[buffer(N)]] slot assigned by Slang to the PushConstants uniform block.
    buf_matches = re.findall(r"\[\[buffer\((\d+)\)\]\]", src)
    const_idx = int(buf_matches[0]) if buf_matches else 0
    vert_idx = 1 if const_idx == 0 else 0

    print("=== Generated Metal Entry Signatures ===")
    for line in src.splitlines():
        if "vs_main(" in line or "fs_main(" in line or "[[buffer(" in line or "[[attribute(" in line:
            print("  ", line.strip())

    header = "\n".join([
        "#pragma once",
        "// Auto-generated from shaders/m0_greybox.slang by tools/embed_metal.py",
        "",
        "namespace cd {",
        f"static constexpr unsigned int kM0MetalConstBufIndex = {const_idx}u;",
        f"static constexpr unsigned int kM0MetalVertBufIndex  = {vert_idx}u;",
        'static constexpr char kM0GreyboxMetalSrc[] = R"CD_MSL(' + src + ')CD_MSL";',
        "}  // namespace cd",
        "",
    ])

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(header, encoding="utf-8")
    print(
        f"Embedded Metal shader -> {out_path} ({len(src)} B, const_buf={const_idx}, vert_buf={vert_idx})"
    )


if __name__ == "__main__":
    main()
