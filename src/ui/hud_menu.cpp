#include "ui/hud_menu.h"
#include "game/benchmark.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cd {

namespace {

// Compact 5x7 procedural bitmap font (5 columns of 7-bit bitmasks, LSB=top row).
// Zero external font files — ~400 bytes total!
struct Glyph5 {
    char ch;
    u8   col[5];
};

static const Glyph5 kFont[] = {
    {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}}, {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
    {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}}, {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
    {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}}, {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
    {'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}}, {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
    {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}}, {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}},
    {'K', {0x7F, 0x08, 0x14, 0x22, 0x41}}, {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
    {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}}, {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
    {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}}, {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
    {'Q', {0x3E, 0x41, 0x51, 0x21, 0x5E}}, {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
    {'S', {0x46, 0x49, 0x49, 0x49, 0x31}}, {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
    {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}}, {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
    {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}}, {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
    {'Y', {0x07, 0x08, 0x70, 0x08, 0x07}}, {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
    {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}}, {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
    {'2', {0x42, 0x61, 0x51, 0x49, 0x46}}, {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
    {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}}, {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
    {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}}, {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
    {'8', {0x36, 0x49, 0x49, 0x49, 0x36}}, {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},
    {':', {0x00, 0x36, 0x36, 0x00, 0x00}}, {'/', {0x20, 0x10, 0x08, 0x04, 0x02}},
    {'-', {0x08, 0x08, 0x08, 0x08, 0x08}}, {'+', {0x08, 0x08, 0x3E, 0x08, 0x08}},
    {'.', {0x00, 0x60, 0x60, 0x00, 0x00}}, {'!', {0x00, 0x00, 0x5F, 0x00, 0x00}},
    {'(', {0x00, 0x1C, 0x22, 0x41, 0x00}}, {')', {0x00, 0x41, 0x22, 0x1C, 0x00}},
    {'[', {0x00, 0x7F, 0x41, 0x41, 0x00}}, {']', {0x00, 0x41, 0x41, 0x7F, 0x00}},
    {'%', {0x23, 0x13, 0x08, 0x64, 0x62}}, {'<', {0x08, 0x14, 0x22, 0x41, 0x00}},
    {'>', {0x00, 0x41, 0x22, 0x14, 0x08}}, {'^', {0x04, 0x02, 0x01, 0x02, 0x04}},
    {'*', {0x14, 0x08, 0x3E, 0x08, 0x14}}, {'_', {0x40, 0x40, 0x40, 0x40, 0x40}},
    {',', {0x00, 0x50, 0x30, 0x00, 0x00}}, {'&', {0x36, 0x49, 0x55, 0x22, 0x50}},
    {'?', {0x02, 0x01, 0x51, 0x09, 0x06}}, {'\'', {0x00, 0x05, 0x03, 0x00, 0x00}},
    {'@', {0x3E, 0x41, 0x5D, 0x55, 0x1E}}, {'$',  {0x24, 0x2A, 0x7F, 0x2A, 0x12}},
};

const u8* find_glyph(char ch) {
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    for (const auto& g : kFont) {
        if (g.ch == ch) return g.col;
    }
    return nullptr;
}

struct UiBuilder {
    std::vector<UiVertex>& verts;
    f32 aspect;

    void quad(f32 x, f32 y, f32 w, f32 h, f32 r, f32 g, f32 b, f32 a) {
        UiVertex v0{x,     y,     0, 0, r, g, b, a};
        UiVertex v1{x + w, y,     0, 0, r, g, b, a};
        UiVertex v2{x + w, y + h, 0, 0, r, g, b, a};
        UiVertex v3{x,     y + h, 0, 0, r, g, b, a};
        verts.push_back(v0); verts.push_back(v1); verts.push_back(v2);
        verts.push_back(v0); verts.push_back(v2); verts.push_back(v3);
    }

    void box_framed(f32 x, f32 y, f32 w, f32 h, f32 border_h,
                    f32 br, f32 bg, f32 bb, f32 ba,
                    f32 fr, f32 fg, f32 fb, f32 fa) {
        f32 bw = border_h / max_val(aspect, 0.5f);
        quad(x - bw, y - border_h, w + bw * 2.0f, h + border_h * 2.0f, br, bg, bb, ba);
        quad(x, y, w, h, fr, fg, fb, fa);
    }

    f32 text_width(const char* s, f32 char_h) const {
        if (!s || !s[0]) return 0.0f;
        f32 px_w = (char_h / 7.0f) / max_val(aspect, 0.5f);
        return static_cast<f32>(std::strlen(s)) * (6.0f * px_w);
    }

    void text(f32 x, f32 y, f32 char_h, const char* s, f32 r, f32 g, f32 b, f32 a = 1.0f, bool shadow = true) {
        if (!s) return;
        f32 py = char_h / 7.0f;
        f32 px = py / max_val(aspect, 0.5f);
        f32 cx = x;
        for (const char* p = s; *p; ++p) {
            const u8* col = find_glyph(*p);
            if (col) {
                u8 rem[5] = {col[0], col[1], col[2], col[3], col[4]};
                for (int c = 0; c < 5; ++c) {
                    for (int r0 = 0; r0 < 7; ++r0) {
                        if (!(rem[c] & (1u << r0))) continue;
                        int vr1 = r0 + 1;
                        while (vr1 < 7 && (rem[c] & (1u << vr1))) ++vr1;
                        u8 vmask = static_cast<u8>((1u << vr1) - (1u << r0));
                        int vc1 = c + 1;
                        while (vc1 < 5 && ((rem[vc1] & vmask) == vmask)) ++vc1;

                        int hc1 = c + 1;
                        while (hc1 < 5 && (rem[hc1] & (1u << r0))) ++hc1;
                        int hr1 = r0 + 1;
                        while (hr1 < 7) {
                            bool ok = true;
                            for (int k = c; k < hc1; ++k) if (!(rem[k] & (1u << hr1))) { ok = false; break; }
                            if (!ok) break;
                            ++hr1;
                        }

                        int ec = vc1, er = vr1;
                        if ((hr1 - r0) * (hc1 - c) > (vr1 - r0) * (vc1 - c)) { ec = hc1; er = hr1; }
                        u8 cmask = static_cast<u8>((1u << er) - (1u << r0));
                        for (int k = c; k < ec; ++k) rem[k] = static_cast<u8>(rem[k] & ~cmask);

                        f32 qw = (static_cast<f32>(ec - c) + 0.05f) * px;
                        f32 qh = (static_cast<f32>(er - r0) + 0.05f) * py;
                        if (shadow) {
                            quad(cx + (c + 0.5f) * px, y + (r0 + 0.5f) * py, qw, qh, 0.02f, 0.02f, 0.04f, a * 0.75f);
                        }
                        quad(cx + c * px, y + r0 * py, qw, qh, r, g, b, a);
                    }
                }
            }
            cx += 6.0f * px;
        }
    }

    void text_centered(f32 cx, f32 y, f32 char_h, const char* s, f32 r, f32 g, f32 b, f32 a = 1.0f) {
        f32 tw = text_width(s, char_h);
        text(cx - tw * 0.5f, y, char_h, s, r, g, b, a, true);
    }

    // Auto-fitting single-line text: shrinks font cleanly whenever needed so text NEVER overflows its box!
    void text_fit(f32 x, f32 y, f32 max_w, f32 char_h, const char* s, f32 r, f32 g, f32 b, f32 a = 1.0f, bool shadow = true) {
        if (!s || !s[0] || max_w <= 0.001f) return;
        f32 tw = text_width(s, char_h);
        f32 h  = char_h;
        if (tw > max_w) {
            h = char_h * (max_w / tw);
            y += (char_h - h) * 0.5f;
        }
        text(x, y, h, s, r, g, b, a, shadow);
    }

    void text_centered_fit(f32 cx, f32 y, f32 max_w, f32 char_h, const char* s, f32 r, f32 g, f32 b, f32 a = 1.0f) {
        if (!s || !s[0] || max_w <= 0.001f) return;
        f32 tw = text_width(s, char_h);
        f32 h  = char_h;
        if (tw > max_w) {
            h = char_h * (max_w / tw);
            y += (char_h - h) * 0.5f;
            tw = max_w;
        }
        text(cx - tw * 0.5f, y, h, s, r, g, b, a, true);
    }

    // True word-wrapping paragraph renderer with optional typewriter limit (max_chars >= 0)!
    // Guarantees EVERY wrapped line stays strictly inside [x .. x + max_w] and [y .. y + max_h]!
    void text_wrapped(
        f32 x, f32 y, f32 max_w, f32 max_h, f32 char_h, f32 line_step,
        const char* s, f32 r, f32 g, f32 b, f32 a = 1.0f, bool centered = false, int max_chars = -1) {
        if (!s || !s[0] || max_w <= 0.001f) return;
        f32 px_w = (char_h / 7.0f) / max_val(aspect, 0.5f);
        f32 char_adv = 6.0f * px_w;
        int max_cols = max_val(4, static_cast<int>(max_w / max_val(char_adv, 1e-5f)));

        f32 cur_y = y;
        int emitted = 0;
        const char* p = s;
        while (*p && (cur_y + char_h <= y + max_h + 0.002f)) {
            while (*p == ' ') ++p;
            if (!*p) break;
            if (*p == '\n') { ++p; cur_y += line_step; continue; }

            // Find longest prefix of words fitting within max_cols!
            int len = 0;
            int last_space = -1;
            while (p[len] && p[len] != '\n' && len < max_cols) {
                if (p[len] == ' ') last_space = len;
                ++len;
            }
            if (p[len] != '\0' && p[len] != '\n' && p[len] != ' ' && last_space > 0) {
                len = last_space;
            }
            // Trim trailing spaces
            int vis_len = len;
            while (vis_len > 0 && p[vis_len - 1] == ' ') --vis_len;

            int take = vis_len;
            if (max_chars >= 0) {
                int rem = max_chars - emitted;
                if (rem <= 0) break;
                if (take > rem) take = rem;
            }
            if (take > 0) {
                char line[128];
                int n = min_val(take, 127);
                std::memcpy(line, p, static_cast<std::size_t>(n));
                line[n] = '\0';
                if (centered) {
                    text_centered_fit(x + max_w * 0.5f, cur_y, max_w, char_h, line, r, g, b, a);
                } else {
                    text_fit(x, cur_y, max_w, char_h, line, r, g, b, a, true);
                }
            }
            emitted += vis_len + 1;
            p += len;
            if (*p == '\n') ++p;
            cur_y += line_step;
        }
    }

    // Festive Holiday Calligraphic / Cursive Script renderer (~0.8 KB, 0 FPS impact!)
    // Adds graceful forward cursive slant, calligraphic broad-nib stroke weight, golden drop-shadow & ribbon flourish!
    void text_script(f32 x, f32 y, f32 char_h, const char* s, f32 r, f32 g, f32 b, f32 a = 1.0f, bool flourish = true) {
        if (!s || !s[0]) return;
        f32 py = char_h / 7.0f;
        f32 px = py / max_val(aspect, 0.5f);
        f32 cx = x;
        bool word_start = true;
        for (const char* p = s; *p; ++p) {
            if (*p == ' ') {
                cx += 4.5f * px;
                word_start = true;
                continue;
            }
            const u8* col = find_glyph(*p);
            // Capitalize word initials slightly taller like real holiday calligraphy!
            f32 scale_y = word_start ? 1.14f : 0.94f;
            f32 y_off   = word_start ? (-0.7f * py) : (0.4f * py);
            if (col) {
                for (int c = 0; c < 5; ++c) {
                    u8 bits = col[c];
                    for (int row = 0; row < 7; ++row) {
                        if (bits & (1u << row)) {
                            // Forward 22-degree cursive italic shear!
                            f32 shear = (6.0f - static_cast<f32>(row)) * 0.42f * px;
                            f32 qx = cx + c * px * 0.94f + shear;
                            f32 qy = y + y_off + row * py * scale_y;
                            // Broad-nib calligraphic horizontal thickening + crisp dark drop shadow
                            quad(qx + 0.55f * px, qy + 0.55f * py, px * 1.28f, py * scale_y * 1.08f, 0.04f, 0.02f, 0.03f, a * 0.78f);
                            quad(qx, qy, px * 1.28f, py * scale_y * 1.08f, r, g, b, a);
                        }
                    }
                }
                // Delicate cursive baseline connector stroke between letters inside a word!
                if (*(p + 1) != '\0' && *(p + 1) != ' ') {
                    quad(cx + 4.3f * px, y + y_off + 6.1f * py * scale_y, px * 1.4f, py * 0.55f, r, g, b, a * 0.85f);
                }
            }
            cx += 5.45f * px;
            word_start = false;
        }
        // Subtle sweeping calligraphic gold underline swash beneath major titles/banners!
        if (flourish) {
            f32 sw = cx - x;
            quad(x + sw * 0.06f, y + char_h * 1.12f, sw * 0.88f, py * 0.55f, 1.0f, 0.82f, 0.24f, a * 0.75f);
            quad(x + sw * 0.22f, y + char_h * 1.24f, sw * 0.56f, py * 0.35f, 1.0f, 0.82f, 0.24f, a * 0.45f);
        }
    }

    void text_script_centered(f32 cx, f32 y, f32 char_h, const char* s, f32 r, f32 g, f32 b, f32 a = 1.0f, bool flourish = true) {
        if (!s || !s[0]) return;
        f32 py = char_h / 7.0f;
        f32 px = py / max_val(aspect, 0.5f);
        f32 tw = static_cast<f32>(std::strlen(s)) * (5.35f * px);
        text_script(cx - tw * 0.5f, y, char_h, s, r, g, b, a, flourish);
    }

    void text_script_centered_fit(f32 cx, f32 y, f32 max_w, f32 char_h, const char* s, f32 r, f32 g, f32 b, f32 a = 1.0f, bool flourish = true) {
        if (!s || !s[0] || max_w <= 0.001f) return;
        f32 py = char_h / 7.0f;
        f32 px = py / max_val(aspect, 0.5f);
        f32 tw = static_cast<f32>(std::strlen(s)) * (5.55f * px);
        f32 h  = char_h;
        if (tw > max_w) {
            h = char_h * (max_w / tw);
            y += (char_h - h) * 0.5f;
        }
        text_script_centered(cx, y, h, s, r, g, b, a, flourish);
    }

    // Draws a crisp triangle for Santa hats, pine trees, cartoon flames, wings & comic speech tails!
    void tri(f32 x0, f32 y0, f32 x1, f32 y1, f32 x2, f32 y2, f32 r, f32 g, f32 b, f32 a) {
        verts.push_back({x0, y0, 0, 0, r, g, b, a});
        verts.push_back({x1, y1, 0, 0, r, g, b, a});
        verts.push_back({x2, y2, 0, 0, r, g, b, a});
    }

    // Draws a crisp small circle/octagonal badge for Gingerbread cookie icons & portrait features!
    void dot(f32 cx, f32 cy, f32 rad_y, f32 r, f32 g, f32 b, f32 a) {
        f32 rx = rad_y / max_val(aspect, 0.5f);
        quad(cx - rx, cy - rad_y * 0.65f, rx * 2.0f, rad_y * 1.30f, r, g, b, a);
        quad(cx - rx * 0.65f, cy - rad_y, rx * 1.30f, rad_y * 2.0f, r, g, b, a);
    }

    // Draws a crisp limited-motion comic speech bubble with triangle tail & auto-wrapped text!
    void speech_bubble(f32 x, f32 y, f32 w, f32 h, f32 tail_x, f32 tail_y, const char* msg, f32 char_h = 0.019f) {
        box_framed(x, y, w, h, 0.004f, 0.08f, 0.06f, 0.10f, 0.96f, 1.0f, 0.98f, 0.92f, 0.98f);
        tri(x + w * 0.35f, y + h, x + w * 0.50f, y + h, tail_x, tail_y, 1.0f, 0.98f, 0.92f, 0.98f);
        f32 pad_x = 0.014f;
        f32 inner_w = max_val(0.05f, w - pad_x * 2.0f);
        if (text_width(msg, char_h) <= inner_w) {
            text_centered_fit(x + w * 0.5f, y + (h - char_h) * 0.5f, inner_w, char_h, msg, 0.14f, 0.06f, 0.10f, 1.0f);
        } else {
            f32 lh = min_val(char_h * 0.92f, h * 0.34f);
            text_wrapped(x + pad_x, y + h * 0.16f, inner_w, h * 0.78f, lh, lh * 1.45f, msg, 0.14f, 0.06f, 0.10f, 1.0f, true);
        }
    }
};

// Returns pointer to the bind slot [0..9] in Config::binds for interactive key rebinding.
KeyCode* bind_slot_ptr(Config& cfg, i32 slot) {
    switch (slot) {
        case 0: return &cfg.binds.move_fwd;
        case 1: return &cfg.binds.move_back;
        case 2: return &cfg.binds.strafe_left;
        case 3: return &cfg.binds.strafe_right;
        case 4: return &cfg.binds.jump_up;
        case 5: return &cfg.binds.crouch_down;
        case 6: return &cfg.binds.roll_left;
        case 7: return &cfg.binds.roll_right;
        case 8: return &cfg.binds.sprint_boost;
        case 9: return &cfg.binds.fire;
        default: return nullptr;
    }
}

i32 page_item_count(MenuPage p) {
    if (p == MenuPage::Main) return 12;
    if (p == MenuPage::Controls) return 19;
    if (p == MenuPage::PartyMatch) return 14;
    return 20;  // Advanced: 4 Sound + 5 Video + 9 Quality/Filter/AA/SSAA/C64/Flare/FOV/Cap/Cam + Apply + Back
}

void draw_gingerbread_face(UiBuilder& ui, f32 cx, f32 cy, f32 h, const GameWorld& w) {
    f32 aspect = max_val(ui.aspect, 0.5f);
    f32 fw = h / aspect;

    // Shimmering Rainbow-Gold Invincibility Aura Frame when Treat Jar is active!
    bool inv = (w.invincible_timer > 0.0f);
    bool bleep = (w.face_bleep_timer > 0.0f);
    bool hurt = (w.face_hurt_timer > 0.0f);
    bool happy = (w.face_happy_timer > 0.0f);

    if (inv) {
        f32 p = w.sim_time * 6.0f;
        f32 ar = 0.65f + 0.35f * std::sin(p);
        f32 ag = 0.65f + 0.35f * std::sin(p + 2.1f);
        f32 ab = 0.55f + 0.45f * std::sin(p + 4.2f);
        ui.box_framed(cx - fw * 0.54f, cy - h * 0.50f, fw * 1.08f, h, 0.005f, ar, ag, ab, 0.98f, 0.14f, 0.10f, 0.04f, 0.92f);
    } else {
        ui.box_framed(cx - fw * 0.52f, cy - h * 0.48f, fw * 1.04f, h * 0.96f, 0.0035f, 0.96f, 0.76f, 0.22f, 0.95f, 0.10f, 0.06f, 0.05f, 0.92f);
    }

    // Warm Baked Gingerbread Cookie Head + Frosted Royal Icing Crown!
    f32 cr = hurt ? 0.80f : (inv ? 0.90f : 0.66f);
    f32 cg = hurt ? 0.30f : (inv ? 0.64f : 0.36f);
    f32 cb = hurt ? 0.16f : (inv ? 0.22f : 0.16f);
    ui.dot(cx, cy, h * 0.38f, cr, cg, cb, 1.0f);
    // Cute frosted white scalloped icing hairline across forehead
    ui.quad(cx - fw * 0.24f, cy - h * 0.30f, fw * 0.48f, h * 0.055f, 0.98f, 0.97f, 0.95f, 1.0f);

    // Classic Doomguy glancing button eyes!
    f32 glance = (bleep || hurt) ? 0.0f : (std::sin(w.sim_time * 1.3f) * fw * 0.045f);
    f32 eye_y  = cy - h * 0.08f;
    f32 eye_dx = fw * 0.14f;
    f32 eye_r  = bleep ? (h * 0.085f) : (h * 0.062f);
    // White sclera on shock / golden shimmer on invincible / glossy coal buttons normally!
    if (bleep) {
        ui.dot(cx - eye_dx, eye_y, eye_r, 1.0f, 1.0f, 1.0f, 1.0f);
        ui.dot(cx + eye_dx, eye_y, eye_r, 1.0f, 1.0f, 1.0f, 1.0f);
        ui.dot(cx - eye_dx, eye_y, eye_r * 0.45f, 0.05f, 0.05f, 0.08f, 1.0f);
        ui.dot(cx + eye_dx, eye_y, eye_r * 0.45f, 0.05f, 0.05f, 0.08f, 1.0f);
    } else if (inv) {
        ui.dot(cx - eye_dx + glance, eye_y, eye_r, 1.0f, 0.92f, 0.24f, 1.0f);
        ui.dot(cx + eye_dx + glance, eye_y, eye_r, 1.0f, 0.92f, 0.24f, 1.0f);
    } else {
        ui.dot(cx - eye_dx + glance, eye_y, eye_r, 0.05f, 0.05f, 0.08f, 1.0f);
        ui.dot(cx + eye_dx + glance, eye_y, eye_r, 0.05f, 0.05f, 0.08f, 1.0f);
        ui.dot(cx - eye_dx + glance - fw * 0.015f, eye_y - h * 0.02f, eye_r * 0.30f, 1.0f, 1.0f, 1.0f, 1.0f);
        ui.dot(cx + eye_dx + glance - fw * 0.015f, eye_y - h * 0.02f, eye_r * 0.30f, 1.0f, 1.0f, 1.0f, 1.0f);
    }

    // Rosy Toy-Story Pink Cheeks!
    ui.dot(cx - fw * 0.22f, cy + h * 0.06f, h * 0.055f, 1.0f, 0.42f, 0.52f, 0.72f);
    ui.dot(cx + fw * 0.22f, cy + h * 0.06f, h * 0.055f, 1.0f, 0.42f, 0.52f, 0.72f);

    // Expressive Mouth (Frosted Icing Smile / Big Ally Grin / Nibble Wince / Censor Bar!)
    if (bleep) {
        ui.quad(cx - fw * 0.24f, cy + h * 0.11f, fw * 0.48f, h * 0.12f, 0.05f, 0.05f, 0.08f, 1.0f);
        ui.text_centered(cx, cy + h * 0.135f, h * 0.075f, "BLEEP!", 1.0f, 0.84f, 0.20f, 1.0f);
    } else if (hurt) {
        // Wincing jagged mouth!
        ui.quad(cx - fw * 0.16f, cy + h * 0.16f, fw * 0.32f, h * 0.05f, 0.98f, 0.95f, 0.90f, 1.0f);
        ui.quad(cx - fw * 0.18f, cy + h * 0.20f, fw * 0.08f, h * 0.05f, 0.98f, 0.95f, 0.90f, 1.0f);
        ui.quad(cx + fw * 0.10f, cy + h * 0.20f, fw * 0.08f, h * 0.05f, 0.98f, 0.95f, 0.90f, 1.0f);
    } else if (happy || inv) {
        // Huge joyful Christmas ear-to-ear grin!
        ui.quad(cx - fw * 0.20f, cy + h * 0.14f, fw * 0.40f, h * 0.11f, 0.98f, 0.98f, 0.96f, 1.0f);
        ui.quad(cx - fw * 0.24f, cy + h * 0.10f, fw * 0.08f, h * 0.08f, 0.98f, 0.98f, 0.96f, 1.0f);
        ui.quad(cx + fw * 0.16f, cy + h * 0.10f, fw * 0.08f, h * 0.08f, 0.98f, 0.98f, 0.96f, 1.0f);
    } else {
        // Classic cheerful frosting smile!
        ui.quad(cx - fw * 0.15f, cy + h * 0.18f, fw * 0.30f, h * 0.055f, 0.98f, 0.97f, 0.95f, 1.0f);
        ui.quad(cx - fw * 0.20f, cy + h * 0.14f, fw * 0.07f, h * 0.055f, 0.98f, 0.97f, 0.95f, 1.0f);
        ui.quad(cx + fw * 0.13f, cy + h * 0.14f, fw * 0.07f, h * 0.055f, 0.98f, 0.97f, 0.95f, 1.0f);
    }
}

// =================================================================================================
// OLD-SCHOOL CARTOON CHARACTER SPRITES (Limited-Motion 6 FPS Cel Cadence — Zero External Bitmaps!)
// =================================================================================================

void draw_cartoon_ginger(
    UiBuilder& ui, f32 cx, f32 cy, f32 h, int frame,
    bool talking, bool aviator_goggles, bool cheering, bool winking, bool with_medal) {
    f32 w = h / max_val(ui.aspect, 0.5f);
    f32 bob = ((frame % 2) == 0) ? 0.0f : (-h * 0.022f);
    cy += bob;
    const f32 cr = 0.68f, cg = 0.36f, cb = 0.15f;

    // Legs & white icing ankle cuffs
    ui.quad(cx - w * 0.16f, cy + h * 0.20f, w * 0.12f, h * 0.25f, cr, cg, cb, 1.0f);
    ui.quad(cx + w * 0.04f, cy + h * 0.20f, w * 0.12f, h * 0.25f, cr, cg, cb, 1.0f);
    ui.quad(cx - w * 0.17f, cy + h * 0.36f, w * 0.14f, h * 0.03f, 0.99f, 0.98f, 0.96f, 1.0f);
    ui.quad(cx + w * 0.03f, cy + h * 0.36f, w * 0.14f, h * 0.03f, 0.99f, 0.98f, 0.96f, 1.0f);

    // Baked Cookie Torso + Red Bow Tie + 3 Gumdrop Buttons!
    ui.dot(cx, cy + h * 0.07f, h * 0.22f, cr, cg, cb, 1.0f);
    ui.quad(cx - w * 0.18f, cy + h * 0.17f, w * 0.36f, h * 0.032f, 0.99f, 0.98f, 0.96f, 1.0f);
    ui.dot(cx, cy + h * 0.01f, h * 0.028f, 0.96f, 0.10f, 0.18f, 1.0f);
    ui.dot(cx, cy + h * 0.08f, h * 0.028f, 0.16f, 0.88f, 0.36f, 1.0f);
    ui.dot(cx, cy + h * 0.15f, h * 0.028f, 1.00f, 0.84f, 0.20f, 1.0f);
    // Red Christmas Bow Tie
    ui.tri(cx, cy - h * 0.08f, cx - w * 0.11f, cy - h * 0.12f, cx - w * 0.11f, cy - h * 0.04f, 0.94f, 0.08f, 0.16f, 1.0f);
    ui.tri(cx, cy - h * 0.08f, cx + w * 0.11f, cy - h * 0.12f, cx + w * 0.11f, cy - h * 0.04f, 0.94f, 0.08f, 0.16f, 1.0f);
    ui.dot(cx, cy - h * 0.08f, h * 0.026f, 1.00f, 0.84f, 0.20f, 1.0f);

    // Optional Golden "Chief Friend of Christmas" Star Medal!
    if (with_medal) {
        ui.quad(cx - w * 0.02f, cy - h * 0.06f, w * 0.04f, h * 0.12f, 0.16f, 0.62f, 1.0f, 1.0f);
        ui.dot(cx, cy + h * 0.07f, h * 0.068f, 1.0f, 0.86f, 0.18f, 1.0f);
        ui.dot(cx, cy + h * 0.07f, h * 0.032f, 1.0f, 0.98f, 0.80f, 1.0f);
    }

    // Animated Arms (waving / cheering at 6 FPS cartoon cadence!)
    f32 wave = ((frame % 4) < 2) ? -h * 0.14f : -h * 0.04f;
    f32 ly = cheering ? (cy - h * 0.15f + wave * 0.4f) : (cy + h * 0.04f);
    f32 ry = (cheering || talking) ? (cy - h * 0.10f + wave) : (cy + h * 0.04f);
    ui.quad(cx - w * 0.34f, ly, w * 0.16f, h * 0.085f, cr, cg, cb, 1.0f);
    ui.dot(cx - w * 0.34f, ly + h * 0.042f, h * 0.052f, cr, cg, cb, 1.0f);
    ui.quad(cx + w * 0.18f, ry, w * 0.16f, h * 0.085f, cr, cg, cb, 1.0f);
    ui.dot(cx + w * 0.34f, ry + h * 0.042f, h * 0.052f, cr, cg, cb, 1.0f);

    // Big Expressive Gingerbread Head + Scalloped Icing Hairline + Crimson Santa Beret!
    f32 hy = cy - h * 0.25f;
    ui.dot(cx, hy, h * 0.20f, cr, cg, cb, 1.0f);
    ui.quad(cx - w * 0.15f, hy - h * 0.14f, w * 0.30f, h * 0.035f, 0.99f, 0.98f, 0.96f, 1.0f);
    // Jaunty Santa Hat!
    ui.tri(cx - w * 0.17f, hy - h * 0.14f, cx + w * 0.16f, hy - h * 0.14f, cx + w * 0.04f, hy - h * 0.38f, 0.92f, 0.08f, 0.16f, 1.0f);
    ui.quad(cx - w * 0.19f, hy - h * 0.17f, w * 0.38f, h * 0.055f, 0.98f, 0.98f, 1.00f, 1.0f);
    ui.dot(cx + w * 0.05f, hy - h * 0.38f, h * 0.055f, 0.99f, 0.99f, 1.00f, 1.0f);

    // Optional Aviator Goggles for 6DoF Pterodactyl Flight Levels!
    if (aviator_goggles) {
        ui.quad(cx - w * 0.18f, hy - h * 0.11f, w * 0.36f, h * 0.035f, 0.25f, 0.15f, 0.08f, 1.0f);
        ui.dot(cx - w * 0.08f, hy - h * 0.09f, h * 0.052f, 0.98f, 0.82f, 0.22f, 1.0f);
        ui.dot(cx + w * 0.08f, hy - h * 0.09f, h * 0.052f, 0.98f, 0.82f, 0.22f, 1.0f);
        ui.dot(cx - w * 0.08f, hy - h * 0.09f, h * 0.036f, 0.26f, 0.94f, 1.00f, 1.0f);
        ui.dot(cx + w * 0.08f, hy - h * 0.09f, h * 0.036f, 0.26f, 0.94f, 1.00f, 1.0f);
    }

    // Blinking Glossy Eyes + Rosy Cheeks!
    bool blink = ((frame % 19) == 18);
    f32 ex = w * 0.08f, ey = hy - h * 0.03f;
    if (blink) {
        ui.quad(cx - ex - w * 0.03f, ey, w * 0.06f, h * 0.015f, 0.05f, 0.05f, 0.08f, 1.0f);
        ui.quad(cx + ex - w * 0.03f, ey, w * 0.06f, h * 0.015f, 0.05f, 0.05f, 0.08f, 1.0f);
    } else {
        ui.dot(cx - ex, ey, h * 0.036f, 0.05f, 0.05f, 0.08f, 1.0f);
        ui.dot(cx - ex - w * 0.01f, ey - h * 0.01f, h * 0.013f, 1.0f, 1.0f, 1.0f, 1.0f);
        if (winking && ((frame % 10) >= 4)) {
            ui.quad(cx + ex - w * 0.035f, ey, w * 0.07f, h * 0.018f, 0.05f, 0.05f, 0.08f, 1.0f);
        } else {
            ui.dot(cx + ex, ey, h * 0.036f, 0.05f, 0.05f, 0.08f, 1.0f);
            ui.dot(cx + ex - w * 0.01f, ey - h * 0.01f, h * 0.013f, 1.0f, 1.0f, 1.0f, 1.0f);
        }
    }
    ui.dot(cx - w * 0.13f, hy + h * 0.04f, h * 0.034f, 1.0f, 0.42f, 0.56f, 0.78f);
    ui.dot(cx + w * 0.13f, hy + h * 0.04f, h * 0.034f, 1.0f, 0.42f, 0.56f, 0.78f);

    // Animated Talking Mouth OR Big Joyful Grin!
    if (talking && ((frame % 2) == 1)) {
        ui.dot(cx, hy + h * 0.085f, h * 0.048f, 0.20f, 0.05f, 0.08f, 1.0f);
        ui.quad(cx - w * 0.05f, hy + h * 0.06f, w * 0.10f, h * 0.018f, 1.0f, 0.98f, 0.96f, 1.0f);
    } else {
        ui.quad(cx - w * 0.09f, hy + h * 0.08f, w * 0.18f, h * 0.032f, 0.99f, 0.98f, 0.96f, 1.0f);
        ui.quad(cx - w * 0.11f, hy + h * 0.06f, w * 0.04f, h * 0.032f, 0.99f, 0.98f, 0.96f, 1.0f);
        ui.quad(cx + w * 0.07f, hy + h * 0.06f, w * 0.04f, h * 0.032f, 0.99f, 0.98f, 0.96f, 1.0f);
    }
}

void draw_cartoon_santa(UiBuilder& ui, f32 cx, f32 cy, f32 h, int frame, bool laughing) {
    f32 w = h / max_val(ui.aspect, 0.5f);
    f32 jiggle = (laughing && (frame % 2 == 1)) ? (-h * 0.032f) : 0.0f;
    cy += jiggle;
    // Jolly Big Crimson Suit + Black Belt + Golden Buckle!
    ui.dot(cx, cy + h * 0.09f, h * 0.27f, 0.90f, 0.08f, 0.14f, 1.0f);
    ui.quad(cx - w * 0.26f, cy + h * 0.08f, w * 0.52f, h * 0.06f, 0.08f, 0.08f, 0.10f, 1.0f);
    ui.box_framed(cx - w * 0.05f, cy + h * 0.085f, w * 0.10f, h * 0.05f, 0.004f, 1.0f, 0.84f, 0.18f, 1.0f, 0.12f, 0.08f, 0.06f, 1.0f);
    ui.quad(cx - w * 0.20f, cy + h * 0.30f, w * 0.40f, h * 0.055f, 0.98f, 0.98f, 1.0f, 1.0f);
    // Waving Crimson Arms!
    f32 arm_y = laughing ? (cy - h * 0.14f - jiggle * 1.4f) : (cy + h * 0.02f);
    ui.quad(cx - w * 0.42f, arm_y, w * 0.20f, h * 0.09f, 0.90f, 0.08f, 0.14f, 1.0f);
    ui.dot(cx - w * 0.42f, arm_y + h * 0.045f, h * 0.055f, 0.98f, 0.98f, 1.0f, 1.0f);
    ui.quad(cx + w * 0.22f, arm_y, w * 0.20f, h * 0.09f, 0.90f, 0.08f, 0.14f, 1.0f);
    ui.dot(cx + w * 0.42f, arm_y + h * 0.045f, h * 0.055f, 0.98f, 0.98f, 1.0f, 1.0f);
    // Rosy Face, Fluffy White Beard & Classic Santa Hat!
    f32 hy = cy - h * 0.22f;
    ui.dot(cx, hy, h * 0.16f, 1.00f, 0.80f, 0.68f, 1.0f);
    ui.dot(cx, hy + h * 0.11f, h * 0.15f, 0.98f, 0.98f, 1.0f, 1.0f);
    ui.dot(cx - w * 0.08f, hy + h * 0.07f, h * 0.08f, 0.98f, 0.98f, 1.0f, 1.0f);
    ui.dot(cx + w * 0.08f, hy + h * 0.07f, h * 0.08f, 0.98f, 0.98f, 1.0f, 1.0f);
    ui.tri(cx - w * 0.16f, hy - h * 0.10f, cx + w * 0.16f, hy - h * 0.10f, cx - w * 0.08f, hy - h * 0.34f, 0.92f, 0.08f, 0.14f, 1.0f);
    ui.quad(cx - w * 0.17f, hy - h * 0.13f, w * 0.34f, h * 0.055f, 0.99f, 0.99f, 1.0f, 1.0f);
    ui.dot(cx - w * 0.09f, hy - h * 0.34f, h * 0.052f, 0.99f, 0.99f, 1.0f, 1.0f);
    // Twinkling Laughing Eyes & Rosy Nose!
    ui.dot(cx - w * 0.06f, hy - h * 0.03f, h * 0.025f, 0.06f, 0.06f, 0.10f, 1.0f);
    ui.dot(cx + w * 0.06f, hy - h * 0.03f, h * 0.025f, 0.06f, 0.06f, 0.10f, 1.0f);
    ui.dot(cx, hy + h * 0.01f, h * 0.032f, 0.98f, 0.38f, 0.42f, 1.0f);
    if (laughing) {
        ui.dot(cx, hy + h * 0.07f, h * 0.042f, 0.48f, 0.06f, 0.10f, 1.0f);
    }
}

void draw_cartoon_pterodactyl(UiBuilder& ui, f32 cx, f32 cy, f32 h, int frame) {
    f32 w = h / max_val(ui.aspect, 0.5f);
    f32 flap = ((frame % 2) == 0) ? (-h * 0.24f) : (h * 0.16f);
    const f32 tr = 0.12f, tg = 0.76f, tb = 0.86f;
    const f32 cr = 0.96f, cg = 0.24f, cb = 0.36f;
    // Sweeping animated coral/teal wings!
    ui.tri(cx - w * 0.08f, cy, cx - w * 0.58f, cy + flap, cx - w * 0.24f, cy + h * 0.14f, cr, cg, cb, 1.0f);
    ui.tri(cx + w * 0.08f, cy, cx + w * 0.58f, cy + flap, cx + w * 0.24f, cy + h * 0.14f, cr, cg, cb, 1.0f);
    ui.dot(cx, cy + h * 0.04f, h * 0.14f, tr, tg, tb, 1.0f);
    // Friendly Head Crest & Golden Beak!
    ui.dot(cx + w * 0.08f, cy - h * 0.12f, h * 0.10f, tr, tg, tb, 1.0f);
    ui.tri(cx + w * 0.06f, cy - h * 0.18f, cx - w * 0.16f, cy - h * 0.28f, cx + w * 0.02f, cy - h * 0.09f, cr, cg, cb, 1.0f);
    ui.tri(cx + w * 0.14f, cy - h * 0.16f, cx + w * 0.36f, cy - h * 0.11f, cx + w * 0.14f, cy - h * 0.07f, 1.0f, 0.84f, 0.22f, 1.0f);
    ui.dot(cx + w * 0.11f, cy - h * 0.14f, h * 0.025f, 0.05f, 0.05f, 0.08f, 1.0f);
}

void draw_cartoon_tree(UiBuilder& ui, f32 cx, f32 base_y, f32 h, int frame) {
    f32 w = h / max_val(ui.aspect, 0.5f);
    ui.quad(cx - w * 0.06f, base_y - h * 0.14f, w * 0.12f, h * 0.14f, 0.45f, 0.22f, 0.10f, 1.0f);
    ui.tri(cx - w * 0.36f, base_y - h * 0.12f, cx + w * 0.36f, base_y - h * 0.12f, cx, base_y - h * 0.58f, 0.08f, 0.52f, 0.22f, 1.0f);
    ui.tri(cx - w * 0.28f, base_y - h * 0.38f, cx + w * 0.28f, base_y - h * 0.38f, cx, base_y - h * 0.82f, 0.10f, 0.62f, 0.26f, 1.0f);
    ui.tri(cx - w * 0.20f, base_y - h * 0.62f, cx + w * 0.20f, base_y - h * 0.62f, cx, base_y - h * 0.96f, 0.14f, 0.70f, 0.30f, 1.0f);
    // Twinkling Tree Star + Ornament Bulbs!
    f32 tw = ((frame % 2) == 0) ? 1.0f : 0.72f;
    ui.dot(cx, base_y - h * 0.98f, h * 0.055f, 1.0f * tw, 0.88f * tw, 0.22f, 1.0f);
    ui.dot(cx - w * 0.12f, base_y - h * 0.32f, h * 0.030f, 1.0f, 0.14f, 0.22f, 1.0f);
    ui.dot(cx + w * 0.14f, base_y - h * 0.26f, h * 0.030f, 0.22f, 0.94f, 1.0f, 1.0f);
    ui.dot(cx + w * 0.08f, base_y - h * 0.56f, h * 0.028f, 1.0f, 0.82f, 0.20f, 1.0f);
    ui.dot(cx - w * 0.07f, base_y - h * 0.68f, h * 0.028f, 1.0f, 0.32f, 0.88f, 1.0f);
}

struct LevelBriefingText {
    const char* line1;
    const char* line2;
    const char* line3;
    const char* line4;
    const char* objective;
};

const LevelBriefingText& briefing_for_level(u32 lvl) {
    static const LevelBriefingText kScripts[10] = {
        { // L1: Peppermint Outpost (FPS)
            "HI FOLKS! I'M GINGER THE GINGERBREAD MAN!",
            "EVERYONE AT THE NORTH POLE WANTS TO EAT ME,",
            "SO FIND THE RED, BLUE & GOLD KEYS TO OPEN",
            "THE SEALED EXIT SANCTUM & BEFRIEND ITS WARDEN!",
            "COLLECT RED -> BLUE -> GOLD KEYS & CLEAR THE SEALED EXIT!"
        },
        { // L2: The Frozen Nest (FPS + Pterodactyl Boss)
            "BBRRR! WE MADE IT TO THE FROZEN CRYSTAL NEST!",
            "A GIANT PTERODACTYL GUARDS THE GLACIER ROOST.",
            "IF I BEFRIEND HER, SHE'LL FLY ME OVER THE CANYONS!",
            "DUCK BEHIND GAZEBOS & FIND THE RED + BLUE KEYS!",
            "BEFRIEND THE GIANT PTERODACTYL & UNLOCK THE NORTH EXIT!"
        },
        { // L3: Moonlit Canyon (Pure 6DoF Flight!)
            "GOGGLES ON! WE'RE FLYING IN FULL 360-DEGREE 6DOF!",
            "MY NEW PTERODACTYL BUDDY LOVES BARREL ROLLS!",
            "DODGE HUNGRY BIRDS, DIVE THROUGH GLOWING SHAFTS,",
            "AND WATCH THE CHRISTMAS VILLAGE GLOW FAR BELOW!",
            "UNLOCK THE SKY GATES & GRAB NORTH POLE MAP PIECE 1!"
        },
        { // L4: Gingerbread Candy Factory (FPS)
            "WHOA! THE NORTH POLE CANDY & COOKIE FACTORY!",
            "PEPPERMINT GEARS & WHIPPED CREAM FOUNTAINS!",
            "DON'T GET EATEN - USE SNIPER ROOFTOPS & TUNNELS",
            "TO TURN THESE HUNGRY ELVES INTO CHEERING ALLIES!",
            "COLLECT THE KEYS INSIDE HOUSES & REACH THE EXIT GATE!"
        },
        { // L5: Plasma Crystal Tunnel (Pure 6DoF Flight!)
            "HOLD ON TIGHT! NEON PLASMA TUNNEL AHEAD!",
            "THE CRYSTAL CAVERN IS SEALED TOP TO BOTTOM.",
            "WEAVE AROUND HOT-AIR BALLOONS & ICE CHANDELIERS",
            "TO SNAG MAP PIECE 2 FOR OUR NORTH POLE QUEST!",
            "FIND ALL 3 SKY KEYS & GRAB NORTH POLE MAP PIECE 2!"
        },
        { // L6: Clockwork Toy Carousel (FPS Madness!)
            "WAIT... IS THAT CLOCKWORK CAROUSEL MUSIC?!",
            "WELCOME TO THE MADNESS TOY-BOX CAROUSEL!",
            "GIANT ABC BLOCKS, LOLLIPOPS & GIGGLY ELVES!",
            "STAY SHARP, CROUCH BEHIND HEDGES & KEEP SMILING!",
            "FIND RED, BLUE & GOLD KEYS TO ESCAPE THE CAROUSEL!"
        },
        { // L7: Polar Bear Glacier Palace (FPS)
            "WE'VE REACHED THE POLAR BEAR GLACIER PALACE!",
            "POLAR BEARS TOSS 3-WAY SNOW BOULDERS AT COOKIES,",
            "SO CLIMB THE ROOFTOP STAIRS OR BLAST UP WITH",
            "THE BUBBLE-BLOWER JETPACK FOR THE HIGH GROUND!",
            "UNLOCK ALL 3 ROYAL DOORS & REACH THE PALACE EXIT!"
        },
        { // L8: Starlight Comet Trench (Pure 6DoF Flight!)
            "FINAL FLIGHT! THE STARLIGHT COMET TRENCH!",
            "WEAVE PAST HANGING STALACTITES & SKY TRAINS!",
            "GRAB THIS LAST MAP PIECE AND WE'LL KNOW THE",
            "EXACT ROUTE STRAIGHT TO SANTA'S GRAND WORKSHOP!",
            "CLAIM THE 3RD & FINAL NORTH POLE MAP PIECE!"
        },
        { // L9: Neon Gift Vault (FPS)
            "THE NEON GIFT VAULT - SKYSCRAPERS OF PRESENTS!",
            "SANTA'S WORKSHOP IS RIGHT BEYOND THIS VAULT!",
            "EXPLORE THE ENTERABLE HOUSES & CONNECTING TUNNELS,",
            "STOCK UP ON WHIPPED CREAM BFG & TREAT JARS!",
            "UNLOCK THE GOLDEN STAR DOOR TO REACH LEVEL 10!"
        },
        { // L10: Santa's Grand Workshop (Final Boss!)
            "THIS IS IT! SANTA'S GRAND WORKSHOP!",
            "SANTA THINKS I'M JUST A TASTY CHRISTMAS SNACK...",
            "TIME TO PROVE I'M A NICE GINGERBREAD MAN!",
            "MAKE SANTA LAUGH THROUGH ALL 3 PHASES TO WIN!",
            "BEFRIEND SANTA CLAUS TO SAVE CHRISTMAS & WATCH THE ENDING!"
        },
    };
    return kScripts[clamp_val(lvl, 1u, 10u) - 1u];
}

void draw_level_briefing(UiBuilder& ui, const UiState& ui_state) {
    const u32 lvl = clamp_val(ui_state.cutscene_level, 1u, 10u);
    const bool is_6dof = (level_mode_for_index(lvl) == LevelMode::Flight6DoF);
    const f32 t = ui_state.cutscene_time;
    const int frame = static_cast<int>(t * 6.0f);  // Classic 6 FPS old-school animation!
    const auto& sc = briefing_for_level(lvl);

    // 1. Deep Polar-Night Background + Animated C64 Demoscene Aurora Raster Bars!
    ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.02f, 0.04f, 0.11f, 0.98f);
    for (int r = 0; r < 6; ++r) {
        f32 ry = 0.06f + static_cast<f32>(r) * 0.032f + std::sin(t * 2.2f + static_cast<f32>(r) * 0.7f) * 0.015f;
        f32 ph = t * 1.8f + static_cast<f32>(r) * 0.8f;
        ui.quad(0.0f, ry, 1.0f, 0.020f,
                0.15f + 0.18f * std::sin(ph), 0.45f + 0.35f * std::sin(ph + 2.0f), 0.75f + 0.25f * std::cos(ph), 0.22f);
    }
    // Twinkling retro stars across background!
    for (int s = 0; s < 22; ++s) {
        f32 sx = std::fmod(static_cast<f32>(s * 73 + 17) * 0.0137f, 0.96f) + 0.02f;
        f32 sy = std::fmod(static_cast<f32>(s * 41 + 11) * 0.0193f, 0.84f) + 0.04f;
        f32 tw = ((frame + s) % 5 == 0) ? 1.0f : 0.45f;
        ui.dot(sx, sy, 0.005f * tw, 0.90f, 0.96f, 1.0f, 0.80f * tw);
    }

    // 2. Classic Festive Header Frame (auto-fitted so long titles never overflow!)
    ui.box_framed(0.05f, 0.04f, 0.90f, 0.11f, 0.005f, 0.96f, 0.78f, 0.22f, 1.0f, 0.44f, 0.05f, 0.12f, 0.96f);
    char hdr[96];
    std::snprintf(hdr, sizeof(hdr), "Mission %u: %s", lvl, level_name_short(lvl));
    ui.text_script_centered_fit(0.50f, 0.055f, 0.84f, 0.036f, hdr, 1.0f, 0.95f, 0.74f, 1.0f, true);
    const char* mode_tag = is_6dof ? "MODE: PURE 6DOF PTERODACTYL FLIGHT" : "MODE: ON-FOOT FPS VILLAGE & MAZES";
    ui.text_centered_fit(0.50f, 0.116f, 0.84f, 0.019f, mode_tag, is_6dof ? 0.28f : 0.40f, 0.96f, is_6dof ? 1.0f : 0.54f);

    // 3. LEFT STAGE: Illustrated Old-School Gingerbread Man Portrait Box!
    ui.box_framed(0.06f, 0.19f, 0.32f, 0.62f, 0.005f, 0.96f, 0.78f, 0.22f, 1.0f, 0.04f, 0.11f, 0.24f, 0.96f);
    // Snowy winter meadow + mini pine trees inside portrait frame!
    ui.quad(0.06f, 0.65f, 0.32f, 0.16f, 0.88f, 0.94f, 1.00f, 0.95f);
    draw_cartoon_tree(ui, 0.115f, 0.67f, 0.20f, frame);
    draw_cartoon_tree(ui, 0.325f, 0.67f, 0.18f, frame + 1);
    if (is_6dof) {
        draw_cartoon_pterodactyl(ui, 0.295f, 0.32f, 0.22f, frame);
    }
    // Typewriter still actively talking for first ~4.2 seconds!
    const int total_chars = static_cast<int>(std::strlen(sc.line1) + std::strlen(sc.line2) + std::strlen(sc.line3) + std::strlen(sc.line4));
    const int shown_chars = static_cast<int>(t * 42.0f);
    const bool talking = (shown_chars < total_chars);
    draw_cartoon_ginger(ui, 0.22f, 0.56f, 0.42f, frame, talking, is_6dof, !talking, false, false);
    // Falling snow dots inside the portrait!
    for (int k = 0; k < 10; ++k) {
        f32 fx = 0.07f + std::fmod(static_cast<f32>(k) * 0.033f + std::sin(t + k) * 0.01f + 1.0f, 0.30f);
        f32 fy = 0.20f + std::fmod(static_cast<f32>(k) * 0.061f + t * 0.12f, 0.56f);
        ui.dot(fx, fy, 0.006f, 1.0f, 1.0f, 1.0f, 0.80f);
    }
    // Animated 8-bit Chiptune Equalizer Bar inside portrait footer!
    ui.quad(0.06f, 0.745f, 0.32f, 0.065f, 0.03f, 0.05f, 0.12f, 0.92f);
    for (int b = 0; b < 8; ++b) {
        f32 bh = 0.008f + 0.026f * (0.5f + 0.5f * std::sin(t * 14.0f + static_cast<f32>(b) * 1.1f));
        ui.quad(0.075f + static_cast<f32>(b) * 0.012f, 0.795f - bh, 0.008f, bh,
                (b % 2 == 0) ? 0.22f : 1.0f, (b % 2 == 0) ? 0.94f : 0.82f, (b % 2 == 0) ? 1.0f : 0.24f, 0.95f);
    }
    ui.text_fit(0.180f, 0.768f, 0.190f, 0.016f, "8-BIT CHIPTUNE ON!", 0.78f, 0.96f, 1.0f);

    // 4. RIGHT STORY DIALOGUE BOX (True Word-Wrapped Typewriter Reveal — Zero Overflow!)
    ui.box_framed(0.41f, 0.19f, 0.53f, 0.62f, 0.005f, 0.96f, 0.78f, 0.22f, 1.0f, 0.05f, 0.08f, 0.17f, 0.96f);
    ui.quad(0.41f, 0.19f, 0.53f, 0.058f, 0.10f, 0.18f, 0.34f, 0.96f);
    ui.text_fit(0.43f, 0.208f, 0.49f, 0.022f, "GINGER THE GINGERBREAD MAN:", 1.0f, 0.86f, 0.26f);

    char story_buf[384];
    std::snprintf(story_buf, sizeof(story_buf), "%s %s %s %s", sc.line1, sc.line2, sc.line3, sc.line4);
    ui.text_wrapped(0.43f, 0.270f, 0.49f, 0.295f, 0.020f, 0.038f, story_buf, 0.96f, 0.98f, 1.00f, 1.0f, false, shown_chars);

    // Highlighted Mission Objective Banner (auto word-wrapped cleanly inside cyan frame!)
    ui.box_framed(0.43f, 0.585f, 0.49f, 0.110f, 0.003f, 0.24f, 0.94f, 1.0f, 0.92f, 0.04f, 0.14f, 0.22f, 0.92f);
    ui.text_fit(0.445f, 0.597f, 0.46f, 0.016f, "MISSION OBJECTIVE:", 0.28f, 0.96f, 1.0f);
    ui.text_wrapped(0.445f, 0.626f, 0.46f, 0.062f, 0.017f, 0.027f, sc.objective, 1.0f, 0.94f, 0.72f);

    // Wrapped Controls Quick-Card strictly inside dialogue panel!
    ui.text_fit(0.43f, 0.722f, 0.49f, 0.015f, "TIPS: [1] QUIET FLUTE STEALTH | [2-5] LOUD ARMOR BREAKERS | [RMB/Z] ZOOM", 0.76f, 0.88f, 1.0f);
    ui.text_fit(0.43f, 0.758f, 0.49f, 0.015f, "[J] BUBBLE JET | [M] MAP | [F4] CYCLE 7 FX (SNOW/NOIR/2D/TV/8-BIT/DISCO)", 0.96f, 0.74f, 0.96f);

    // 5. Pulsing Retro Press-Start Footer!
    f32 pulse = 0.65f + 0.35f * std::sin(t * 6.5f);
    ui.box_framed(0.24f, 0.855f, 0.52f, 0.078f, 0.004f, 1.0f * pulse, 0.84f * pulse, 0.22f, 0.98f, 0.46f, 0.06f, 0.14f, 0.95f);
    ui.text_centered_fit(0.50f, 0.882f, 0.48f, 0.024f, "PRESS SPACE / ENTER / CLICK TO PLAY!", 1.0f, 0.98f, 0.86f);
}

void draw_cartoon_reindeer_flight(UiBuilder& ui, f32 cx, f32 cy, f32 h, int frame) {
    f32 w = h / max_val(ui.aspect, 0.5f);
    f32 gallop = ((frame % 2) == 0) ? 1.0f : -1.0f;
    const f32 br = 0.56f, bg = 0.31f, bb = 0.14f;
    const f32 lb = 0.72f, lg = 0.44f, lbb = 0.22f;

    // Sparkling Golden Magic Hoof-Trail Dust behind Santa's Flying Reindeer!
    for (int s = 0; s < 10; ++s) {
        f32 sx = cx - w * (0.48f + static_cast<f32>(s) * 0.14f);
        f32 sy = cy + h * (0.04f + std::sin(static_cast<f32>(frame) * 0.9f + static_cast<f32>(s) * 0.8f) * 0.08f);
        f32 sr = h * (0.042f - static_cast<f32>(s) * 0.003f);
        ui.dot(sx, sy, max_val(sr, h * 0.012f), 1.0f, 0.86f, (s % 2 == 0) ? 0.24f : 0.80f, 0.92f - static_cast<f32>(s) * 0.07f);
    }

    // Animated Galloping Legs + Dark Hooves!
    f32 fl_dx = gallop * w * 0.12f;
    f32 bl_dx = -gallop * w * 0.12f;
    ui.quad(cx - w * 0.30f + bl_dx, cy + h * 0.14f, w * 0.09f, h * 0.24f, br, bg, bb, 1.0f);
    ui.quad(cx - w * 0.18f - bl_dx, cy + h * 0.14f, w * 0.09f, h * 0.22f, br * 0.85f, bg * 0.85f, bb * 0.85f, 1.0f);
    ui.quad(cx + w * 0.14f + fl_dx, cy + h * 0.14f, w * 0.09f, h * 0.24f, br, bg, bb, 1.0f);
    ui.quad(cx + w * 0.24f - fl_dx, cy + h * 0.14f, w * 0.09f, h * 0.22f, br * 0.85f, bg * 0.85f, bb * 0.85f, 1.0f);
    // Golden Hooves
    ui.quad(cx - w * 0.31f + bl_dx, cy + h * 0.36f, w * 0.10f, h * 0.045f, 0.20f, 0.12f, 0.08f, 1.0f);
    ui.quad(cx + w * 0.14f + fl_dx, cy + h * 0.36f, w * 0.10f, h * 0.045f, 0.20f, 0.12f, 0.08f, 1.0f);

    // Gingerbread Man Hero Riding Triumphantly on Santa's Reindeer Back with Aviator Goggles!
    draw_cartoon_ginger(ui, cx - w * 0.02f, cy - h * 0.22f, h * 0.68f, frame, false, true, true, false, true);

    // Sleek Chestnut Reindeer Body, Cozy Belly & Festive Red Saddle Blanket + Jingle Bells!
    ui.quad(cx - w * 0.34f, cy - h * 0.05f, w * 0.68f, h * 0.24f, br, bg, bb, 1.0f);
    ui.dot(cx - w * 0.34f, cy + h * 0.06f, h * 0.11f, br, bg, bb, 1.0f);
    ui.dot(cx + w * 0.32f, cy + h * 0.05f, h * 0.12f, br, bg, bb, 1.0f);
    ui.quad(cx - w * 0.24f, cy + h * 0.11f, w * 0.48f, h * 0.08f, lb, lg, lbb, 1.0f);
    // Fluffy White Tail
    ui.dot(cx - w * 0.42f, cy - h * 0.04f, h * 0.055f, 0.98f, 0.97f, 0.95f, 1.0f);
    // Festive Red Saddle & Gold Jingle-Bell Harness Collar!
    ui.quad(cx - w * 0.15f, cy - h * 0.06f, w * 0.30f, h * 0.13f, 0.92f, 0.08f, 0.16f, 1.0f);
    ui.quad(cx + w * 0.20f, cy - h * 0.06f, w * 0.09f, h * 0.24f, 0.92f, 0.08f, 0.16f, 1.0f);
    ui.dot(cx + w * 0.245f, cy + h * 0.00f, h * 0.032f, 1.0f, 0.86f, 0.20f, 1.0f);
    ui.dot(cx + w * 0.245f, cy + h * 0.09f, h * 0.032f, 1.0f, 0.86f, 0.20f, 1.0f);

    // Graceful Neck, Smiling Reindeer Head, Branching Golden Antlers & Glowing Red Rudolph Nose!
    ui.quad(cx + w * 0.24f, cy - h * 0.26f, w * 0.16f, h * 0.24f, br, bg, bb, 1.0f);
    ui.dot(cx + w * 0.38f, cy - h * 0.26f, h * 0.12f, br, bg, bb, 1.0f);
    ui.quad(cx + w * 0.38f, cy - h * 0.31f, w * 0.20f, h * 0.11f, br, bg, bb, 1.0f);
    // Branching Antlers!
    ui.quad(cx + w * 0.28f, cy - h * 0.56f, w * 0.042f, h * 0.24f, 0.88f, 0.72f, 0.38f, 1.0f);
    ui.quad(cx + w * 0.36f, cy - h * 0.52f, w * 0.040f, h * 0.20f, 0.88f, 0.72f, 0.38f, 1.0f);
    ui.quad(cx + w * 0.22f, cy - h * 0.48f, w * 0.12f, h * 0.036f, 0.88f, 0.72f, 0.38f, 1.0f);
    ui.quad(cx + w * 0.36f, cy - h * 0.44f, w * 0.11f, h * 0.036f, 0.88f, 0.72f, 0.38f, 1.0f);
    // Bright Eye + Golden Reins to Ginger's Hands!
    ui.dot(cx + w * 0.40f, cy - h * 0.29f, h * 0.028f, 0.05f, 0.05f, 0.08f, 1.0f);
    ui.dot(cx + w * 0.39f, cy - h * 0.30f, h * 0.011f, 1.0f, 1.0f, 1.0f, 1.0f);
    ui.quad(cx + w * 0.08f, cy - h * 0.20f, w * 0.36f, h * 0.014f, 1.0f, 0.84f, 0.22f, 0.92f);
    // Glowing Pulsing Red Rudolph Nose + Soft Ruby Halo!
    f32 glow = ((frame % 2) == 0) ? 1.0f : 0.72f;
    ui.dot(cx + w * 0.58f, cy - h * 0.27f, h * 0.088f * glow, 1.0f, 0.18f, 0.24f, 0.38f);
    ui.dot(cx + w * 0.58f, cy - h * 0.27f, h * 0.045f, 1.0f, 0.08f, 0.16f, 1.0f);
    ui.dot(cx + w * 0.565f, cy - h * 0.285f, h * 0.015f, 1.0f, 0.90f, 0.90f, 1.0f);
}

void draw_cartoon_ending(UiBuilder& ui, const UiState& ui_state) {
    const f32 t = ui_state.cutscene_time;
    const int frame = static_cast<int>(t * 6.0f);  // Classic limited-motion cartoon cadence!

    // Determine active scene [0..5] across the 6-Scene Old-School Limited-Motion Cartoon!
    int scene = 0;
    f32 st = t;
    if      (t < 5.8f)  { scene = 0; st = t; }
    else if (t < 11.8f) { scene = 1; st = t - 5.8f; }
    else if (t < 18.0f) { scene = 2; st = t - 11.8f; }
    else if (t < 24.2f) { scene = 3; st = t - 18.0f; }
    else if (t < 30.0f) { scene = 4; st = t - 24.2f; }
    else                { scene = 5; st = t - 30.0f; }

    // 1. Full 16:9 Cinema Letterbox Frame!
    ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.01f, 0.01f, 0.03f, 1.0f);
    const f32 vx = 0.04f, vy = 0.09f, vw = 0.92f, vh = 0.74f;
    ui.box_framed(vx, vy, vw, vh, 0.005f, 0.98f, 0.82f, 0.24f, 1.0f, 0.04f, 0.07f, 0.18f, 1.0f);

    const char* caption = "";

    if (scene == 0) {
        // SCENE 1: THE GREAT NORTH POLE LAUGH-OFF IN SANTA'S GRAND WORKSHOP!
        caption = "SANTA DROPS HIS COOKIE FORK & BURSTS OUT LAUGHING - CHRISTMAS IS SAVED!";
        ui.quad(vx, vy, vw, vh * 0.70f, 0.42f, 0.06f, 0.10f, 1.0f);          // Warm crimson workshop walls
        ui.quad(vx, vy + vh * 0.70f, vw, vh * 0.30f, 0.46f, 0.24f, 0.12f, 1.0f); // Polished gingerbread floor
        draw_cartoon_tree(ui, 0.50f, vy + vh * 0.76f, 0.46f, frame);
        // Falling Rainbow Confetti & Whipped Cream Celebration Bursts!
        const f32 cc[4][3] = {{1.0f, 0.16f, 0.28f}, {1.0f, 0.84f, 0.20f}, {0.20f, 0.96f, 1.0f}, {1.0f, 0.34f, 0.90f}};
        for (int k = 0; k < 22; ++k) {
            f32 cx = vx + 0.03f + std::fmod(static_cast<f32>(k) * 0.043f + std::sin(t * 2.5f + k) * 0.02f + 1.0f, vw - 0.06f);
            f32 cy = vy + 0.02f + std::fmod(static_cast<f32>(k) * 0.071f + st * 0.18f, vh - 0.06f);
            ui.quad(cx, cy, 0.011f, 0.016f, cc[k % 4][0], cc[k % 4][1], cc[k % 4][2], 0.95f);
        }
        draw_cartoon_santa(ui, 0.31f, 0.54f, 0.44f, frame, true);
        draw_cartoon_ginger(ui, 0.69f, 0.58f, 0.36f, frame, false, false, true, false, false);
        ui.speech_bubble(0.14f, 0.16f, 0.30f, 0.095f, 0.28f, 0.32f, "HO! HO! HO! WHAT A NICE COOKIE!", 0.019f);
        if (st > 1.6f) {
            ui.speech_bubble(0.57f, 0.20f, 0.30f, 0.090f, 0.68f, 0.36f, "YAY! FRIENDS FOREVER, SANTA!", 0.019f);
        }
    } else if (scene == 1) {
        // SCENE 2: EVERYBODY IN CHRISTMASLAND BECOMES FRIENDS (PANORAMIC LIMITED-MOTION LINEUP!)
        caption = "CANDY CANES, ELVES, PENGUINS, REINDEER, POLAR BEARS & PTERODACTYL CHEER!";
        // Aurora sky + snowy hill pan!
        for (int a = 0; a < 4; ++a) {
            f32 ay = vy + 0.04f + static_cast<f32>(a) * 0.055f + std::sin(t * 2.0f + a) * 0.015f;
            ui.quad(vx, ay, vw, 0.038f, 0.12f, 0.68f + 0.10f * a, 0.88f, 0.28f);
        }
        ui.quad(vx, vy + vh * 0.64f, vw, vh * 0.36f, 0.90f, 0.96f, 1.00f, 1.0f);
        f32 pan = std::sin(st * 0.55f) * 0.035f;
        // Giant Friendly Pterodactyl soaring overhead!
        draw_cartoon_pterodactyl(ui, 0.50f - pan * 2.0f, 0.23f, 0.24f, frame);
        // Cute hopping Cast Lineup: Elf, Penguin, Ginger, Reindeer (glowing red nose!), Polar Bear!
        f32 hop_a = ((frame % 2) == 0) ? 0.0f : -0.025f;
        f32 hop_b = ((frame % 2) == 1) ? 0.0f : -0.025f;
        // Giggly Elf (left)
        ui.dot(0.16f + pan, 0.59f + hop_a, 0.09f, 0.10f, 0.66f, 0.28f, 1.0f);
        ui.dot(0.16f + pan, 0.47f + hop_a, 0.055f, 1.0f, 0.82f, 0.70f, 1.0f);
        ui.tri(0.12f + pan, 0.43f + hop_a, 0.20f + pan, 0.43f + hop_a, 0.16f + pan, 0.32f + hop_a, 0.10f, 0.72f, 0.30f, 1.0f);
        // Penguin
        ui.dot(0.31f + pan, 0.60f + hop_b, 0.095f, 0.10f, 0.14f, 0.24f, 1.0f);
        ui.dot(0.31f + pan, 0.61f + hop_b, 0.062f, 0.98f, 0.98f, 1.0f, 1.0f);
        ui.tri(0.30f + pan, 0.52f + hop_b, 0.34f + pan, 0.53f + hop_b, 0.30f + pan, 0.55f + hop_b, 1.0f, 0.64f, 0.10f, 1.0f);
        // Hero Gingerbread Man right in the center!
        draw_cartoon_ginger(ui, 0.50f + pan, 0.57f, 0.34f, frame, false, false, true, false, false);
        // Reindeer with pulsing glowing red nose!
        ui.dot(0.68f + pan, 0.58f + hop_b, 0.10f, 0.54f, 0.30f, 0.14f, 1.0f);
        ui.dot(0.68f + pan, 0.45f + hop_b, 0.065f, 0.58f, 0.34f, 0.16f, 1.0f);
        ui.dot(0.68f + pan, 0.47f + hop_b, 0.025f, 1.0f, 0.08f, 0.14f, (frame % 2 == 0) ? 1.0f : 0.6f);
        // Polar Bear with cozy red scarf!
        ui.dot(0.84f + pan, 0.57f + hop_a, 0.125f, 0.96f, 0.98f, 1.00f, 1.0f);
        ui.dot(0.84f + pan, 0.42f + hop_a, 0.078f, 0.98f, 0.99f, 1.00f, 1.0f);
        ui.quad(0.79f + pan, 0.48f + hop_a, 0.10f, 0.025f, 0.94f, 0.08f, 0.16f, 1.0f);
        ui.speech_bubble(0.32f, 0.31f, 0.36f, 0.082f, 0.50f, 0.41f, "NO MORE NIBBLING - PARTY TIME!", 0.019f);
    } else if (scene == 2) {
        // SCENE 3: THE GRAND GOLDEN SLEIGH PARADE ACROSS THE MOONLIT AURORA SKY!
        caption = "GINGER RIDES SHOTGUN ON SANTA'S GOLDEN SLEIGH BLOWING RAINBOW BUBBLES!";
        // Giant glowing silver harvest-moon + scrolling parallax arctic mountain silhouettes!
        ui.dot(0.80f, 0.24f, 0.11f, 0.98f, 0.96f, 0.84f, 0.96f);
        for (int m = 0; m < 7; ++m) {
            f32 mx = vx + std::fmod(static_cast<f32>(m) * 0.20f - st * 0.07f + 4.0f, 1.10f) - 0.08f;
            f32 mh = 0.20f + static_cast<f32>(m % 3) * 0.06f;
            ui.tri(mx - 0.12f, vy + vh, mx + 0.12f, vy + vh, mx, vy + vh - mh, 0.10f, 0.20f, 0.40f, 1.0f);
            ui.tri(mx - 0.045f, vy + vh - mh * 0.62f, mx + 0.045f, vy + vh - mh * 0.62f, mx, vy + vh - mh, 0.90f, 0.96f, 1.0f, 0.90f);
        }
        // Flying Golden Sleigh gliding left-to-right across the moon!
        f32 sx = 0.24f + clamp_val(st / 6.2f, 0.0f, 1.0f) * 0.42f;
        f32 sy = 0.46f + std::sin(t * 3.8f) * 0.035f;
        // Rainbow Soap Bubbles trailing joyfully behind the flying sleigh!
        for (int b = 0; b < 9; ++b) {
            f32 bx = sx - 0.08f - static_cast<f32>(b) * 0.032f;
            f32 by = sy - 0.02f + std::sin(t * 6.0f + b) * 0.035f;
            f32 h = static_cast<f32>(b) * 0.7f + t;
            ui.dot(bx, by, 0.018f + (b % 3) * 0.005f, 0.55f + 0.45f * std::cos(h), 0.55f + 0.45f * std::cos(h + 2.1f), 0.55f + 0.45f * std::cos(h + 4.2f), 0.88f);
        }
        // Bounding Reindeer pulling the sleigh!
        for (int r = 0; r < 2; ++r) {
            f32 rx = sx + 0.16f + static_cast<f32>(r) * 0.085f;
            f32 ry = sy - 0.01f + (((frame + r) % 2 == 0) ? -0.02f : 0.02f);
            ui.quad(sx + 0.06f, sy + 0.01f, rx - sx - 0.06f, 0.008f, 1.0f, 0.84f, 0.22f, 0.90f);
            ui.quad(rx - 0.03f, ry, 0.06f, 0.042f, 0.56f, 0.32f, 0.15f, 1.0f);
            ui.dot(rx + 0.035f, ry - 0.018f, 0.022f, 0.56f, 0.32f, 0.15f, 1.0f);
            if (r == 1) ui.dot(rx + 0.052f, ry - 0.016f, 0.012f, 1.0f, 0.10f, 0.16f, 1.0f);
        }
        // Sleigh hull, runners, Santa & Shotgun Gingerbread Man!
        draw_cartoon_santa(ui, sx - 0.02f, sy - 0.04f, 0.19f, frame, true);
        draw_cartoon_ginger(ui, sx + 0.045f, sy - 0.03f, 0.16f, frame, false, true, true, false, false);
        ui.quad(sx - 0.08f, sy + 0.02f, 0.16f, 0.065f, 0.90f, 0.08f, 0.14f, 1.0f);
        ui.quad(sx - 0.09f, sy + 0.095f, 0.19f, 0.018f, 1.0f, 0.84f, 0.20f, 1.0f);
        ui.speech_bubble(sx - 0.04f, sy - 0.24f, 0.26f, 0.075f, sx + 0.04f, sy - 0.12f, "WOOHOO! BUBBLES FOR ALL!", 0.017f);
    } else if (scene == 3) {
        // SCENE 4 (SPECIAL SUGGESTION BY ARTURO GARZA!): GINGERBREAD MAN FLIES ON SANTA'S RED-NOSED REINDEER!
        caption = "GINGER SOARS HIGH ACROSS THE STARRY AURORA SKY RIDING SANTA'S FLYING REINDEER!";
        // Deep Midnight Starfield + Shimmering Emerald/Violet Aurora Ribbons!
        for (int a = 0; a < 5; ++a) {
            f32 ay = vy + 0.03f + static_cast<f32>(a) * 0.052f + std::sin(t * 2.4f + static_cast<f32>(a) * 0.8f) * 0.018f;
            ui.quad(vx, ay, vw, 0.036f, 0.14f + 0.12f * (a % 2), 0.78f - 0.08f * a, 0.88f, 0.26f);
        }
        for (int s = 0; s < 24; ++s) {
            f32 sx2 = vx + 0.02f + std::fmod(static_cast<f32>(s) * 0.077f - st * 0.04f + 4.0f, vw - 0.04f);
            f32 sy2 = vy + 0.03f + std::fmod(static_cast<f32>(s) * 0.061f, vh * 0.56f);
            ui.dot(sx2, sy2, ((frame + s) % 3 == 0) ? 0.0055f : 0.0032f, 0.96f, 0.98f, 1.0f, 0.92f);
        }
        // Bright Golden Harvest Moon + Parallax Snowy Pine Village Rooftops Scrolling Far Below!
        ui.dot(0.18f, 0.23f, 0.095f, 1.0f, 0.96f, 0.78f, 0.96f);
        ui.quad(vx, vy + vh * 0.76f, vw, vh * 0.24f, 0.84f, 0.93f, 1.00f, 1.0f);
        for (int h = 0; h < 6; ++h) {
            f32 hx = vx + 0.04f + std::fmod(static_cast<f32>(h) * 0.18f - st * 0.10f + 4.0f, vw - 0.08f);
            draw_cartoon_tree(ui, hx, vy + vh * 0.86f, 0.17f + static_cast<f32>(h % 2) * 0.04f, frame + h);
            ui.quad(hx + 0.045f, vy + vh * 0.74f, 0.065f, 0.075f, 0.58f, 0.28f, 0.14f, 1.0f);
            ui.tri(hx + 0.038f, vy + vh * 0.74f, hx + 0.117f, vy + vh * 0.74f, hx + 0.078f, vy + vh * 0.67f, 0.94f, 0.98f, 1.0f, 1.0f);
            ui.quad(hx + 0.064f, vy + vh * 0.765f, 0.024f, 0.026f, 1.0f, 0.86f, 0.26f, 0.96f);  // Warm cozy lit house window!
        }
        // Hero Gingerbread Man soaring across the sky ON Santa's glowing Red-Nosed Reindeer!
        f32 rx = 0.26f + clamp_val(st / 6.2f, 0.0f, 1.0f) * 0.44f;
        f32 ry = 0.44f + std::sin(t * 3.4f) * 0.048f;
        draw_cartoon_reindeer_flight(ui, rx, ry, 0.34f, frame);
        ui.speech_bubble(clamp_val(rx - 0.16f, 0.08f, 0.56f), ry - 0.27f, 0.35f, 0.082f, rx, ry - 0.15f,
                         "WOOHOO! FLYING ON SANTA'S REINDEER!", 0.017f);
    } else if (scene == 4) {
        // SCENE 5: COZY FIREPLACE FEAST & GOLDEN "CHIEF FRIEND OF CHRISTMAS" MEDAL!
        caption = "BY THE CRACKLING FIREPLACE, SANTA AWARDS THE GOLDEN STAR FRIENDSHIP MEDAL!";
        ui.quad(vx, vy, vw, vh * 0.72f, 0.22f, 0.10f, 0.08f, 1.0f);
        ui.quad(vx, vy + vh * 0.72f, vw, vh * 0.28f, 0.42f, 0.22f, 0.10f, 1.0f);
        // Cozy Brick Fireplace with crackling 6 FPS limited-motion animated flames!
        ui.box_framed(0.41f, 0.28f, 0.18f, 0.36f, 0.008f, 0.62f, 0.22f, 0.14f, 1.0f, 0.08f, 0.04f, 0.04f, 1.0f);
        f32 fh = (frame % 2 == 0) ? 0.17f : 0.21f;
        ui.tri(0.44f, 0.62f, 0.56f, 0.62f, 0.50f, 0.62f - fh, 1.0f, 0.42f, 0.08f, 1.0f);
        ui.tri(0.46f, 0.62f, 0.54f, 0.62f, 0.50f, 0.62f - fh * 0.68f, 1.0f, 0.88f, 0.20f, 1.0f);
        draw_cartoon_tree(ui, 0.15f, 0.72f, 0.44f, frame);
        draw_cartoon_santa(ui, 0.33f, 0.55f, 0.40f, frame, false);
        draw_cartoon_ginger(ui, 0.67f, 0.58f, 0.36f, frame, false, false, true, false, true);
        // Warm steaming Cocoa Mugs on cozy table!
        ui.quad(0.45f, 0.69f, 0.10f, 0.08f, 0.52f, 0.28f, 0.12f, 1.0f);
        ui.quad(0.465f, 0.65f, 0.026f, 0.040f, 0.94f, 0.10f, 0.18f, 1.0f);
        ui.quad(0.510f, 0.65f, 0.026f, 0.040f, 0.18f, 0.80f, 1.00f, 1.0f);
        ui.speech_bubble(0.51f, 0.15f, 0.38f, 0.095f, 0.66f, 0.36f, "HONORARY CHIEF FRIEND OF CHRISTMAS!", 0.018f);
    } else {
        // SCENE 6: "THE END - MERRY CHRISTMAS!" + CLASSIC SCROLLING CAST CREDITS!
        caption = "THANK YOU FOR PLAYING CHRISTMAS DREAMS! MERRY CHRISTMAS TO ALL!";
        // Shimmering polar aurora backdrop!
        for (int a = 0; a < 5; ++a) {
            f32 ay = vy + 0.05f + static_cast<f32>(a) * 0.08f + std::sin(t * 2.0f + a) * 0.02f;
            ui.quad(vx, ay, vw, 0.045f, 0.14f, 0.60f, 0.90f, 0.22f);
        }
        draw_cartoon_tree(ui, 0.14f, 0.78f, 0.44f, frame);
        draw_cartoon_ginger(ui, 0.28f, 0.55f, 0.46f, frame, false, false, true, true, true);
        ui.text_script_centered(0.28f, 0.14f, 0.042f, "The End!", 1.0f, 0.88f, 0.24f, 1.0f, true);

        // Classic Old-School Scrolling Cast Credits on the right half!
        static const char* kCredits[] = {
            "CDINTERACTIVE PRESENTS",
            "CHRISTMAS DREAMS",
            "DESIGNER: JAVIER HUERTA",
            "DEVELOPER: ANTIGRAVITY",
            "SPECIAL THANKS TO: ARTURO GARZA",
            "--- STARRING ---",
            "GINGER THE GINGERBREAD MAN",
            "SANTA CLAUS (CHIEF FRIEND)",
            "SANTA'S FLYING REINDEER",
            "THE GIANT PTERODACTYL",
            "PEPPERMINT CANDY CANES",
            "GIGGLY SNOWBALL ELVES",
            "SLIDING EMPEROR PENGUINS",
            "GLACIER POLAR BEARS",
            "AND YOU - THE HERO!",
            "100% PROCEDURAL UNDER 1 MB!",
            "MERRY CHRISTMAS!"
        };
        const int ncred = static_cast<int>(sizeof(kCredits) / sizeof(kCredits[0]));
        f32 scroll = std::fmod(st * 0.055f, 1.25f);
        for (int c = 0; c < ncred; ++c) {
            f32 cy = 0.78f + static_cast<f32>(c) * 0.068f - scroll * 0.95f;
            if (cy > vy + 0.04f && cy < vy + vh - 0.05f) {
                bool hi = (c == 0 || c == 1 || c == 4 || c == ncred - 1);
                ui.text_centered_fit(0.69f, cy, 0.44f, hi ? 0.023f : 0.019f, kCredits[c],
                                     hi ? 1.0f : 0.90f, hi ? 0.86f : 0.96f, hi ? 0.24f : 1.0f);
            }
        }
    }

    // Top Cinema Title Bar & Scene Progress Pills (1..6)!
    ui.text_script_centered_fit(0.42f, 0.018f, 0.62f, 0.034f, "Christmas Dreams - Cartoon Finale", 1.0f, 0.92f, 0.60f, 1.0f, false);
    for (int p = 0; p < 6; ++p) {
        f32 px = 0.78f + static_cast<f32>(p) * 0.031f;
        bool cur = (p == scene);
        ui.box_framed(px, 0.028f, 0.021f, 0.028f, 0.002f, 1.0f, 0.84f, 0.22f, cur ? 1.0f : 0.45f,
                      cur ? 0.92f : 0.10f, cur ? 0.14f : 0.14f, cur ? 0.22f : 0.24f, 0.95f);
    }

    // Bottom Subtitle Caption Bar & Controls (auto-fitted strictly inside frame!)
    ui.box_framed(0.06f, 0.848f, 0.88f, 0.056f, 0.003f, 0.98f, 0.82f, 0.24f, 0.95f, 0.06f, 0.08f, 0.16f, 0.95f);
    ui.text_centered_fit(0.50f, 0.866f, 0.84f, 0.020f, caption, 1.0f, 0.97f, 0.86f);
    ui.text_centered_fit(0.50f, 0.935f, 0.92f, 0.017f,
                         "[ SPACE / CLICK ] NEXT SCENE   |   [ ESC / ENTER ] RETURN TO GAME   |   8-BIT FINALE CHIPTUNE",
                         0.76f, 0.88f, 1.0f);
}

const char* cast_eater_name(CastKind k) {
    switch (k) {
        case CastKind::CandyCane:      return "PEPPERMINT CANDY CANE";
        case CastKind::GigglyElf:      return "GIGGLY ELF";
        case CastKind::Penguin:        return "SLIDING PENGUIN";
        case CastKind::PolarBear:      return "GLACIER POLAR BEAR";
        case CastKind::NastyBird:      return "NASTY SKY BIRD";
        case CastKind::Reindeer:       return "RED-NOSED REINDEER";
        case CastKind::Pterodactyl:    return "GIANT PTERODACTYL";
        case CastKind::NutcrackerMech: return "CLOCKWORK NUTCRACKER MECH";
        case CastKind::FrostOwlQueen:  return "QUEEN FROST-OWL";
        case CastKind::SantaBoss:      return "SANTA CLAUS";
    }
    return "HUNGRY ELF";
}

// Bold High-DPI Resolution-Independent 2D HUD Crosshair (crisp at 1080p, 1440p, 4K, 5120x1440 & Retina!)
// Zero depth-buffer wall clipping, thick dark contrast outline, weapon-tailored shape & live target lock-on color!
void draw_hud_crosshair(UiBuilder& ui, const GameWorld& w) {
    const f32 asp = max_val(ui.aspect, 0.5f);
    const f32 cx  = 0.50f;
    const f32 cy  = 0.50f;
    const bool is_6dof = (w.level.mode == LevelMode::Flight6DoF);

    // Pick crisp high-visibility weapon accent, overriding to Emerald (effective) or Crimson (immune) on target lock!
    f32 cr = 1.00f, cg = 0.24f, cb = 0.34f;
    if (is_6dof) {
        cr = 0.26f; cg = 0.96f; cb = 1.00f;  // Polar Cyan fighter reticle in 6DoF flight!
    } else {
        switch (w.active_weapon) {
            case WeaponSlot::ChristmasFlute:          cr = 1.00f; cg = 0.88f; cb = 0.28f; break;
            case WeaponSlot::CandyThrower:            cr = 1.00f; cg = 0.22f; cb = 0.34f; break;
            case WeaponSlot::PartyPopper:             cr = 1.00f; cg = 0.42f; cb = 0.94f; break;
            case WeaponSlot::ConfettiGrenadeLauncher: cr = 1.00f; cg = 0.62f; cb = 0.16f; break;
            case WeaponSlot::WhippedCreamLauncher:    cr = 0.74f; cg = 0.98f; cb = 1.00f; break;
        }
    }
    bool locked_ok = false;
    if (w.scope_has_target) {
        locked_ok = weapon_can_affect_cast(w.active_weapon, w.scope_target_kind, 1u, w.scope_dist, w.scope_target_armor);
        if (locked_ok) { cr = 0.22f; cg = 1.00f; cb = 0.48f; }
        else           { cr = 1.00f; cg = 0.18f; cb = 0.22f; }
    }

    // Generous screen-height-scaled dimensions (looks bold and effortless to track even on 4K & 5120x1440!):
    f32 spread = 0.0f;
    if (w.active_weapon == WeaponSlot::PartyPopper)             spread = 0.0055f;
    else if (w.active_weapon == WeaponSlot::ConfettiGrenadeLauncher) spread = 0.0040f;
    else if (w.active_weapon == WeaponSlot::WhippedCreamLauncher)    spread = 0.0075f;
    const f32 bloom = clamp_val(w.weapon_recoil, 0.0f, 1.0f) * 0.011f;
    const f32 gap   = 0.0115f + spread + bloom;
    const f32 arm   = is_6dof ? 0.0220f : 0.0205f;
    const f32 th_in = 0.0040f;
    const f32 pad   = 0.0018f;  // Thick obsidian outline so reticle pops on bright snow AND dark sky!
    const f32 th_o  = th_in + pad * 2.0f;

    auto draw_bar = [&](f32 x0, f32 y0, f32 bw, f32 bh) {
        ui.quad(x0 - pad / asp, y0 - pad, bw + (pad * 2.0f) / asp, bh + pad * 2.0f, 0.02f, 0.02f, 0.04f, 0.92f);
        ui.quad(x0, y0, bw, bh, cr, cg, cb, 0.98f);
    };

    // 4 Cardinal Tactical Crosshair Arms (Left, Right, Top, Bottom)
    draw_bar(cx - (gap + arm) / asp, cy - th_in * 0.5f, arm / asp, th_in);
    draw_bar(cx + gap / asp,         cy - th_in * 0.5f, arm / asp, th_in);
    draw_bar(cx - (th_in * 0.5f) / asp, cy - gap - arm, th_in / asp, arm);
    draw_bar(cx - (th_in * 0.5f) / asp, cy + gap,       th_in / asp, arm);

    // Extra Weapon / 6DoF Outer Brackets so wider-spread weapons & Pterodactyl Flight feel distinct & iconic!
    if (is_6dof || w.active_weapon == WeaponSlot::PartyPopper || w.active_weapon == WeaponSlot::WhippedCreamLauncher) {
        const f32 bx = (gap + arm + 0.0085f) / asp;
        const f32 bh = 0.024f;
        const f32 bt = 0.0032f;
        const f32 bk = 0.0075f / asp;
        // Left '[' and Right ']' flight/blast brackets
        draw_bar(cx - bx, cy - bh * 0.5f, bt / asp, bh);
        draw_bar(cx - bx, cy - bh * 0.5f, bk, bt);
        draw_bar(cx - bx, cy + bh * 0.5f - bt, bk, bt);
        draw_bar(cx + bx - bt / asp, cy - bh * 0.5f, bt / asp, bh);
        draw_bar(cx + bx - bk,       cy - bh * 0.5f, bk, bt);
        draw_bar(cx + bx - bk,       cy + bh * 0.5f - bt, bk, bt);
    } else if (w.active_weapon == WeaponSlot::ConfettiGrenadeLauncher) {
        // Ballistic drop-arc tick below the bottom arm for easy lobbing!
        const f32 dy = cy + gap + arm + 0.010f;
        draw_bar(cx - 0.010f / asp, dy - 0.0018f, 0.020f / asp, 0.0036f);
    }

    // Crisp Center Precision Pip (dark-ringed bright dot; pulses larger on active enemy lock-on!)
    const f32 pip_r = w.scope_has_target ? 0.0044f : 0.0034f;
    ui.dot(cx, cy, pip_r + 0.0022f, 0.02f, 0.02f, 0.04f, 0.94f);
    ui.dot(cx, cy, pip_r, locked_ok ? 0.96f : 1.00f, locked_ok ? 1.00f : 0.96f, locked_ok ? 0.45f : 0.92f, 1.00f);

    // 6DoF subtle artificial-horizon roll ticks (always on) + Guide Pulse directional chevron (ONLY while pulse active!).
    if (is_6dof && !w.level.is_pacman_secret) {
        auto draw_seg = [&](f32 x0, f32 y0, f32 x1, f32 y1, f32 ht, f32 r, f32 g, f32 b, f32 a) {
            f32 dx = (x1 - x0) * asp;
            f32 dy = (y1 - y0);
            f32 len = std::sqrt(dx * dx + dy * dy);
            if (len < 1e-5f) return;
            f32 nx = (-dy / len) * (ht / asp);
            f32 ny = ( dx / len) * ht;
            ui.tri(x0 - nx, y0 - ny, x1 - nx, y1 - ny, x1 + nx, y1 + ny, r, g, b, a);
            ui.tri(x0 - nx, y0 - ny, x1 + nx, y1 + ny, x0 + nx, y0 + ny, r, g, b, a);
        };
        Vec3 cam_r = w.curr_cam_rot.right();
        Vec3 cam_u = w.curr_cam_rot.up();
        Vec3 cam_f = w.curr_cam_rot.forward();
        f32 ux =  cam_r.y;   // dot(world_up, cam_r)
        f32 uy = -cam_u.y;   // screen Y points down -> -dot(world_up, cam_u)
        f32 ulen = std::sqrt(ux * ux + uy * uy);
        f32 h_alpha = clamp_val((0.92f - std::fabs(cam_f.y)) / 0.16f, 0.0f, 1.0f) * 0.76f;
        if (ulen > 0.08f && h_alpha > 0.05f) {
            ux /= ulen; uy /= ulen;
            f32 hx = -uy, hy = ux;  // Horizon line perpendicular to world-up
            for (f32 s : {-1.0f, 1.0f}) {
                f32 ax = cx + (hx * s * 0.068f) / asp, ay = cy + hy * s * 0.068f;
                f32 bx = cx + (hx * s * 0.098f) / asp, by = cy + hy * s * 0.098f;
                f32 tx = bx + (ux * 0.011f) / asp,     ty = by + uy * 0.011f;
                draw_seg(ax, ay, bx, by, 0.0032f, 0.02f, 0.03f, 0.05f, h_alpha);
                draw_seg(bx, by, tx, ty, 0.0030f, 0.02f, 0.03f, 0.05f, h_alpha);
                draw_seg(ax, ay, bx, by, 0.0017f, 0.78f, 0.96f, 1.00f, h_alpha);
                draw_seg(bx, by, tx, ty, 0.0016f, 1.00f, 0.88f, 0.34f, h_alpha);
            }
            // Tiny gold "UP" pip so inverted roll (180 deg) reads immediately without auto-leveling!
            f32 nx0 = cx + (ux * 0.066f) / asp, ny0 = cy + uy * 0.066f;
            f32 nxl = cx + (ux * 0.056f - hx * 0.007f) / asp, nyl = cy + uy * 0.056f - hy * 0.007f;
            f32 nxr = cx + (ux * 0.056f + hx * 0.007f) / asp, nyr = cy + uy * 0.056f + hy * 0.007f;
            ui.tri(nx0, ny0, nxl, nyl, nxr, nyr, 1.00f, 0.88f, 0.30f, h_alpha);
        }

        if (w.guide_pulse_timer > 0.0f && w.guide_has_goal) {
            Vec3 to_wp = w.guide_next_wp - w.curr_cam_pos;
            f32 lx =  dot(to_wp, cam_r);
            f32 ly = -dot(to_wp, cam_u);
            f32 lz =  dot(to_wp, cam_f);
            bool behind = (lz < 0.0f);
            f32 sl = std::sqrt(lx * lx + ly * ly);
            if (sl < 0.001f && behind) { lx = 0.0f; ly = 1.0f; sl = 1.0f; }
            if (sl > 0.14f * max_val(std::fabs(lz), 1.0f) || behind) {
                f32 dx = lx / sl, dy = ly / sl;
                f32 px = -dy, py = dx;
                f32 fade  = clamp_val(w.guide_pulse_timer / 1.5f, 0.0f, 1.0f);
                f32 pulse = behind ? (0.48f + 0.52f * (0.5f + 0.5f * std::sin(w.sim_time * 12.0f))) : 1.0f;
                f32 ga    = fade * pulse * 0.96f;
                f32 gr = clamp_val(w.guide_color.x * 1.15f + 0.10f, 0.25f, 1.0f);
                f32 gg = clamp_val(w.guide_color.y * 1.15f + 0.10f, 0.25f, 1.0f);
                f32 gb = clamp_val(w.guide_color.z * 1.15f + 0.10f, 0.25f, 1.0f);
                auto draw_chev = [&](f32 r_in, f32 len, f32 hw) {
                    f32 tx = cx + (dx * (r_in + len)) / asp, ty = cy + dy * (r_in + len);
                    f32 bx = cx + (dx * r_in) / asp,         by = cy + dy * r_in;
                    f32 o = 0.0032f;
                    ui.tri(cx + (dx * (r_in + len + o)) / asp, cy + dy * (r_in + len + o),
                           cx + (dx * (r_in - o) - px * (hw + o)) / asp, cy + dy * (r_in - o) - py * (hw + o),
                           cx + (dx * (r_in - o) + px * (hw + o)) / asp, cy + dy * (r_in - o) + py * (hw + o),
                           0.02f, 0.02f, 0.04f, ga * 0.90f);
                    ui.tri(tx, ty, bx - (px * hw) / asp, by - py * hw, bx + (px * hw) / asp, by + py * hw,
                           gr, gg, gb, ga);
                };
                draw_chev(0.112f, 0.026f, 0.014f);
                if (behind) draw_chev(0.142f, 0.018f, 0.011f);
            }
        }
    }
    (void)th_o;
}

// Crisp Peppermint & Brass 2-Step Rooftop Sniper Scope Overlay (Right-Click hold or 'Z' 2.5x/5x!)
void draw_sniper_scope(UiBuilder& ui, const GameWorld& w) {
    const f32 asp = max_val(ui.aspect, 0.5f);
    const f32 ry  = 0.38f;
    const f32 rx  = ry / asp;
    const f32 cx  = 0.50f;
    const f32 cy  = 0.50f;

    // Clean dark binocular matte borders + octagonal corner masks framing the crisp scope lens!
    ui.quad(0.0f, 0.0f, 1.0f, max_val(0.0f, cy - ry), 0.01f, 0.02f, 0.04f, 0.84f);
    ui.quad(0.0f, cy + ry, 1.0f, max_val(0.0f, 1.0f - (cy + ry)), 0.01f, 0.02f, 0.04f, 0.84f);
    ui.quad(0.0f, cy - ry, max_val(0.0f, cx - rx), ry * 2.0f, 0.01f, 0.02f, 0.04f, 0.84f);
    ui.quad(cx + rx, cy - ry, max_val(0.0f, 1.0f - (cx + rx)), ry * 2.0f, 0.01f, 0.02f, 0.04f, 0.84f);

    // 4 Corner chamfer triangles so the lens reads as a classic circular/octagonal sniper optic!
    const f32 c_in = 0.72f;
    ui.tri(cx - rx, cy - ry, cx - rx * c_in, cy - ry, cx - rx, cy - ry * c_in, 0.01f, 0.02f, 0.04f, 0.84f);
    ui.tri(cx + rx, cy - ry, cx + rx * c_in, cy - ry, cx + rx, cy - ry * c_in, 0.01f, 0.02f, 0.04f, 0.84f);
    ui.tri(cx - rx, cy + ry, cx - rx * c_in, cy + ry, cx - rx, cy + ry * c_in, 0.01f, 0.02f, 0.04f, 0.84f);
    ui.tri(cx + rx, cy + ry, cx + rx * c_in, cy + ry, cx + rx, cy + ry * c_in, 0.01f, 0.02f, 0.04f, 0.84f);

    // Bold high-DPI golden-peppermint scope crosshairs (with dark backing) & mil-dots!
    ui.quad(cx - rx, cy - 0.0028f, rx * 2.0f, 0.0056f, 0.02f, 0.02f, 0.04f, 0.82f);
    ui.quad(cx - 0.0028f / asp, cy - ry, 0.0056f / asp, ry * 2.0f, 0.02f, 0.02f, 0.04f, 0.82f);
    ui.quad(cx - rx, cy - 0.0016f, rx * 2.0f, 0.0032f, 0.98f, 0.84f, 0.28f, 0.90f);
    ui.quad(cx - 0.0016f / asp, cy - ry, 0.0032f / asp, ry * 2.0f, 0.98f, 0.84f, 0.28f, 0.90f);
    for (int m = -4; m <= 4; ++m) {
        if (m == 0) continue;
        f32 fm = static_cast<f32>(m);
        ui.quad(cx + fm * rx * 0.18f - 0.0024f / asp, cy - 0.011f, 0.0048f / asp, 0.022f, 1.0f, 0.22f, 0.32f, 0.94f);
        ui.quad(cx - 0.011f / asp, cy + fm * ry * 0.18f - 0.0024f, 0.022f / asp, 0.0048f, 1.0f, 0.22f, 0.32f, 0.94f);
    }

    // Center aiming bead: glows vivid emerald-gold on enemy lock-on!
    if (w.scope_has_target) {
        ui.dot(cx, cy, 0.0125f, 0.02f, 0.02f, 0.04f, 0.92f);
        ui.dot(cx, cy, 0.0102f, 0.24f, 1.00f, 0.48f, 0.98f);
        ui.dot(cx, cy, 0.0048f, 1.00f, 0.96f, 0.42f, 1.00f);
    } else {
        ui.dot(cx, cy, 0.0092f, 0.02f, 0.02f, 0.04f, 0.92f);
        ui.dot(cx, cy, 0.0068f, 1.00f, 0.14f, 0.26f, 0.98f);
    }

    // Compact live digital Sniper Rangefinder & Target Lock-On Pills!
    char sbuf[72];
    std::snprintf(sbuf, sizeof(sbuf), "SCOPE %.1fX [RMB / Z]", w.zoom_mag);
    ui.box_framed(cx - rx + 0.012f, cy + ry - 0.044f, 0.165f, 0.032f, 0.002f, 1.0f, 0.82f, 0.24f, 0.90f, 0.04f, 0.08f, 0.15f, 0.84f);
    ui.text_centered_fit(cx - rx + 0.094f, cy + ry - 0.036f, 0.155f, 0.015f, sbuf, 1.0f, 0.92f, 0.56f);

    if (w.scope_has_target) {
        bool eff = weapon_can_affect_cast(w.active_weapon, w.scope_target_kind, 1u, w.scope_dist, w.scope_target_armor);
        const char* atag = (w.scope_target_armor >= 3u) ? "[GOLD] "
                         : (w.scope_target_armor == 2u) ? "[ICE] "
                         : (w.scope_target_armor == 1u) ? "[TIN] " : "";
        std::snprintf(sbuf, sizeof(sbuf), "%s %s%s %.0fM (%.0f%%)",
                      eff ? "LOCK:" : "IMMUNE! SWITCH GUN:",
                      atag, cast_eater_name(w.scope_target_kind), w.scope_dist, w.scope_target_rem_pct);
        ui.box_framed(cx - 0.23f, cy - ry + 0.012f, 0.46f, 0.034f, 0.0025f,
                      eff ? 0.24f : 1.0f, eff ? 1.0f : 0.22f, eff ? 0.52f : 0.26f, 0.95f,
                      eff ? 0.04f : 0.22f, eff ? 0.16f : 0.04f, eff ? 0.10f : 0.06f, 0.88f);
        ui.text_centered_fit(cx, cy - ry + 0.020f, 0.44f, 0.016f, sbuf,
                             eff ? 0.88f : 1.0f, eff ? 1.0f : 0.82f, eff ? 0.72f : 0.44f);
    } else {
        std::snprintf(sbuf, sizeof(sbuf), "RANGE %.0fM", w.scope_dist);
        ui.box_framed(cx + rx - 0.140f, cy + ry - 0.044f, 0.128f, 0.032f, 0.002f, 0.28f, 0.90f, 1.0f, 0.85f, 0.04f, 0.08f, 0.15f, 0.82f);
        ui.text_centered_fit(cx + rx - 0.076f, cy + ry - 0.036f, 0.118f, 0.015f, sbuf, 0.76f, 0.96f, 1.0f);
    }
}

// Compact cartoon eater portrait (reuses Santa/Pterodactyl helpers + draws chomping Elf/Bear/Deer/Penguin/Cane/Bird!)
void draw_cartoon_eater(UiBuilder& ui, CastKind k, f32 cx, f32 cy, f32 h, int frame, bool chomping, bool burping) {
    if (k == CastKind::SantaBoss) {
        draw_cartoon_santa(ui, cx, cy, h, frame, chomping || burping);
        return;
    }
    if (k == CastKind::Pterodactyl) {
        draw_cartoon_pterodactyl(ui, cx, cy - h * 0.05f, h * 0.85f, frame);
        return;
    }
    f32 w = h / max_val(ui.aspect, 0.5f);
    f32 bounce = ((frame % 2) == 0) ? 0.0f : (-h * 0.025f);
    cy += bounce;
    f32 br = 0.12f, bg = 0.64f, bb = 0.28f;  // Default Giggly Elf green
    f32 hr = 1.00f, hg = 0.82f, hb = 0.68f;
    if (k == CastKind::PolarBear)      { br = 0.94f; bg = 0.97f; bb = 1.00f; hr = 0.96f; hg = 0.98f; hb = 1.00f; }
    else if (k == CastKind::Reindeer)  { br = 0.56f; bg = 0.31f; bb = 0.14f; hr = 0.60f; hg = 0.34f; hb = 0.16f; }
    else if (k == CastKind::Penguin)   { br = 0.10f; bg = 0.14f; bb = 0.24f; hr = 0.10f; hg = 0.14f; hb = 0.24f; }
    else if (k == CastKind::CandyCane) { br = 0.95f; bg = 0.10f; bb = 0.20f; hr = 0.98f; hg = 0.97f; hb = 0.96f; }
    else if (k == CastKind::NastyBird) { br = 0.24f; bg = 0.36f; bb = 0.68f; hr = 0.28f; hg = 0.42f; hb = 0.78f; }

    // Plump happy body (+ penguin white belly or elf red belt)
    ui.dot(cx, cy + h * 0.14f, h * 0.24f, br, bg, bb, 1.0f);
    if (k == CastKind::Penguin) ui.dot(cx, cy + h * 0.16f, h * 0.15f, 0.98f, 0.98f, 1.0f, 1.0f);
    if (k == CastKind::PolarBear) ui.quad(cx - w * 0.22f, cy - h * 0.02f, w * 0.44f, h * 0.055f, 0.92f, 0.10f, 0.18f, 1.0f);

    // Expressive Head
    f32 hy = cy - h * 0.18f;
    ui.dot(cx, hy, h * 0.18f, hr, hg, hb, 1.0f);
    if (k == CastKind::GigglyElf) {
        ui.tri(cx - w * 0.16f, hy - h * 0.12f, cx + w * 0.16f, hy - h * 0.12f, cx - w * 0.04f, hy - h * 0.36f, 0.92f, 0.10f, 0.18f, 1.0f);
        ui.dot(cx - w * 0.04f, hy - h * 0.36f, h * 0.045f, 1.0f, 0.84f, 0.22f, 1.0f);
    } else if (k == CastKind::Reindeer) {
        ui.quad(cx - w * 0.16f, hy - h * 0.30f, w * 0.04f, h * 0.16f, 0.84f, 0.68f, 0.38f, 1.0f);
        ui.quad(cx + w * 0.12f, hy - h * 0.30f, w * 0.04f, h * 0.16f, 0.84f, 0.68f, 0.38f, 1.0f);
        ui.dot(cx + w * 0.05f, hy + h * 0.01f, h * 0.045f, 1.0f, 0.08f, 0.14f, 1.0f);
    } else if (k == CastKind::PolarBear) {
        ui.dot(cx - w * 0.13f, hy - h * 0.14f, h * 0.055f, 0.96f, 0.98f, 1.0f, 1.0f);
        ui.dot(cx + w * 0.13f, hy - h * 0.14f, h * 0.055f, 0.96f, 0.98f, 1.0f, 1.0f);
    }

    // Eyes (satisfied happy squint during the BURP, hungry wide eyes while chomping!)
    if (burping) {
        ui.quad(cx - w * 0.09f, hy - h * 0.04f, w * 0.06f, h * 0.018f, 0.05f, 0.05f, 0.08f, 1.0f);
        ui.quad(cx + w * 0.03f, hy - h * 0.04f, w * 0.06f, h * 0.018f, 0.05f, 0.05f, 0.08f, 1.0f);
    } else {
        ui.dot(cx - w * 0.06f, hy - h * 0.04f, h * 0.032f, 0.05f, 0.05f, 0.08f, 1.0f);
        ui.dot(cx + w * 0.06f, hy - h * 0.04f, h * 0.032f, 0.05f, 0.05f, 0.08f, 1.0f);
    }
    // Giant Chomping Mouth OR Round Burping "O" Mouth!
    if (burping) {
        ui.dot(cx + w * 0.04f, hy + h * 0.08f, h * 0.060f, 0.36f, 0.06f, 0.12f, 1.0f);
    } else if (chomping && ((frame % 2) == 0)) {
        ui.dot(cx + w * 0.04f, hy + h * 0.07f, h * 0.078f, 0.42f, 0.05f, 0.10f, 1.0f);
        ui.quad(cx - w * 0.01f, hy + h * 0.02f, w * 0.10f, h * 0.022f, 1.0f, 0.99f, 0.97f, 1.0f);
    } else {
        ui.quad(cx - w * 0.05f, hy + h * 0.08f, w * 0.12f, h * 0.022f, 0.36f, 0.06f, 0.10f, 1.0f);
    }
}

// Option C "Eaten!" Overlay: Beat 1 (3D Chomp-Cam Banner) -> Beat 2 (Bite-by-Bite Cartoon + *BUUUURP!*) -> Beat 3 (Game Over!)
void draw_eaten_overlay(UiBuilder& ui, const GameWorld& w, const Config& cfg) {
    char buf[96];
    const char* eater = cast_eater_name(w.eaten_by_kind);

    if (w.eaten_phase == EatenPhase::ChompCam3D) {
        // Beat 1: Let the slow-mo 3D Chomp-Cam & 28 flying 3D cookie crumbs shine!
        f32 p = 0.72f + 0.28f * std::sin(w.eaten_timer * 22.0f);
        ui.quad(0.0f, 0.0f, 1.0f, 0.045f, 0.85f, 0.08f, 0.14f, 0.55f * p);
        ui.quad(0.0f, 0.955f, 1.0f, 0.045f, 0.85f, 0.08f, 0.14f, 0.55f * p);
        ui.box_framed(0.24f, 0.075f, 0.52f, 0.082f, 0.005f, 1.0f, 0.82f, 0.22f, 0.98f, 0.52f, 0.06f, 0.12f, 0.92f);
        std::snprintf(buf, sizeof(buf), "*CHOMP!* *CRUNCH!*");
        ui.text_script_centered_fit(0.50f, 0.092f, 0.48f, 0.036f, buf, 1.0f, 0.95f, 0.72f, 1.0f, true);
        return;
    }

    if (w.eaten_phase == EatenPhase::BiteCartoon) {
        // Beat 2: Old-School 90s Bite-by-Bite Cartoon Vignette WITH COMIC *BUUUURP!* CLOUD!
        f32 ct = max_val(0.0f, w.eaten_timer - 1.05f);
        int frame = static_cast<int>(ct * 7.0f);
        int stage = (ct < 0.48f) ? 0 : (ct < 0.96f ? 1 : (ct < 1.45f ? 2 : 3));  // 0=Chomp1, 1=Munch2, 2=Gulp3, 3=BURP!

        ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.02f, 0.02f, 0.06f, 0.56f);
        ui.box_framed(0.15f, 0.13f, 0.70f, 0.70f, 0.006f, 1.0f, 0.82f, 0.22f, 1.0f, 0.06f, 0.09f, 0.20f, 0.96f);
        ui.quad(0.15f, 0.13f, 0.70f, 0.082f, 0.54f, 0.06f, 0.12f, 0.98f);
        std::snprintf(buf, sizeof(buf), "OH CRUMBS! EATEN BY %s!", eater);
        ui.text_centered_fit(0.50f, 0.158f, 0.66f, 0.024f, buf, 1.0f, 0.96f, 0.74f);

        // Snowy comic floor stage inside vignette!
        ui.quad(0.15f, 0.61f, 0.70f, 0.13f, 0.88f, 0.95f, 1.00f, 0.95f);

        // Left: The hungry ChristmasLand creature chomping -> then happily BURPING!
        draw_cartoon_eater(ui, w.eaten_by_kind, 0.34f, 0.50f, 0.38f, frame, stage < 3, stage == 3);

        // Right: Bite-by-Bite Gingerbread Cookie shrinking from 1 bite -> 2 bites -> pile of crumbs!
        const f32 cr = 0.68f, cg = 0.36f, cb = 0.15f;
        if (stage == 0) {
            // Bite 1: Right arm chomped off, shocked cookie!
            draw_cartoon_ginger(ui, 0.64f, 0.52f, 0.34f, frame, true, false, false, false, false);
            ui.dot(0.70f, 0.49f, 0.055f, 0.06f, 0.09f, 0.20f, 1.0f);  // Bite-mark cutout!
            ui.speech_bubble(0.54f, 0.25f, 0.25f, 0.080f, 0.64f, 0.36f, "*CHOMP!* MY ARM!", 0.019f);
        } else if (stage == 1) {
            // Bite 2: Legs & lower torso gone — wide-eyed floating gingerbread head & half-torso!
            ui.dot(0.64f, 0.52f, 0.085f, cr, cg, cb, 1.0f);
            ui.dot(0.64f, 0.42f, 0.075f, cr, cg, cb, 1.0f);
            ui.dot(0.615f, 0.41f, 0.018f, 1.0f, 1.0f, 1.0f, 1.0f);
            ui.dot(0.665f, 0.41f, 0.018f, 1.0f, 1.0f, 1.0f, 1.0f);
            ui.dot(0.615f, 0.41f, 0.008f, 0.05f, 0.05f, 0.08f, 1.0f);
            ui.dot(0.665f, 0.41f, 0.008f, 0.05f, 0.05f, 0.08f, 1.0f);
            ui.dot(0.64f, 0.455f, 0.022f, 0.20f, 0.05f, 0.08f, 1.0f);
            ui.speech_bubble(0.53f, 0.24f, 0.27f, 0.080f, 0.64f, 0.34f, "*MUNCH!* OH CRUMBS!", 0.018f);
        } else {
            // Bite 3 & Stage 4 (BURP!): Just a hilarious pile of baked crumbs + his red Christmas bow tie left!
            for (int c = 0; c < 10; ++c) {
                f32 cx2 = 0.58f + static_cast<f32>((c * 17) % 13) * 0.010f;
                f32 cy2 = 0.625f + static_cast<f32>(c % 3) * 0.014f;
                ui.dot(cx2, cy2, 0.012f + (c % 2) * 0.005f, (c % 4 == 0) ? 0.98f : cr, (c % 4 == 0) ? 0.96f : cg, (c % 4 == 0) ? 0.94f : cb, 1.0f);
            }
            ui.tri(0.64f, 0.62f, 0.61f, 0.60f, 0.61f, 0.64f, 0.94f, 0.08f, 0.16f, 1.0f);
            ui.tri(0.64f, 0.62f, 0.67f, 0.60f, 0.67f, 0.64f, 0.94f, 0.08f, 0.16f, 1.0f);
            ui.dot(0.64f, 0.62f, 0.011f, 1.0f, 0.84f, 0.20f, 1.0f);
            if (stage == 2) {
                ui.speech_bubble(0.24f, 0.24f, 0.26f, 0.080f, 0.35f, 0.36f, "*GULP!* YUMMY!", 0.019f);
            } else {
                // THE SIGNATURE CARTOON *BUUUURP!* CLOUD & SPEECH BUBBLE!!
                f32 bt = clamp_val((ct - 1.45f) / 0.90f, 0.0f, 1.0f);
                f32 bx = 0.43f + bt * 0.12f;
                f32 by = 0.42f - bt * 0.09f;
                f32 ba = clamp_val(1.1f - bt * 0.45f, 0.25f, 0.92f);
                ui.dot(bx,         by,         0.024f + bt * 0.025f, 0.52f, 1.00f, 0.62f, ba * 0.72f);
                ui.dot(bx + 0.03f, by - 0.02f, 0.032f + bt * 0.032f, 0.68f, 1.00f, 0.74f, ba * 0.78f);
                ui.dot(bx + 0.06f, by - 0.05f, 0.042f + bt * 0.038f, 0.48f, 0.96f, 0.58f, ba * 0.75f);
                const char* bmsg = (w.eaten_by_kind == CastKind::SantaBoss) ? "HO HO *BUUUURP!* TASTY!" : "*BUUUURP!* DELICIOUS!";
                ui.speech_bubble(0.36f, 0.23f, 0.40f, 0.092f, 0.39f, 0.38f, bmsg, 0.021f);
            }
        }
        // Flying 2D cookie crumbs during active chomps!
        if (stage < 2) {
            for (int k = 0; k < 8; ++k) {
                f32 fx = 0.56f + std::cos(ct * 8.0f + k) * 0.10f;
                f32 fy = 0.46f + std::sin(ct * 7.0f + k * 1.4f) * 0.09f;
                ui.dot(fx, fy, 0.009f, cr, cg, cb, 0.95f);
            }
        }

        // Bottom Fresh-Batch status footer!
        ui.quad(0.15f, 0.74f, 0.70f, 0.090f, 0.04f, 0.06f, 0.13f, 0.96f);
        if (w.lives > 0) {
            std::snprintf(buf, sizeof(buf), "WARMING FRESH BATCH IN OVEN... (LIVES LEFT: %d)", w.lives);
            ui.text_centered_fit(0.50f, 0.772f, 0.66f, 0.021f, buf, 0.32f, 1.00f, 0.58f);
        } else {
            ui.text_centered_fit(0.50f, 0.772f, 0.66f, 0.021f, "UH-OH! THAT WAS YOUR LAST GINGERBREAD BATCH!", 1.00f, 0.36f, 0.42f);
        }
        return;
    }

    // Beat 3: Proper 0-Lives "OUT OF FRESH BATCHES!" Cartoon Oven Game Over Screen!
    ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.02f, 0.02f, 0.06f, 0.88f);
    ui.box_framed(0.14f, 0.12f, 0.72f, 0.76f, 0.006f, 1.0f, 0.82f, 0.22f, 1.0f, 0.07f, 0.06f, 0.14f, 0.98f);
    ui.quad(0.14f, 0.12f, 0.72f, 0.11f, 0.58f, 0.06f, 0.12f, 0.98f);
    ui.text_script_centered_fit(0.50f, 0.145f, 0.66f, 0.042f, "Out of Fresh Batches!", 1.0f, 0.94f, 0.72f, 1.0f, true);

    // Empty silver cookie sheet with leftover crumbs & bow tie + smiling full eater!
    ui.box_framed(0.46f, 0.48f, 0.32f, 0.11f, 0.004f, 0.75f, 0.80f, 0.86f, 1.0f, 0.24f, 0.26f, 0.32f, 1.0f);
    for (int c = 0; c < 9; ++c) {
        ui.dot(0.50f + static_cast<f32>(c) * 0.028f, 0.525f + (c % 2) * 0.020f, 0.011f, 0.70f, 0.38f, 0.16f, 1.0f);
    }
    draw_cartoon_eater(ui, w.eaten_by_kind, 0.30f, 0.47f, 0.34f, static_cast<int>(w.eaten_timer * 5.0f), false, true);
    ui.speech_bubble(0.44f, 0.28f, 0.36f, 0.088f, 0.35f, 0.39f, "*BUUUURP!* GOT ANY MILK?!", 0.019f);

    std::snprintf(buf, sizeof(buf), "EATEN BY: %s  |  ALLIES MADE: %u / %zu", eater, w.allies_count(), w.targets.size());
    ui.text_centered_fit(0.50f, 0.635f, 0.66f, 0.019f, buf, 0.86f, 0.94f, 1.0f);
    std::snprintf(buf, sizeof(buf), "SCORE: %u   |   HIGH SCORE: %u", w.score, max_val(w.score, cfg.high_score));
    ui.text_centered_fit(0.50f, 0.678f, 0.66f, 0.022f, buf, 1.00f, 0.88f, 0.28f);

    f32 pulse = 0.70f + 0.30f * std::sin(w.eaten_timer * 6.5f);
    ui.box_framed(0.24f, 0.745f, 0.52f, 0.082f, 0.004f, 0.28f * pulse, 1.0f * pulse, 0.54f * pulse, 1.0f, 0.08f, 0.34f, 0.18f, 0.96f);
    ui.text_centered_fit(0.50f, 0.774f, 0.48f, 0.023f, "PRESS [SPACE / ENTER / CLICK] TO RE-BAKE LEVEL!", 1.0f, 0.99f, 0.90f);
}

// 8-Bit Pixel-Art Dancing Gingerbread Man Splash Screen ("YOU FOUND THE ULTRA SECRET LEVEL!")
void draw_ultra_secret_splash(UiBuilder& ui, const UiState& ui_state) {
    const f32 t = ui_state.cutscene_time;
    const int frame = static_cast<int>(t * 6.0f);

    // 1. Ultra-Psychedelic C64 Racing Rainbow Raster Bars Background!
    ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.03f, 0.01f, 0.08f, 1.0f);
    for (int r = 0; r < 18; ++r) {
        f32 ry = static_cast<f32>(r) / 18.0f + std::sin(t * 5.0f + static_cast<f32>(r) * 0.55f) * 0.014f;
        f32 ph = t * 6.0f + static_cast<f32>(r) * 0.42f;
        ui.quad(0.0f, ry, 1.0f, 0.044f,
                0.50f + 0.48f * std::sin(ph),
                0.50f + 0.48f * std::sin(ph + 2.094f),
                0.50f + 0.48f * std::sin(ph + 4.188f), 0.32f);
    }

