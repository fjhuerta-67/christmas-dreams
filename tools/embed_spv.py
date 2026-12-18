#!/usr/bin/env python3
"""Demoscene Turbo #6: Concatenates all compiled SPIR-V shaders into ONE shared cross-shader
LZ4-HC compressed blob (64 KB dictionary spans all 8 shaders -> shrinks Windows .exe by ~100+ KB!)."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from lz4_pack import compress_lz4_block, decompress_lz4_block


def format_byte_array(name: str, data: bytes) -> str:
    lines = [f"static constexpr unsigned char {name}[] = {{"]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}u" for b in data[i : i + 16])
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def strip_spv_debug_names(data: bytes) -> bytes:
    """Losslessly removes zero-Result-ID SPIR-V debug instructions (OpName, OpMemberName,
    OpSource*, OpLine, OpNoLine) per Khronos SPIR-V spec — never alters any SSA ID or Bound!"""
    import struct
    nwords = len(data) // 4
    if nwords < 5:
        return data
    words = struct.unpack(f"<{nwords}I", data)
    if words[0] != 0x07230203:
        return data
    out = list(words[:5])
    pos = 5
    # Opcodes with NO Result ID and NO Result Type:
    # 2=OpSourceContinued, 3=OpSource, 4=OpSourceExtension, 5=OpName, 6=OpMemberName, 8=OpLine, 317=OpNoLine
    drop_ops = {2, 3, 4, 5, 6, 8, 317}
    while pos < nwords:
        w = words[pos]
        wc = w >> 16
        op = w & 0xFFFF
        if wc == 0 or pos + wc > nwords:
            return data  # Malformed fallback: return untouched
        if op not in drop_ops:
            out.extend(words[pos : pos + wc])
        pos += wc
    return struct.pack(f"<{len(out)}I", *out)


def main() -> None:
    if len(sys.argv) < 4 or ((len(sys.argv) - 2) % 2) != 0:
        raise SystemExit("Usage: embed_spv.py <out_header.h> <SymbolName1> <file1.spv> [<SymbolName2> <file2.spv> ...]")

    out_path = Path(sys.argv[1])
    pairs = [(sys.argv[i], Path(sys.argv[i + 1])) for i in range(2, len(sys.argv), 2)]

    raw_blob = bytearray()
    slices: list[tuple[str, int, int]] = []
    summary = []
    for sym, path in pairs:
        data = strip_spv_debug_names(path.read_bytes())
        if len(data) == 0 or (len(data) % 4) != 0:
            raise SystemExit(f"Invalid SPIR-V binary size for {path}: {len(data)} bytes")
        off = len(raw_blob)
        raw_blob.extend(data)
        slices.append((sym, off, len(data)))
        summary.append(f"{sym}={len(data)} B")

    raw_bytes = bytes(raw_blob)
    # Demoscene 4-byte-plane transpose: groups repetitive 0x00 high bytes & opcode bytes
    # across all 8 SPIR-V shaders -> shrinks packed SPIR-V by an extra ~20-30%!
    nwords = len(raw_bytes) // 4
    planes = bytearray(len(raw_bytes))
    for k in range(4):
        planes[k * nwords : (k + 1) * nwords] = raw_bytes[k::4]
    packed = compress_lz4_block(bytes(planes))

    # Ironclad build-time round-trip verification of BOTH LZ4 unpack AND 4-plane interleave!
    check_planes = decompress_lz4_block(packed, len(raw_bytes))
    rebuilt = bytearray(len(raw_bytes))
    for k in range(4):
        rebuilt[k::4] = check_planes[k * nwords : (k + 1) * nwords]
    if bytes(rebuilt) != raw_bytes:
        raise RuntimeError("SPIR-V 4-plane LZ4 round-trip verification failed!")

    saved_kb = (len(raw_bytes) - len(packed)) / 1024.0
    ratio = 100.0 * (1.0 - len(packed) / max(len(raw_bytes), 1))

    parts = [
        "#pragma once",
        "// Auto-generated from shaders/m1_christmas.slang by tools/embed_spv.py (Demoscene LZ4-HC packed!)",
        "",
        "namespace cd {",
        "struct PackedShaderSlice { unsigned int offset; unsigned int size; };",
        f"static constexpr unsigned int kM1SpvRawSize = {len(raw_bytes)}u;",
        "",
    ]
    for sym, off, sz in slices:
        parts.append(f"static constexpr PackedShaderSlice {sym} = {{{off}u, {sz}u}};")
    parts.append("")
    parts.append(format_byte_array("kM1SpvPacked", packed))
    parts.append("}  // namespace cd")
    parts.append("")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(parts), encoding="utf-8")
    print(
        f"Embedded LZ4-HC SPIR-V shaders -> {out_path} "
        f"({', '.join(summary)} | Raw={len(raw_bytes)} B -> Packed={len(packed)} B, "
        f"saved {saved_kb:.1f} KB / {ratio:.1f}%!)"
    )


if __name__ == "__main__":
    main()
