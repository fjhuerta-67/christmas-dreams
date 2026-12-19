#!/usr/bin/env python3
"""
CDInteractive — Christmas Dreams
Zero-dependency procedural high-res App Icon & Steam / Steam Deck Library Artwork generator!
Produces crisp anti-aliased PNGs & multi-size Win32 .ico using only Python stdlib (math/zlib/struct).
"""

import math
import os
import struct
import sys
import zlib


def clamp(v, lo=0.0, hi=1.0):
    return lo if v < lo else (hi if v > hi else v)


def smoothstep(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0))
    return t * t * (3.0 - 2.0 * t)


def mix(a, b, t):
    return a + (b - a) * t


def blend_rgba(dst, r, g, b, a):
    if a <= 0.0:
        return dst
    if a >= 1.0:
        return (r, g, b, 1.0)
    dr, dg, db, da = dst
    oa = a + da * (1.0 - a)
    if oa <= 1e-6:
        return (0.0, 0.0, 0.0, 0.0)
    inv = 1.0 / oa
    return (
        (r * a + dr * da * (1.0 - a)) * inv,
        (g * a + dg * da * (1.0 - a)) * inv,
        (b * a + db * da * (1.0 - a)) * inv,
        oa,
    )


def write_png(path, w, h, rgba_bytes, quantize_step=1):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    # Apply subtle quantization (optional, e.g. step=4 -> 6-bit/ch) + PNG Sub filter (type 1) for 4x-6x smaller PNGs!
    if quantize_step > 1:
        q = bytearray(len(rgba_bytes))
        half = quantize_step // 2
        for i, b in enumerate(rgba_bytes):
            if (i & 3) == 3:
                q[i] = b
            else:
                v = ((b + half) // quantize_step) * quantize_step
                q[i] = 255 if v > 255 else v
        src = q
    else:
        src = rgba_bytes

    raw = bytearray()
    stride = w * 4
    for y in range(h):
        raw.append(1)  # PNG Filter Type 1 (Sub): compresses smooth sky/aurora gradients massively!
        row_off = y * stride
        raw.extend(src[row_off : row_off + 4])
        for x in range(4, stride):
            raw.append((src[row_off + x] - src[row_off + x - 4]) & 0xFF)

    def chunk(tag, data):
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), 9)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)
    return png


def write_ico(path, png_frames):
    """Write a multi-resolution Windows .ico embedding PNG frames [(size, png_bytes), ...]."""
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    n = len(png_frames)
    header = struct.pack("<HHH", 0, 1, n)
    offset = 6 + 16 * n
    entries = bytearray()
    payload = bytearray()
    for sz, pbytes in png_frames:
        dim = 0 if sz >= 256 else sz
        entries.extend(struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(pbytes), offset))
        payload.extend(pbytes)
        offset += len(pbytes)
    with open(path, "wb") as f:
        f.write(header + entries + payload)