    // Center Arcade Cabinet Frame!
    f32 bp = 0.5f + 0.5f * std::sin(t * 11.0f);
    ui.box_framed(0.09f, 0.06f, 0.82f, 0.88f, 0.007f,
                  1.0f, 0.25f + 0.70f * bp, 0.92f - 0.50f * bp, 1.0f,
                  0.05f, 0.02f, 0.14f, 0.94f);

    // Flashing Neon Title Header!
    ui.quad(0.09f, 0.06f, 0.82f, 0.125f, 0.34f + 0.26f * bp, 0.04f, 0.42f, 0.96f);
    ui.text_centered_fit(0.50f, 0.086f, 0.78f, 0.038f, "YOU FOUND THE ULTRA SECRET LEVEL!",
                         1.0f, 0.86f + 0.14f * bp, 0.20f + 0.65f * (1.0f - bp));
    ui.text_centered_fit(0.50f, 0.142f, 0.74f, 0.020f,
                         "PSYCHEDELIC 3D PAC-MAN CANDY MAZE - EAT ALL CANDY & DODGE 4 CHASERS!",
                         0.28f, 1.00f, 0.92f);

    // 2. Authentic 13x15 8-Bit Pixel-Art Dancing Gingerbread Man (2 Disco Groove Frames!)
    static const char* kDance[2][15] = {
        {
            "......W......",
            ".....RRR.....",
            "....RRRRR....",
            "...WWWWWWW...",
            "....BBBBB....",
            "...BWBBWBB...",
            ".W..BBPBB....",
            "BB..BWWWB....",
            ".BBBBBRBBBB..",
            "....BBGBB.BB.",
            "....BBBBB..W.",
            "....BB.BB....",
            "...BB...BB...",
            "..WW.....WW..",
            "............."
        },
        {
            "......W......",
            ".....RRR.....",
            "....RRRRR....",
            "...WWWWWWW...",
            "....BBBBB....",
            "...BBWBBWB...",
            "....BBPBB..W.",
            "....BWWWB..BB",
            "..BBBBRBBBB..",
            ".BB.BBGBB....",
            ".W..BBBBB....",
            "....BB.BB....",
            "....BB..BB...",
            "...WW....WW..",
            "............."
        }
    };
    const int df = frame & 1;
    const f32 asp = max_val(ui.aspect, 0.5f);
    const f32 ph = 0.032f;
    const f32 pw = ph / asp;
    const f32 sx0 = 0.50f - 6.5f * pw + ((df == 0) ? -0.012f : 0.012f);
    const f32 sy0 = 0.235f + ((df == 0) ? -0.014f : 0.010f);

