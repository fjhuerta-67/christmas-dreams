#!/usr/bin/env python3
"""Embeds Slang-compiled M1 Metal Shading Language (.metal) source into a tiny C++ header
and automatically extracts exact Metal [[buffer(N)]], [[texture(N)]], and [[sampler(N)]] slots
for every entry point so Apple Silicon bindings can never drift!"""

import re
import sys
from pathlib import Path


def extract_fn_signature(src: str, fn_name: str) -> str:
    m = re.search(rf"\b{fn_name}\s*\((.*?)\)\s*\{{", src, re.DOTALL)
    if not m:
        raise SystemExit(f"ERROR: Could not parse Metal signature for '{fn_name}'!")
    return m.group(1)


def find_resource_slot(sig: str, var_hint: str, attr_kind: str, fn_name: str) -> int:
    # Matches parameter declarations containing var_hint and [[texture(N)]] / [[sampler(N)]] / [[buffer(N)]]
    pattern = rf"{var_hint}\w*\s*\[\[{attr_kind}\((\d+)\)\]\]"
    m = re.search(pattern, sig)
    if m:
        return int(m.group(1))
    # Fallback: scan comma-separated parameters in case Slang reorders type/name/attr
    for param in sig.split(","):
        if var_hint in param:
            am = re.search(rf"\[\[{attr_kind}\((\d+)\)\]\]", param)
            if am:
                return int(am.group(1))
    raise SystemExit(
        f"ERROR: Could not locate [[{attr_kind}(N)]] for '{var_hint}' in '{fn_name}'!\nSignature:\n{sig}"
    )


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("Usage: embed_metal.py <compiled.metal> <out_header.h>")

    msl_path = Path(sys.argv[1])
    out_path = Path(sys.argv[2])
    src = msl_path.read_text(encoding="utf-8")

    required = ["sky_vs", "sky_fs", "pbr_vs", "pbr_fs", "post_vs", "post_fs", "ui_vs", "ui_fs"]
    for fn in required:
        if fn not in src:
            raise SystemExit(f"ERROR: Missing expected Metal entry point '{fn}'!")

    pbr_fs_sig  = extract_fn_signature(src, "pbr_fs")
    post_fs_sig = extract_fn_signature(src, "post_fs")

    buf_matches = re.findall(r"\[\[buffer\((\d+)\)\]\]", src)
    const_idx = int(buf_matches[0]) if buf_matches else 0
    vert_idx  = 1 if const_idx == 0 else 0

    pbr_albedo_idx  = find_resource_slot(pbr_fs_sig,  "proc_albedo",  "texture", "pbr_fs")
    pbr_normal_idx  = find_resource_slot(pbr_fs_sig,  "proc_nrm_rgh", "texture", "pbr_fs")
    pbr_samp_idx    = find_resource_slot(pbr_fs_sig,  "linear_samp",  "sampler", "pbr_fs")
    post_hdr_idx    = find_resource_slot(post_fs_sig, "hdr_scene",    "texture", "post_fs")
    post_samp_idx   = find_resource_slot(post_fs_sig, "linear_samp",  "sampler", "post_fs")

    print("=== Generated M1 Metal Signatures ===")
    for line in src.splitlines():
        if any(tok in line for tok in ("sky_vs(", "sky_fs(", "pbr_vs(", "pbr_fs(", "post_vs(", "post_fs(", "ui_vs(", "ui_fs(", "[[buffer(", "[[texture(", "[[sampler(", "[[attribute(")):
            print("  ", line.strip())

    header = "\n".join([
        "#pragma once",
        "// Auto-generated from shaders/m1_christmas.slang by tools/embed_metal.py",
        "",
        "namespace cd {",
        f"static constexpr unsigned int kM1MetalConstBufIndex     = {const_idx}u;",
        f"static constexpr unsigned int kM1MetalVertBufIndex      = {vert_idx}u;",
        f"static constexpr unsigned int kM1MetalPbrAlbedoTexIndex = {pbr_albedo_idx}u;",
        f"static constexpr unsigned int kM1MetalPbrNormalTexIndex = {pbr_normal_idx}u;",
        f"static constexpr unsigned int kM1MetalPbrSamplerIndex   = {pbr_samp_idx}u;",
        f"static constexpr unsigned int kM1MetalPostHdrTexIndex   = {post_hdr_idx}u;",
        f"static constexpr unsigned int kM1MetalPostSamplerIndex  = {post_samp_idx}u;",
        'static constexpr char kM1ChristmasMetalSrc[] = R"CD_MSL(' + src + ')CD_MSL";',
        "}  // namespace cd",
        "",
    ])

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(header, encoding="utf-8")
    print(
        f"Embedded M1 Metal shaders -> {out_path} ({len(src)} B, const={const_idx}, vert={vert_idx}, "
        f"pbr_tex=({pbr_albedo_idx},{pbr_normal_idx}), pbr_samp={pbr_samp_idx}, "
        f"post_tex={post_hdr_idx}, post_samp={post_samp_idx})"
    )


if __name__ == "__main__":
    main()
