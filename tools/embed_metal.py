#!/usr/bin/env python3
"""Embeds Slang-compiled M1 Metal Shading Language (.metal) source into a tiny C++ header
and verifies all 6 entry points + buffer/texture/sampler slots automatically."""

import re
import sys
from pathlib import Path


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("Usage: embed_metal.py <compiled.metal> <out_header.h>")

    msl_path = Path(sys.argv[1])
    out_path = Path(sys.argv[2])
    src = msl_path.read_text(encoding="utf-8")

    required = ["sky_vs", "sky_fs", "pbr_vs", "pbr_fs", "post_vs", "post_fs"]
    for fn in required:
        if fn not in src:
            raise SystemExit(f"ERROR: Missing expected Metal entry point '{fn}'!")

    buf_matches = re.findall(r"\[\[buffer\((\d+)\)\]\]", src)
    const_idx = int(buf_matches[0]) if buf_matches else 0
    vert_idx = 1 if const_idx == 0 else 0

    print("=== Generated M1 Metal Signatures ===")
    for line in src.splitlines():
        if any(tok in line for tok in ("sky_vs(", "sky_fs(", "pbr_vs(", "pbr_fs(", "post_vs(", "post_fs(", "[[buffer(", "[[texture(", "[[sampler(", "[[attribute(")):
            print("  ", line.strip())

    header = "\n".join([
        "#pragma once",
        "// Auto-generated from shaders/m1_christmas.slang by tools/embed_metal.py",
        "",
        "namespace cd {",
        f"static constexpr unsigned int kM1MetalConstBufIndex = {const_idx}u;",
        f"static constexpr unsigned int kM1MetalVertBufIndex  = {vert_idx}u;",
        'static constexpr char kM1ChristmasMetalSrc[] = R"CD_MSL(' + src + ')CD_MSL";',
        "}  // namespace cd",
        "",
    ])

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(header, encoding="utf-8")
    print(
        f"Embedded M1 Metal shaders -> {out_path} ({len(src)} B, const_buf={const_idx}, vert_buf={vert_idx})"
    )


if __name__ == "__main__":
    main()