    // Disco Spotlight Halo behind Dancing 8-Bit Gingerbread Man!
    ui.dot(0.50f, 0.47f, 0.23f, 1.0f, 0.22f, 0.88f, 0.24f);
    ui.dot(0.50f, 0.47f, 0.15f, 0.22f, 0.96f, 1.0f, 0.22f);

    for (int r = 0; r < 15; ++r) {
        for (int c = 0; c < 13; ++c) {
            char ch = kDance[df][r][c];
            if (ch == '.') continue;
            f32 cr = 0.76f, cg = 0.40f, cb = 0.16f;
            if      (ch == 'W') { cr = 0.99f; cg = 0.99f; cb = 1.00f; }
            else if (ch == 'R') { cr = 0.98f; cg = 0.10f; cb = 0.22f; }
            else if (ch == 'G') { cr = 0.14f; cg = 0.96f; cb = 0.34f; }
            else if (ch == 'P') { cr = 1.00f; cg = 0.44f; cb = 0.72f; }
            ui.quad(sx0 + static_cast<f32>(c) * pw, sy0 + static_cast<f32>(r) * ph, pw * 0.96f, ph * 0.96f, cr, cg, cb, 1.0f);
        }
    }

    // Twinkling 8-bit disco sparkles + floating musical notes on both sides!
    for (int s = 0; s < 10; ++s) {
        f32 ang = t * 2.8f + static_cast<f32>(s) * (kTwoPi / 10.0f);
        f32 rad = 0.22f + 0.04f * std::sin(t * 7.0f + static_cast<f32>(s));
        f32 sx = 0.50f + std::cos(ang) * rad / asp * 1.35f;
        f32 sy = 0.47f + std::sin(ang) * rad;
        f32 sp = t * 5.0f + static_cast<f32>(s);
        ui.quad(sx - 0.008f, sy - 0.008f, 0.016f, 0.016f,
                0.55f + 0.45f * std::sin(sp), 0.55f + 0.45f * std::sin(sp + 2.1f), 0.55f + 0.45f * std::sin(sp + 4.2f), 0.96f);
    }