# Compact 5x7 crisp bitmap font for festive Steam Hero/Capsule/Logo lettering!
FONT_5X7 = {
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
    "C": ["01111", "10000", "10000", "10000", "10000", "10000", "01111"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "F": ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
    "G": ["01111", "10000", "10000", "10111", "10001", "10001", "01110"],
    "H": ["10001", "10001", "10001", "11111", "10001", "10001", "10001"],
    "I": ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    "K": ["10001", "10010", "10100", "11000", "10100", "10010", "10001"],
    "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    "M": ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
    "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "U": ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
    "V": ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    "W": ["10001", "10001", "10001", "10101", "10101", "11011", "10001"],
    "X": ["10001", "10001", "01010", "00100", "01010", "10001", "10001"],
    "Y": ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    "0": ["01110", "10011", "10101", "10101", "11001", "10001", "01110"],
    "1": ["00100", "01100", "00100", "00100", "00100", "00100", "01110"],
    "6": ["01110", "10000", "11110", "10001", "10001", "10001", "01110"],
    "-": ["00000", "00000", "00000", "11111", "00000", "00000", "00000"],
    " ": ["00000", "00000", "00000", "00000", "00000", "00000", "00000"],
}


def draw_text(buf, w, h, text, cx, cy, scale, col_top, col_bot, outline_col=(0.08, 0.02, 0.06), outline_px=3):
    text = text.upper()
    gw = 6 * scale
    tw = len(text) * gw - scale
    th = 7 * scale
    x0 = int(cx - tw * 0.5)
    y0 = int(cy - th * 0.5)

    def stamp(ox, oy, c_top, c_bot, pad=0):
        for ci, ch in enumerate(text):
            rows = FONT_5X7.get(ch, FONT_5X7[" "])
            gx = x0 + ci * gw + ox
            for ry, row in enumerate(rows):
                for rx, bit in enumerate(row):
                    if bit != "1":
                        continue
                    px0 = max(0, gx + rx * scale - pad)
                    px1 = min(w, gx + (rx + 1) * scale + pad)
                    py0 = max(0, y0 + ry * scale + oy - pad)
                    py1 = min(h, y0 + (ry + 1) * scale + oy + pad)
                    for py in range(py0, py1):
                        t = clamp((py - y0) / max(th, 1))
                        r = int(clamp(mix(c_top[0], c_bot[0], t)) * 255)
                        g = int(clamp(mix(c_top[1], c_bot[1], t)) * 255)
                        b = int(clamp(mix(c_top[2], c_bot[2], t)) * 255)
                        idx = (py * w + px0) * 4
                        for _ in range(px0, px1):
                            buf[idx] = r
                            buf[idx + 1] = g
                            buf[idx + 2] = b
                            buf[idx + 3] = 255
                            idx += 4

    if outline_px > 0:
        # Soft drop shadow + crisp dark candy outline
        stamp(outline_px + 2, outline_px + 3, (0.04, 0.01, 0.04), (0.04, 0.01, 0.04), pad=outline_px)
        stamp(0, 0, outline_col, outline_col, pad=outline_px)
    stamp(0, 0, col_top, col_bot, pad=0)


def eval_gingerbread_hero(nx, ny, aa):
    """Evaluate crisp Pixar-style Gingerbread Man with Santa Hat at local coords [-1..1]. Returns (r,g,b,a)."""
    col = (0.0, 0.0, 0.0, 0.0)
    gb = (0.76, 0.42, 0.17)
    gb_hi = (0.90, 0.56, 0.27)
    gb_sh = (0.52, 0.24, 0.08)

    # Torso + rounded arms + legs (cookie silhouette SDF)
    def sd_capsule(px, py, ax, ay, bx, by, r):
        pax, pay = px - ax, py - ay
        bax, bay = bx - ax, by - ay
        h = clamp((pax * bax + pay * bay) / max(bax * bax + bay * bay, 1e-6))
        return math.hypot(pax - bax * h, pay - bay * h) - r

    d_head = math.hypot(nx, ny + 0.18) - 0.34
    d_body = sd_capsule(nx, ny, 0.0, 0.12, 0.0, 0.54, 0.24)
    d_arm_l = sd_capsule(nx, ny, -0.18, 0.24, -0.56, 0.08, 0.115)
    d_arm_r = sd_capsule(nx, ny, 0.18, 0.24, 0.56, 0.08, 0.115)
    d_leg_l = sd_capsule(nx, ny, -0.12, 0.54, -0.24, 0.84, 0.12)
    d_leg_r = sd_capsule(nx, ny, 0.12, 0.54, 0.24, 0.84, 0.12)
    d_cookie = min(d_head, d_body, d_arm_l, d_arm_r, d_leg_l, d_leg_r)

    if d_cookie < aa * 2.5:
        a = 1.0 - smoothstep(-aa, aa, d_cookie)
        # Warm 3D baked cookie shading + glossy rim highlight
        shade = clamp(0.62 - nx * 0.28 - (ny + 0.1) * 0.25 + (-d_cookie) * 0.65)
        r = mix(gb_sh[0], gb_hi[0], shade)
        g = mix(gb_sh[1], gb_hi[1], shade)
        b = mix(gb_sh[2], gb_hi[2], shade)
        # Crisp white royal-icing outline along cookie rim
        rim = smoothstep(-0.045, -0.015, d_cookie) * (1.0 - smoothstep(-0.008, 0.012, d_cookie))
        r = mix(r, 0.99, rim * 0.65)
        g = mix(g, 0.97, rim * 0.65)
        b = mix(b, 0.94, rim * 0.65)
        col = blend_rgba(col, r, g, b, a)

        # Royal icing cuffs on wrists & ankles
        for cx, cy, rad in [(-0.46, 0.12, 0.045), (0.46, 0.12, 0.045), (-0.21, 0.76, 0.048), (0.21, 0.76, 0.048)]:
            dc = math.hypot(nx - cx, ny - cy) - rad
            if dc < aa:
                col = blend_rgba(col, 0.99, 0.98, 0.96, 1.0 - smoothstep(-aa, aa, dc))

        # Eyes (glossy dark chocolate + white sparkle!)
        for ex in (-0.12, 0.12):
            de = math.hypot(nx - ex, ny + 0.23) - 0.055
            if de < aa:
                col = blend_rgba(col, 0.10, 0.06, 0.05, 1.0 - smoothstep(-aa, aa, de))
            ds = math.hypot(nx - (ex - 0.018), ny + 0.25) - 0.020
            if ds < aa:
                col = blend_rgba(col, 1.0, 1.0, 1.0, 1.0 - smoothstep(-aa, aa, ds))
        # Rosy cheeks
        for ex in (-0.20, 0.20):
            dc = math.hypot(nx - ex, ny + 0.14) - 0.055
            if dc < aa:
                col = blend_rgba(col, 0.98, 0.42, 0.48, (1.0 - smoothstep(-aa, aa, dc)) * 0.55)
        # Big happy royal-icing smile arc!
        sm_r = abs(math.hypot(nx, ny + 0.16) - 0.14) - 0.024
        if ny > -0.14 and abs(nx) < 0.16 and sm_r < aa:
            col = blend_rgba(col, 1.0, 0.99, 0.96, 1.0 - smoothstep(-aa, aa, sm_r))

        # Festive peppermint red bow tie + 2 vibrant gumdrop buttons (emerald & gold)!
        db1 = math.hypot((nx + 0.06) * 0.9, (ny - 0.15) * 1.4) - 0.065
        db2 = math.hypot((nx - 0.06) * 0.9, (ny - 0.15) * 1.4) - 0.065
        db = min(db1, db2)
        if db < aa:
            col = blend_rgba(col, 0.96, 0.10, 0.22, 1.0 - smoothstep(-aa, aa, db))
        for by, bc in [(0.32, (0.14, 0.90, 0.36)), (0.49, (1.00, 0.82, 0.12))]:
            dg = math.hypot(nx, ny - by) - 0.062
            if dg < aa:
                col = blend_rgba(col, bc[0], bc[1], bc[2], 1.0 - smoothstep(-aa, aa, dg))
            dgh = math.hypot(nx + 0.018, ny - (by - 0.018)) - 0.020
            if dgh < aa:
                col = blend_rgba(col, 1.0, 1.0, 1.0, (1.0 - smoothstep(-aa, aa, dgh)) * 0.8)

    # Iconic tilted plush red Santa Hat + fluffy white brim + pom-pom!
    # Cone triangle leaning right toward (+0.42, -0.68)
    d_hat = sd_capsule(nx, ny, -0.22, -0.44, 0.22, -0.78, 0.18 * clamp(1.0 - (ny + 0.44) / -0.42, 0.18, 1.0))
    if ny < -0.38 and d_hat < aa * 2.0:
        a = 1.0 - smoothstep(-aa, aa, d_hat)
        sh = clamp(0.65 - nx * 0.35)
        col = blend_rgba(col, mix(0.68, 0.98, sh), mix(0.04, 0.12, sh), mix(0.08, 0.18, sh), a)
    d_brim = sd_capsule(nx, ny, -0.31, -0.43, 0.31, -0.43, 0.085)
    if d_brim < aa * 2.0:
        a = 1.0 - smoothstep(-aa, aa, d_brim)
        col = blend_rgba(col, 0.97, 0.98, 1.0, a)
    d_pom = math.hypot(nx - 0.32, ny + 0.72) - 0.105
    if d_pom < aa * 2.0:
        a = 1.0 - smoothstep(-aa, aa, d_pom)
        col = blend_rgba(col, 0.99, 0.99, 1.0, a)

    return col


def eval_star_pinata(nx, ny, aa):
    """Glittering 7-Point Mexican Posada Star Pinata at local coords [-1..1]."""
    r = math.hypot(nx, ny)
    if r > 0.95:
        return (0.0, 0.0, 0.0, 0.0)
    ang = math.atan2(ny, nx)
    # 7-pointed star SDF
    pts = 7.0
    wave = math.cos(ang * pts)
    star_r = 0.44 + 0.36 * (0.5 + 0.5 * wave) ** 2.1
    d = r - star_r
    if d > aa * 2.0:
        return (0.0, 0.0, 0.0, 0.0)
    a = 1.0 - smoothstep(-aa, aa, d)
    # Vibrant Mexican Posada rainbow stripes (Rosa Mexicano, Marigold Gold, Turquoise, Lime!)
    band = int((ang / (2.0 * math.pi) + 0.5) * 7.0) % 7
    pal = [
        (1.00, 0.12, 0.52),  # Rosa Mexicano
        (1.00, 0.82, 0.10),  # Marigold Gold
        (0.10, 0.88, 1.00),  # Turquoise
        (0.18, 0.92, 0.38),  # Lime
        (1.00, 0.22, 0.18),  # Crimson
        (0.74, 0.22, 1.00),  # Violet
        (1.00, 0.52, 0.08),  # Cempasuchil Orange
    ]
    c = pal[band]
    core = smoothstep(0.42, 0.22, r)
    rr = mix(c[0], 1.00, core * 0.45)
    gg = mix(c[1], 0.88, core * 0.45)
    bb = mix(c[2], 0.22, core * 0.45)
    # Sparkle sequins
    spark = 0.5 + 0.5 * math.sin(nx * 36.0) * math.cos(ny * 36.0)
    if spark > 0.90:
        rr, gg, bb = 1.0, 0.98, 0.82
    return (rr, gg, bb, a)


def render_polar_bg(w, h, rounded_icon=False, hero_mode=False, pinata_pos=None, hero_pos=None):
    buf = bytearray(w * h * 4)
    inv_w = 1.0 / w
    inv_h = 1.0 / h
    aa = 2.2 / min(w, h)

    # Pre-seed crisp twinkling stars
    stars = []
    seed = 20261225
    for _ in range(90 if not rounded_icon else 42):
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        sx = (seed & 0xFFFF) / 65535.0
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        sy = ((seed & 0xFFFF) / 65535.0) * 0.68
        sr = 0.0022 + ((seed >> 16) & 3) * 0.0012
        stars.append((sx, sy, sr))

    for y in range(h):
        v = y * inv_h
        for x in range(w):
            u = x * inv_w
            # Rounded squircle mask for App Icon
            mask_a = 1.0
            border_t = 0.0
            if rounded_icon:
                qx = abs(u - 0.5) - 0.34
                qy = abs(v - 0.5) - 0.34
                sd_box = math.hypot(max(qx, 0.0), max(qy, 0.0)) + min(max(qx, qy), 0.0) - 0.145
                if sd_box > aa:
                    continue
                mask_a = 1.0 - smoothstep(-aa, aa, sd_box)
                border_t = smoothstep(-0.042, -0.028, sd_box) * (1.0 - smoothstep(-0.008, 0.005, sd_box))

            # Deep midnight polar sky + sweeping Emerald/Cyan/Magenta Aurora Borealis ribbons!
            r = mix(0.03, 0.09, v)
            g = mix(0.06, 0.16, v)
            b = mix(0.18, 0.36, v)

            aur1 = math.exp(-abs(v - (0.28 + 0.09 * math.sin(u * 5.2 + 0.8))) * 9.5)
            aur2 = math.exp(-abs(v - (0.38 + 0.07 * math.cos(u * 6.4 - 0.5))) * 11.0)
            r += aur1 * 0.12 + aur2 * 0.62
            g += aur1 * 0.88 + aur2 * 0.22
            b += aur1 * 0.72 + aur2 * 0.82

            # Warm glowing full Polar Moon halo
            mx, my = (0.18, 0.22) if hero_mode else (0.78, 0.20)
            md = math.hypot((u - mx) * (w / h), v - my)
            moon = math.exp(-md * 7.0) * 0.45 + (1.0 - smoothstep(0.065, 0.075, md)) * 0.95
            r += moon * 0.95
            g += moon * 0.92
            b += moon * 0.80

            # Snowy North Pole hills at bottom
            hill = 0.78 - 0.055 * math.sin(u * 4.5 + 0.4) - 0.025 * math.cos(u * 9.0)
            if v > hill - 0.01:
                ht = smoothstep(hill - 0.008, hill + 0.008, v)
                snow_sh = clamp((v - hill) * 2.2)
                r = mix(r, mix(0.86, 0.70, snow_sh), ht)
                g = mix(g, mix(0.94, 0.84, snow_sh), ht)
                b = mix(b, mix(1.00, 0.96, snow_sh), ht)

            # Candy-cane diagonal striped festive frame for app icons!
            if border_t > 0.01:
                stripe = 1.0 if math.sin((u + v) * 38.0) > 0.0 else 0.0
                cr = mix(0.95, 1.00, stripe)
                cg = mix(0.08, 0.96, stripe)
                cb = mix(0.18, 0.94, stripe)
                r = mix(r, cr, border_t)
                g = mix(g, cg, border_t)
                b = mix(b, cb, border_t)

            col = (clamp(r), clamp(g), clamp(b), mask_a)

            # Foreground Pinata (if placed)
            if pinata_pos is not None:
                px, py, ps = pinata_pos
                pnx = (u - px) * (w / h) / ps
                pny = (v - py) / ps
                if abs(pnx) < 1.0 and abs(pny) < 1.0:
                    pr, pg, pb, pa = eval_star_pinata(pnx, pny, aa / ps)
                    col = blend_rgba(col, pr, pg, pb, pa * mask_a)

            # Foreground Gingerbread Man Hero (if placed)
            if hero_pos is not None:
                hx, hy, hs = hero_pos
                hnx = (u - hx) * (w / h) / hs
                hny = (v - hy) / hs
                if abs(hnx) < 1.1 and abs(hny) < 1.1:
                    hr, hg, hb, ha = eval_gingerbread_hero(hnx, hny, aa / hs)
                    col = blend_rgba(col, hr, hg, hb, ha * mask_a)

            idx = (y * w + x) * 4
            buf[idx] = int(clamp(col[0]) * 255)
            buf[idx + 1] = int(clamp(col[1]) * 255)
            buf[idx + 2] = int(clamp(col[2]) * 255)
            buf[idx + 3] = int(clamp(col[3]) * 255)

    # Crisp twinkling stars painted cleanly onto sky
    for sx, sy, sr in stars:
        cx, cy = int(sx * w), int(sy * h)
        rad = max(1, int(sr * min(w, h)))
        for dy in range(-rad, rad + 1):
            py = cy + dy
            if py < 0 or py >= h:
                continue
            for dx in range(-rad, rad + 1):
                px = cx + dx
                if px < 0 or px >= w:
                    continue
                if dx * dx + dy * dy <= rad * rad:
                    idx = (py * w + px) * 4
                    if buf[idx + 3] > 200 and buf[idx] < 160:
                        buf[idx] = min(255, buf[idx] + 185)
                        buf[idx + 1] = min(255, buf[idx + 1] + 205)
                        buf[idx + 2] = min(255, buf[idx + 2] + 235)
    return buf


def render_transparent_logo(w, h):
    buf = bytearray(w * h * 4)
    draw_text(buf, w, h, "CHRISTMAS", w * 0.5, h * 0.25, max(2, h // 26), (1.0, 0.94, 0.42), (1.0, 0.52, 0.14), (0.35, 0.04, 0.10), 4)
    draw_text(buf, w, h, "DREAMS", w * 0.5, h * 0.60, max(2, h // 24), (1.0, 1.0, 1.0), (0.38, 0.94, 1.0), (0.06, 0.08, 0.24), 4)
    draw_text(buf, w, h, "CDINTERACTIVE", w * 0.5, h * 0.90, max(2, h // 68), (1.0, 0.86, 0.24), (1.0, 0.68, 0.18), (0.12, 0.04, 0.08), 2)
    return buf


def generate_all(out_dir, update_repo_icons=False):
    os.makedirs(out_dir, exist_ok=True)
    steam_dir = os.path.join(out_dir, "steam_art")
    os.makedirs(steam_dir, exist_ok=True)

    # 1. Crisp 512x512 App Icon (used on Linux, Steam Deck, macOS .icns)
    icon512_buf = render_polar_bg(512, 512, rounded_icon=True, hero_pos=(0.50, 0.57, 0.43), pinata_pos=(0.24, 0.24, 0.15))
    icon512_png = write_png(os.path.join(steam_dir, "icon.png"), 512, 512, icon512_buf, quantize_step=8)

    # 2. Steam Deck / Steam Library Vertical Capsule (600x900 -> <appid>p.png)
    cap_buf = render_polar_bg(600, 900, rounded_icon=False, hero_pos=(0.45, 0.66, 0.30), pinata_pos=(0.80, 0.44, 0.125))
    draw_text(cap_buf, 600, 900, "CHRISTMAS", 300, 120, 9, (1.0, 0.94, 0.42), (1.0, 0.50, 0.12), (0.32, 0.04, 0.10), 4)
    draw_text(cap_buf, 600, 900, "DREAMS", 300, 215, 11, (1.0, 1.0, 1.0), (0.36, 0.94, 1.0), (0.06, 0.08, 0.24), 4)
    draw_text(cap_buf, 600, 900, "CDINTERACTIVE", 300, 855, 4, (1.0, 0.86, 0.26), (1.0, 0.68, 0.16), (0.08, 0.03, 0.08), 2)
    write_png(os.path.join(steam_dir, "capsule_vertical.png"), 600, 900, cap_buf, quantize_step=8)

    # 3. Steam Library Horizontal Header Capsule (920x430 -> <appid>.png)
    hdr_buf = render_polar_bg(920, 430, rounded_icon=False, hero_mode=True, hero_pos=(0.22, 0.62, 0.44), pinata_pos=(0.87, 0.28, 0.21))
    draw_text(hdr_buf, 920, 430, "CHRISTMAS", 555, 155, 8, (1.0, 0.94, 0.42), (1.0, 0.50, 0.12), (0.32, 0.04, 0.10), 4)
    draw_text(hdr_buf, 920, 430, "DREAMS", 555, 245, 10, (1.0, 1.0, 1.0), (0.36, 0.94, 1.0), (0.06, 0.08, 0.24), 4)
    draw_text(hdr_buf, 920, 430, "CDINTERACTIVE - 6DOF + FPS", 555, 345, 3, (1.0, 0.86, 0.26), (1.0, 0.68, 0.16), (0.08, 0.03, 0.08), 2)
    write_png(os.path.join(steam_dir, "header.png"), 920, 430, hdr_buf, quantize_step=8)

    # 4. Steam Deck Top Hero Banner (1280x414 -> <appid>_hero.png — clean scenic art since Steam overlays logo.png!)
    hero_buf = render_polar_bg(1280, 414, rounded_icon=False, hero_mode=True, hero_pos=(0.20, 0.62, 0.46), pinata_pos=(0.82, 0.38, 0.25))
    write_png(os.path.join(steam_dir, "hero.png"), 1280, 414, hero_buf, quantize_step=8)

    # 5. Steam Library Transparent Title Logo (800x240 -> <appid>_logo.png)
    logo_buf = render_transparent_logo(800, 240)
    write_png(os.path.join(steam_dir, "logo.png"), 800, 240, logo_buf, quantize_step=4)

    if update_repo_icons:
        # Crisp multi-size Win32 .ico (32 + 64 + 128 -> super sharp & ultra-compact <= 15 KB!) + Android xhdpi (128) & xxxhdpi (192)!
        frames = []
        for sz in (32, 64, 128):
            b = render_polar_bg(sz, sz, rounded_icon=True, hero_pos=(0.50, 0.57, 0.43), pinata_pos=(0.24, 0.24, 0.15))
            p = write_png(os.path.join(out_dir, f"icon_{sz}.png"), sz, sz, b, quantize_step=12)
            frames.append((sz, p))
        write_ico("win32/christmas_dreams.ico", frames)
        write_png("android/res/mipmap-xhdpi/ic_launcher.png", 128, 128, render_polar_bg(128, 128, rounded_icon=True, hero_pos=(0.50, 0.57, 0.43), pinata_pos=(0.24, 0.24, 0.15)), quantize_step=8)
        write_png("android/res/mipmap-xxxhdpi/ic_launcher.png", 192, 192, render_polar_bg(192, 192, rounded_icon=True, hero_pos=(0.50, 0.57, 0.43), pinata_pos=(0.24, 0.24, 0.15)), quantize_step=8)
        print(f"Updated win32/christmas_dreams.ico & Android xhdpi/xxxhdpi icons (512px PNG={len(icon512_png)} B).")


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "build_art"
    upd = "--update-repo-icons" in sys.argv[2:]
    generate_all(out, update_repo_icons=upd)
