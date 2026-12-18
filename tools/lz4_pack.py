#!/usr/bin/env python3
"""Demoscene Turbo #6: Pure-Python zero-dependency LZ4-HC block compressor + roundtrip verifier.
Pairs with the 30-line C++ decoder in src/core/lz_unpack.h to shrink SPIR-V & Metal shaders by 70-80%!"""

from __future__ import annotations


def decompress_lz4_block(src: bytes, dst_len: int) -> bytes:
    """Bit-exact Python reference matching cd::lz4_unpack() for build-time verification."""
    if dst_len == 0:
        if len(src) != 0:
            raise ValueError("Non-empty compressed stream for empty output")
        return b""
    out = bytearray()
    sp = 0
    n = len(src)
    while sp < n:
        tok = src[sp]
        sp += 1
        lit_len = tok >> 4
        if lit_len == 15:
            while True:
                b = src[sp]
                sp += 1
                lit_len += b
                if b != 255:
                    break
        out.extend(src[sp : sp + lit_len])
        sp += lit_len
        if sp >= n:
            break
        offset = src[sp] | (src[sp + 1] << 8)
        sp += 2
        if offset == 0 or offset > len(out):
            raise ValueError(f"Invalid LZ4 offset {offset} at out pos {len(out)}")
        match_len = (tok & 0x0F) + 4
        if (tok & 0x0F) == 15:
            while True:
                b = src[sp]
                sp += 1
                match_len += b
                if b != 255:
                    break
        for _ in range(match_len):
            out.append(out[-offset])
    if len(out) != dst_len:
        raise ValueError(f"LZ4 size mismatch: got {len(out)}, expected {dst_len}")
    return bytes(out)


def compress_lz4_block(data: bytes, max_chain: int = 256) -> bytes:
    """High-compression hash-chain LZ4 block encoder with lazy matching & 64 KB sliding window."""
    n = len(data)
    if n == 0:
        return b""

    out = bytearray()
    head: dict[bytes, list[int]] = {}
    anchor = 0
    pos = 0
    # Leave last 5 bytes as trailing literals (standard LZ4 end-of-block safety)
    mflimit = n - 5

    def find_best_match(p: int) -> tuple[int, int]:
        if p > mflimit:
            return 0, 0
        key = data[p : p + 4]
        cands = head.get(key)
        if not cands:
            return 0, 0
        best_len = 0
        best_off = 0
        min_idx = max(0, p - 65535)
        checked = 0
        for ci in range(len(cands) - 1, -1, -1):
            c = cands[ci]
            if c < min_idx:
                break
            checked += 1
            if checked > max_chain:
                break
            # Quick reject on current best_len end byte before scanning
            if best_len >= 4 and (p + best_len >= n or data[c + best_len] != data[p + best_len]):
                continue
            ml = 4
            lim = n - p
            while ml < lim and data[c + ml] == data[p + ml]:
                ml += 1
            if ml > best_len:
                best_len = ml
                best_off = p - c
                if best_len >= 256:
                    break
        return best_len, best_off

    def add_pos(p: int) -> None:
        if p <= mflimit:
            key = data[p : p + 4]
            lst = head.get(key)
            if lst is None:
                head[key] = [p]
            else:
                lst.append(p)
                if len(lst) > max_chain * 2:
                    del lst[:max_chain]

    def emit_seq(lit_start: int, lit_len: int, match_off: int, match_len: int) -> None:
        tok_lit = min(lit_len, 15)
        tok_mat = min(match_len - 4, 15) if match_len > 0 else 0
        out.append((tok_lit << 4) | tok_mat)
        if lit_len >= 15:
            rem = lit_len - 15
            while rem >= 255:
                out.append(255)
                rem -= 255
            out.append(rem)
        out.extend(data[lit_start : lit_start + lit_len])
        if match_len > 0:
            out.append(match_off & 0xFF)
            out.append((match_off >> 8) & 0xFF)
            if match_len - 4 >= 15:
                rem = (match_len - 4) - 15
                while rem >= 255:
                    out.append(255)
                    rem -= 255
                out.append(rem)

    while pos <= mflimit:
        ml, off = find_best_match(pos)
        add_pos(pos)
        if ml >= 4:
            # Lazy match check: see if advancing 1 byte finds a strictly longer match!
            if pos + 1 <= mflimit:
                ml2, off2 = find_best_match(pos + 1)
                if ml2 > ml + 1:
                    pos += 1
                    add_pos(pos)
                    ml, off = ml2, off2
            emit_seq(anchor, pos - anchor, off, ml)
            for k in range(pos + 1, min(pos + ml, mflimit + 1)):
                add_pos(k)
            pos += ml
            anchor = pos
        else:
            pos += 1

    # Emit final trailing literals (no match offset at end of stream)
    rem_lit = n - anchor
    if rem_lit > 0:
        emit_seq(anchor, rem_lit, 0, 0)

    packed = bytes(out)
    # Build-time ironclad bit-exact round-trip verification!
    verify = decompress_lz4_block(packed, n)
    if verify != data:
        raise RuntimeError("LZ4-HC round-trip verification failed!")
    return packed