    // 3. Classic Animated 8-Bit Chomping Pac-Man & Candy Parade Strip!
    const f32 py = 0.755f;
    f32 pac_x = 0.16f + std::fmod(t * 0.22f, 0.68f);
    for (int d = 0; d < 12; ++d) {
        f32 dx = 0.18f + static_cast<f32>(d) * 0.058f;
        if (dx > pac_x + 0.025f) {
            bool big = (d == 11);
            ui.dot(dx, py, big ? 0.020f : 0.009f, 1.0f, big ? 0.34f : 0.92f, big ? 0.96f : 0.24f, 0.98f);
        }
    }
    ui.dot(pac_x, py, 0.032f, 1.00f, 0.88f, 0.12f, 1.0f);
    if ((frame & 1) == 0) {
        ui.tri(pac_x, py, pac_x + 0.032f / asp, py - 0.024f, pac_x + 0.032f / asp, py + 0.024f, 0.05f, 0.02f, 0.14f, 1.0f);
    }

    // Footer Warp Countdown!
    f32 rem = max_val(0.0f, 3.8f - t);
    char fbuf[80];
    std::snprintf(fbuf, sizeof(fbuf), "WARPING INTO MAZE IN %.1FS...  [SPACE / CLICK TO START NOW!]", rem);
    ui.box_framed(0.16f, 0.835f, 0.68f, 0.068f, 0.003f, 0.28f, 1.0f, 0.62f, 0.95f, 0.08f, 0.24f, 0.20f, 0.94f);
    ui.text_centered_fit(0.50f, 0.858f, 0.64f, 0.021f, fbuf, 1.0f, 0.98f, 0.80f);
}

// Active Tickle Struggle Overlay when caught by a Chaser in the Ultra-Secret Pac-Man Candy Maze!
void draw_tickle_overlay(UiBuilder& ui, const GameWorld& w) {
    if (w.tickle_chaser_idx < 0 || static_cast<std::size_t>(w.tickle_chaser_idx) >= w.targets.size()) return;
    const CastKind ck = w.targets[static_cast<std::size_t>(w.tickle_chaser_idx)].kind;
    const f32 p = 0.5f + 0.5f * std::sin(w.sim_time * 24.0f);
    const f32 prog = clamp_val(w.tickle_progress / 100.0f, 0.0f, 1.0f);
    const f32 time_f = clamp_val(w.tickle_timer / 4.5f, 0.0f, 1.0f);

    // Pulsing neon border + comic center tickle box!
    ui.box_framed(0.18f, 0.54f, 0.64f, 0.22f, 0.006f,
                  1.0f, 0.24f + 0.72f * p, 0.88f, 1.0f,
                  0.14f, 0.03f, 0.22f, 0.92f);

    char tbuf[96];
    std::snprintf(tbuf, sizeof(tbuf), "CAUGHT BY %s! TICKLE THEM TO LAUGH!", cast_eater_name(ck));
    ui.text_centered_fit(0.50f, 0.562f, 0.60f, 0.022f, tbuf, 1.0f, 0.94f, 0.32f);

    // Animated wiggle feather bars on left & right!
    f32 wig = std::sin(w.sim_time * 32.0f) * 0.012f;
    ui.quad(0.205f + wig, 0.605f, 0.022f, 0.055f, 0.24f, 1.0f, 0.92f, 0.95f);
    ui.quad(0.773f - wig, 0.605f, 0.022f, 0.055f, 0.24f, 1.0f, 0.92f, 0.95f);

    // Rainbow Laugh Meter Bar (0..100%)!
    ui.box_framed(0.24f, 0.608f, 0.52f, 0.044f, 0.003f, 1.0f, 0.88f, 0.24f, 1.0f, 0.05f, 0.02f, 0.10f, 0.95f);
    ui.quad(0.244f, 0.612f, 0.512f * prog, 0.036f, 0.22f + 0.76f * p, 0.98f, 0.42f + 0.52f * (1.0f - p), 0.98f);
    std::snprintf(tbuf, sizeof(tbuf), "LAUGH METER: %.0f%%", prog * 100.0f);
    ui.text_centered_fit(0.50f, 0.620f, 0.48f, 0.020f, tbuf, 1.0f, 1.0f, 1.0f);

    // Countdown Bar + Mash Prompt!
    ui.quad(0.24f, 0.664f, 0.52f * time_f, 0.014f, 1.0f, 0.30f, 0.36f, 0.95f);
    std::snprintf(tbuf, sizeof(tbuf), "MASH [CLICK / SPACE / E] FAST!  (%.1FS LEFT)", w.tickle_timer);
    ui.text_centered_fit(0.50f, 0.696f, 0.58f, 0.023f, tbuf, 1.0f, 0.98f, 0.72f);
}

// ==================== OPENING STORYBOOK BACKSTORY ("CDInteractive Presents...") ====================
void draw_opening_backstory(UiBuilder& ui, const UiState& ui_state) {
    const f32 t = ui_state.cutscene_time;
    const int frame = static_cast<int>(t * 6.0f);

    int page = 0;
    f32 pt   = t;
    if      (t < 7.2f)  { page = 0; pt = t; }
    else if (t < 14.4f) { page = 1; pt = t - 7.2f; }
    else                { page = 2; pt = t - 14.4f; }

    // 1. Deep Polar Midnight Backdrop + Classic C64 Demoscene Animated Rasterbar Ribbon!
    ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.015f, 0.025f, 0.075f, 1.0f);
    for (int r = 0; r < 8; ++r) {
        f32 ry = 0.014f + static_cast<f32>(r) * 0.0085f + std::sin(t * 3.0f + static_cast<f32>(r) * 0.6f) * 0.004f;
        f32 ph = t * 2.4f + static_cast<f32>(r) * 0.75f;
        ui.quad(0.0f, ry, 1.0f, 0.007f,
                0.55f + 0.45f * std::sin(ph),
                0.55f + 0.45f * std::sin(ph + 2.1f),
                0.55f + 0.45f * std::sin(ph + 4.2f), 0.72f);
    }

    // Gentle falling snow across the whole cinema frame!
    for (int s = 0; s < 26; ++s) {
        f32 sx = std::fmod(static_cast<f32>(s) * 0.041f + std::sin(t * 1.4f + static_cast<f32>(s)) * 0.022f + 1.0f, 1.0f);
        f32 sy = std::fmod(static_cast<f32>(s) * 0.073f + t * (0.06f + 0.02f * static_cast<f32>(s % 3)), 1.0f);
        ui.dot(sx, sy, 0.005f + 0.002f * static_cast<f32>(s % 2), 0.94f, 0.97f, 1.0f, 0.72f);
    }

    // 2. Studio Presentation Header ("CDInteractive Presents")
    ui.text_script_centered(0.50f, 0.032f, 0.026f, "CDInteractive Presents", 1.00f, 0.86f, 0.30f, 1.0f, true);

    // 3. Golden Cinema Storybook Frame
    const f32 vx = 0.05f, vy = 0.095f, vw = 0.90f, vh = 0.730f;
    ui.box_framed(vx, vy, vw, vh, 0.005f, 0.98f, 0.80f, 0.24f, 1.0f, 0.04f, 0.07f, 0.16f, 0.96f);

    const char* chapter_hdr = "";
    const char* line1       = "";
    const char* line2       = "";
    const char* line3       = "";

    if (page == 0) {
        // CHAPTER 1: THE NIGHT CHRISTMASLAND FORGOT TO LAUGH!
        chapter_hdr = "PROLOGUE I : THE NIGHT CHRISTMASLAND FROZE SERIOUS";
        line1 = "ONCE UPON A STARRY CHRISTMAS EVE, A CLOUD OF GRUMPY FROST SWEPT ACROSS THE NORTH POLE!";
        line2 = "ELVES, PENGUINS, REINDEER, POLAR BEARS & EVEN SANTA FORGOT HOW TO LAUGH...";
        line3 = "WORSE YET, EVERYBODY WOKE UP STARVING FOR ONE THING: FRESHLY BAKED GINGERBREAD!";

        // Moonlit North Pole sky + aurora + snowy hills!
        ui.quad(vx, vy, vw, vh * 0.56f, 0.04f, 0.07f, 0.20f, 1.0f);
        for (int a = 0; a < 4; ++a) {
            f32 ay = vy + 0.04f + static_cast<f32>(a) * 0.045f + std::sin(t * 2.2f + static_cast<f32>(a)) * 0.012f;
            ui.quad(vx, ay, vw, 0.032f, 0.14f, 0.76f, 0.62f + 0.09f * static_cast<f32>(a), 0.26f);
        }
        ui.dot(0.84f, 0.20f, 0.075f, 0.98f, 0.96f, 0.84f, 0.94f);
        ui.quad(vx, vy + vh * 0.56f, vw, vh * 0.44f, 0.86f, 0.93f, 0.99f, 1.0f);

        // Glowing Festive Title right in the polar sky!
        ui.text_script_centered(0.47f, 0.135f, 0.054f, "Christmas Dreams", 1.00f, 0.22f, 0.28f, 1.0f, true);
        ui.text_centered_fit(0.47f, 0.220f, 0.72f, 0.016f, "A 100% PROCEDURAL TOY-STORY X C64 DEMOSCENE ADVENTURE UNDER 1 MB", 0.76f, 0.94f, 1.0f);

        // North Pole Workshop, Christmas Tree & serious Santa / Elves pacing below!
        draw_cartoon_tree(ui, 0.17f, 0.56f, 0.30f, frame);
        draw_cartoon_tree(ui, 0.83f, 0.56f, 0.28f, frame);
        draw_cartoon_santa(ui, 0.50f, 0.46f, 0.32f, frame, false);
        // Grumpy storm cloud hovering above Santa!
        f32 cx = 0.50f + std::sin(pt * 1.6f) * 0.035f;
        ui.dot(cx - 0.045f, 0.285f, 0.046f, 0.32f, 0.36f, 0.48f, 0.92f);
        ui.dot(cx,          0.275f, 0.056f, 0.26f, 0.30f, 0.42f, 0.94f);
        ui.dot(cx + 0.045f, 0.285f, 0.046f, 0.32f, 0.36f, 0.48f, 0.92f);
        ui.speech_bubble(0.58f, 0.30f, 0.27f, 0.078f, 0.54f, 0.41f, "HMMPH! NO LAUGHING! COOKIES!", 0.016f);
    } else if (page == 1) {
        // CHAPTER 2: THE FRESHLY-BAKED HERO & HIS SKY PTERODACTYL!
        chapter_hdr = "PROLOGUE II : ONE HEROIC COOKIE & A LOYAL PTERODACTYL";
        line1 = "DING! FRESH OUT OF THE HOLIDAY OVEN LEAPED ONE FEARLESS GINGERBREAD MAN!";
        line2 = "HE GRABBED HIS MAGIC CHRISTMAS FLUTE TO TURN GRUMPS BACK INTO GIGGLING FRIENDS...";
        line3 = "AND TEAMED UP WITH A FRIENDLY GIANT PTERODACTYL TO SOAR THROUGH ICE SKIES!";

        // Warm bakery left half + starry sky right half!
        ui.quad(vx, vy, vw * 0.50f, vh * 0.62f, 0.36f, 0.14f, 0.08f, 1.0f);
        ui.quad(vx + vw * 0.50f, vy, vw * 0.50f, vh * 0.62f, 0.05f, 0.10f, 0.26f, 1.0f);
        ui.quad(vx, vy + vh * 0.62f, vw, vh * 0.38f, 0.32f, 0.18f, 0.10f, 1.0f);

        // Glowing Holiday Bakery Oven on left!
        ui.box_framed(0.09f, 0.26f, 0.17f, 0.28f, 0.006f, 0.96f, 0.78f, 0.24f, 1.0f, 0.66f, 0.16f, 0.12f, 1.0f);
        ui.quad(0.115f, 0.34f, 0.12f, 0.16f, 1.0f, 0.62f, 0.16f, 0.92f);
        ui.text_centered(0.175f, 0.285f, 0.015f, "OVEN 350F", 1.0f, 0.94f, 0.72f);

        // Hero Gingerbread Man leaping joyfully with Bubble Jetpack & Flute!
        f32 leap = std::fabs(std::sin(pt * 3.5f)) * 0.035f;
        draw_cartoon_ginger(ui, 0.38f, 0.44f - leap, 0.36f, frame, true, true, true, false, false);
        ui.speech_bubble(0.24f, 0.145f, 0.34f, 0.078f, 0.38f, 0.26f, "NOBODY NIBBLES ME - TIME FOR JOY!", 0.017f);

        // Soaring Giant Pterodactyl in starry night sky!
        f32 px = 0.72f + std::sin(pt * 2.1f) * 0.045f;
        f32 py = 0.35f + std::cos(pt * 2.6f) * 0.025f;
        draw_cartoon_pterodactyl(ui, px, py, 0.36f, frame);
        ui.speech_bubble(0.58f, 0.165f, 0.31f, 0.074f, px, py - 0.06f, "SCREEE! HOP ON FOR 6DOF FLIGHT!", 0.016f);
    } else {
        // CHAPTER 3: THE GRAND QUEST ACROSS 10 DREAMWORLDS!
        chapter_hdr = "PROLOGUE III : 10 DREAMWORLDS, 5 JOY WEAPONS & SECRET MAZES";
        line1 = "STORM MULTI-STORY STRONGHOLDS ON FOOT & FLY 360-DEGREE DESCENT ICE TUNNELS!";
        line2 = "UNLOCK ALL 5 JOY WEAPONS TO CRACK TIN, GLACIAL ICE & ROYAL GOLDEN ARMOR!";
        line3 = "FIND BUBBLE JETPACKS, TREAT JARS & ULTRA-SECRET PAC-MAN CANDY MAZES!";

        ui.quad(vx, vy, vw, vh * 0.62f, 0.06f, 0.11f, 0.24f, 1.0f);
        ui.quad(vx, vy + vh * 0.62f, vw, vh * 0.38f, 0.10f, 0.14f, 0.26f, 1.0f);

        // 3 Illustrated Quest Cards across the center!
        const char* ctitle[3] = {"7 FPS STRONGHOLDS", "3 PURE-6DOF SKIES", "5 JOY WEAPONS + FX"};
        const char* csub1[3]  = {"MULTI-STORY MAZES", "ZERO AUTO-LEVEL",   "FLUTE TO CREAM BFG"};
        const char* csub2[3]  = {"SNIPER ROOFTOPS",   "3D VOXEL TUNNELS",  "7 C64 VISUAL MODES"};
        const f32   ccol[3][3]= {{1.00f, 0.82f, 0.24f}, {0.26f, 0.94f, 1.00f}, {1.00f, 0.38f, 0.88f}};
        for (int c = 0; c < 3; ++c) {
            f32 cx = 0.085f + static_cast<f32>(c) * 0.285f;
            ui.box_framed(cx, 0.18f, 0.260f, 0.36f, 0.004f, ccol[c][0], ccol[c][1], ccol[c][2], 0.95f, 0.05f, 0.08f, 0.18f, 0.92f);
            ui.text_centered_fit(cx + 0.130f, 0.205f, 0.240f, 0.018f, ctitle[c], ccol[c][0], ccol[c][1], ccol[c][2]);
            if (c == 0) draw_cartoon_ginger(ui, cx + 0.130f, 0.355f, 0.18f, frame, true, false, false, false, false);
            else if (c == 1) draw_cartoon_pterodactyl(ui, cx + 0.130f, 0.350f, 0.18f, frame);
            else draw_cartoon_tree(ui, cx + 0.130f, 0.435f, 0.19f, frame);
            ui.text_centered_fit(cx + 0.130f, 0.458f, 0.240f, 0.015f, csub1[c], 0.96f, 0.98f, 1.0f);
            ui.text_centered_fit(cx + 0.130f, 0.492f, 0.240f, 0.015f, csub2[c], 0.74f, 0.88f, 1.0f);
        }
    }

    // 4. Storybook Narration Box at Bottom of Cinema Frame
    ui.box_framed(0.08f, 0.590f, 0.84f, 0.210f, 0.004f, 0.98f, 0.82f, 0.24f, 0.96f, 0.05f, 0.08f, 0.18f, 0.94f);
    ui.text_centered_fit(0.50f, 0.610f, 0.80f, 0.021f, chapter_hdr, 1.00f, 0.86f, 0.30f);
    ui.text_centered_fit(0.50f, 0.654f, 0.80f, 0.017f, line1, 0.96f, 0.98f, 1.00f);
    ui.text_centered_fit(0.50f, 0.696f, 0.80f, 0.017f, line2, 0.84f, 0.96f, 1.00f);
    ui.text_centered_fit(0.50f, 0.738f, 0.80f, 0.017f, line3, 1.00f, 0.90f, 0.56f);

    // Chapter Progress Pips (1 / 2 / 3)
    for (int p = 0; p < 3; ++p) {
        f32 px = 0.46f + static_cast<f32>(p) * 0.04f;
        bool act = (p == page);
        ui.dot(px, 0.782f, act ? 0.011f : 0.007f, act ? 1.0f : 0.42f, act ? 0.86f : 0.50f, act ? 0.24f : 0.68f, 0.95f);
    }

    // 5. Pulsing Continue / Skip Footer Bar
    f32 pulse = 0.70f + 0.30f * std::sin(t * 6.0f);
    ui.box_framed(0.18f, 0.856f, 0.64f, 0.072f, 0.004f, 1.0f * pulse, 0.84f * pulse, 0.24f, 0.98f, 0.44f, 0.06f, 0.14f, 0.94f);
    ui.text_centered_fit(0.50f, 0.880f, 0.60f, 0.021f,
                         page < 2 ? "SPACE / CLICK: NEXT PAGE   |   ENTER / ESC / A: START GAME!"
                                  : "PRESS SPACE / ENTER / CLICK / A TO BEGIN CHRISTMAS DREAMS!",
                         1.0f, 0.98f, 0.86f);

    // 6. Subtle Hidden Easter Egg Emblem ("CDi") tucked into bottom-right corner — click to unlock Secret Credits!
    f32 tw = 0.42f + 0.35f * std::sin(t * 3.8f);
    ui.box_framed(0.892f, 0.868f, 0.062f, 0.042f, 0.002f, 0.96f * tw, 0.80f * tw, 0.28f * tw, 0.65f, 0.06f, 0.08f, 0.18f, 0.62f);
    ui.text_centered_fit(0.923f, 0.880f, 0.054f, 0.015f, "CDi", 0.98f * tw, 0.88f * tw, 0.44f * tw);
}

// ==================== HIDDEN CDINTERACTIVE SECRET CREDITS HALL OF FAME ====================
void draw_secret_credits(UiBuilder& ui, const UiState& ui_state) {
    const f32 t = ui_state.cutscene_time;
    const int frame = static_cast<int>(t * 6.5f);

    // 1. Deep Obsidian Demoscene Void + Classic Amiga/C64 Candy-Cane Rotozoomer + 3D Scrolling Starfield!
    ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.015f, 0.012f, 0.048f, 1.0f);
    {
        // Classic 1990s Amiga/C64 Rotozoomer Checkerboard Grid rotating & breathing behind the Hall of Fame!
        const f32 ca = std::cos(t * 0.45f), sa = std::sin(t * 0.45f);
        const f32 zoom = 0.068f + 0.024f * std::sin(t * 0.85f);
        for (int gy = -5; gy <= 5; ++gy) {
            for (int gx = -8; gx <= 8; ++gx) {
                if (((gx + gy) & 1) != 0) continue;
                f32 rx = (static_cast<f32>(gx) * ca - static_cast<f32>(gy) * sa) * zoom + 0.50f;
                f32 ry = (static_cast<f32>(gx) * sa + static_cast<f32>(gy) * ca) * zoom * 1.45f + 0.50f;
                if (rx < -0.08f || rx > 1.08f || ry < -0.08f || ry > 1.08f) continue;
                f32 ph = t * 1.8f + static_cast<f32>(gx * 0.35f + gy * 0.42f);
                ui.quad(rx - zoom * 0.42f, ry - zoom * 0.58f, zoom * 0.84f, zoom * 1.16f,
                        0.45f + 0.45f * std::sin(ph),
                        0.25f + 0.35f * std::sin(ph + 2.1f),
                        0.55f + 0.45f * std::sin(ph + 4.2f), 0.11f);
            }
        }
    }
    for (int s = 0; s < 42; ++s) {
        f32 spd = 0.04f + 0.05f * static_cast<f32>(s % 4);
        f32 sx  = std::fmod(static_cast<f32>(s) * 0.037f + t * spd, 1.0f);
        f32 sy  = std::fmod(static_cast<f32>(s) * 0.089f + 0.04f, 0.92f) + 0.04f;
        f32 tw  = 0.55f + 0.45f * std::sin(t * 5.0f + static_cast<f32>(s));
        ui.dot(sx, sy, 0.0035f + 0.0018f * static_cast<f32>(s % 3), tw, 0.88f * tw, 1.0f * tw, 0.88f);
    }

    // 2. Classic Commodore 64 / Amiga Sinusoidal Rainbow Rasterbars!
    for (int b = 0; b < 11; ++b) {
        f32 by = 0.09f + static_cast<f32>(b) * 0.076f + std::sin(t * 2.6f + static_cast<f32>(b) * 0.65f) * 0.030f;
        f32 ph = t * 2.8f + static_cast<f32>(b) * 0.58f;
        ui.quad(0.0f, by, 1.0f, 0.022f,
                0.55f + 0.45f * std::sin(ph),
                0.55f + 0.45f * std::sin(ph + 2.1f),
                0.55f + 0.45f * std::sin(ph + 4.2f), 0.24f);
    }

    // 3. Secret Unlocked Top Badge + Glowing Studio Logo ("CDInteractive")!
    ui.box_framed(0.24f, 0.028f, 0.52f, 0.040f, 0.003f, 1.0f, 0.84f, 0.22f, 0.96f, 0.46f, 0.06f, 0.16f, 0.92f);
    ui.text_centered_fit(0.50f, 0.038f, 0.48f, 0.019f, "*** SECRET UNLOCKED : HALL OF FAME ***", 1.0f, 0.96f, 0.48f);

    ui.text_script_centered(0.50f, 0.088f, 0.056f, "CDInteractive", 1.00f, 0.88f, 0.26f, 1.0f, true);
    ui.text_centered_fit(0.50f, 0.172f, 0.76f, 0.017f, "CHRISTMAS DREAMS INTERACTIVE  -  CRAFTING DREAMS UNDER 1 MEGABYTE", 0.42f, 0.96f, 1.00f);

    // 4. Animated Mascots Flanking the Golden Hall-of-Fame Plaque!
    draw_cartoon_ginger(ui, 0.115f, 0.50f + std::sin(t * 4.0f) * 0.02f, 0.34f, frame, false, true, true, true, true);
    draw_cartoon_pterodactyl(ui, 0.885f, 0.36f + std::cos(t * 3.2f) * 0.025f, 0.25f, frame);
    draw_cartoon_tree(ui, 0.885f, 0.72f, 0.26f, frame);

    // 5. Central Illuminated Gold-Trimmed Credits Plaque!
    ui.box_framed(0.21f, 0.218f, 0.58f, 0.545f, 0.005f, 1.0f, 0.84f, 0.24f, 0.98f, 0.05f, 0.08f, 0.18f, 0.94f);

    // Designer Plaque
    ui.box_framed(0.24f, 0.248f, 0.52f, 0.135f, 0.003f, 0.98f, 0.34f, 0.44f, 0.92f, 0.18f, 0.04f, 0.10f, 0.88f);
    ui.text_centered_fit(0.50f, 0.260f, 0.48f, 0.016f, "GAME DESIGNER & CREATIVE DIRECTOR", 1.00f, 0.84f, 0.32f);
    ui.text_script_centered(0.50f, 0.292f, 0.036f, "Javier Huerta", 1.00f, 0.98f, 0.92f, 1.0f, true);
    ui.text_centered_fit(0.50f, 0.348f, 0.48f, 0.018f, "FJHUERTA@GMAIL.COM", 0.48f, 0.96f, 1.00f);

    // Developer Plaque
    ui.box_framed(0.24f, 0.408f, 0.52f, 0.135f, 0.003f, 0.28f, 0.94f, 1.00f, 0.92f, 0.04f, 0.12f, 0.20f, 0.88f);
    ui.text_centered_fit(0.50f, 0.420f, 0.48f, 0.016f, "LEAD DEVELOPER & ENGINE ARCHITECT", 0.42f, 0.96f, 1.00f);
    ui.text_script_centered(0.50f, 0.452f, 0.036f, "Antigravity", 1.00f, 0.94f, 0.42f, 1.0f, true);
    ui.text_centered_fit(0.50f, 0.508f, 0.48f, 0.015f, "C++20 | VULKAN HDR10 | APPLE METAL EDR | 48KHZ DOLBY ATMOS", 0.82f, 0.92f, 1.00f);

    // Company & Special Thanks Dedication Footer inside Plaque
    ui.box_framed(0.24f, 0.568f, 0.52f, 0.168f, 0.003f, 1.0f, 0.82f, 0.24f, 0.88f, 0.08f, 0.07f, 0.16f, 0.88f);
    ui.text_centered_fit(0.50f, 0.582f, 0.48f, 0.018f, "SPECIAL THANKS TO: ARTURO GARZA", 1.00f, 0.92f, 0.34f);
    ui.text_centered_fit(0.50f, 0.618f, 0.48f, 0.015f, "STUDIO : CDINTERACTIVE (CHRISTMAS DREAMS INTERACTIVE)", 0.92f, 0.96f, 1.00f);
    ui.text_centered_fit(0.50f, 0.654f, 0.48f, 0.015f, "100% PROCEDURAL ART, 3D SCULPTS, MAPS & ORCHESTRAL SYNTHESIS", 1.00f, 0.54f, 0.92f);
    ui.text_centered_fit(0.50f, 0.692f, 0.48f, 0.014f, "SECRET ACCESS: [F12]  |  TYPE 'CDI'  |  CLICK 'CDi'  |  PAD LB+RB+BACK", 0.56f, 1.00f, 0.68f);

    // 6. Classic Amiga/C64 Per-Character Bouncing Sinusoidal Demoscene Greeting Scroller + Return Prompt!
    f32 pulse = 0.72f + 0.28f * std::sin(t * 6.0f);
    {
        static constexpr const char kScroll[] =
            "   *** MERRY CHRISTMAS FROM JAVIER HUERTA & ANTIGRAVITY AT CDINTERACTIVE!   "
            "SPECIAL THANKS TO ARTURO GARZA!   100% PROCEDURAL UNDER 720 KB!   "
            "GREETZ TO THE C64 & AMIGA DEMOSCENE! ***   ";
        const std::size_t slen = sizeof(kScroll) - 1u;
        const f32 char_step = 0.019f;
        const f32 total_w   = static_cast<f32>(slen) * char_step;
        const f32 scroll_x  = std::fmod(t * 0.18f, total_w);
        char one[2] = {' ', '\0'};
        for (std::size_t ci = 0; ci < slen; ++ci) {
            f32 x = 0.98f + static_cast<f32>(ci) * char_step - scroll_x;
            while (x < -0.05f) x += total_w;
            if (x < 0.03f || x > 0.95f) continue;
            one[0] = kScroll[ci];
            if (one[0] == ' ') continue;
            f32 wy = 0.795f + std::sin(x * 16.0f - t * 6.2f) * 0.018f;
            f32 ph = x * 5.0f + t * 2.8f;
            ui.text(x, wy, 0.022f, one,
                    0.58f + 0.42f * std::sin(ph),
                    0.58f + 0.42f * std::sin(ph + 2.1f),
                    0.58f + 0.42f * std::sin(ph + 4.2f));
        }
    }

    ui.box_framed(0.28f, 0.862f, 0.44f, 0.064f, 0.004f, 1.0f * pulse, 0.84f * pulse, 0.24f, 0.96f, 0.42f, 0.06f, 0.14f, 0.92f);
    ui.text_centered_fit(0.50f, 0.884f, 0.40f, 0.020f, "PRESS ESC / ENTER / CLICK / B TO RETURN", 1.0f, 0.98f, 0.86f);
}

// ==================== M5 DOOM-STYLE END-OF-LEVEL RANK TALLY INTERMISSION ====================
void draw_level_tally(UiBuilder& ui, const UiState& ui_state) {
    const f32 t = ui_state.cutscene_time;
    const auto& td = ui_state.tally;
    const int frame = static_cast<int>(t * 6.0f);

    // Festive Midnight Polar Backdrop + Twinkling Golden Stars!
    ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.025f, 0.040f, 0.105f, 1.0f);
    for (int s = 0; s < 30; ++s) {
        f32 sx = std::fmod(static_cast<f32>(s) * 0.073f + 0.03f, 0.94f) + 0.03f;
        f32 sy = std::fmod(static_cast<f32>(s) * 0.119f + 0.05f, 0.88f) + 0.05f;
        f32 tw = 0.50f + 0.50f * std::sin(t * 4.5f + static_cast<f32>(s));
        ui.dot(sx, sy, 0.0038f, 1.0f * tw, 0.90f * tw, 0.45f * tw, 0.85f);
    }

    // Header Banner
    ui.box_framed(0.14f, 0.055f, 0.72f, 0.115f, 0.005f, 1.0f, 0.84f, 0.24f, 0.98f, 0.48f, 0.06f, 0.14f, 0.94f);
    ui.text_script_centered(0.50f, 0.070f, 0.044f, "Level Complete!", 1.0f, 0.94f, 0.48f, 1.0f, true);
    char sub[96];
    std::snprintf(sub, sizeof(sub), "%s  -  FINISHED!", level_name_short(td.level_index));
    ui.text_centered_fit(0.50f, 0.132f, 0.66f, 0.019f, sub, 0.96f, 0.98f, 1.00f);

    // Left Animated Cheering Gingerbread Man!
    draw_cartoon_ginger(ui, 0.16f, 0.50f + std::fabs(std::sin(t * 5.0f)) * -0.025f, 0.34f, frame, false, true, true, true, true);

    // Central Tally Scoreboard Card (animated count-up!)
    ui.box_framed(0.28f, 0.215f, 0.44f, 0.540f, 0.004f, 1.0f, 0.84f, 0.24f, 0.96f, 0.05f, 0.09f, 0.18f, 0.94f);
    f32 p1 = clamp_val(t / 0.85f, 0.0f, 1.0f);
    f32 p2 = clamp_val((t - 0.55f) / 0.85f, 0.0f, 1.0f);
    f32 p3 = clamp_val((t - 1.10f) / 0.75f, 0.0f, 1.0f);
    f32 p4 = clamp_val((t - 1.65f) / 0.65f, 0.0f, 1.0f);

    u32 ally_pct   = td.allies_tot  ? static_cast<u32>((100.0f * static_cast<f32>(td.allies)  / static_cast<f32>(td.allies_tot))  * p1 + 0.5f) : 100u;
    u32 secret_pct = td.secrets_tot ? static_cast<u32>((100.0f * static_cast<f32>(td.secrets) / static_cast<f32>(td.secrets_tot)) * p2 + 0.5f) : 100u;
    u32 c_sec      = static_cast<u32>(td.clear_sec * p3);
    u32 p_sec      = static_cast<u32>(td.par_sec);
    u32 show_score = static_cast<u32>(static_cast<f32>(td.score) * p4);

    char line[96];
    std::snprintf(line, sizeof(line), "ALLIES BEFRIENDED :  %3u%%  (%u/%u)", ally_pct, td.allies, td.allies_tot);
    ui.text_fit(0.31f, 0.255f, 0.38f, 0.022f, line, 0.34f, 1.00f, 0.56f);
    std::snprintf(line, sizeof(line), "SECRETS FOUND     :  %3u%%  (%u/%u)", secret_pct, td.secrets, td.secrets_tot);
    ui.text_fit(0.31f, 0.345f, 0.38f, 0.022f, line, 0.36f, 0.94f, 1.00f);
    std::snprintf(line, sizeof(line), "TIME / PAR        :  %u:%02u / %u:%02u", c_sec / 60u, c_sec % 60u, p_sec / 60u, p_sec % 60u);
    ui.text_fit(0.31f, 0.435f, 0.38f, 0.022f, line, 1.00f, 0.88f, 0.32f);
    std::snprintf(line, sizeof(line), "COOKIE LIVES LOST :  %u  (%s)", td.lives_lost, td.lives_lost == 0u ? "PERFECT BATCH!" : "TOASTY!");
    ui.text_fit(0.31f, 0.525f, 0.38f, 0.022f, line, td.lives_lost == 0u ? 0.34f : 1.00f, td.lives_lost == 0u ? 1.00f : 0.70f, 0.48f);

    ui.quad(0.305f, 0.605f, 0.39f, 0.003f, 0.98f, 0.80f, 0.24f, 0.80f);
    std::snprintf(line, sizeof(line), "TOTAL SCORE       :  %u PTS", show_score);
    ui.text_fit(0.31f, 0.640f, 0.38f, 0.026f, line, 1.00f, 0.96f, 0.52f);

    // Right Giant Stamped Rank Medal (S = Radiant Gold, A = Emerald, B = Polar Cyan, C = Bronze!)
    if (t >= 1.55f) {
        f32 pop = clamp_val((t - 1.55f) * 3.5f, 0.0f, 1.0f);
        f32 mr = 1.00f, mg = 0.86f, mb = 0.22f;
        const char* rlabel = "S-RANK SANTA LEGEND!";
        if (td.rank == 'A') { mr = 0.26f; mg = 1.00f; mb = 0.56f; rlabel = "A-RANK FESTIVE HERO!"; }
        else if (td.rank == 'B') { mr = 0.28f; mg = 0.90f; mb = 1.00f; rlabel = "B-RANK JOLLY BAKER!"; }
        else if (td.rank != 'S') { mr = 0.94f; mg = 0.58f; mb = 0.28f; rlabel = "C-RANK COOKIE SCOUT!"; }
        ui.box_framed(0.745f, 0.265f, 0.215f, 0.380f, 0.005f, mr, mg, mb, pop, 0.10f, 0.06f, 0.14f, 0.92f * pop);
        ui.text_centered_fit(0.852f, 0.295f, 0.19f, 0.018f, "LEVEL RANK", 0.92f, 0.96f, 1.00f, pop);
        char rbuf[2] = {td.rank, '\0'};
        ui.text_script_centered(0.852f, 0.365f, 0.155f * (0.65f + 0.35f * pop), rbuf, mr, mg, mb, pop, true);
        ui.text_centered_fit(0.852f, 0.585f, 0.195f, 0.015f, rlabel, mr, mg, mb, pop);
    }

    f32 pulse = 0.72f + 0.28f * std::sin(t * 6.0f);
    ui.box_framed(0.24f, 0.825f, 0.52f, 0.072f, 0.004f, 1.0f * pulse, 0.84f * pulse, 0.24f, 0.98f, 0.44f, 0.06f, 0.14f, 0.94f);
    ui.text_centered_fit(0.50f, 0.850f, 0.48f, 0.022f, "PRESS SPACE / ENTER / CLICK / A FOR NEXT LEVEL!", 1.0f, 0.98f, 0.84f);
}

bool advance_secret_cdi_code(u8& idx, KeyCode k) {
    if (k == KeyCode::None || k == KeyCode::MouseLeft || k == KeyCode::MouseRight) return false;
    if (idx == 0 && k == KeyCode::C)      { idx = 1; return false; }
    if (idx == 1 && k == KeyCode::D)      { idx = 2; return false; }
    if (idx == 2 && k == KeyCode::I)      { idx = 0; return true;  }
    idx = (k == KeyCode::C) ? 1 : 0;
    return false;
}

}  // namespace

void UiState::start_opening_backstory() {
    cutscene        = CutsceneMode::OpeningBackstory;
    cutscene_time   = 0.0f;
    menu_open       = false;
    secret_code_idx = 0;
}

void UiState::start_secret_credits() {
    cutscene        = CutsceneMode::SecretCredits;
    cutscene_time   = 0.0f;
    menu_open       = false;
    secret_code_idx = 0;
}

void UiState::start_level_briefing(u32 level_1_to_10) {
    cutscene       = CutsceneMode::LevelBriefing;
    cutscene_level = clamp_val(level_1_to_10, 1u, 10u);
    cutscene_time  = 0.0f;
    menu_open      = false;
}

void UiState::start_level_tally(const GameWorld& world) {
    cutscene       = CutsceneMode::LevelTally;
    cutscene_level = clamp_val(world.level.level_index, 1u, 10u);
    cutscene_time  = 0.0f;
    menu_open      = false;
    tally.level_index = cutscene_level;
    tally.allies      = world.allies_count();
    tally.allies_tot  = static_cast<u32>(world.targets.size());
    tally.secrets     = world.secrets_found_count();
    tally.secrets_tot = static_cast<u32>(world.level.secrets.size());
    tally.clear_sec   = world.sim_time;
    tally.rank        = world.compute_level_rank(&tally.par_sec);
    tally.lives_lost  = world.lives_lost_in_level;
    tally.score       = world.score;
}

void UiState::start_cartoon_ending() {
    cutscene      = CutsceneMode::CartoonEnding;
    cutscene_time = 0.0f;
    menu_open     = false;
}

void UiState::start_ultra_secret_splash(u32 from_level_1_to_10) {
    cutscene       = CutsceneMode::UltraSecretSplash;
    cutscene_level = clamp_val(from_level_1_to_10, 1u, 10u);
    cutscene_time  = 0.0f;
    menu_open      = false;
}

bool UiState::step_cutscene(const MenuEvents& ev, f32 dt) {
    if (cutscene == CutsceneMode::None) return false;
    cutscene_time += dt;
    if (cutscene_time < 0.28f) return true;  // Brief debounce so level-load key doesn't insta-skip!

    const bool next_pressed = ev.mouse_click || (ev.any_key == KeyCode::Space) || ev.nav_right;
    const bool exit_pressed = ev.toggle_menu || ev.nav_back || ev.nav_enter;

    if (cutscene == CutsceneMode::SecretCredits) {
        if (next_pressed || exit_pressed) {
            cutscene = CutsceneMode::None;
            return false;
        }
        return true;
    }

    if (cutscene == CutsceneMode::OpeningBackstory) {
        // Hidden Easter Egg: click tiny "CDi" crest OR type "C-D-I" to jump straight to Secret Credits!
        bool clicked_cdi = ev.mouse_click && ev.mouse_x_01 >= 0.885f && ev.mouse_x_01 <= 0.962f &&
                           ev.mouse_y_01 >= 0.858f && ev.mouse_y_01 <= 0.920f;
        if (clicked_cdi || advance_secret_cdi_code(secret_code_idx, ev.any_key)) {
            start_secret_credits();
            return true;
        }
        if (exit_pressed) {
            cutscene = CutsceneMode::None;
            return false;
        }
        if (next_pressed) {
            if      (cutscene_time < 7.2f)  cutscene_time = 7.2f;
            else if (cutscene_time < 14.4f) cutscene_time = 14.4f;
            else {
                cutscene = CutsceneMode::None;
                return false;
            }
        }
        if (cutscene_time >= 23.0f) {
            cutscene = CutsceneMode::None;
            return false;
        }
        return true;
    }

    if (cutscene == CutsceneMode::UltraSecretSplash) {
        if (cutscene_time >= 3.8f || (cutscene_time >= 0.75f && (next_pressed || exit_pressed))) {
            cutscene = CutsceneMode::None;
            return false;
        }
        return true;
    }

    if (cutscene == CutsceneMode::LevelBriefing || cutscene == CutsceneMode::LevelTally) {
        if (next_pressed || exit_pressed) {
            if (cutscene == CutsceneMode::LevelTally && cutscene_time < 1.65f) {
                cutscene_time = 1.65f;  // Fast-forward count-up on first click, advance on second!
                return true;
            }
            cutscene = CutsceneMode::None;
            return false;
        }
        return true;
    }

    // CartoonEnding: Space/Click skips cleanly to next cartoon scene; Esc/Enter exits to game!
    if (exit_pressed) {
        cutscene = CutsceneMode::None;
        return false;
    }
    if (next_pressed) {
        if      (cutscene_time < 5.8f)  cutscene_time = 5.8f;
        else if (cutscene_time < 11.8f) cutscene_time = 11.8f;
        else if (cutscene_time < 18.0f) cutscene_time = 18.0f;
        else if (cutscene_time < 24.2f) cutscene_time = 24.2f;
        else if (cutscene_time < 30.0f) cutscene_time = 30.0f;
        else {
            cutscene = CutsceneMode::None;
            return false;
        }
    }
    return true;
}

MenuActions UiState::handle_menu(const MenuEvents& ev, Config& cfg, f32 dt) {
    MenuActions act{};
    saved_flash = max_val(0.0f, saved_flash - dt);

    if (ev.toggle_menu) {
        if (rebinding_slot >= 0) {
            rebinding_slot = -1;
            return act;
        }
        if (typing_field != 0) {
            typing_field = 0;
            return act;
        }
        if (menu_open && page != MenuPage::Main) {
            page   = MenuPage::Main;
            cursor = 0;
            return act;
        }
        menu_open = !menu_open;
        page      = MenuPage::Main;
        cursor    = 0;
        if (!menu_open) act.resume_game = true;
        return act;
    }

    if (!menu_open) return act;

    // 1. Active Key Rebinding Mode: capture the next key pressed!
    if (rebinding_slot >= 0) {
        if (ev.any_key != KeyCode::None) {
            if (KeyCode* dst = bind_slot_ptr(cfg, rebinding_slot)) {
                *dst = ev.any_key;
                std::snprintf(status_msg, sizeof(status_msg), "BOUND TO [%s]", key_code_label(ev.any_key));
                saved_flash = 1.6f;
            }
            rebinding_slot = -1;
        }
        return act;
    }

    // 2. Active Custom Resolution Digit, PartyMatch IP:Port, OR Dev Mode Password Typing Mode!
    if (typing_field != 0) {
        if (typing_field == 4) {
            char ch = ev.typed_net_char ? ev.typed_net_char : ev.typed_digit;
            if (ch >= 0x21 && ch <= 0x7E) {
                std::size_t n = std::strlen(edit_buf);
                if (n + 1 < sizeof(edit_buf) - 2) {
                    edit_buf[n]     = ch;
                    edit_buf[n + 1] = '\0';
                }
            } else if (ev.backspace) {
                std::size_t n = std::strlen(edit_buf);
                if (n > 0) edit_buf[n - 1] = '\0';
            } else if (ev.nav_enter || ev.nav_back) {
                if (ev.nav_enter) {
                    if (std::strcmp(edit_buf, "feb0375j$") == 0) {
                        cfg.dev_mode_unlocked = true;
                        std::snprintf(status_msg, sizeof(status_msg), "DEV MODE UNLOCKED! ALL 10 LEVELS & SHORTCUTS OPEN!");
                        saved_flash = 3.2f;
                    } else {
                        std::snprintf(status_msg, sizeof(status_msg), "INVALID DEV PASSWORD!");
                        saved_flash = 2.4f;
                    }
                }
                std::memset(edit_buf, 0, sizeof(edit_buf));
                typing_field = 0;
            }
            return act;
        }
        if (typing_field == 3) {
            char ch = ev.typed_net_char ? ev.typed_net_char : ev.typed_digit;
            if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                ch == '.' || ch == ':' || ch == '-') {
                std::size_t n = std::strlen(edit_buf);
                if (n + 1 < sizeof(edit_buf) - 2) {
                    edit_buf[n]     = ch;
                    edit_buf[n + 1] = '\0';
                }
            } else if (ev.backspace) {
                std::size_t n = std::strlen(edit_buf);
                if (n > 0) edit_buf[n - 1] = '\0';
            } else if (ev.nav_enter || ev.nav_back) {
                if (ev.nav_enter && edit_buf[0]) {
                    std::snprintf(cfg.pm_join_addr, sizeof(cfg.pm_join_addr), "%s", edit_buf);
                    act.save_config_now = true;
                    std::snprintf(status_msg, sizeof(status_msg), "TARGET SET: %s", cfg.pm_join_addr);
                    saved_flash = 2.6f;
                }
                typing_field = 0;
            }
            return act;
        }
        if (ev.typed_digit >= '0' && ev.typed_digit <= '9') {
            std::size_t n = std::strlen(edit_buf);
            if (n < 4) {
                edit_buf[n]     = ev.typed_digit;
                edit_buf[n + 1] = '\0';
            }
        } else if (ev.backspace) {
            std::size_t n = std::strlen(edit_buf);
            if (n > 0) edit_buf[n - 1] = '\0';
        } else if (ev.nav_enter || ev.nav_back) {
            if (ev.nav_enter && edit_buf[0]) {
                u32 v = static_cast<u32>(std::strtoul(edit_buf, nullptr, 10));
                if (typing_field == 1) cfg.window_width  = clamp_val(v, 640u, 7680u);
                if (typing_field == 2) cfg.window_height = clamp_val(v, 360u, 4320u);
                cfg.res_preset = ResolutionPreset::Custom;
                std::snprintf(status_msg, sizeof(status_msg), "CUSTOM %uX%u READY - CLICK APPLY BELOW!", cfg.window_width, cfg.window_height);
                saved_flash = 3.0f;
            }
            typing_field = 0;
        }
        return act;
    }

    // Hidden CDInteractive Secret Credits Easter Egg inside Config Menu:
    // Type "C-D-I" OR click the tiny twinkling "CDi" crest in the bottom-right corner of the menu window!
    bool clicked_menu_cdi = ev.mouse_click && ev.mouse_x_01 >= 0.770f && ev.mouse_x_01 <= 0.838f &&
                            ev.mouse_y_01 >= 0.832f && ev.mouse_y_01 <= 0.888f;
    if (clicked_menu_cdi || advance_secret_cdi_code(secret_code_idx, ev.any_key)) {
        act.open_secret_credits = true;
        menu_open               = false;
        return act;
    }

    const i32 count = page_item_count(page);
    if (ev.nav_up)   cursor = (cursor + count - 1) % count;
    if (ev.nav_down) cursor = (cursor + 1) % count;

    // Mouse Hover & Touch Click over vertical menu rows (aligned with list_top = 0.215f).
    // ONLY move cursor on hover when pointer ACTUALLY moved (or clicked) so a parked mouse at (0.5, 0.5)
    // NEVER hijacks Steam Deck / Gamepad / Keyboard navigation!
    bool mouse_moved = (last_hover_mx >= 0.0f) &&
                       (std::fabs(ev.mouse_x_01 - last_hover_mx) > 0.004f ||
                        std::fabs(ev.mouse_y_01 - last_hover_my) > 0.004f);
    if (ev.mouse_x_01 >= 0.0f && ev.mouse_y_01 >= 0.0f) {
        last_hover_mx = ev.mouse_x_01;
        last_hover_my = ev.mouse_y_01;
    }
    bool clicked_row = false;
    if ((mouse_moved || ev.mouse_click) &&
        ev.mouse_x_01 >= 0.18f && ev.mouse_x_01 <= 0.82f &&
        ev.mouse_y_01 >= 0.215f && ev.mouse_y_01 <= 0.83f) {
        f32 row_h = 0.60f / static_cast<f32>(count);
        i32 hit = static_cast<i32>((ev.mouse_y_01 - 0.215f) / row_h);
        if (hit >= 0 && hit < count) {
            cursor = hit;
            clicked_row = ev.mouse_click;
        }
    }

    i32 dir = (ev.nav_right ? 1 : 0) - (ev.nav_left ? 1 : 0);
    const bool activate = ev.nav_enter || (ev.mouse_click && ev.mouse_x_01 >= 0.18f && ev.mouse_x_01 <= 0.82f);
    // Allow tapping left/right halves of slider rows on touchscreen or mouse!
    const i32 slider_dir = (dir != 0) ? dir : (ev.mouse_click ? ((ev.mouse_x_01 < 0.55f) ? -1 : 1) : (ev.nav_enter ? 1 : 0));

    if (ev.nav_back) {
        if (page != MenuPage::Main) {
            page   = MenuPage::Main;
            cursor = 0;
        } else {
            menu_open       = false;
            act.resume_game = true;
        }
        return act;
    }

    if (page == MenuPage::Main) {
        const u32 allowed_max = cfg.dev_mode_unlocked ? 10u : clamp_val(cfg.max_unlocked_level, 1u, 10u);
        if (cfg.active_level > allowed_max) cfg.active_level = allowed_max;
        if (cursor == 0 && activate) {
            menu_open       = false;
            act.resume_game = true;
        } else if (cursor == 1 && (dir != 0 || activate)) {
            int d = (static_cast<int>(cfg.difficulty) + (dir != 0 ? dir : 1) + 4) % 4;
            cfg.difficulty = static_cast<DifficultyLevel>(d);
        } else if (cursor == 2 && (dir != 0 || activate)) {
            if (dir != 0) {
                if (allowed_max <= 1u) {
                    std::snprintf(status_msg, sizeof(status_msg), "BEAT L1 TO UNLOCK L2! (OR ENTER DEV PASSWORD BELOW)");
                    saved_flash = 2.6f;
                } else {
                    int n = static_cast<int>(allowed_max);
                    int lv = (static_cast<int>(cfg.active_level) - 1 + dir + n) % n + 1;
                    cfg.active_level = static_cast<u32>(lv);
                }
            } else {
                act.load_level_now = true;
                act.target_level   = cfg.active_level;
                menu_open          = false;
                act.resume_game    = true;
            }
        } else if (cursor == 3 && activate) {
            page   = MenuPage::Controls;
            cursor = 0;
        } else if (cursor == 4 && activate) {
            page   = MenuPage::Advanced;
            cursor = 0;
        } else if (cursor == 5 && activate) {
            page   = MenuPage::PartyMatch;
            cursor = 0;
            act.enter_partymatch_page = true;
        } else if (cursor == 6 && activate) {
            act.play_backstory_now = true;
            menu_open              = false;
        } else if (cursor == 7 && activate) {
            if (cfg.dev_mode_unlocked || cfg.campaign_completed) {
                act.play_ending_now = true;
                menu_open           = false;
            } else {
                std::snprintf(status_msg, sizeof(status_msg), "BEAT LEVEL 10 SANTA TO UNLOCK ENDING (OR DEV MODE)!");
                saved_flash = 2.6f;
            }
        } else if (cursor == 8 && activate) {
            if (cfg.dev_mode_unlocked) {
                cfg.dev_mode_unlocked = false;
                if (cfg.active_level > cfg.max_unlocked_level) cfg.active_level = cfg.max_unlocked_level;
                std::snprintf(status_msg, sizeof(status_msg), "DEV MODE LOCKED AGAIN!");
                saved_flash = 2.0f;
            } else {
                typing_field = 4;
                edit_buf[0]  = '\0';
            }
        } else if (cursor == 9 && (ev.nav_enter || clicked_row)) {
            act.start_benchmark = true;
        } else if (cursor == 10 && activate) {
            act.save_config_now = true;
            std::snprintf(status_msg, sizeof(status_msg), "CONFIG.INI SAVED!");
            saved_flash = 2.0f;
        } else if (cursor == 11 && activate) {
            act.quit_game = true;
        }
    } else if (page == MenuPage::PartyMatch) {
        const u32 pm_allowed_max = cfg.dev_mode_unlocked ? 10u : clamp_val(cfg.max_unlocked_level, 1u, 10u);
        if (cfg.pm_arena_level > pm_allowed_max) cfg.pm_arena_level = pm_allowed_max;
        if (cursor == 0 && (dir != 0 || activate)) {
            cfg.dm_mode = (cfg.dm_mode == DeathmatchMode::TimedJoyTag)
                              ? DeathmatchMode::LastSeriousCookie
                              : DeathmatchMode::TimedJoyTag;
        } else if (cursor == 1 && (dir != 0 || activate)) {
            if (pm_allowed_max <= 1u) {
                std::snprintf(status_msg, sizeof(status_msg), "UNLOCK MORE LEVELS IN CAMPAIGN (OR DEV MODE)!");
                saved_flash = 2.4f;
            } else {
                int n = static_cast<int>(pm_allowed_max);
                int lv = (static_cast<int>(cfg.pm_arena_level) - 1 + (dir != 0 ? dir : 1) + n) % n + 1;
                cfg.pm_arena_level = static_cast<u32>(lv);
                cfg.dm_arena_mode  = level_mode_for_index(cfg.pm_arena_level);
            }
        } else if (cursor == 2 && (dir != 0 || activate)) {
            int np = static_cast<int>(cfg.dm_max_players) + (dir != 0 ? dir * 2 : 2);
            if (np > 16) np = 2;
            if (np < 2) np = 16;
            cfg.dm_max_players = static_cast<u32>(np);
            if (cfg.pm_bot_count >= cfg.dm_max_players) cfg.pm_bot_count = cfg.dm_max_players - 1u;
        } else if (cursor == 3 && (dir != 0 || activate)) {
            int max_b = static_cast<int>(clamp_val(cfg.dm_max_players, 2u, 16u)) - 1;
            int nb = static_cast<int>(cfg.pm_bot_count) + (dir != 0 ? dir : 1);
            if (nb > max_b) nb = 0;
            if (nb < 0) nb = max_b;
            cfg.pm_bot_count = static_cast<u32>(nb);
        } else if (cursor == 4 && (dir != 0 || activate)) {
            const u32 times[5] = {120, 180, 300, 600, 900};
            int idx = 2;
            for (int k = 0; k < 5; ++k) if (cfg.dm_time_limit_sec == times[k]) idx = k;
            cfg.dm_time_limit_sec = times[(idx + (dir != 0 ? dir : 1) + 5) % 5];
        } else if (cursor == 5 && (dir != 0 || activate)) {
            int r = (static_cast<int>(cfg.pm_pickup_rules) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.pm_pickup_rules = static_cast<PickupRuleMode>(r);
        } else if (cursor == 6 && (dir != 0 || activate)) {
            int np = (static_cast<int>(cfg.net_profile) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.net_profile = static_cast<NetProfile>(np);
        } else if (cursor == 7 && dir != 0) {
            int p = static_cast<int>(cfg.udp_port) + dir;
            cfg.udp_port = static_cast<u16>(clamp_val(p, 1024, 65535));
        } else if (cursor == 8 && activate) {
            typing_field = 3;
            std::snprintf(edit_buf, sizeof(edit_buf), "%s", cfg.pm_join_addr);
        } else if (cursor == 9 && activate) {
            cfg.active_level        = cfg.pm_arena_level;
            act.host_partymatch_now = true;
            act.save_config_now     = true;
            menu_open               = false;
            act.resume_game         = true;
        } else if (cursor == 10 && activate) {
            act.join_partymatch_now = true;
            act.save_config_now     = true;
            menu_open               = false;
            act.resume_game         = true;
        } else if (cursor == 11 && activate) {
            act.join_lan_server_now = true;
            act.refresh_partymatch  = true;
            std::snprintf(status_msg, sizeof(status_msg), "SCANNING LAN & STUN PUBLIC IP...");
            saved_flash = 2.0f;
        } else if (cursor == 12 && activate) {
            act.leave_partymatch_now = true;
            menu_open                = false;
            act.resume_game          = true;
        } else if (cursor == 13 && activate) {
            act.save_config_now = true;
            page   = MenuPage::Main;
            cursor = 5;
        }
    } else if (page == MenuPage::Controls) {
        if (cursor == 0 && (dir != 0 || activate)) {
            int c = (static_cast<int>(cfg.control_device) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.control_device = static_cast<ControlDevice>(c);
            cfg.touch_hud_overlay = (cfg.control_device == ControlDevice::TouchScreen);
        } else if (cursor == 1 && (dir != 0 || activate)) {
            cfg.touch_hud_overlay = !cfg.touch_hud_overlay;
        } else if (cursor == 2 && (dir != 0 || activate)) {
            cfg.mouse_sens_fps  = clamp_val(cfg.mouse_sens_fps  + static_cast<f32>(slider_dir) * 0.0003f, 0.0004f, 0.010f);
            cfg.mouse_sens_6dof = clamp_val(cfg.mouse_sens_6dof + static_cast<f32>(slider_dir) * 0.0003f, 0.0004f, 0.012f);
        } else if (cursor == 3 && (dir != 0 || activate)) {
            cfg.gamepad_move_sens = clamp_val(cfg.gamepad_move_sens + static_cast<f32>(slider_dir) * 0.10f, 0.30f, 2.00f);
        } else if (cursor == 4 && (dir != 0 || activate)) {
            cfg.gamepad_aim_sens = clamp_val(cfg.gamepad_aim_sens + static_cast<f32>(slider_dir) * 0.15f, 0.30f, 4.00f);
        } else if (cursor == 5 && (dir != 0 || activate)) {
            cfg.invert_pitch_fps  = !cfg.invert_pitch_fps;
            cfg.invert_pitch_6dof = cfg.invert_pitch_fps;
        } else if (cursor == 6 && (dir != 0 || activate)) {
            int h = (static_cast<int>(cfg.dof6_horizon_assist) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.dof6_horizon_assist = static_cast<HorizonAssist>(h);
        } else if (cursor >= 7 && cursor <= 16 && activate) {
            rebinding_slot = cursor - 7;
        } else if (cursor == 17 && activate) {
            cfg.binds             = KeyBindings{};
            cfg.mouse_sens_fps    = 0.0022f;
            cfg.mouse_sens_6dof   = 0.0026f;
            cfg.gamepad_move_sens = 1.00f;
            cfg.gamepad_aim_sens  = 1.25f;
            std::snprintf(status_msg, sizeof(status_msg), "CONTROLS & SENSITIVITY RESET!");
            saved_flash = 1.8f;
        } else if (cursor == 18 && activate) {
            act.save_config_now = true;
            page   = MenuPage::Main;
            cursor = 3;
        }
    } else if (page == MenuPage::Advanced) {
        // 0..3: Sound, 4..8: Video (Display Mode + Res + HDR), 9..13: Quality/C64 FX/FOV/Cap, 14: Apply & Save, 15: Back
        if (cursor == 0 && (dir != 0 || activate)) {
            int m = (static_cast<int>(cfg.spatial_mode) + (dir != 0 ? dir : 1) + 4) % 4;
            cfg.spatial_mode = static_cast<SpatialAudioMode>(m);
        } else if (cursor == 1 && (dir != 0 || activate)) {
            cfg.vol_master = clamp_val(cfg.vol_master + static_cast<f32>(slider_dir) * 0.05f, 0.0f, 1.0f);
        } else if (cursor == 2 && (dir != 0 || activate)) {
            cfg.vol_music = clamp_val(cfg.vol_music + static_cast<f32>(slider_dir) * 0.05f, 0.0f, 1.0f);
        } else if (cursor == 3 && (dir != 0 || activate)) {
            cfg.bleep_style = (cfg.bleep_style == BleepStyle::Classic1kHz) ? BleepStyle::SleighBell : BleepStyle::Classic1kHz;
        } else if (cursor == 4 && (dir != 0 || activate)) {
            cfg.fullscreen      = !cfg.fullscreen;
            act.apply_video_res = true;
            act.save_config_now = true;
            std::snprintf(status_msg, sizeof(status_msg), "DISPLAY: %s!", cfg.fullscreen ? "FULLSCREEN" : "WINDOWED");
            saved_flash = 1.8f;
        } else if (cursor == 5 && (dir != 0 || activate)) {
            int p = (static_cast<int>(cfg.res_preset) + (dir != 0 ? dir : 1) + 7) % 7;
            cfg.res_preset = static_cast<ResolutionPreset>(p);
            resolution_preset_dims(cfg.res_preset, cfg.window_width, cfg.window_height);
            std::snprintf(status_msg, sizeof(status_msg), "SELECTED %uX%u - CLICK [APPLY VIDEO & HDR] BELOW!", cfg.window_width, cfg.window_height);
            saved_flash = 3.0f;
        } else if (cursor == 6 && activate) {
            typing_field = 1;
            std::snprintf(edit_buf, sizeof(edit_buf), "%u", cfg.window_width);
        } else if (cursor == 7 && activate) {
            typing_field = 2;
            std::snprintf(edit_buf, sizeof(edit_buf), "%u", cfg.window_height);
        } else if (cursor == 8 && (dir != 0 || activate)) {
            int h = (static_cast<int>(cfg.hdr_mode) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.hdr_mode = static_cast<HdrMode>(h);
            std::snprintf(status_msg, sizeof(status_msg), "HDR: %s - CLICK [APPLY VIDEO & HDR] BELOW!",
                          cfg.hdr_mode == HdrMode::Sdr ? "SDR" : (cfg.hdr_mode == HdrMode::Hdr10 ? "HDR10/EDR" : "AUTO"));
            saved_flash = 3.0f;
        } else if (cursor == 9 && (dir != 0 || activate)) {
            int q = (static_cast<int>(cfg.graphics_quality) + (dir != 0 ? dir : 1) + 4) % 4;
            cfg.graphics_quality = static_cast<GraphicsQuality>(q);
        } else if (cursor == 10 && (dir != 0 || activate)) {
            int tf = (static_cast<int>(cfg.tex_filter) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.tex_filter = static_cast<TexFilterMode>(tf);
            std::snprintf(status_msg, sizeof(status_msg), "FILTER: %s (LIVE!)", tex_filter_label(cfg.tex_filter));
            saved_flash = 2.0f;
        } else if (cursor == 11 && (dir != 0 || activate)) {
            int cur_aa = (cfg.fxaa_enabled && cfg.rcas_sharpen) ? 0 : (cfg.fxaa_enabled ? 1 : (cfg.rcas_sharpen ? 2 : 3));
            int nxt_aa = (cur_aa + (dir != 0 ? dir : 1) + 4) % 4;
            cfg.fxaa_enabled = (nxt_aa == 0 || nxt_aa == 1);
            cfg.rcas_sharpen = (nxt_aa == 0 || nxt_aa == 2);
            std::snprintf(status_msg, sizeof(status_msg), "AA/SHARPEN: %s (LIVE!)",
                          nxt_aa == 0 ? "FXAA + RCAS" : (nxt_aa == 1 ? "FXAA ONLY" : (nxt_aa == 2 ? "RCAS ONLY" : "OFF")));
            saved_flash = 2.0f;
        } else if (cursor == 12 && (dir != 0 || activate)) {
            const u32 scales[5] = {75, 100, 125, 150, 200};
            int idx = 1;
            for (int i = 0; i < 5; ++i) if (cfg.render_scale_pct == scales[i]) idx = i;
            cfg.render_scale_pct = scales[(idx + (dir != 0 ? dir : 1) + 5) % 5];
            std::snprintf(status_msg, sizeof(status_msg), "RENDER SCALE: %u%% (%s)!",
                          cfg.render_scale_pct, cfg.render_scale_pct > 100 ? "SSAA SUPERSAMPLED" : (cfg.render_scale_pct < 100 ? "PERF UPSCALE" : "NATIVE"));
            saved_flash = 2.4f;
        } else if (cursor == 13 && (dir != 0 || activate)) {
            int fx = (static_cast<int>(cfg.demoscene_fx) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.demoscene_fx = static_cast<DemosceneFxLevel>(fx);
        } else if (cursor == 14 && (dir != 0 || activate)) {
            cfg.anamorphic_flares = !cfg.anamorphic_flares;
        } else if (cursor == 15 && dir != 0) {
            cfg.fov_fps  = clamp_val(cfg.fov_fps  + static_cast<f32>(dir) * 5.0f, 75.0f, 120.0f);
            cfg.fov_6dof = clamp_val(cfg.fov_6dof + static_cast<f32>(dir) * 5.0f, 80.0f, 125.0f);
        } else if (cursor == 16 && (dir != 0 || activate)) {
            const u32 caps[5] = {0, 60, 120, 144, 240};
            int idx = 0;
            for (int i = 0; i < 5; ++i) if (cfg.fps_cap == caps[i]) idx = i;
            cfg.fps_cap = caps[(idx + (dir != 0 ? dir : 1) + 5) % 5];
        } else if (cursor == 17 && (dir != 0 || activate)) {
            cfg.third_person = !cfg.third_person;
            act.save_config_now = true;
            std::snprintf(status_msg, sizeof(status_msg), "CAMERA: %s!", cfg.third_person ? "3RD-PERSON" : "1ST-PERSON");
            saved_flash = 1.8f;
        } else if (cursor == 18 && activate) {
            act.apply_video_res = true;
            act.save_config_now = true;
            std::snprintf(status_msg, sizeof(status_msg), "APPLIED %s %uX%u @ %u%% (%s) & SAVED!",
                          cfg.fullscreen ? "FULLSCREEN" : "WINDOWED",
                          cfg.window_width, cfg.window_height, cfg.render_scale_pct,
                          cfg.hdr_mode == HdrMode::Sdr ? "SDR" : (cfg.hdr_mode == HdrMode::Hdr10 ? "HDR" : "AUTO"));
            saved_flash = 2.6f;
        } else if (cursor == 19 && activate) {
            act.save_config_now = true;
            page   = MenuPage::Main;
            cursor = 4;
        }
    }
    return act;
}

void build_benchmark_ui(
    const Benchmark& run, const Config& cfg, f32 aspect,
    const char* gpu, const char* output, const char* sound,
    std::vector<UiVertex>& verts) {
    verts.clear();
    UiBuilder ui{verts, max_val(aspect, 0.5f)};
    char buf[192];

    if (!run.finished()) {
        // Leave the scene unobstructed below a single strip. Each segment is one chapter.
        ui.quad(0.015f, 0.018f, 0.774f, 0.071f, 0.02f, 0.05f, 0.13f, 0.87f);
        ui.text_centered_fit(0.094f, 0.038f, 0.14f, 0.022f, run.warming_up() ? "WARMING UP" : "BENCHMARK",
                             1.0f, 0.83f, 0.28f);
        const u32 chapter = run.chapter();
        std::snprintf(buf, sizeof(buf), "%u/6  %s", chapter + 1, Benchmark::chapter_name(chapter));
        ui.text_fit(0.185f, 0.038f, 0.30f, 0.022f, buf, 0.94f, 0.98f, 1.0f);
        const f32 elapsed = static_cast<f32>(run.elapsed());
        std::snprintf(buf, sizeof(buf), "%02u/60S", static_cast<u32>(elapsed));
        ui.text_centered_fit(0.55f, 0.039f, 0.105f, 0.020f, buf, 0.80f, 0.91f, 1.0f);
        std::snprintf(buf, sizeof(buf), "%.1f FPS", run.live_fps());
        ui.text_centered_fit(0.697f, 0.035f, 0.16f, 0.028f, buf, 0.36f, 1.0f, 0.79f);
        for (u32 i = 0; i < 6; ++i) {
            const f32 x = 0.015f + 0.129f * i;
            const f32 fill = clamp_val(elapsed / 10.0f - i, 0.0f, 1.0f);
            ui.quad(x, 0.081f, 0.126f, 0.008f, 0.25f, 0.33f, 0.46f, 1.0f);
            ui.quad(x, 0.081f, 0.126f * fill, 0.008f, 1.0f, 0.82f, 0.24f, 1.0f);
        }
        ui.box_framed(0.805f, 0.018f, 0.18f, 0.071f, 0.002f, 1.0f, 0.76f, 0.28f, 1.0f, 0.51f, 0.06f, 0.12f, 0.98f);
        ui.text_centered_fit(0.895f, 0.043f, 0.16f, 0.021f, "STOP [ESC/B]", 1.0f, 0.96f, 0.86f);
        return;
    }

    const auto& stats = run.stats;
    ui.quad(0, 0, 1, 1, 0.02f, 0.04f, 0.10f, 0.66f);
    ui.box_framed(0.09f, 0.046f, 0.82f, 0.908f, 0.005f, 0.98f, 0.78f, 0.23f, 1.0f, 0.035f, 0.07f, 0.15f, 1.0f);
    ui.quad(0.09f, 0.046f, 0.82f, 0.11f, 0.55f, 0.045f, 0.12f, 1.0f);
    ui.quad(0.09f, 0.156f, 0.82f, 0.004f, 0.98f, 0.78f, 0.23f, 1.0f);
    draw_cartoon_ginger(ui, 0.15f, 0.111f, 0.084f, 0, false, false, true, false, true);
    draw_cartoon_santa(ui, 0.85f, 0.111f, 0.095f, 0, true);
    ui.text_script_centered_fit(0.50f, 0.078f, 0.60f, 0.041f, "Christmas Dreams - Benchmark", 1.0f, 0.93f, 0.70f);

    // Align values on a common baseline, with the average taking the spotlight.
    auto metric = [&](f32 x, f32 w, f32 h, const char* label, f32 r, f32 g, f32 b) {
        ui.text_centered_fit(x, 0.276f - h, w, h, buf, r, g, b);
        ui.text_centered_fit(x, 0.300f, w, 0.021f, label, 0.83f, 0.91f, 1.0f);
    };
    std::snprintf(buf, sizeof(buf), "%.1f", stats.average_fps);
    metric(0.230f, 0.230f, 0.080f, "AVERAGE FPS", 1.0f, 0.82f, 0.25f);
    std::snprintf(buf, sizeof(buf), "%.1f", stats.low_fps);
    metric(0.440f, 0.155f, 0.052f, "1% LOW FPS", 0.36f, 1.0f, 0.79f);
    std::snprintf(buf, sizeof(buf), "%.2f", stats.worst_ms);
    metric(0.620f, 0.155f, 0.052f, "WORST MS", 0.94f, 0.98f, 1.0f);
    std::snprintf(buf, sizeof(buf), "%u", stats.spikes);
    metric(0.800f, 0.165f, 0.052f, "SPIKES >33.33MS", 1.0f, 0.47f, 0.50f);

    // One bar per second, scaled to the measured peak and grouped above each scene's FPS.
    ui.quad(0.09f, 0.354f, 0.82f, 0.278f, 0.065f, 0.13f, 0.235f, 1.0f);
    std::snprintf(buf, sizeof(buf), "WORST FRAME PER SECOND   [0 - %.2f MS]", stats.worst_ms);
    ui.text_fit(0.116f, 0.375f, 0.47f, 0.018f, buf, 0.78f, 0.89f, 1.0f);
    std::snprintf(buf, sizeof(buf), "%u FRAMES / 60S", stats.frames);
    ui.text_centered_fit(0.756f, 0.375f, 0.25f, 0.018f, buf, 0.78f, 0.89f, 1.0f);
    for (u32 i = 0; i < 6; ++i) {
        const f32 x = 0.116f + 0.128f * i;
        for (u32 j = 0; j < 10; ++j) {
            const f32 ms = stats.peaks_ms[10 * i + j];
            const f32 h = 0.097f * ms / max_val(stats.worst_ms, 0.001f);
            const bool spike = ms > BenchmarkStats::kSpikeMs;
            ui.quad(x + 0.003f + j * 0.0124f, 0.514f - h, 0.0105f, h,
                    spike ? 1.0f : 0.24f, spike ? 0.47f : 0.91f, spike ? 0.50f : 0.86f, 1.0f);
        }
        ui.text_centered_fit(x + 0.064f, 0.535f, 0.12f, 0.017f, Benchmark::chapter_name(i), 0.90f, 0.96f, 1.0f);
        std::snprintf(buf, sizeof(buf), "%.1f FPS", stats.scene_fps(i));
        ui.text_centered_fit(x + 0.064f, 0.576f, 0.12f, 0.023f, buf, 1.0f, 0.85f, 0.34f);
    }

    char cap[32] = "CAP OFF";
    if (cfg.fps_cap) std::snprintf(cap, sizeof(cap), "CAP %u / SYNC", cfg.fps_cap);
    std::snprintf(buf, sizeof(buf), "%uX%u   SCALE %u%%   %s   %s   %s", cfg.window_width, cfg.window_height,
                  cfg.render_scale_pct, graphics_quality_label(cfg.graphics_quality), cap, output ? output : "");
    ui.text_centered_fit(0.50f, 0.663f, 0.77f, 0.021f, buf, 0.96f, 0.98f, 1.0f);
    ui.text_centered_fit(0.50f, 0.711f, 0.77f, 0.020f, gpu, 0.69f, 0.88f, 1.0f);
    ui.text_centered_fit(0.50f, 0.755f, 0.77f, 0.019f, sound, 0.69f, 0.88f, 1.0f);

    ui.box_framed(0.16f, 0.815f, 0.32f, 0.105f, 0.003f, 0.32f, 1.0f, 0.72f, 1.0f, 0.04f, 0.34f, 0.24f, 1.0f);
    ui.box_framed(0.52f, 0.815f, 0.32f, 0.105f, 0.003f, 1.0f, 0.80f, 0.24f, 1.0f, 0.48f, 0.055f, 0.13f, 1.0f);
    ui.text_centered_fit(0.32f, 0.854f, 0.295f, 0.027f, "RUN AGAIN [ENTER/A]", 1.0f, 0.98f, 0.90f);
    ui.text_centered_fit(0.68f, 0.854f, 0.295f, 0.027f, "MENU [ESC/B]", 1.0f, 0.98f, 0.90f);
}

void build_hud_and_menu_ui(
    const GameWorld& world,
    const Config& cfg,
    const UiState& ui_state,
    f32 aspect,
    f32 fps,
    const char* hdr_label,
    std::vector<UiVertex>& out_verts,
    const char* audio_label,
    const char* pad_label,
    const char* pad_diag) {
    out_verts.clear();
    UiBuilder ui{out_verts, max_val(aspect, 0.5f)};

    const bool is_6dof      = (world.level.mode == LevelMode::Flight6DoF);
    const bool has_real_pad = (pad_label && pad_label[0] && std::strcmp(pad_label, "TOUCH") != 0);
    char buf[192];

    // ==================== 0. OPENING BACKSTORY, SECRET CREDITS, BRIEFING, ULTRA-SECRET & ENDING ====================
    if (ui_state.cutscene == CutsceneMode::OpeningBackstory) {
        draw_opening_backstory(ui, ui_state);
        return;
    }
    if (ui_state.cutscene == CutsceneMode::SecretCredits) {
        draw_secret_credits(ui, ui_state);
        return;
    }
    if (ui_state.cutscene == CutsceneMode::UltraSecretSplash) {
        draw_ultra_secret_splash(ui, ui_state);
        return;
    }
    if (ui_state.cutscene == CutsceneMode::LevelBriefing) {
        draw_level_briefing(ui, ui_state);
        return;
    }
    if (ui_state.cutscene == CutsceneMode::LevelTally) {
        draw_level_tally(ui, ui_state);
        return;
    }
    if (ui_state.cutscene == CutsceneMode::CartoonEnding) {
        draw_cartoon_ending(ui, ui_state);
        return;
    }

    // ==================== 0B. OPTION C "EATEN!" SEQUENCE (3D CHOMP-CAM / BITE+BURP / GAME OVER) ====================
    if (world.is_eaten() && !ui_state.menu_open) {
        draw_eaten_overlay(ui, world, cfg);
        if (world.eaten_phase != EatenPhase::ChompCam3D) return;
    }

    // ==================== 0C. BOLD HIGH-DPI 2D CROSSHAIR OR 2-STEP SNIPER SCOPE OVERLAY ====================
    if (!world.is_eaten() && !ui_state.menu_open) {
        if (world.zoom_mag > 1.35f) {
            draw_sniper_scope(ui, world);
        } else if (!world.level.is_pacman_secret) {
            draw_hud_crosshair(ui, world);
        }
    }

    // ==================== 0D. ULTRA-SECRET PAC-MAN TICKLE STRUGGLE OVERLAY ====================
    if (world.level.is_pacman_secret && world.tickle_chaser_idx >= 0 && !world.is_eaten() && !ui_state.menu_open) {
        draw_tickle_overlay(ui, world);
    }

    // ==================== 1. TOP TELEMETRY RIBBON ====================
    ui.quad(0.0f, 0.0f, 1.0f, 0.052f, 0.03f, 0.06f, 0.13f, 0.72f);
    ui.quad(0.0f, 0.052f, 1.0f, 0.003f, 0.96f, 0.76f, 0.22f, 0.85f);

    // Left: Current Level Name (1..10 or 11=Pac-Man!) in festive holiday calligraphic script!
    ui.text_script(0.014f, 0.014f, 0.022f, level_name_short(world.level.level_index),
                   world.level.is_pacman_secret ? 1.00f : (is_6dof ? 0.38f : 1.00f),
                   world.level.is_pacman_secret ? 0.34f : (is_6dof ? 0.96f : 0.86f),
                   world.level.is_pacman_secret ? 0.96f : (is_6dof ? 1.00f : 0.32f), 1.0f, false);

    // Center Objective: Live 16P PartyMatch Telemetry OR Pac-Man Candy Counter OR Campaign Allies/Exit!
    if (world.party.role != PartyRole::Off) {
        u32 secs = static_cast<u32>(max_val(0.0f, world.party.time_left_sec));
        u32 mm = secs / 60u, ss = secs % 60u;
        const char* mtag = (world.party.rule_mode == DeathmatchMode::TimedJoyTag) ? "JOY-TAG" : "LAST COOKIE";
        f32 kbps = (world.party.role == PartyRole::Client) ? world.party.stats.kbps_in : world.party.stats.kbps_out;
        if (world.party.role == PartyRole::Client && !world.party.connected) {
            std::snprintf(buf, sizeof(buf), "CONNECTING TO %s... [NAT-PUNCH]", cfg.pm_join_addr);
        } else {
            std::snprintf(buf, sizeof(buf), "%s %02u:%02u | %u/%uP | %.0fMS | %.1fKB/S [TAB]",
                          mtag, mm, ss, world.party.active_player_count(), world.party.max_players,
                          world.party.stats.rtt_ms, kbps);
        }
        ui.text_centered_fit(0.51f, 0.017f, 0.39f, 0.019f, buf, 0.32f, 1.00f, 0.92f);
    } else if (world.level.is_pacman_secret) {
        std::snprintf(buf, sizeof(buf), "PAC-LAND CANDIES: %u / %zu | DODGE 4 CHASERS!",
                      world.pac_candies_remaining(), world.pac_candies.size());
        ui.text_centered_fit(0.51f, 0.017f, 0.39f, 0.020f, buf, 1.00f, 0.88f, 0.24f);
    } else if (!is_6dof) {
        Vec3 to_ex = world.level.exit_pos - world.curr_cam_pos;
        f32 dist   = length(to_ex);
        Vec3 dir   = normalize_or(to_ex);
        f32 side   = dot(dir, world.curr_cam_rot.right());
        f32 fwd    = dot(dir, world.curr_cam_rot.forward());
        const char* arrow = (fwd < 0.0f) ? "V" : (side < -0.25f ? "<<" : (side > 0.25f ? ">>" : "^"));
        std::snprintf(buf, sizeof(buf), "ALLIES %u/%zu | SECRETS %u/%zu | EXIT %.0fM %s",
                      world.allies_count(), world.targets.size(),
                      world.secrets_found_count(), world.level.secrets.size(), dist, arrow);
        ui.text_centered(0.51f, 0.017f, 0.020f, buf, 0.28f, 1.00f, 0.56f);
    } else if (world.map_piece_collected) {
        std::snprintf(buf, sizeof(buf), "MAP PIECE FOUND! | SECRETS %u/%zu | [ ] NEXT LVL",
                      world.secrets_found_count(), world.level.secrets.size());
        ui.text_centered(0.51f, 0.017f, 0.020f, buf, 1.00f, 0.84f, 0.22f);
    } else if (world.guide_has_goal) {
        int px = 0, py = 0, pz = 0;
        LevelData::dof6_cell_of(world.dof6.pos, px, py, pz);
        int dd = world.guide_goal_deck - py;
        char dstr[20];
        if (dd > 0)      std::snprintf(dstr, sizeof(dstr), "UP %d DECK", dd);
        else if (dd < 0) std::snprintf(dstr, sizeof(dstr), "DN %d DECK", -dd);
        else             std::snprintf(dstr, sizeof(dstr), "SAME DECK");
        std::snprintf(buf, sizeof(buf), "%s - %.0fM - %s %s",
                      world.guide_label, world.guide_goal_dist, dstr, has_real_pad ? "[DPAD-UP]" : "[P]");
        ui.text_centered_fit(0.51f, 0.017f, 0.39f, 0.019f, buf,
                             clamp_val(world.guide_color.x * 1.20f + 0.26f, 0.38f, 1.0f),
                             clamp_val(world.guide_color.y * 1.20f + 0.26f, 0.38f, 1.0f),
                             clamp_val(world.guide_color.z * 1.20f + 0.26f, 0.38f, 1.0f));
    } else {
        std::snprintf(buf, sizeof(buf), "6DOF FLIGHT | SECRETS %u/%zu | %s GUIDE",
                      world.secrets_found_count(), world.level.secrets.size(), has_real_pad ? "[DPAD-UP]" : "[P]");
        ui.text_centered_fit(0.51f, 0.017f, 0.39f, 0.019f, buf, 1.00f, 0.45f, 0.92f);
    }

    // Right FPS + Live 3D Resolution + HDR + Audio Backend + Live Gamepad Badge + Camera Mode + Menu Hint
    if (audio_label && audio_label[0]) {
        if (pad_label && pad_label[0]) {
            std::snprintf(buf, sizeof(buf), "%.0f FPS | %s | %s | PAD | [V] %s | [ESC]",
                          fps, hdr_label ? hdr_label : "HDR", audio_label, world.third_person ? "3P" : "1P");
        } else {
            std::snprintf(buf, sizeof(buf), "%.0f FPS | %s | %s | [V] %s | [ESC]",
                          fps, hdr_label ? hdr_label : "HDR", audio_label, world.third_person ? "3P" : "1P");
        }
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f FPS | %uX%u | %s | [V] %s | [M] | [ESC]",
                      fps, clamp_val(cfg.window_width, 640u, 5120u), clamp_val(cfg.window_height, 360u, 2880u),
                      hdr_label ? hdr_label : "HDR", world.third_person ? "3P" : "1P");
    }
    ui.text_fit(0.71f, 0.017f, 0.278f, 0.016f, buf, 0.90f, 0.96f, 1.00f);

    // ==================== 1B. LIVE ARCADE SCORE, HIGH SCORE, COMBO & FLOATING POINTS POPUP ====================
    if (!ui_state.menu_open) {
        u32 hi = max_val(world.score, cfg.high_score);
        ui.box_framed(0.014f, 0.062f, 0.235f, 0.054f, 0.0025f, 1.0f, 0.82f, 0.24f, 0.92f, 0.04f, 0.06f, 0.14f, 0.80f);
        if (world.combo_mult >= 2u) {
            std::snprintf(buf, sizeof(buf), "SCORE %u  [X%u!]", world.score, world.combo_mult);
            ui.text_fit(0.024f, 0.069f, 0.215f, 0.020f, buf, 1.00f, 0.88f, 0.24f);
        } else {
            std::snprintf(buf, sizeof(buf), "SCORE %u", world.score);
            ui.text_fit(0.024f, 0.069f, 0.215f, 0.020f, buf, 1.00f, 0.95f, 0.62f);
        }
        std::snprintf(buf, sizeof(buf), "HIGH SCORE %u", hi);
        ui.text_fit(0.024f, 0.095f, 0.215f, 0.014f, buf, 0.64f, 0.92f, 1.00f);

        if (world.score_popup_timer > 0.0f && world.score_popup[0]) {
            f32 pa = clamp_val(world.score_popup_timer, 0.0f, 1.0f);
            f32 rise = (2.0f - min_val(world.score_popup_timer, 2.0f)) * 0.012f;
            ui.text_fit(0.018f, 0.125f - rise, 0.26f, 0.019f, world.score_popup, 0.36f, 1.00f, 0.56f, pa);
        }
    }

    // ==================== 2. FLOATING EVENT BANNER, BOSS BAR & ACTIVE BUFF BARS ====================
    // Keep top banners and meters clear of the score box (x <= 0.249) and open automap (x >= 0.695).
    const bool map_up    = world.automap_open && !ui_state.menu_open;
    const f32  top_cx    = map_up ? 0.472f : 0.50f;
    const f32  top_max_w = map_up ? 0.422f : 0.84f;
    if (world.party.role != PartyRole::Off && world.party.banner_timer > 0.0f && world.party.status_banner[0]) {
        f32 alpha = clamp_val(world.party.banner_timer, 0.0f, 1.0f);
        f32 bw = clamp_val(ui.text_width(world.party.status_banner, 0.022f) + 0.06f, 0.36f, top_max_w);
        ui.box_framed(top_cx - bw * 0.5f, 0.072f, bw, 0.048f, 0.003f,
                      0.26f, 0.96f, 1.00f, alpha, 0.05f, 0.14f, 0.28f, alpha * 0.92f);
        ui.text_centered_fit(top_cx, 0.085f, bw - 0.03f, 0.021f, world.party.status_banner, 0.96f, 1.00f, 0.86f, alpha);
    } else if (world.pickup_banner_timer > 0.0f && world.pickup_banner[0]) {
        f32 alpha = clamp_val(world.pickup_banner_timer, 0.0f, 1.0f);
        f32 bw = clamp_val(ui.text_width(world.pickup_banner, 0.027f) + 0.06f, 0.36f, top_max_w);
        ui.box_framed(top_cx - bw * 0.5f, 0.082f, bw, 0.058f, 0.003f,
                      1.0f, 0.82f, 0.22f, alpha, 0.48f, 0.05f, 0.12f, alpha * 0.90f);
        ui.text_script_centered_fit(top_cx, 0.095f, bw - 0.03f, 0.027f, world.pickup_banner, 1.0f, 0.96f, 0.80f, alpha, !map_up);
    }

    // M10.1 Festive Whole-World Mexican Posada Pinata Party Meter (Party -> Loot Grab -> 5s Invincible Return!)
    if (world.pinata_phase != PinataPhase::Idle && !ui_state.menu_open) {
        f32 by    = (world.pickup_banner_timer > 0.0f) ? 0.150f : 0.074f;
        f32 bar_w = min_val(0.60f, top_max_w);
        f32 bx    = top_cx - bar_w * 0.5f;
        if (world.pinata_phase == PinataPhase::Party) {
            f32 hp_r = clamp_val(world.pinata_hp / max_val(world.pinata_max_hp, 1.0f), 0.0f, 1.0f);
            f32 pulse = 0.5f + 0.5f * std::sin(world.sim_time * 12.0f);
            ui.box_framed(bx, by, bar_w, 0.060f, 0.0040f,
                          1.00f, 0.24f + 0.62f * pulse, 0.72f, 0.98f,
                          0.14f, 0.02f, 0.10f, 0.90f);
            ui.quad(bx + 0.007f, by + 0.030f, (bar_w - 0.014f) * hp_r, 0.023f,
                    1.00f, 0.20f + 0.65f * (1.0f - hp_r), 0.18f + 0.74f * hp_r, 0.96f);
            std::snprintf(buf, sizeof(buf), "DALE, DALE, DALE! SMASH THE PINATA! (%.0f%%) - ALL DANCING!", hp_r * 100.0f);
            ui.text_centered_fit(top_cx, by + 0.007f, bar_w - 0.02f, 0.017f, buf, 1.00f, 0.95f, 0.42f);
        } else if (world.pinata_phase == PinataPhase::Loot) {
            f32 lt_r = clamp_val(world.pinata_loot_timer / 9.0f, 0.0f, 1.0f);
            ui.box_framed(bx, by, bar_w, 0.060f, 0.0040f,
                          1.00f, 0.86f, 0.18f, 0.98f,
                          0.14f, 0.08f, 0.02f, 0.90f);
            ui.quad(bx + 0.007f, by + 0.030f, (bar_w - 0.014f) * lt_r, 0.023f, 0.22f, 0.98f, 0.54f, 0.96f);
            std::snprintf(buf, sizeof(buf), "PINATA BROKE! PICK UP ALL POWER-UPS & CANDY! (%.1FS)", world.pinata_loot_timer);
            ui.text_centered_fit(top_cx, by + 0.007f, bar_w - 0.02f, 0.017f, buf, 1.00f, 0.96f, 0.68f);
        } else {
            f32 rec_r = clamp_val(world.pinata_recover_timer / 5.0f, 0.0f, 1.0f);
            ui.box_framed(bx, by, bar_w, 0.060f, 0.0040f,
                          0.20f, 0.98f, 0.88f, 0.98f,
                          0.04f, 0.10f, 0.14f, 0.90f);
            ui.quad(bx + 0.007f, by + 0.030f, (bar_w - 0.014f) * rec_r, 0.023f, 1.00f, 0.84f, 0.18f, 0.95f);
            std::snprintf(buf, sizeof(buf), "INVINCIBLE %.1FS! ENEMIES & WORLD RETURNING!", world.pinata_recover_timer);
            ui.text_centered_fit(top_cx, by + 0.007f, bar_w - 0.02f, 0.017f, buf, 0.68f, 1.00f, 0.94f);
        }
    }

    // M10.3 Magnitude 9.5 Seismic Earthquake Meter (shows live countdown while every wall in the world is dropped!)
    if (world.quake_timer > 0.0f && world.pinata_phase == PinataPhase::Idle && !ui_state.menu_open) {
        f32 by    = (world.pickup_banner_timer > 0.0f) ? 0.150f : 0.074f;
        f32 bar_w = min_val(0.60f, top_max_w);
        f32 bx    = top_cx - bar_w * 0.5f;
        f32 qr    = clamp_val(world.quake_timer / 14.0f, 0.0f, 1.0f);
        f32 pulse = 0.5f + 0.5f * std::sin(world.sim_time * 16.0f);
        ui.box_framed(bx, by, bar_w, 0.060f, 0.0040f,
                      1.00f, 0.42f + 0.42f * pulse, 0.10f, 0.98f,
                      0.14f, 0.04f, 0.02f, 0.90f);
        ui.quad(bx + 0.007f, by + 0.030f, (bar_w - 0.014f) * qr, 0.023f,
                1.00f, 0.24f + 0.56f * qr, 0.10f, 0.96f);
        std::snprintf(buf, sizeof(buf),
                      (world.quake_timer > 1.6f) ? "MAGNITUDE 9.5 EARTHQUAKE! WALLS DROPPED! (%.1FS)"
                                                 : "AFTERSHOCK! WORLD WALLS RISING BACK UP! (%.1FS)",
                      world.quake_timer);
        ui.text_centered_fit(top_cx, by + 0.007f, bar_w - 0.02f, 0.017f, buf, 1.00f, 0.94f, 0.48f);
    }

    // Dramatic Top-Screen Boss Life/Joy Meter for L2 Giant Pterodactyl & L10 3-Phase Santa Final Boss!
    if (const TargetEntity* boss = world.active_boss(); boss != nullptr && !ui_state.menu_open && world.pinata_phase == PinataPhase::Idle && world.quake_timer <= 0.0f) {
        f32 rem   = clamp_val(1.0f - (boss->joy / max_val(boss->max_joy, 1.0f)), 0.0f, 1.0f);
        f32 by    = (world.pickup_banner_timer > 0.0f) ? 0.150f : 0.074f;
        f32 bar_w = min_val(0.52f, top_max_w);
        f32 bx    = top_cx - bar_w * 0.5f;
        ui.box_framed(bx, by, bar_w, 0.056f, 0.0035f, 1.0f, 0.82f, 0.22f, 0.96f, 0.07f, 0.03f, 0.08f, 0.88f);
        f32 br = (rem > 0.50f) ? 0.98f : (rem > 0.25f ? 1.00f : 0.28f);
        f32 bg = (rem > 0.50f) ? 0.12f : (rem > 0.25f ? 0.68f : 0.96f);
        f32 bb = (rem > 0.50f) ? 0.18f : (rem > 0.25f ? 0.12f : 0.36f);
        ui.quad(bx + 0.006f, by + 0.028f, (bar_w - 0.012f) * rem, 0.022f, br, bg, bb, 0.95f);
        if (boss->kind == CastKind::Pterodactyl) {
            std::snprintf(buf, sizeof(buf), "GIANT PTERODACTYL (BOSS) - %.0f%% LEFT", rem * 100.0f);
        } else if (boss->kind == CastKind::NutcrackerMech) {
            std::snprintf(buf, sizeof(buf), "CLOCKWORK NUTCRACKER MECH (BOSS) - %.0f%% LEFT", rem * 100.0f);
        } else if (boss->kind == CastKind::FrostOwlQueen) {
            std::snprintf(buf, sizeof(buf), "QUEEN FROST-OWL (BOSS) - %.0f%% LEFT", rem * 100.0f);
        } else {
            std::snprintf(buf, sizeof(buf), "SANTA CLAUS [PHASE %u/3] - %.0f%% LEFT", boss->boss_phase, rem * 100.0f);
        }
        ui.text_centered_fit(top_cx, by + 0.006f, bar_w - 0.02f, 0.017f, buf, 1.0f, 0.94f, 0.72f);
    }

    // M5 Crisp High-DPI Center-Screen Hit-Marker ('X') & Live Joy Streak Badge!
    if (!ui_state.menu_open && !world.is_eaten()) {
        if (world.hitmarker_timer > 0.0f) {
            f32 ha = clamp_val(world.hitmarker_timer * 5.0f, 0.0f, 1.0f);
            f32 hr = world.hitmarker_immune ? 0.62f : (world.hitmarker_crit ? 1.00f : 1.00f);
            f32 hg = world.hitmarker_immune ? 0.72f : (world.hitmarker_crit ? 0.86f : 1.00f);
            f32 hb = world.hitmarker_immune ? 0.88f : (world.hitmarker_crit ? 0.20f : 1.00f);
            f32 sp = world.hitmarker_crit ? 0.028f : 0.020f;
            f32 asp = max_val(aspect, 0.5f);
            for (int seg = 0; seg < 4; ++seg) {
                f32 sx = (seg & 1) ? 1.0f : -1.0f;
                f32 sy = (seg & 2) ? 1.0f : -1.0f;
                for (int k = 1; k <= 4; ++k) {
                    f32 d = sp * (0.48f + static_cast<f32>(k) * 0.24f);
                    f32 px = 0.50f + sx * (d / asp);
                    f32 py = 0.50f + sy * d;
                    ui.quad(px - 0.0038f / asp, py - 0.0038f, 0.0076f / asp, 0.0076f, 0.02f, 0.02f, 0.04f, ha * 0.88f);
                    ui.quad(px - 0.0024f / asp, py - 0.0024f, 0.0048f / asp, 0.0048f, hr, hg, hb, ha);
                }
            }
        }
        if (world.streak_count >= 2u && world.streak_timer > 0.0f) {
            f32 sa = clamp_val(world.streak_timer, 0.0f, 1.0f);
            ui.box_framed(0.415f, 0.560f, 0.170f, 0.036f, 0.0025f, 1.0f, 0.86f, 0.24f, sa, 0.36f, 0.06f, 0.16f, 0.86f * sa);
            std::snprintf(buf, sizeof(buf), "%uX JOY STREAK!", world.streak_count);
            ui.text_centered_fit(0.50f, 0.569f, 0.155f, 0.018f, buf, 1.00f, 0.94f, 0.42f, sa);
        }
    }

    // Active Ultimate Christmas Treat Jar Invincibility Bar!
    f32 buff_y = 0.785f;
    if (world.invincible_timer > 0.0f) {
        f32 max_t = treat_jar_invincibility_sec(cfg.difficulty);
        f32 frac  = clamp_val(world.invincible_timer / max_val(max_t, 1.0f), 0.0f, 1.0f);
        f32 p = world.sim_time * 7.0f;
        f32 rr = 0.65f + 0.35f * std::sin(p);
        f32 gg = 0.65f + 0.35f * std::sin(p + 2.1f);
        f32 bb = 0.65f + 0.35f * std::sin(p + 4.2f);
        ui.box_framed(0.30f, buff_y, 0.40f, 0.036f, 0.003f, rr, gg, bb, 0.95f, 0.06f, 0.04f, 0.08f, 0.85f);
        ui.quad(0.303f, buff_y + 0.004f, 0.394f * frac, 0.028f, rr, gg, bb, 0.85f);
        std::snprintf(buf, sizeof(buf), "TREAT JAR INVINCIBLE: %.1FS", world.invincible_timer);
        ui.text_centered(0.50f, buff_y + 0.009f, 0.019f, buf, 1.0f, 1.0f, 1.0f);
        buff_y -= 0.046f;
    }
    if (world.super_cocoa_timer > 0.0f) {
        f32 frac = clamp_val(world.super_cocoa_timer / 10.0f, 0.0f, 1.0f);
        ui.box_framed(0.33f, buff_y, 0.34f, 0.032f, 0.0025f, 0.20f, 0.94f, 1.0f, 0.95f, 0.04f, 0.09f, 0.14f, 0.85f);
        ui.quad(0.333f, buff_y + 0.004f, 0.334f * frac, 0.024f, 0.16f, 0.82f, 0.98f, 0.85f);
        std::snprintf(buf, sizeof(buf), "SUPER HOT COCOA 2X JOY: %.1FS", world.super_cocoa_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 0.98f, 0.92f);
        buff_y -= 0.040f;
    }
    if (world.rapid_fire_timer > 0.0f) {
        f32 frac = clamp_val(world.rapid_fire_timer / 12.0f, 0.0f, 1.0f);
        ui.box_framed(0.32f, buff_y, 0.36f, 0.032f, 0.0025f, 1.0f, 0.78f, 0.18f, 0.95f, 0.18f, 0.04f, 0.06f, 0.86f);
        ui.quad(0.323f, buff_y + 0.004f, 0.354f * frac, 0.024f, 0.98f, 0.32f, 0.16f, 0.86f);
        std::snprintf(buf, sizeof(buf), "RAPID-FIRE CLOCK 2.1X: %.1FS", world.rapid_fire_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 0.96f, 0.76f);
        buff_y -= 0.040f;
    }
    if (world.spring_boots_timer > 0.0f) {
        f32 frac = clamp_val(world.spring_boots_timer / 15.0f, 0.0f, 1.0f);
        ui.box_framed(0.32f, buff_y, 0.36f, 0.032f, 0.0025f, 0.24f, 1.0f, 0.56f, 0.95f, 0.04f, 0.14f, 0.08f, 0.86f);
        ui.quad(0.323f, buff_y + 0.004f, 0.354f * frac, 0.024f, 0.18f, 0.88f, 0.44f, 0.86f);
        std::snprintf(buf, sizeof(buf), "SPRING BOOTS SUPER-JUMP: %.1FS", world.spring_boots_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 0.92f, 1.0f, 0.88f);
        buff_y -= 0.040f;
    }
    if (world.magnet_star_timer > 0.0f) {
        f32 frac = clamp_val(world.magnet_star_timer / 15.0f, 0.0f, 1.0f);
        ui.box_framed(0.31f, buff_y, 0.38f, 0.032f, 0.0025f, 1.0f, 0.90f, 0.24f, 0.96f, 0.12f, 0.10f, 0.03f, 0.88f);
        ui.quad(0.313f, buff_y + 0.004f, 0.374f * frac, 0.024f, 0.96f, 0.74f, 0.16f, 0.88f);
        std::snprintf(buf, sizeof(buf), "NORTH STAR MAGNET + 2X SCORE: %.1FS", world.magnet_star_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 0.99f, 0.86f);
        buff_y -= 0.040f;
    }
    if (world.fx_8bit_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_8bit_timer / 11.0f, 0.0f, 1.0f);
        ui.box_framed(0.34f, buff_y, 0.32f, 0.032f, 0.0025f, 0.42f, 0.86f, 0.90f, 0.95f, 0.10f, 0.10f, 0.36f, 0.90f);
        ui.quad(0.343f, buff_y + 0.004f, 0.314f * frac, 0.024f, 0.36f, 0.82f, 0.92f, 0.88f);
        std::snprintf(buf, sizeof(buf), "8-BIT C64 MODE: %.1FS", world.fx_8bit_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 1.0f, 1.0f);
        buff_y -= 0.040f;
    }
    if (world.fx_halluc_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_halluc_timer / 8.5f, 0.0f, 1.0f);
        f32 p = world.sim_time * 6.0f;
        f32 hr = 0.6f + 0.4f * std::sin(p), hg = 0.6f + 0.4f * std::sin(p + 2.1f), hb = 0.6f + 0.4f * std::sin(p + 4.2f);
        ui.box_framed(0.33f, buff_y, 0.34f, 0.032f, 0.0025f, hr, hg, hb, 0.95f, 0.12f, 0.03f, 0.16f, 0.88f);
        ui.quad(0.333f, buff_y + 0.004f, 0.334f * frac, 0.024f, hr, hg, hb, 0.82f);
        std::snprintf(buf, sizeof(buf), "HALLUCINATION MODE: %.1FS", world.fx_halluc_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 1.0f, 1.0f);
        buff_y -= 0.040f;
    }
    if (world.fx_disco_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_disco_timer / 14.0f, 0.0f, 1.0f);
        ui.box_framed(0.32f, buff_y, 0.36f, 0.032f, 0.0025f, 1.0f, 0.24f, 0.92f, 0.95f, 0.14f, 0.04f, 0.18f, 0.88f);
        ui.quad(0.323f, buff_y + 0.004f, 0.354f * frac, 0.024f, 0.96f, 0.24f, 0.82f, 0.85f);
        std::snprintf(buf, sizeof(buf), "ELF DJ DISCO CLUB: %.1FS", world.fx_disco_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 0.96f, 0.42f);
        buff_y -= 0.040f;
    }
    if (world.fx_snow_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_snow_timer / 12.0f, 0.0f, 1.0f);
        ui.box_framed(0.32f, buff_y, 0.36f, 0.032f, 0.0025f, 0.56f, 0.94f, 1.0f, 0.95f, 0.06f, 0.14f, 0.22f, 0.88f);
        ui.quad(0.323f, buff_y + 0.004f, 0.354f * frac, 0.024f, 0.52f, 0.88f, 1.0f, 0.85f);
        std::snprintf(buf, sizeof(buf), "BLIZZARD SNOWSTORM: %.1FS", world.fx_snow_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 0.96f, 0.99f, 1.0f);
        buff_y -= 0.040f;
    }
    if (world.fx_noir_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_noir_timer / 12.0f, 0.0f, 1.0f);
        ui.box_framed(0.32f, buff_y, 0.36f, 0.032f, 0.0025f, 0.86f, 0.86f, 0.88f, 0.95f, 0.08f, 0.08f, 0.10f, 0.90f);
        ui.quad(0.323f, buff_y + 0.004f, 0.354f * frac, 0.024f, 0.68f, 0.68f, 0.72f, 0.85f);
        std::snprintf(buf, sizeof(buf), "1940S HOLIDAY NOIR B&W: %.1FS", world.fx_noir_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 1.0f, 1.0f);
        buff_y -= 0.040f;
    }
    if (world.fx_2d_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_2d_timer / 12.0f, 0.0f, 1.0f);
        ui.box_framed(0.32f, buff_y, 0.36f, 0.032f, 0.0025f, 1.0f, 0.86f, 0.18f, 0.96f, 0.10f, 0.10f, 0.12f, 0.92f);
        ui.quad(0.323f, buff_y + 0.004f, 0.354f * frac, 0.024f, 0.96f, 0.34f, 0.24f, 0.88f);
        std::snprintf(buf, sizeof(buf), "FLAT 2D COMIC MODE: %.1FS", world.fx_2d_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 0.98f, 0.76f);
        buff_y -= 0.040f;
    }
    if (world.current_crt_intensity() > 0.05f) {
        ui.box_framed(0.33f, buff_y, 0.34f, 0.030f, 0.0025f, 0.95f, 0.62f, 0.18f, 0.92f, 0.12f, 0.08f, 0.04f, 0.86f);
        std::snprintf(buf, sizeof(buf), "%s", world.crumb_meter <= 25.0f ? "LOW CRUMBS! OLD TV STATIC" : "CLASSIC VINTAGE CRT TV");
        ui.text_centered(0.50f, buff_y + 0.007f, 0.016f, buf, 1.0f, 0.88f, 0.56f);
    }

    // Tactical FPS Crouch indicator pill, Glacial Ice Skating indicator & Optional Found Bubble-Blower Jetpack Fuel Gauge!
    if (!is_6dof && !ui_state.menu_open) {
        f32 left_y = 0.808f;
        if (world.on_ice_now) {
            ui.box_framed(0.018f, left_y, 0.170f, 0.034f, 0.0025f, 0.42f, 0.94f, 1.0f, 0.94f, 0.04f, 0.14f, 0.24f, 0.86f);
            ui.text_centered(0.103f, left_y + 0.009f, 0.016f, "ICE SKATING!", 0.78f, 0.98f, 1.0f);
            left_y -= 0.042f;
        }
        if (world.fps.crouch_t > 0.35f) {
            ui.box_framed(0.018f, left_y, 0.165f, 0.036f, 0.0025f, 0.24f, 0.94f, 1.0f, 0.94f, 0.04f, 0.10f, 0.18f, 0.86f);
            ui.text_centered(0.100f, left_y + 0.010f, 0.017f, "CROUCHING [CTRL/C]", 0.72f, 0.98f, 1.0f);
            left_y -= 0.046f;
        }
        if (world.has_jetpack) {
            f32 fuel = clamp_val(world.fps.jetpack_fuel, 0.0f, 1.0f);
            f32 p = world.sim_time * (world.fps.jetpack_active ? 10.0f : 3.2f);
            f32 br = world.fps.jetpack_active ? (0.58f + 0.42f * std::sin(p))        : 0.24f;
            f32 bg = world.fps.jetpack_active ? (0.58f + 0.42f * std::sin(p + 2.1f)) : 0.92f;
            f32 bb = world.fps.jetpack_active ? (0.58f + 0.42f * std::sin(p + 4.2f)) : 1.00f;
            ui.box_framed(0.018f, left_y, 0.215f, 0.038f, 0.0025f, br, bg, bb, 0.96f, 0.05f, 0.04f, 0.12f, 0.88f);
            ui.quad(0.021f, left_y + 0.021f, 0.209f * fuel, 0.013f, br, bg, bb, 0.94f);
            std::snprintf(buf, sizeof(buf), "%s %.0f%%",
                          world.fps.jetpack_active ? "BUBBLE JET ON!" : "BUBBLE JET [J]",
                          fuel * 100.0f);
            ui.text_centered(0.125f, left_y + 0.004f, 0.014f, buf, 0.98f, 0.96f, 1.0f);
        }
    }

    // 6DoF Descent-Style Left Speed Gauge!
    if (is_6dof && !ui_state.menu_open) {
        f32 spd_f = clamp_val(world.current_speed() / 36.0f, 0.0f, 1.0f);
        ui.box_framed(0.022f, 0.34f, 0.016f, 0.28f, 0.0025f, 0.30f, 0.92f, 1.0f, 0.80f, 0.04f, 0.08f, 0.16f, 0.65f);
        ui.quad(0.024f, 0.34f + 0.28f * (1.0f - spd_f), 0.012f, 0.28f * spd_f, 0.24f, 0.94f, 1.0f, 0.90f);
        std::snprintf(buf, sizeof(buf), "SPD %.0f", world.current_speed());
        ui.text(0.014f, 0.635f, 0.016f, buf, 0.68f, 0.94f, 1.0f);
    }

    // ==================== 3. CLASSIC DOOM x CHRISTMASLAND BOTTOM DASHBOARD ====================
    const f32 dy = 0.855f;
    const f32 dh = 0.145f;
    // Frosted gingerbread-cocoa metallic base panel + festive red & gold trim!
    ui.quad(0.0f, dy, 1.0f, dh, 0.11f, 0.05f, 0.04f, 0.88f);
    ui.quad(0.0f, dy, 1.0f, 0.005f, 0.96f, 0.76f, 0.22f, 0.98f);
    ui.quad(0.0f, dy + 0.005f, 1.0f, 0.004f, 0.84f, 0.08f, 0.14f, 0.95f);

    // LEFT WING: Crumb Meter (Energy), Cyan Frost Shield Armor & Fresh Batches (Lives)!
    {
        f32 crumb_f = clamp_val(world.crumb_meter / 100.0f, 0.0f, 1.0f);
        std::snprintf(buf, sizeof(buf), "CRUMBS: %.0f%%", world.crumb_meter);
        ui.text(0.020f, dy + 0.018f, 0.021f, buf, 1.0f, 0.94f, 0.80f);
        if (world.shield_meter > 0.5f) {
            std::snprintf(buf, sizeof(buf), "SHIELD +%.0f", world.shield_meter);
            ui.text_fit(0.180f, dy + 0.020f, 0.125f, 0.018f, buf, 0.34f, 0.96f, 1.00f);
        }

        f32 bar_r = (crumb_f < 0.30f) ? 0.98f : (crumb_f < 0.60f ? 1.00f : 0.20f);
        f32 bar_g = (crumb_f < 0.30f) ? 0.16f : (crumb_f < 0.60f ? 0.78f : 0.92f);
        f32 bar_b = (crumb_f < 0.30f) ? 0.20f : (crumb_f < 0.60f ? 0.18f : 0.40f);
        ui.box_framed(0.020f, dy + 0.047f, 0.28f, 0.024f, 0.0025f, 0.96f, 0.76f, 0.22f, 0.90f, 0.05f, 0.03f, 0.03f, 0.92f);
        ui.quad(0.022f, dy + 0.050f, 0.276f * crumb_f, 0.018f, bar_r, bar_g, bar_b, 0.96f);

        if (world.shield_meter > 0.5f) {
            f32 sh_f = clamp_val(world.shield_meter / 100.0f, 0.0f, 1.0f);
            ui.box_framed(0.020f, dy + 0.075f, 0.28f, 0.015f, 0.002f, 0.36f, 0.96f, 1.00f, 0.92f, 0.04f, 0.10f, 0.16f, 0.90f);
            ui.quad(0.022f, dy + 0.077f, 0.276f * sh_f, 0.011f, 0.26f, 0.92f, 1.00f, 0.96f);
        }

        char lives_lbl[24];
        std::snprintf(lives_lbl, sizeof(lives_lbl), "LIVES %d:", world.lives);
        ui.text(0.020f, dy + 0.098f, 0.020f, lives_lbl, 1.0f, 0.84f, 0.28f);
        for (int lv = 0; lv < world.lives && lv < 7; ++lv) {
            f32 lx = 0.145f + static_cast<f32>(lv) * 0.024f;
            ui.dot(lx, dy + 0.108f, 0.014f, 0.74f, 0.42f, 0.18f, 1.0f);
            ui.dot(lx, dy + 0.108f, 0.0065f, 1.00f, 0.86f, 0.24f, 1.0f);
        }
    }

    // CLASSIC DOOM HOLIDAY KEY SLOTS (Between Crumb Bar & Gingerbread Portrait!)
    {
        ui.text(0.326f, dy + 0.018f, 0.016f, "KEYS", 1.0f, 0.86f, 0.32f);
        const char* ktags[3] = {"RED", "BLU", "GLD"};
        for (int k = 0; k < 3; ++k) {
            KeyColor kc = static_cast<KeyColor>(k);
            bool in_lvl = false;
            for (const auto& ks : world.level.keys) if (ks.color == kc) in_lvl = true;
            bool owned = world.has_key(kc);
            Vec3 col = key_color_rgb(kc);
            f32 ky = dy + 0.044f + static_cast<f32>(k) * 0.030f;
            if (owned) {
                ui.box_framed(0.324f, ky, 0.074f, 0.024f, 0.002f, 1.0f, 0.98f, 0.85f, 1.0f, col.x, col.y, col.z, 0.95f);
                ui.text_centered(0.361f, ky + 0.005f, 0.014f, ktags[k], 0.05f, 0.05f, 0.06f);
            } else if (in_lvl) {
                ui.box_framed(0.324f, ky, 0.074f, 0.024f, 0.002f, col.x, col.y, col.z, 0.78f, 0.06f, 0.05f, 0.08f, 0.80f);
                ui.text_centered(0.361f, ky + 0.005f, 0.014f, ktags[k], col.x * 0.7f, col.y * 0.7f, col.z * 0.7f);
            } else {
                ui.box_framed(0.324f, ky, 0.074f, 0.024f, 0.0015f, 0.28f, 0.26f, 0.28f, 0.40f, 0.04f, 0.04f, 0.05f, 0.55f);
                ui.text_centered(0.361f, ky + 0.005f, 0.014f, "-", 0.40f, 0.40f, 0.45f);
            }
        }
    }

    // CENTER MEDALLION: Animated Classic Doom Gingerbread Man Portrait!
    draw_gingerbread_face(ui, 0.50f, dy + 0.076f, 0.124f, world);

    // RIGHT WING: Progressive 5-Weapon Friendship Arsenal Cards (Flute -> Candy -> Popper -> Confetti Grenade -> Cream BFG)!
    {
        struct WCard { WeaponSlot slot; const char* tag; char ammo[12]; f32 r, g, b; };
        WCard cards[5] = {
            {WeaponSlot::ChristmasFlute,          "1 FLUTE", "INF", 1.00f, 0.82f, 0.24f},
            {WeaponSlot::CandyThrower,            "2 CANDY", "",    0.98f, 0.22f, 0.30f},
            {WeaponSlot::PartyPopper,             "3 POPPR", "",    1.00f, 0.38f, 0.88f},
            {WeaponSlot::ConfettiGrenadeLauncher, "4 GRNAD", "",    0.26f, 0.96f, 0.72f},
            {WeaponSlot::WhippedCreamLauncher,    "5 CREAM", "",    0.96f, 0.98f, 1.00f},
        };
        std::snprintf(cards[1].ammo, sizeof(cards[1].ammo), "%d", world.ammo_candy);
        std::snprintf(cards[2].ammo, sizeof(cards[2].ammo), "%d", world.ammo_confetti);
        std::snprintf(cards[3].ammo, sizeof(cards[3].ammo), "%d", world.ammo_grenade);
        std::snprintf(cards[4].ammo, sizeof(cards[4].ammo), "%d", world.ammo_cream);

        for (int k = 0; k < 5; ++k) {
            f32 cx = 0.592f + static_cast<f32>(k) * 0.080f;
            f32 cw = 0.075f;
            f32 cy = dy + 0.022f;
            f32 ch = 0.105f;
            bool owned  = world.has_weapon(cards[k].slot);
            bool active = owned && (world.active_weapon == cards[k].slot);
            if (active) {
                ui.box_framed(cx, cy, cw, ch, 0.0035f, 1.0f, 0.84f, 0.24f, 1.0f, 0.42f, 0.08f, 0.12f, 0.96f);
            } else if (owned) {
                ui.box_framed(cx, cy, cw, ch, 0.0020f, 0.44f, 0.38f, 0.28f, 0.80f, 0.07f, 0.05f, 0.06f, 0.86f);
            } else {
                ui.box_framed(cx, cy, cw, ch, 0.0015f, 0.22f, 0.24f, 0.30f, 0.52f, 0.04f, 0.04f, 0.06f, 0.65f);
            }
            f32 dim = owned ? 1.0f : 0.40f;
            ui.text_centered_fit(cx + cw * 0.5f, cy + 0.015f, cw - 0.008f, 0.015f, cards[k].tag, cards[k].r * dim, cards[k].g * dim, cards[k].b * dim);
            ui.text_centered_fit(cx + cw * 0.5f, cy + 0.052f, cw - 0.008f, owned ? 0.030f : 0.016f,
                                 owned ? cards[k].ammo : "LOCK",
                                 owned ? 1.0f : 0.52f, owned ? 1.0f : 0.58f, owned ? 1.0f : 0.68f);
        }
        ui.text_centered_fit(0.790f, dy + 0.129f, 0.39f, 0.012f,
                             (pad_label && pad_label[0]) ? "SWITCH: WHEEL / 1-5 / LB-RB / Y" : "SWITCH WEAPON: SCROLL WHEEL OR KEYS 1-5",
                             0.78f, 0.86f, 0.92f);
    }

    // ==================== 3B. DUKE NUKEM 3D PORTABLE HOLIDAY UTILITY BELT (5 ON-DEMAND SLOTS!) ====================
    if (!ui_state.menu_open && !world.level.is_pacman_secret) {
        const bool touch_ui = (cfg.control_device == ControlDevice::TouchScreen || cfg.touch_hud_overlay);
        const f32 bx0 = touch_ui ? 0.545f : 0.706f;
        const f32 bw  = 0.280f;
        const f32 by0 = 0.776f;
        const f32 bh  = 0.071f;
        ui.box_framed(bx0, by0, bw, bh, 0.0024f, 0.96f, 0.78f, 0.24f, 0.88f, 0.04f, 0.06f, 0.14f, 0.84f);
        const char* bhdr = touch_ui ? "UTILITY BELT (TAP SLOT TO USE!)"
                         : ((pad_label && pad_label[0]) ? "BELT: D-PAD L/R NEXT | DOWN USE"
                                                        : "BELT: [G] NEXT | [F] USE | [H] MILK");
        ui.text_centered_fit(bx0 + bw * 0.5f, by0 + 0.004f, bw - 0.010f, 0.0125f, bhdr, 1.00f, 0.92f, 0.56f);

        struct BCard { BeltSlot slot; const char* tag; char qty[16]; f32 r, g, b; };
        BCard bcards[5] = {
            {BeltSlot::MilkFlask,   "MILK", "", 1.00f, 0.96f, 0.86f},
            {BeltSlot::SpringBoots, "BOOT", "", 0.26f, 1.00f, 0.56f},
            {BeltSlot::TreatJar,    "JAR",  "", 1.00f, 0.84f, 0.24f},
            {BeltSlot::SuperCocoa,  "COCA", "", 0.24f, 0.94f, 1.00f},
            {BeltSlot::TurboClock,  "CLOK", "", 1.00f, 0.56f, 0.18f},
        };
        const u32 m_pct = world.belt_slot_amount(BeltSlot::MilkFlask);
        if (m_pct > 0u) std::snprintf(bcards[0].qty, sizeof(bcards[0].qty), "%u%%", m_pct);
        else            std::snprintf(bcards[0].qty, sizeof(bcards[0].qty), "--");
        for (int k = 1; k < 5; ++k) {
            u32 cnt = world.belt_slot_amount(bcards[k].slot);
            if (cnt > 0u) std::snprintf(bcards[k].qty, sizeof(bcards[k].qty), "X%u", cnt);
            else          std::snprintf(bcards[k].qty, sizeof(bcards[k].qty), "--");
        }

        const f32 pad_x = 0.004f;
        const f32 sw = (bw - pad_x * 6.0f) / 5.0f;
        const f32 sy = by0 + 0.020f;
        const f32 sh = 0.046f;
        for (int k = 0; k < 5; ++k) {
            f32 sx = bx0 + pad_x + static_cast<f32>(k) * (sw + pad_x);
            bool has = world.belt_slot_amount(bcards[k].slot) > 0u;
            bool sel = (world.belt_selected == bcards[k].slot);
            if (sel) {
                ui.box_framed(sx, sy - 0.002f, sw, sh + 0.002f, 0.0028f,
                              1.00f, 0.88f, 0.26f, 1.00f,
                              has ? bcards[k].r * 0.34f : 0.12f,
                              has ? bcards[k].g * 0.34f : 0.12f,
                              has ? bcards[k].b * 0.34f : 0.16f, 0.96f);
            } else if (has) {
                ui.box_framed(sx, sy, sw, sh, 0.0018f, bcards[k].r, bcards[k].g, bcards[k].b, 0.82f, 0.06f, 0.08f, 0.14f, 0.88f);
            } else {
                ui.box_framed(sx, sy, sw, sh, 0.0012f, 0.26f, 0.30f, 0.38f, 0.48f, 0.03f, 0.04f, 0.07f, 0.65f);
            }
            f32 dim = has ? 1.0f : 0.42f;
            ui.text_centered_fit(sx + sw * 0.5f, sy + 0.005f, sw - 0.006f, 0.013f, bcards[k].tag,
                                 bcards[k].r * dim, bcards[k].g * dim, bcards[k].b * dim);
            ui.text_centered_fit(sx + sw * 0.5f, sy + 0.023f, sw - 0.006f, has ? 0.018f : 0.013f, bcards[k].qty,
                                 has ? 1.00f : 0.48f, has ? 1.00f : 0.54f, has ? 0.92f : 0.62f);
        }
    }

    // ==================== 4. TOUCH SCREEN VIRTUAL OVERLAY (WHEN ENABLED) ====================
    if (!ui_state.menu_open && (cfg.control_device == ControlDevice::TouchScreen || cfg.touch_hud_overlay)) {
        ui.box_framed(0.035f, 0.62f, 0.12f, 0.18f, 0.003f, 0.35f, 0.90f, 1.0f, 0.55f, 0.06f, 0.14f, 0.24f, 0.35f);
        ui.text_centered(0.095f, 0.70f, 0.018f, "MOVE", 0.80f, 0.96f, 1.0f, 0.85f);

        ui.box_framed(0.845f, 0.62f, 0.12f, 0.10f, 0.003f, 1.0f, 0.28f, 0.32f, 0.65f, 0.45f, 0.06f, 0.10f, 0.42f);
        ui.text_centered(0.905f, 0.66f, 0.020f, "FIRE", 1.0f, 0.95f, 0.90f, 0.90f);

        ui.box_framed(0.845f, 0.735f, 0.12f, 0.075f, 0.003f, 1.0f, 0.82f, 0.24f, 0.65f, 0.20f, 0.16f, 0.04f, 0.42f);
        ui.text_centered(0.905f, 0.762f, 0.018f, "JUMP", 1.0f, 0.96f, 0.82f, 0.90f);
    }

    // ==================== 4B. CLASSIC DOOM EXPLORED-ONLY AUTOMAP OVERLAY ('M' TOGGLE) ====================
    if (world.automap_open && !ui_state.menu_open && is_6dof && !world.level.is_pacman_secret) {
        // 6DoF Per-Deck Slice Automap + 4-Deck Vertical Stack [D4][D3][D2][D1]!
        const f32 mx0 = 0.695f, my0 = 0.074f, mw = 0.288f, mh = 0.420f;
        int pcx = 0, pcy = 0, pcz = 0;
        LevelData::dof6_cell_of(world.dof6.pos, pcx, pcy, pcz);
        (void)pcx; (void)pcz;
        const Vec3 dcol = dof6_deck_color(pcy);
        ui.box_framed(mx0, my0, mw, mh, 0.003f, dcol.x, dcol.y, dcol.z, 0.96f, 0.02f, 0.04f, 0.09f, 0.92f);
        std::snprintf(buf, sizeof(buf), "DECK %d/4 MAP [M]", pcy + 1);
        ui.text_centered_fit(mx0 + mw * 0.5f, my0 + 0.010f, mw - 0.016f, 0.016f, buf,
                             clamp_val(dcol.x + 0.20f, 0.3f, 1.0f),
                             clamp_val(dcol.y + 0.20f, 0.3f, 1.0f),
                             clamp_val(dcol.z + 0.20f, 0.3f, 1.0f));

        constexpr int kNX = LevelData::kDof6X, kNY = LevelData::kDof6Y, kNZ = LevelData::kDof6Z;
        const f32 stack_w = 0.038f;
        const f32 stack_x = mx0 + mw - 0.012f - stack_w;
        const f32 area_x  = mx0 + 0.012f, area_y = my0 + 0.038f;
        const f32 area_w  = stack_x - area_x - 0.012f, area_h = mh - 0.070f;
        const f32 asp     = max_val(aspect, 0.5f);
        const f32 ch      = min_val(area_h / static_cast<f32>(kNZ), (area_w / static_cast<f32>(kNX)) * asp);
        const f32 cw      = ch / asp;
        const f32 gx0     = area_x + (area_w - cw * static_cast<f32>(kNX)) * 0.5f;
        const f32 gy0     = area_y + (area_h - ch * static_cast<f32>(kNZ)) * 0.5f;
        ui.quad(gx0 - 0.003f, gy0 - 0.003f, cw * kNX + 0.006f, ch * kNZ + 0.006f, 0.01f, 0.02f, 0.05f, 0.85f);

        auto cell_exp = [&](int x, int y, int z) -> u8 {
            if (!LevelData::dof6_in_bounds(x, y, z)) return 0u;
            int i = LevelData::dof6_idx(x, y, z);
            return world.level.dof6_open[i] ? world.dof6_explored[i] : 0u;
        };
        const f32 gap_y = 0.0022f, gap_x = gap_y / asp;

        // Pass 1: Faintly ghosted explored open cells on adjacent decks (pcy - 1, pcy + 1).
        for (int dy : {-1, 1}) {
            int ny = pcy + dy;
            if (ny < 0 || ny >= kNY) continue;
            Vec3 gc = dof6_deck_color(ny);
            for (int z = 0; z < kNZ; ++z) {
                for (int x = 0; x < kNX; ++x) {
                    if (cell_exp(x, ny, z) == 0u || cell_exp(x, pcy, z) > 0u) continue;
                    f32 sx = gx0 + static_cast<f32>(x) * cw + gap_x * 1.4f;
                    f32 sy = gy0 + static_cast<f32>(z) * ch + gap_y * 1.4f;
                    ui.quad(sx, sy, cw - gap_x * 2.8f, ch - gap_y * 2.8f, gc.x, gc.y, gc.z, 0.16f);
                }
            }
        }
        // Pass 2: Bright explored open cells on current deck (connect seamlessly across open neighbors).
        for (int z = 0; z < kNZ; ++z) {
            for (int x = 0; x < kNX; ++x) {
                u8 ev = cell_exp(x, pcy, z);
                if (ev == 0u) continue;
                f32 a  = (ev >= 2u) ? 0.62f : 0.36f;
                f32 sx = gx0 + static_cast<f32>(x) * cw;
                f32 sy = gy0 + static_cast<f32>(z) * ch;
                f32 lx = cell_exp(x - 1, pcy, z) ? 0.0f : gap_x;
                f32 rx = cell_exp(x + 1, pcy, z) ? 0.0f : gap_x;
                f32 ty = cell_exp(x, pcy, z - 1) ? 0.0f : gap_y;
                f32 by = cell_exp(x, pcy, z + 1) ? 0.0f : gap_y;
                ui.quad(sx + lx, sy + ty, cw - lx - rx, ch - ty - by, dcol.x * 0.78f, dcol.y * 0.78f, dcol.z * 0.78f, a);
                // Pass 3: UP (emerald ^) and DOWN (amber v) vertical shaft indicators!
                bool has_up = (pcy + 1 < kNY) && world.level.dof6_open[LevelData::dof6_idx(x, pcy + 1, z)] != 0u;
                bool has_dn = (pcy > 0)       && world.level.dof6_open[LevelData::dof6_idx(x, pcy - 1, z)] != 0u;
                f32 mcx = sx + cw * 0.5f, mcy = sy + ch * 0.5f;
                f32 tw = cw * (has_up && has_dn ? 0.20f : 0.28f);
                f32 th = ch * 0.24f;
                if (has_up) {
                    f32 ux = mcx - (has_dn ? cw * 0.20f : 0.0f);
                    ui.tri(ux, mcy - th, ux - tw, mcy + th * 0.8f, ux + tw, mcy + th * 0.8f, 0.18f, 1.00f, 0.66f, 0.98f);
                }
                if (has_dn) {
                    f32 dx = mcx + (has_up ? cw * 0.20f : 0.0f);
                    ui.tri(dx, mcy + th, dx - tw, mcy - th * 0.8f, dx + tw, mcy - th * 0.8f, 1.00f, 0.56f, 0.14f, 0.98f);
                }
            }
        }
        // Pass 4: Discovered locked door bars on current deck (and remember closed-door decks for stack dots).
        bool deck_has_door[kNY] = {};
        Vec3 deck_door_col[kNY]{};
        for (std::size_t d = 0; d < world.level.locked_doors.size() && d < world.door_open_t.size(); ++d) {
            if (world.door_open_t[d] >= 0.72f) continue;
            const auto& ld = world.level.locked_doors[d];
            Vec3 dc = (ld.closed_box.min + ld.closed_box.max) * 0.5f;
            int dx = 0, dy = 0, dz = 0;
            LevelData::dof6_cell_of(dc, dx, dy, dz);
            bool seen = cell_exp(dx, dy, dz) > 0u || cell_exp(dx - 1, dy, dz) > 0u ||
                        cell_exp(dx + 1, dy, dz) > 0u || cell_exp(dx, dy, dz - 1) > 0u ||
                        cell_exp(dx, dy, dz + 1) > 0u;
            if (!seen) continue;
            Vec3 kc = key_color_rgb(ld.color);
            deck_has_door[dy] = true;
            deck_door_col[dy] = kc;
            if (dy != pcy) continue;
            bool z_thin = (ld.closed_box.max.x - ld.closed_box.min.x) > (ld.closed_box.max.z - ld.closed_box.min.z);
            f32 sx = gx0 + static_cast<f32>(dx) * cw;
            f32 sy = gy0 + static_cast<f32>(dz) * ch;
            if (z_thin) ui.quad(sx + gap_x, sy + ch * 0.36f, cw - gap_x * 2.0f, ch * 0.28f, kc.x, kc.y, kc.z, 1.0f);
            else        ui.quad(sx + cw * 0.36f, sy + gap_y, cw * 0.28f, ch - gap_y * 2.0f, kc.x, kc.y, kc.z, 1.0f);
        }
        // Pass 5: Guide Pulse breadcrumb dots on current deck (only while pulse active!).
        auto to_d6 = [&](f32 wx, f32 wz, f32& ox, f32& oy) {
            f32 fx = clamp_val(wx / LevelData::kDof6Cell + 3.5f, 0.0f, static_cast<f32>(kNX));
            f32 fz = clamp_val(wz / LevelData::kDof6Cell + 5.5f, 0.0f, static_cast<f32>(kNZ));
            ox = gx0 + fx * cw;
            oy = gy0 + fz * ch;
        };
        if (world.guide_pulse_timer > 0.0f && world.guide_path.size() >= 2u) {
            f32 fade = clamp_val(world.guide_pulse_timer / 1.5f, 0.0f, 1.0f);
            for (std::size_t i = 1u; i < world.guide_path.size(); ++i) {
                int wx = 0, wy = 0, wz = 0;
                LevelData::dof6_cell_of(world.guide_path[i], wx, wy, wz);
                (void)wx; (void)wz;
                if (wy != pcy) continue;
                f32 bx, by;
                to_d6(world.guide_path[i].x, world.guide_path[i].z, bx, by);
                ui.dot(bx, by, 0.0046f, world.guide_color.x, world.guide_color.y, world.guide_color.z, fade * 0.95f);
            }
        }
        // Pass 6: Player position & facing indicator!
        Vec3 pfwd = world.curr_cam_rot.forward();
        f32 px, py, fx, fy;
        to_d6(world.dof6.pos.x, world.dof6.pos.z, px, py);
        to_d6(world.dof6.pos.x + pfwd.x * 14.0f, world.dof6.pos.z + pfwd.z * 14.0f, fx, fy);
        ui.dot(fx, fy, 0.0046f, 1.0f, 0.96f, 0.30f, 1.0f);
        ui.dot(px, py, 0.0076f, 1.0f, 1.0f, 1.0f, 1.0f);

        // Pass 7: 4-Deck vertical stack [D4][D3][D2][D1] on the right edge!
        const f32 pill_h = 0.044f, pill_gap = 0.012f;
        const f32 stack_h = pill_h * 4.0f + pill_gap * 3.0f;
        const f32 stack_y0 = area_y + (area_h - stack_h) * 0.5f;
        for (int row = 0; row < kNY; ++row) {
            int d = (kNY - 1) - row;  // Top = D4 (y=3), bottom = D1 (y=0)
            f32 py0 = stack_y0 + static_cast<f32>(row) * (pill_h + pill_gap);
            Vec3 sc = dof6_deck_color(d);
            bool cur = (d == pcy);
            ui.box_framed(stack_x, py0, stack_w, pill_h, cur ? 0.0026f : 0.0014f,
                          cur ? 1.0f : sc.x * 0.65f, cur ? 1.0f : sc.y * 0.65f, cur ? 1.0f : sc.z * 0.65f, cur ? 1.0f : 0.65f,
                          sc.x * (cur ? 0.62f : 0.20f), sc.y * (cur ? 0.62f : 0.20f), sc.z * (cur ? 0.62f : 0.20f), cur ? 0.95f : 0.72f);
            char dlbl[4];
            std::snprintf(dlbl, sizeof(dlbl), "D%d", d + 1);
            ui.text_centered_fit(stack_x + stack_w * 0.5f, py0 + pill_h * 0.30f, stack_w - 0.006f, 0.015f, dlbl,
                                 cur ? 1.0f : 0.78f, cur ? 1.0f : 0.84f, cur ? 1.0f : 0.90f);
            if (deck_has_door[d]) {
                ui.dot(stack_x + 0.005f, py0 + 0.008f, 0.0038f, deck_door_col[d].x, deck_door_col[d].y, deck_door_col[d].z, 0.98f);
            }
            if (world.guide_pulse_timer > 0.0f && world.guide_has_goal && world.guide_goal_deck == d) {
                f32 pulse = 0.55f + 0.45f * (0.5f + 0.5f * std::sin(world.sim_time * 10.0f));
                ui.dot(stack_x + stack_w - 0.005f, py0 + pill_h - 0.008f, 0.0048f,
                       world.guide_color.x, world.guide_color.y, world.guide_color.z, pulse);
            }
        }
        ui.text_centered_fit(mx0 + mw * 0.5f, my0 + mh - 0.022f, mw - 0.016f, 0.0115f,
                             has_real_pad ? "^:UP V:DN DPAD:GUIDE LB+RB:LVL" : "^:UP V:DN [P]:GUIDE [R]:LVL",
                             0.78f, 0.90f, 1.0f);
    } else if (world.automap_open && !ui_state.menu_open) {
        const f32 mx0 = 0.695f, my0 = 0.074f, mw = 0.288f, mh = 0.420f;
        ui.box_framed(mx0, my0, mw, mh, 0.003f, 0.96f, 0.76f, 0.22f, 0.95f, 0.02f, 0.04f, 0.09f, 0.90f);
        ui.text_centered(mx0 + mw * 0.5f, my0 + 0.010f, 0.016f,
                         world.level.is_pacman_secret ? "PAC-LAND MAP [M]" : "DOOM AUTOMAP [M]",
                         1.0f, 0.88f, 0.36f);

        const f32 min_x = world.map_min_x, max_x = world.map_max_x;
        const f32 min_z = world.map_min_z, max_z = world.map_max_z;
        const f32 ix0 = mx0 + 0.012f, iy0 = my0 + 0.038f, iw = mw - 0.024f, ih = mh - 0.068f;
        auto to_map = [&](f32 wx, f32 wz, f32& sx, f32& sy) {
            sx = ix0 + clamp_val((wx - min_x) / max_val(max_x - min_x, 1.0f), 0.0f, 1.0f) * iw;
            sy = iy0 + clamp_val((wz - min_z) / max_val(max_z - min_z, 1.0f), 0.0f, 1.0f) * ih;
        };

        // Subtle charted-territory highlight (coalesced horizontal runs -> crisp fog-of-war silhouette!)
        if (!world.level.is_pacman_secret) {
            const int dim = GameWorld::kMapFogDim;
            const f32 cw = iw / static_cast<f32>(dim);
            const f32 ch = ih / static_cast<f32>(dim);
            for (int gz = 0; gz < dim; ++gz) {
                int gx = 0;
                while (gx < dim) {
                    if (!world.map_explored[gz * dim + gx]) { ++gx; continue; }
                    int gx0 = gx;
                    while (gx + 1 < dim && world.map_explored[gz * dim + gx + 1]) ++gx;
                    ui.quad(ix0 + static_cast<f32>(gx0) * cw, iy0 + static_cast<f32>(gz) * ch,
                            static_cast<f32>(gx - gx0 + 1) * cw, ch, 0.09f, 0.18f, 0.30f, 0.72f);
                    ++gx;
                }
            }
        }

        // Draw walls, maze partitions & buildings ONLY inside explored areas (long walls split into 10m chunks so fog clips cleanly!)
        for (const auto& b : world.level.colliders) {
            f32 bh = b.max.y - b.min.y;
            if (bh < 2.2f || (!is_6dof && b.min.y > 7.5f) ||
                (b.max.x - b.min.x > 220.0f && b.max.z - b.min.z > 220.0f)) continue;
            f32 dx = b.max.x - b.min.x, dz = b.max.z - b.min.z;
            int sx_n = (!world.level.is_pacman_secret && dx > 12.0f) ? clamp_val(static_cast<int>(dx / 10.0f), 2, 16) : 1;
            int sz_n = (!world.level.is_pacman_secret && dz > 12.0f) ? clamp_val(static_cast<int>(dz / 10.0f), 2, 16) : 1;
            for (int iz = 0; iz < sz_n; ++iz) {
                f32 wz0 = b.min.z + dz * (static_cast<f32>(iz)     / static_cast<f32>(sz_n));
                f32 wz1 = b.min.z + dz * (static_cast<f32>(iz + 1) / static_cast<f32>(sz_n));
                for (int ix = 0; ix < sx_n; ++ix) {
                    f32 wx0 = b.min.x + dx * (static_cast<f32>(ix)     / static_cast<f32>(sx_n));
                    f32 wx1 = b.min.x + dx * (static_cast<f32>(ix + 1) / static_cast<f32>(sx_n));
                    if (!world.is_automap_box_explored(wx0, wz0, wx1, wz1)) continue;
                    f32 x0, y0, x1, y1;
                    to_map(wx0, wz0, x0, y0);
                    to_map(wx1, wz1, x1, y1);
                    ui.quad(x0, y0, max_val(x1 - x0, 0.0022f), max_val(y1 - y0, 0.0022f), 0.36f, 0.72f, 0.96f, 0.76f);
                }
            }
        }
        // Locked Holiday Doors (color bars appear ONLY once discovered in explored territory!)
        for (std::size_t d = 0; d < world.level.locked_doors.size() && d < world.door_open_t.size(); ++d) {
            if (world.door_open_t[d] >= 0.72f) continue;
            const auto& ld = world.level.locked_doors[d];
            if (!world.is_automap_box_explored(ld.closed_box.min.x, ld.closed_box.min.z, ld.closed_box.max.x, ld.closed_box.max.z)) continue;
            Vec3 col = key_color_rgb(ld.color);
            f32 x0, y0, x1, y1;
            to_map(ld.closed_box.min.x, ld.closed_box.min.z, x0, y0);
            to_map(ld.closed_box.max.x, ld.closed_box.max.z, x1, y1);
            ui.quad(x0 - 0.002f, y0 - 0.002f, max_val(x1 - x0, 0.006f) + 0.004f, max_val(y1 - y0, 0.006f) + 0.004f, col.x, col.y, col.z, 1.0f);
        }
        // Discovered Doom Swirling Teleporter Pads (ONLY inside explored territory!)
        for (const auto& tp : world.level.teleporters) {
            if (world.is_automap_explored(tp.src_pos.x, tp.src_pos.z)) {
                f32 tx, ty;
                to_map(tp.src_pos.x, tp.src_pos.z, tx, ty);
                ui.dot(tx, ty, 0.0072f, 0.18f, 1.00f, 0.62f, 1.0f);
                ui.dot(tx, ty, 0.0036f, 0.98f, 0.92f, 0.34f, 1.0f);
            }
            if (world.is_automap_explored(tp.dst_pos.x, tp.dst_pos.z)) {
                f32 tx, ty;
                to_map(tp.dst_pos.x, tp.dst_pos.z, tx, ty);
                ui.dot(tx, ty, 0.0072f, 0.20f, 0.94f, 1.00f, 1.0f);
                ui.dot(tx, ty, 0.0036f, 0.98f, 0.92f, 0.34f, 1.0f);
            }
        }
        // Discovered Bubble-Blower Jetpacks & Interactive Party Stations (ONLY inside explored territory; uncollected Keys stay hidden — no spoilers!)
        for (const auto& pk : world.pickups) {
            if (!pk.active || pk.kind != PickupKind::BubbleJetpack) continue;
            if (!world.is_automap_explored(pk.base_pos.x, pk.base_pos.z)) continue;
            f32 jx, jy;
            to_map(pk.base_pos.x, pk.base_pos.z, jx, jy);
            ui.dot(jx, jy, 0.0075f, 0.96f, 0.32f, 0.94f, 1.0f);
            ui.dot(jx, jy, 0.0040f, 0.22f, 0.96f, 1.00f, 1.0f);
        }
        for (const auto& sp : world.level.special_props) {
            if (!world.is_automap_explored(sp.pos.x, sp.pos.z)) continue;
            f32 sx, sy;
            to_map(sp.pos.x, sp.pos.z, sx, sy);
            if (sp.kind == SpecialPropKind::ElfDjBooth) {
                ui.dot(sx, sy, 0.0068f, 1.00f, 0.22f, 0.88f, 0.96f);
                ui.dot(sx, sy, 0.0032f, 1.00f, 0.90f, 0.24f, 1.00f);
            } else if (sp.kind == SpecialPropKind::PinataStarSwitch) {
                if (!world.pinata_used_in_level) {
                    ui.dot(sx, sy, 0.0080f, 1.00f, 0.16f, 0.66f, 1.00f);
                    ui.dot(sx, sy, 0.0042f, 1.00f, 0.92f, 0.18f, 1.00f);
                }
            } else if (sp.kind == SpecialPropKind::HallucinationPlant) {
                ui.dot(sx, sy, 0.0062f, 0.24f, 1.00f, 0.42f, 0.95f);
            } else {
                ui.dot(sx, sy, 0.0052f, 0.24f, 0.90f, 1.00f, 0.92f);
            }
        }
        // Pac-Man Ultra-Secret Candy Dots & Live Chaser Radar OR Discovered Campaign Goal Star!
        if (world.level.is_pacman_secret) {
            for (const auto& c : world.pac_candies) {
                if (!c.active) continue;
                f32 cx, cy;
                to_map(c.pos.x, c.pos.z, cx, cy);
                if (c.power) ui.dot(cx, cy, 0.0075f, 1.00f, 0.28f, 0.96f, 1.0f);
                else         ui.dot(cx, cy, 0.0036f, 1.00f, 0.92f, 0.24f, 0.95f);
            }
            static constexpr f32 kGhostRgb[4][3] = {
                {1.00f, 0.16f, 0.22f},  // Blinky Red
                {1.00f, 0.54f, 0.86f},  // Pinky Pink
                {0.18f, 0.94f, 1.00f},  // Inky Cyan
                {1.00f, 0.64f, 0.14f},  // Clyde Orange
            };
            const bool ghosts_scared = (world.invincible_timer > 0.0f && world.super_cocoa_timer > 0.0f);
            for (std::size_t gi = 0; gi < world.targets.size(); ++gi) {
                const auto& ch = world.targets[gi];
                f32 tx, ty;
                to_map(ch.pos.x, ch.pos.z, tx, ty);
                if (ch.state_timer > 0.0f || ghosts_scared) {
                    ui.dot(tx, ty, 0.0070f, 0.22f, 0.52f, 1.00f, 0.96f);
                } else {
                    const f32* gc = kGhostRgb[gi & 3u];
                    ui.dot(tx, ty, 0.0078f, gc[0], gc[1], gc[2], 1.00f);
                }
            }
        } else {
            Vec3 goal = world.level.has_exit ? world.level.exit_pos : world.level.map_piece_pos;
            if (world.is_automap_explored(goal.x, goal.z)) {
                f32 gx, gy;
                to_map(goal.x, goal.z, gx, gy);
                ui.dot(gx, gy, 0.009f, 0.25f, 1.0f, 0.55f, 1.0f);
            }
        }
        // Player Position + Facing Direction Dot!
        Vec3 ppos = is_6dof ? world.dof6.pos : world.fps.pos;
        Vec3 pfwd = world.curr_cam_rot.forward();
        f32 px, py, fx, fy;
        to_map(ppos.x, ppos.z, px, py);
        to_map(ppos.x + pfwd.x * 14.0f, ppos.z + pfwd.z * 14.0f, fx, fy);
        ui.dot(fx, fy, 0.0045f, 1.0f, 0.96f, 0.30f, 1.0f);
        ui.dot(px, py, 0.0080f, 1.0f, 1.0f, 1.0f, 1.0f);
        ui.text_centered_fit(mx0 + mw * 0.5f, my0 + mh - 0.022f, mw - 0.016f, 0.012f,
                             world.level.is_pacman_secret ? "WHT:YOU | YEL:CANDY | RED:CHASERS | PNK:POW" : "WHT:YOU | FOG:UNEXPLORED | BARS:DOORS",
                             0.78f, 0.90f, 1.0f);
    }

    // ==================== 4C. LIVE 16-PLAYER PARTYMATCH SCOREBOARD & "EVERYONE WINS!" PODIUM ====================
    if (world.party.role != PartyRole::Off && (world.scoreboard_open || world.party.round_over) && !ui_state.menu_open) {
        ui.box_framed(0.14f, 0.085f, 0.72f, 0.720f, 0.005f, 1.00f, 0.84f, 0.24f, 0.98f, 0.04f, 0.07f, 0.16f, 0.92f);
        ui.quad(0.14f, 0.085f, 0.72f, 0.068f, 0.48f, 0.06f, 0.14f, 0.96f);
        if (world.party.round_over) {
            ui.text_script_centered_fit(0.50f, 0.097f, 0.68f, 0.030f, "Everyone Wins! PartyMatch Podium!", 1.0f, 0.94f, 0.62f, 1.0f, true);
        } else {
            const char* rlbl = (world.party.role == PartyRole::Host) ? "HOSTING 16P PARTYMATCH" : "CONNECTED TO PARTYMATCH";
            ui.text_centered_fit(0.50f, 0.106f, 0.68f, 0.023f, rlbl, 1.0f, 0.95f, 0.72f);
        }

        // Gather & sort active players by Friend Points descending!
        u8 order[kMaxPartyPlayers];
        u32 nact = 0;
        for (u32 i = 0; i < kMaxPartyPlayers; ++i) {
            if (world.party.players[i].active) order[nact++] = static_cast<u8>(i);
        }
        for (u32 a = 0; a < nact; ++a) {
            for (u32 b = a + 1; b < nact; ++b) {
                if (world.party.players[order[b]].friend_pts > world.party.players[order[a]].friend_pts) {
                    u8 tmp = order[a]; order[a] = order[b]; order[b] = tmp;
                }
            }
        }

        ui.text_fit(0.165f, 0.164f, 0.67f, 0.015f, "RANK   PLAYER                   TYPE    STATE          FRIEND PTS", 0.98f, 0.86f, 0.34f);
        ui.quad(0.16f, 0.186f, 0.68f, 0.002f, 0.96f, 0.78f, 0.24f, 0.70f);

        const u32 max_show = min_val(nact, 16u);
        const f32 rh = 0.032f;
        for (u32 k = 0; k < max_show; ++k) {
            const PartyPlayer& pl = world.party.players[order[k]];
            f32 ry = 0.194f + static_cast<f32>(k) * rh;
            bool is_me = (pl.id == world.party.local_id);
            ui.quad(0.16f, ry, 0.68f, rh - 0.003f,
                    is_me ? 0.16f : 0.07f, is_me ? 0.28f : 0.11f, is_me ? 0.42f : 0.22f, is_me ? 0.86f : 0.56f);
            const char* st_str = (pl.state == PartyPlayerState::LaughingTag) ? "LAUGHING!"
                               : (pl.state == PartyPlayerState::CheerSquad)  ? "CHEER SQUAD" : "COMPETING";
            std::snprintf(buf, sizeof(buf), "#%-2u    %-16s         %-5s   %-11s    %u PTS",
                          k + 1u, pl.name, pl.is_bot ? "BOT" : (is_me ? "YOU" : "HUMAN"),
                          st_str, static_cast<unsigned>(pl.friend_pts));
            f32 tr = (k == 0) ? 1.0f : (is_me ? 0.42f : 0.90f);
            f32 tg = (k == 0) ? 0.90f : (is_me ? 1.00f : 0.95f);
            f32 tb = (k == 0) ? 0.30f : (is_me ? 0.68f : 1.00f);
            ui.text_fit(0.168f, ry + 0.007f, 0.66f, 0.016f, buf, tr, tg, tb);
        }

        // Bottom Network Telemetry & Public STUN Share Bar!
        ui.quad(0.14f, 0.735f, 0.72f, 0.070f, 0.03f, 0.05f, 0.12f, 0.95f);
        if (world.party.round_over) {
            std::snprintf(buf, sizeof(buf), "NEXT ROUND STARTING IN %.0FS...  |  YOUR PUBLIC IP: %s",
                          max_val(0.0f, world.party.round_end_cd), world.party.public_str);
            ui.text_centered_fit(0.50f, 0.752f, 0.68f, 0.017f, buf, 0.36f, 1.00f, 0.64f);
        } else {
            std::snprintf(buf, sizeof(buf), "INTERNET IP (STUN): %s  |  UDP %u  |  %uHZ  |  IN %.1f / OUT %.1f KB/S  |  LOSS %.0f%%",
                          world.party.public_str, static_cast<unsigned>(cfg.udp_port), world.party.stats.send_hz,
                          world.party.stats.kbps_in, world.party.stats.kbps_out, world.party.stats.packet_loss * 100.0f);
            ui.text_centered_fit(0.50f, 0.750f, 0.69f, 0.015f, buf, 0.44f, 0.94f, 1.00f);
            ui.text_centered_fit(0.50f, 0.778f, 0.69f, 0.013f,
                                 "SHARE YOUR STUN IP WITH FRIENDS TO PLAY OVER THE INTERNET (OR SAME WI-FI VIA LAN BROWSER)!",
                                 0.86f, 0.92f, 0.98f);
        }
    }

    // ==================== 5. INTERACTIVE PROCEDURAL CONFIG MENU (ESC / F10) ====================
    if (!ui_state.menu_open) return;

    // Dim backdrop so frosted Christmas menu pops cleanly!
    ui.quad(0.0f, 0.0f, 1.0f, 1.0f, 0.02f, 0.04f, 0.10f, 0.72f);

    // Frosted Polar-Navy Menu Window with Crimson & Gold Christmas Frame!
    ui.box_framed(0.16f, 0.10f, 0.68f, 0.79f, 0.006f, 0.96f, 0.76f, 0.22f, 1.0f, 0.05f, 0.09f, 0.18f, 0.96f);
    ui.quad(0.16f, 0.10f, 0.68f, 0.075f, 0.56f, 0.06f, 0.12f, 0.96f);
    ui.quad(0.16f, 0.175f, 0.68f, 0.004f, 0.96f, 0.76f, 0.22f, 1.0f);

    const char* title = (ui_state.page == MenuPage::Main)       ? "Christmas Dreams - Config"
                      : (ui_state.page == MenuPage::Controls)   ? "Controls - Keys, Gamepad & Touch"
                      : (ui_state.page == MenuPage::PartyMatch) ? "PartyMatch - 16P Arena Setup"
                                                                : "Advanced - Sound, Video & C64 FX";
    ui.text_script_centered(0.50f, 0.120f, 0.030f, title, 1.0f, 0.94f, 0.72f, 1.0f, true);

    char rows[22][96];
    i32 count = page_item_count(ui_state.page);

    if (ui_state.page == MenuPage::Main) {
        const u32 allowed_max = cfg.dev_mode_unlocked ? 10u : clamp_val(cfg.max_unlocked_level, 1u, 10u);
        std::snprintf(rows[0],  sizeof(rows[0]),  "RESUME CHRISTMAS DREAMS");
        std::snprintf(rows[1],  sizeof(rows[1]),  "1. DIFFICULTY LEVEL : < %s >", difficulty_label(cfg.difficulty));
        const u32 sel_lv = min_val(cfg.active_level, allowed_max);
        char rch = (sel_lv >= 1u && sel_lv <= 10u) ? cfg.level_ranks[sel_lv - 1u] : '-';
        if (rch == 'S' || rch == 'A' || rch == 'B' || rch == 'C') {
            std::snprintf(rows[2], sizeof(rows[2]), "PLAY LEVEL (%u/10)  : < %s [%c] >",
                          allowed_max, level_name_short(sel_lv), rch);
        } else {
            std::snprintf(rows[2], sizeof(rows[2]), "PLAY LEVEL (%u/10)  : < %s >",
                          allowed_max, level_name_short(sel_lv));
        }
        std::snprintf(rows[3],  sizeof(rows[3]),  "2. CONTROLS (KEYBINDS / CONTROLLER / TOUCH) ->");
        std::snprintf(rows[4],  sizeof(rows[4]),  "3. ADVANCED OPTIONS (SOUND / VIDEO / C64 FX) ->");
        std::snprintf(rows[5],  sizeof(rows[5]),  "4. PARTYMATCH SETUP (16P LAN + INTERNET) ->");
        std::snprintf(rows[6],  sizeof(rows[6]),  "5. WATCH OPENING BACKSTORY ->");
        std::snprintf(rows[7],  sizeof(rows[7]),  (cfg.dev_mode_unlocked || cfg.campaign_completed)
                                                      ? "6. WATCH CARTOON ENDING VIDEO ->"
                                                      : "6. CARTOON ENDING VIDEO [LOCKED - BEAT L10]");
        if (ui_state.typing_field == 4) {
            char stars[20];
            std::size_t n = min_val(std::strlen(ui_state.edit_buf), static_cast<std::size_t>(16));
            for (std::size_t k = 0; k < n; ++k) stars[k] = '*';
            stars[n] = '\0';
            std::snprintf(rows[8], sizeof(rows[8]), "7. DEV PASSWORD     : [ %s_ ] (ENTER)", stars);
        } else {
            std::snprintf(rows[8], sizeof(rows[8]), "7. DEV MODE         : [ %s ]",
                          cfg.dev_mode_unlocked ? "UNLOCKED! (ALL 10 LEVELS)" : "LOCKED (ENTER PASSWORD)");
        }
        std::snprintf(rows[9],  sizeof(rows[9]),  "8. RUN BENCHMARK    : 60S");
        std::snprintf(rows[10], sizeof(rows[10]), "SAVE SETTINGS TO CONFIG.INI");
        std::snprintf(rows[11], sizeof(rows[11]), "QUIT TO DESKTOP");
    } else if (ui_state.page == MenuPage::PartyMatch) {
        std::snprintf(rows[0],  sizeof(rows[0]),  "PARTYMATCH MODE     : < %s >",
                      cfg.dm_mode == DeathmatchMode::TimedJoyTag ? "TIMED JOY-TAG (DEFAULT)" : "LAST SERIOUS COOKIE");
        std::snprintf(rows[1],  sizeof(rows[1]),  "PARTYMATCH ARENA    : < %s >", level_name_short(cfg.pm_arena_level));
        std::snprintf(rows[2],  sizeof(rows[2]),  "MAX PLAYERS         : < %u PLAYERS >", cfg.dm_max_players);
        std::snprintf(rows[3],  sizeof(rows[3]),  "AI GINGERBREAD BOTS : < %u BOTS >", cfg.pm_bot_count);
        std::snprintf(rows[4],  sizeof(rows[4]),  "MATCH TIME LIMIT    : < %u MIN >", cfg.dm_time_limit_sec / 60u);
        std::snprintf(rows[5],  sizeof(rows[5]),  "BONUS PICKUP RULES  : < %s >", pickup_rule_label(cfg.pm_pickup_rules));
        std::snprintf(rows[6],  sizeof(rows[6]),  "SLOW-NET PROFILE    : < %s >",
                      cfg.net_profile == NetProfile::SlowNet20Hz ? "SLOW-NET 20HZ (<6.5KB/S)"
                      : (cfg.net_profile == NetProfile::Normal30Hz ? "NORMAL 30HZ" : "AUTO ADAPTIVE"));
        std::snprintf(rows[7],  sizeof(rows[7]),  "UDP PORT            : < %u >", static_cast<unsigned>(cfg.udp_port));
        if (ui_state.typing_field == 3) {
            std::snprintf(rows[8], sizeof(rows[8]), "JOIN IP:PORT        : [ %s_ ] (TYPE + ENTER)", ui_state.edit_buf);
        } else {
            std::snprintf(rows[8], sizeof(rows[8]), "JOIN IP:PORT        : [ %s ] (ENTER TO EDIT)", cfg.pm_join_addr);
        }
        std::snprintf(rows[9],  sizeof(rows[9]),  ">>> HOST 16P PARTYMATCH (LAN + INTERNET) <<<");
        std::snprintf(rows[10], sizeof(rows[10]), ">>> JOIN IP:PORT (INTERNET NAT-PUNCH / DIRECT) <<<");
        if (!world.party.lan_servers.empty()) {
            char lan_ip[32];
            format_net_addr(world.party.lan_servers[0].addr, lan_ip, sizeof(lan_ip));
            std::snprintf(rows[11], sizeof(rows[11]), ">>> JOIN LAN: %s (%u/%uP %s) <<<",
                          lan_ip, static_cast<unsigned>(world.party.lan_servers[0].player_count),
                          static_cast<unsigned>(world.party.lan_servers[0].max_players),
                          level_name_short(world.party.lan_servers[0].arena_level));
        } else {
            std::snprintf(rows[11], sizeof(rows[11]), "REFRESH LAN SERVERS & PUBLIC STUN IP (0 LAN FOUND)");
        }
        std::snprintf(rows[12], sizeof(rows[12]), world.party.role != PartyRole::Off
                                                      ? "LEAVE ACTIVE PARTYMATCH (RETURN TO CAMPAIGN)"
                                                      : "RETURN TO SOLO CAMPAIGN");
        std::snprintf(rows[13], sizeof(rows[13]), "<- BACK TO MAIN MENU");
    } else if (ui_state.page == MenuPage::Controls) {
        const char* prof_lbl = (cfg.control_device == ControlDevice::KeyboardMouse && has_real_pad)
                                   ? "KEYBOARD + PAD (AUTO)"
                                   : control_device_label(cfg.control_device);
        std::snprintf(rows[0],  sizeof(rows[0]),  "CONTROL PROFILE     : < %s >", prof_lbl);
        std::snprintf(rows[1],  sizeof(rows[1]),  "TOUCH HUD OVERLAY   : < %s >", cfg.touch_hud_overlay ? "ON" : "OFF");
        std::snprintf(rows[2],  sizeof(rows[2]),  "MOUSE SENSITIVITY   : < %.2fX >", cfg.mouse_sens_fps / 0.0022f);
        std::snprintf(rows[3],  sizeof(rows[3]),  "MOVE STICK SENS     : < %.2fX >", cfg.gamepad_move_sens);
        std::snprintf(rows[4],  sizeof(rows[4]),  "AIM STICK SENS      : < %.2fX >", cfg.gamepad_aim_sens);
        std::snprintf(rows[5],  sizeof(rows[5]),  "INVERT PITCH        : < %s >", cfg.invert_pitch_fps ? "ON" : "OFF");
        std::snprintf(rows[6],  sizeof(rows[6]),  "6DOF HORIZON ASSIST : < %s >",
                      cfg.dof6_horizon_assist == HorizonAssist::Off ? "OFF (PURE DESCENT!)"
                      : (cfg.dof6_horizon_assist == HorizonAssist::Strong ? "STRONG" : "GENTLE"));
        const char* bnames[10] = {
            "BIND MOVE FORWARD ", "BIND MOVE BACK    ", "BIND STRAFE LEFT  ", "BIND STRAFE RIGHT ",
            "BIND JUMP / UP    ", "BIND CROUCH / DOWN", "BIND 6DOF ROLL L  ", "BIND 6DOF ROLL R  ",
            "BIND SPRINT/BOOST ", "BIND FIRE WEAPON  "
        };
        Config tmp = cfg;
        for (int b = 0; b < 10; ++b) {
            const KeyCode* kc = bind_slot_ptr(tmp, b);
            const char* label = (ui_state.rebinding_slot == b) ? "PRESS ANY KEY..." : key_code_label(kc ? *kc : KeyCode::None);
            std::snprintf(rows[7 + b], sizeof(rows[7 + b]), "%s  : [ %s ]", bnames[b], label);
        }
        std::snprintf(rows[17], sizeof(rows[17]), "RESET CONTROLS & SENSITIVITY");
        std::snprintf(rows[18], sizeof(rows[18]), "<- BACK TO MAIN MENU");
    } else {
        std::snprintf(rows[0],  sizeof(rows[0]),  "A. SOUND OUTPUT     : < %s >", audio_mode_label(cfg.spatial_mode));
        std::snprintf(rows[1],  sizeof(rows[1]),  "   MASTER VOLUME    : < %.0f%% >", cfg.vol_master * 100.0f);
        std::snprintf(rows[2],  sizeof(rows[2]),  "   MUSIC VOLUME     : < %.0f%% >", cfg.vol_music * 100.0f);
        std::snprintf(rows[3],  sizeof(rows[3]),  "   BLEEP STYLE      : < %s >",
                      cfg.bleep_style == BleepStyle::SleighBell ? "SLEIGH BELL" : "CLASSIC 1KHZ");
        std::snprintf(rows[4],  sizeof(rows[4]),  "B. DISPLAY MODE     : < %s > [F11]",
                      cfg.fullscreen ? "FULLSCREEN (DIRECT)" : "WINDOWED");
        std::snprintf(rows[5],  sizeof(rows[5]),  "   VIDEO RESOLUTION : < %s >", resolution_preset_label(cfg.res_preset));
        if (ui_state.typing_field == 1) {
            std::snprintf(rows[6], sizeof(rows[6]), "   CUSTOM WIDTH     : [ %.8s_ ] (TYPE DIGITS + ENTER)", ui_state.edit_buf);
        } else {
            std::snprintf(rows[6], sizeof(rows[6]), "   CUSTOM WIDTH     : [ %u ] (ENTER TO TYPE)", cfg.window_width);
        }
        if (ui_state.typing_field == 2) {
            std::snprintf(rows[7], sizeof(rows[7]), "   CUSTOM HEIGHT    : [ %.8s_ ] (TYPE DIGITS + ENTER)", ui_state.edit_buf);
        } else {
            std::snprintf(rows[7], sizeof(rows[7]), "   CUSTOM HEIGHT    : [ %u ] (ENTER TO TYPE)", cfg.window_height);
        }
        std::snprintf(rows[8],  sizeof(rows[8]),  "   HDR OUTPUT       : < %s >",
                      cfg.hdr_mode == HdrMode::Sdr ? "SDR" : (cfg.hdr_mode == HdrMode::Hdr10 ? "HDR10 / EDR" : "AUTO"));
        std::snprintf(rows[9],  sizeof(rows[9]),  "C. GRAPHICS QUALITY : < %s >", graphics_quality_label(cfg.graphics_quality));
        std::snprintf(rows[10], sizeof(rows[10]), "   TEXTURE FILTER   : < %s >", tex_filter_label(cfg.tex_filter));
        const char* aa_lbl = (cfg.fxaa_enabled && cfg.rcas_sharpen) ? "FXAA + RCAS SHARPEN"
                           : (cfg.fxaa_enabled ? "FXAA ONLY" : (cfg.rcas_sharpen ? "RCAS SHARPEN ONLY" : "OFF"));
        std::snprintf(rows[11], sizeof(rows[11]), "   AA + SHARPENING  : < %s >", aa_lbl);
        const char* ss_tag = (cfg.render_scale_pct > 100u) ? "SSAA"
                           : (cfg.render_scale_pct < 100u ? "PERF + RCAS" : "NATIVE");
        std::snprintf(rows[12], sizeof(rows[12]), "   SUPERSAMPLING    : < %u%% (%s) >", cfg.render_scale_pct, ss_tag);
        std::snprintf(rows[13], sizeof(rows[13]), "   DEMOSCENE C64 FX : < %s >", demoscene_fx_label(cfg.demoscene_fx));
        std::snprintf(rows[14], sizeof(rows[14]), "   ANAMORPHIC FLARE : < %s >", cfg.anamorphic_flares ? "ON" : "OFF");
        std::snprintf(rows[15], sizeof(rows[15]), "   FIELD OF VIEW    : < %.0f DEG >", cfg.fov_fps);
        if (cfg.fps_cap == 0) {
            std::snprintf(rows[16], sizeof(rows[16]), "   FPS CAP          : < UNCAPPED >");
        } else {
            std::snprintf(rows[16], sizeof(rows[16]), "   FPS CAP          : < %u FPS >", cfg.fps_cap);
        }
        std::snprintf(rows[17], sizeof(rows[17]), "   CAMERA VIEW      : < %s > [V]",
                      cfg.third_person ? "3RD-PERSON" : "1ST-PERSON");
        std::snprintf(rows[18], sizeof(rows[18]), ">>> APPLY VIDEO, SSAA & HDR + SAVE <<<");
        std::snprintf(rows[19], sizeof(rows[19]), "<- BACK TO MAIN MENU");
    }

    const f32 list_top = 0.215f;
    const f32 row_h    = 0.60f / static_cast<f32>(count);
    const f32 font_h   = clamp_val(row_h * 0.56f, 0.013f, 0.025f);

    for (i32 r = 0; r < count; ++r) {
        f32 ry = list_top + static_cast<f32>(r) * row_h;
        bool sel = (r == ui_state.cursor);
        bool is_apply = (ui_state.page == MenuPage::Advanced && r == 18) ||
                        (ui_state.page == MenuPage::PartyMatch && (r == 9 || r == 10));
        if (sel) {
            ui.box_framed(0.19f, ry, 0.62f, row_h * 0.86f, 0.0025f, 1.0f, 0.84f, 0.24f, 1.0f,
                          is_apply ? 0.08f : 0.42f, is_apply ? 0.48f : 0.08f, is_apply ? 0.22f : 0.14f, 0.96f);
            ui.text(0.205f, ry + row_h * 0.16f, font_h, ">", 1.0f, 0.88f, 0.24f, 1.0f, false);
            ui.text_fit(0.228f, ry + row_h * 0.16f, 0.565f, font_h, rows[r], 1.0f, 0.98f, 0.92f, 1.0f, false);
        } else if (is_apply) {
            ui.box_framed(0.19f, ry, 0.62f, row_h * 0.86f, 0.0020f, 0.28f, 0.98f, 0.58f, 0.92f, 0.06f, 0.28f, 0.16f, 0.86f);
            ui.text_fit(0.228f, ry + row_h * 0.16f, 0.565f, font_h, rows[r], 0.88f, 1.00f, 0.90f, 1.0f, false);
        } else {
            ui.quad(0.19f, ry, 0.62f, row_h * 0.86f, 0.08f, 0.13f, 0.24f, 0.45f);
            ui.text_fit(0.228f, ry + row_h * 0.16f, 0.565f, font_h, rows[r], 0.78f, 0.88f, 0.98f, 1.0f, false);
        }
    }

    // Bottom Menu Footer / Saved Status + Live STUN Public IP (PartyMatch) + Tiny Hidden "CDi" Easter Egg Crest!
    if (ui_state.saved_flash > 0.0f && ui_state.status_msg[0]) {
        ui.text_centered_fit(0.488f, (ui_state.page == MenuPage::Controls && pad_diag && pad_diag[0]) ? 0.827f : 0.835f,
                             0.56f, 0.020f, ui_state.status_msg, 0.24f, 1.00f, 0.54f);
    } else if (ui_state.page == MenuPage::PartyMatch) {
        std::snprintf(buf, sizeof(buf), "YOUR INTERNET IP (STUN): %s  |  LAN: %zu  |  TAB: SCOREBOARD  |  --dedicated FOR CLOUD",
                      world.party.public_str, world.party.lan_servers.size());
        ui.text_centered_fit(0.49f, 0.838f, 0.58f, 0.015f, buf, 0.36f, 0.96f, 1.00f);
    } else if (ui_state.page == MenuPage::Controls) {
        const f32 ly1 = (pad_diag && pad_diag[0]) ? 0.829f : 0.838f;
        if (pad_label && pad_label[0]) {
            std::snprintf(buf, sizeof(buf), "DETECTED PAD: %s  |  RT:FIRE  LT:SCOPE  LB+RB:LVL  DPAD-UP:GUIDE  START:MENU", pad_label);
            ui.text_centered_fit(0.488f, ly1, 0.562f, 0.014f, buf, 0.28f, 1.00f, 0.62f);
        } else {
            ui.text_centered_fit(0.488f, ly1, 0.562f, 0.014f, "NO CONTROLLER DETECTED YET - SWITCH TO GAMEPAD MODE & MOVE ANY STICK!", 1.00f, 0.80f, 0.30f);
        }
    } else {
        ui.text_centered_fit(0.49f, 0.838f, 0.56f, 0.016f, "ARROWS / WHEEL / GAMEPAD: NAVIGATE  |  LEFT/RIGHT: CHANGE  |  ENTER/A: SELECT  |  ESC/B: BACK", 0.76f, 0.86f, 0.96f);
    }
    if (ui_state.page == MenuPage::Controls && pad_diag && pad_diag[0]) {
        std::snprintf(buf, sizeof(buf), "DIAG: %s", pad_diag);
        ui.text_centered_fit(0.488f, 0.855f, 0.562f, 0.012f, buf, 0.62f, 0.90f, 1.00f);
    }
    ui.box_framed(0.778f, 0.840f, 0.052f, 0.036f, 0.0018f, 0.82f, 0.68f, 0.24f, 0.52f, 0.07f, 0.10f, 0.20f, 0.65f);
    ui.text_centered_fit(0.804f, 0.850f, 0.044f, 0.013f, "CDi", 0.92f, 0.80f, 0.36f, 0.72f);
}

}  // namespace cd
