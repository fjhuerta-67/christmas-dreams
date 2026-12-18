#include "ui/hud_menu.h"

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
                for (int c = 0; c < 5; ++c) {
                    u8 bits = col[c];
                    for (int row = 0; row < 7; ++row) {
                        if (bits & (1u << row)) {
                            if (shadow) {
                                quad(cx + (c + 0.5f) * px, y + (row + 0.5f) * py, px * 1.05f, py * 1.05f, 0.02f, 0.02f, 0.04f, a * 0.75f);
                            }
                            quad(cx + c * px, y + row * py, px * 1.05f, py * 1.05f, r, g, b, a);
                        }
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

    // Draws a crisp small circle/octagonal badge for Gingerbread cookie icons & portrait features!
    void dot(f32 cx, f32 cy, f32 rad_y, f32 r, f32 g, f32 b, f32 a) {
        f32 rx = rad_y / max_val(aspect, 0.5f);
        quad(cx - rx, cy - rad_y * 0.65f, rx * 2.0f, rad_y * 1.30f, r, g, b, a);
        quad(cx - rx * 0.65f, cy - rad_y, rx * 1.30f, rad_y * 2.0f, r, g, b, a);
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
    if (p == MenuPage::Main) return 8;
    if (p == MenuPage::Controls) return 17;
    if (p == MenuPage::PartyMatch) return 9;
    return 17;  // Advanced: 4 Sound + 5 Video + 6 Quality/C64 FX/FOV/Cap/Camera + Apply + Back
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

}  // namespace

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

    // 2. Active Custom Resolution Digit Typing Mode!
    if (typing_field != 0) {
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
                std::snprintf(status_msg, sizeof(status_msg), "CUSTOM RES: %uX%u", cfg.window_width, cfg.window_height);
                saved_flash = 1.8f;
            }
            typing_field = 0;
        }
        return act;
    }

    const i32 count = page_item_count(page);
    if (ev.nav_up)   cursor = (cursor + count - 1) % count;
    if (ev.nav_down) cursor = (cursor + 1) % count;

    // Optional Mouse Hover & Click over vertical menu rows!
    if (ev.mouse_x_01 >= 0.18f && ev.mouse_x_01 <= 0.82f && ev.mouse_y_01 >= 0.22f && ev.mouse_y_01 <= 0.86f) {
        f32 row_h = 0.60f / static_cast<f32>(count);
        i32 hit = static_cast<i32>((ev.mouse_y_01 - 0.22f) / row_h);
        if (hit >= 0 && hit < count) {
            cursor = hit;
        }
    }

    const i32 dir = (ev.nav_right ? 1 : 0) - (ev.nav_left ? 1 : 0);
    const bool activate = ev.nav_enter || (ev.mouse_click && ev.mouse_x_01 >= 0.18f && ev.mouse_x_01 <= 0.82f);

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
        if (cursor == 0 && activate) {
            menu_open       = false;
            act.resume_game = true;
        } else if (cursor == 1 && (dir != 0 || activate)) {
            int d = (static_cast<int>(cfg.difficulty) + (dir != 0 ? dir : 1) + 4) % 4;
            cfg.difficulty = static_cast<DifficultyLevel>(d);
        } else if (cursor == 2 && (dir != 0 || activate)) {
            if (dir != 0) {
                int lv = (static_cast<int>(cfg.active_level) - 1 + dir + 10) % 10 + 1;
                cfg.active_level = static_cast<u32>(lv);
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
        } else if (cursor == 6 && activate) {
            act.save_config_now = true;
            std::snprintf(status_msg, sizeof(status_msg), "CONFIG.INI SAVED!");
            saved_flash = 2.0f;
        } else if (cursor == 7 && activate) {
            act.quit_game = true;
        }
    } else if (page == MenuPage::PartyMatch) {
        if (cursor == 0 && (dir != 0 || activate)) {
            cfg.dm_mode = (cfg.dm_mode == DeathmatchMode::TimedJoyTag)
                              ? DeathmatchMode::LastSeriousCookie
                              : DeathmatchMode::TimedJoyTag;
        } else if (cursor == 1 && (dir != 0 || activate)) {
            int lv = (static_cast<int>(cfg.pm_arena_level) - 1 + (dir != 0 ? dir : 1) + 10) % 10 + 1;
            cfg.pm_arena_level = static_cast<u32>(lv);
            cfg.dm_arena_mode  = level_mode_for_index(cfg.pm_arena_level);
        } else if (cursor == 2 && (dir != 0 || activate)) {
            int np = static_cast<int>(cfg.dm_max_players) + (dir != 0 ? dir * 2 : 2);
            if (np > 16) np = 2;
            if (np < 2) np = 16;
            cfg.dm_max_players = static_cast<u32>(np);
        } else if (cursor == 3 && (dir != 0 || activate)) {
            const u32 times[5] = {120, 180, 300, 600, 900};
            int idx = 2;
            for (int k = 0; k < 5; ++k) if (cfg.dm_time_limit_sec == times[k]) idx = k;
            cfg.dm_time_limit_sec = times[(idx + (dir != 0 ? dir : 1) + 5) % 5];
        } else if (cursor == 4 && (dir != 0 || activate)) {
            int r = (static_cast<int>(cfg.pm_pickup_rules) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.pm_pickup_rules = static_cast<PickupRuleMode>(r);
        } else if (cursor == 5 && (dir != 0 || activate)) {
            int np = (static_cast<int>(cfg.net_profile) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.net_profile = static_cast<NetProfile>(np);
        } else if (cursor == 6 && dir != 0) {
            int p = static_cast<int>(cfg.udp_port) + dir;
            cfg.udp_port = static_cast<u16>(clamp_val(p, 1024, 65535));
        } else if (cursor == 7 && activate) {
            cfg.active_level    = cfg.pm_arena_level;
            act.load_level_now  = true;
            act.target_level    = cfg.pm_arena_level;
            act.save_config_now = true;
            menu_open           = false;
            act.resume_game     = true;
        } else if (cursor == 8 && activate) {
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
        } else if (cursor == 2 && dir != 0) {
            cfg.mouse_sens_fps  = clamp_val(cfg.mouse_sens_fps  + static_cast<f32>(dir) * 0.0003f, 0.0004f, 0.010f);
            cfg.mouse_sens_6dof = clamp_val(cfg.mouse_sens_6dof + static_cast<f32>(dir) * 0.0003f, 0.0004f, 0.012f);
        } else if (cursor == 3 && (dir != 0 || activate)) {
            cfg.invert_pitch_fps  = !cfg.invert_pitch_fps;
            cfg.invert_pitch_6dof = cfg.invert_pitch_fps;
        } else if (cursor == 4 && (dir != 0 || activate)) {
            int h = (static_cast<int>(cfg.dof6_horizon_assist) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.dof6_horizon_assist = static_cast<HorizonAssist>(h);
        } else if (cursor >= 5 && cursor <= 14 && activate) {
            rebinding_slot = cursor - 5;
        } else if (cursor == 15 && activate) {
            cfg.binds = KeyBindings{};
            std::snprintf(status_msg, sizeof(status_msg), "CONTROLS RESET TO DEFAULTS!");
            saved_flash = 1.8f;
        } else if (cursor == 16 && activate) {
            act.save_config_now = true;
            page   = MenuPage::Main;
            cursor = 2;
        }
    } else if (page == MenuPage::Advanced) {
        // 0..3: Sound, 4..8: Video (Display Mode + Res + HDR), 9..13: Quality/C64 FX/FOV/Cap, 14: Apply & Save, 15: Back
        if (cursor == 0 && (dir != 0 || activate)) {
            int m = (static_cast<int>(cfg.spatial_mode) + (dir != 0 ? dir : 1) + 4) % 4;
            cfg.spatial_mode = static_cast<SpatialAudioMode>(m);
        } else if (cursor == 1 && dir != 0) {
            cfg.vol_master = clamp_val(cfg.vol_master + static_cast<f32>(dir) * 0.05f, 0.0f, 1.0f);
        } else if (cursor == 2 && dir != 0) {
            cfg.vol_music = clamp_val(cfg.vol_music + static_cast<f32>(dir) * 0.05f, 0.0f, 1.0f);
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
        } else if (cursor == 6 && activate) {
            typing_field = 1;
            std::snprintf(edit_buf, sizeof(edit_buf), "%u", cfg.window_width);
        } else if (cursor == 7 && activate) {
            typing_field = 2;
            std::snprintf(edit_buf, sizeof(edit_buf), "%u", cfg.window_height);
        } else if (cursor == 8 && (dir != 0 || activate)) {
            int h = (static_cast<int>(cfg.hdr_mode) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.hdr_mode = static_cast<HdrMode>(h);
        } else if (cursor == 9 && (dir != 0 || activate)) {
            int q = (static_cast<int>(cfg.graphics_quality) + (dir != 0 ? dir : 1) + 4) % 4;
            cfg.graphics_quality = static_cast<GraphicsQuality>(q);
        } else if (cursor == 10 && (dir != 0 || activate)) {
            int fx = (static_cast<int>(cfg.demoscene_fx) + (dir != 0 ? dir : 1) + 3) % 3;
            cfg.demoscene_fx = static_cast<DemosceneFxLevel>(fx);
        } else if (cursor == 11 && (dir != 0 || activate)) {
            cfg.anamorphic_flares = !cfg.anamorphic_flares;
        } else if (cursor == 12 && dir != 0) {
            cfg.fov_fps  = clamp_val(cfg.fov_fps  + static_cast<f32>(dir) * 5.0f, 75.0f, 120.0f);
            cfg.fov_6dof = clamp_val(cfg.fov_6dof + static_cast<f32>(dir) * 5.0f, 80.0f, 125.0f);
        } else if (cursor == 13 && (dir != 0 || activate)) {
            const u32 caps[5] = {0, 60, 120, 144, 240};
            int idx = 0;
            for (int i = 0; i < 5; ++i) if (cfg.fps_cap == caps[i]) idx = i;
            cfg.fps_cap = caps[(idx + (dir != 0 ? dir : 1) + 5) % 5];
        } else if (cursor == 14 && (dir != 0 || activate)) {
            cfg.third_person = !cfg.third_person;
            act.save_config_now = true;
            std::snprintf(status_msg, sizeof(status_msg), "CAMERA: %s!", cfg.third_person ? "3RD-PERSON" : "1ST-PERSON");
            saved_flash = 1.8f;
        } else if (cursor == 15 && activate) {
            act.apply_video_res = true;
            act.save_config_now = true;
            std::snprintf(status_msg, sizeof(status_msg), "APPLIED %s %uX%u & SAVED!",
                          cfg.fullscreen ? "FULLSCREEN" : "WINDOWED", cfg.window_width, cfg.window_height);
            saved_flash = 2.2f;
        } else if (cursor == 16 && activate) {
            act.save_config_now = true;
            page   = MenuPage::Main;
            cursor = 4;
        }
    }
    return act;
}

void build_hud_and_menu_ui(
    const GameWorld& world,
    const Config& cfg,
    const UiState& ui_state,
    f32 aspect,
    f32 fps,
    const char* hdr_label,
    std::vector<UiVertex>& out_verts) {
    out_verts.clear();
    UiBuilder ui{out_verts, max_val(aspect, 0.5f)};

    const bool is_6dof = (world.level.mode == LevelMode::Flight6DoF);
    char buf[128];

    // ==================== 1. TOP TELEMETRY RIBBON ====================
    ui.quad(0.0f, 0.0f, 1.0f, 0.052f, 0.03f, 0.06f, 0.13f, 0.72f);
    ui.quad(0.0f, 0.052f, 1.0f, 0.003f, 0.96f, 0.76f, 0.22f, 0.85f);

    // Left: Current Level Name (1..10) in festive holiday calligraphic script!
    ui.text_script(0.014f, 0.014f, 0.022f, level_name_short(world.level.level_index),
                   is_6dof ? 0.38f : 1.00f, is_6dof ? 0.96f : 0.86f, is_6dof ? 1.00f : 0.32f, 1.0f, false);

    // Center Objective: Allies + Secrets (X/3) + Exit Gate or Map Piece Compass!
    if (!is_6dof) {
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
    } else {
        Vec3 to_mp = world.level.map_piece_pos - world.curr_cam_pos;
        f32 dist   = length(to_mp);
        Vec3 dir   = normalize_or(to_mp);
        f32 side   = dot(dir, world.curr_cam_rot.right());
        f32 fwd    = dot(dir, world.curr_cam_rot.forward());
        const char* arrow = (fwd < 0.0f) ? "BEHIND" : (side < -0.25f ? "<<<" : (side > 0.25f ? ">>>" : "^"));
        std::snprintf(buf, sizeof(buf), "MAP PIECE %.0fM %s | SECRETS %u/%zu",
                      dist, arrow, world.secrets_found_count(), world.level.secrets.size());
        ui.text_centered(0.51f, 0.017f, 0.020f, buf, 1.00f, 0.45f, 0.92f);
    }

    // Right FPS + HDR + Camera Mode + Automap + Menu Hint
    std::snprintf(buf, sizeof(buf), "%.0f FPS | %s | [V] %s | [M] MAP | [ESC]",
                  fps, hdr_label ? hdr_label : "HDR", world.third_person ? "3P" : "1P");
    f32 rw = ui.text_width(buf, 0.017f);
    ui.text(0.986f - rw, 0.017f, 0.017f, buf, 0.90f, 0.96f, 1.00f);

    // ==================== 2. FLOATING EVENT BANNER, BOSS BAR & ACTIVE BUFF BARS ====================
    if (world.pickup_banner_timer > 0.0f && world.pickup_banner[0]) {
        f32 alpha = clamp_val(world.pickup_banner_timer, 0.0f, 1.0f);
        f32 bw = max_val(0.36f, ui.text_width(world.pickup_banner, 0.027f) + 0.06f);
        ui.box_framed(0.5f - bw * 0.5f, 0.082f, bw, 0.058f, 0.003f,
                      1.0f, 0.82f, 0.22f, alpha, 0.48f, 0.05f, 0.12f, alpha * 0.90f);
        ui.text_script_centered(0.5f, 0.095f, 0.027f, world.pickup_banner, 1.0f, 0.96f, 0.80f, alpha, true);
    }

    // Dramatic Top-Screen Boss Life/Joy Meter for L2 Giant Pterodactyl & L10 3-Phase Santa Final Boss!
    if (const TargetEntity* boss = world.active_boss(); boss != nullptr && !ui_state.menu_open) {
        f32 rem = clamp_val(1.0f - (boss->joy / max_val(boss->max_joy, 1.0f)), 0.0f, 1.0f);
        f32 by  = (world.pickup_banner_timer > 0.0f) ? 0.150f : 0.074f;
        ui.box_framed(0.24f, by, 0.52f, 0.056f, 0.0035f, 1.0f, 0.82f, 0.22f, 0.96f, 0.07f, 0.03f, 0.08f, 0.88f);
        f32 br = (rem > 0.50f) ? 0.98f : (rem > 0.25f ? 1.00f : 0.28f);
        f32 bg = (rem > 0.50f) ? 0.12f : (rem > 0.25f ? 0.68f : 0.96f);
        f32 bb = (rem > 0.50f) ? 0.18f : (rem > 0.25f ? 0.12f : 0.36f);
        ui.quad(0.246f, by + 0.028f, 0.508f * rem, 0.022f, br, bg, bb, 0.95f);
        if (boss->kind == CastKind::Pterodactyl) {
            std::snprintf(buf, sizeof(buf), "GIANT PTERODACTYL (BOSS) - %.0f%% LEFT", rem * 100.0f);
        } else {
            std::snprintf(buf, sizeof(buf), "SANTA CLAUS [PHASE %u/3] - %.0f%% LEFT", boss->boss_phase, rem * 100.0f);
        }
        ui.text_centered(0.50f, by + 0.006f, 0.017f, buf, 1.0f, 0.94f, 0.72f);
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
    if (world.fx_8bit_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_8bit_timer / 20.0f, 0.0f, 1.0f);
        ui.box_framed(0.34f, buff_y, 0.32f, 0.032f, 0.0025f, 0.42f, 0.86f, 0.90f, 0.95f, 0.10f, 0.10f, 0.36f, 0.90f);
        ui.quad(0.343f, buff_y + 0.004f, 0.314f * frac, 0.024f, 0.36f, 0.82f, 0.92f, 0.88f);
        std::snprintf(buf, sizeof(buf), "8-BIT C64 MODE: %.1FS", world.fx_8bit_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 1.0f, 1.0f);
        buff_y -= 0.040f;
    }
    if (world.fx_halluc_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_halluc_timer / 20.0f, 0.0f, 1.0f);
        f32 p = world.sim_time * 6.0f;
        f32 hr = 0.6f + 0.4f * std::sin(p), hg = 0.6f + 0.4f * std::sin(p + 2.1f), hb = 0.6f + 0.4f * std::sin(p + 4.2f);
        ui.box_framed(0.33f, buff_y, 0.34f, 0.032f, 0.0025f, hr, hg, hb, 0.95f, 0.12f, 0.03f, 0.16f, 0.88f);
        ui.quad(0.333f, buff_y + 0.004f, 0.334f * frac, 0.024f, hr, hg, hb, 0.82f);
        std::snprintf(buf, sizeof(buf), "HALLUCINATION MODE: %.1FS", world.fx_halluc_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 1.0f, 1.0f);
        buff_y -= 0.040f;
    }
    if (world.fx_disco_timer > 0.0f) {
        f32 frac = clamp_val(world.fx_disco_timer / 24.0f, 0.0f, 1.0f);
        ui.box_framed(0.32f, buff_y, 0.36f, 0.032f, 0.0025f, 1.0f, 0.24f, 0.92f, 0.95f, 0.14f, 0.04f, 0.18f, 0.88f);
        ui.quad(0.323f, buff_y + 0.004f, 0.354f * frac, 0.024f, 0.96f, 0.24f, 0.82f, 0.85f);
        std::snprintf(buf, sizeof(buf), "ELF DJ DISCO BALL PARTY: %.1FS", world.fx_disco_timer);
        ui.text_centered(0.50f, buff_y + 0.008f, 0.017f, buf, 1.0f, 0.96f, 0.42f);
        buff_y -= 0.040f;
    }
    if (world.current_crt_intensity() > 0.05f) {
        ui.box_framed(0.33f, buff_y, 0.34f, 0.030f, 0.0025f, 0.95f, 0.62f, 0.18f, 0.92f, 0.12f, 0.08f, 0.04f, 0.86f);
        std::snprintf(buf, sizeof(buf), "%s", world.crumb_meter <= 25.0f ? "LOW CRUMBS! OLD TV STATIC" : "OLD-SCHOOL CRT TV PREVIEW");
        ui.text_centered(0.50f, buff_y + 0.007f, 0.016f, buf, 1.0f, 0.88f, 0.56f);
    }

    // Tactical FPS Crouch indicator pill & Optional Found Bubble-Blower Jetpack Fuel Gauge!
    if (!is_6dof && !ui_state.menu_open) {
        f32 left_y = 0.808f;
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

    // LEFT WING: Crumb Meter (Energy) & Fresh Batches (Lives)!
    {
        f32 crumb_f = clamp_val(world.crumb_meter / 100.0f, 0.0f, 1.0f);
        std::snprintf(buf, sizeof(buf), "CRUMBS: %.0f%%", world.crumb_meter);
        ui.text(0.020f, dy + 0.022f, 0.022f, buf, 1.0f, 0.94f, 0.80f);

        f32 bar_r = (crumb_f < 0.30f) ? 0.98f : (crumb_f < 0.60f ? 1.00f : 0.20f);
        f32 bar_g = (crumb_f < 0.30f) ? 0.16f : (crumb_f < 0.60f ? 0.78f : 0.92f);
        f32 bar_b = (crumb_f < 0.30f) ? 0.20f : (crumb_f < 0.60f ? 0.18f : 0.40f);
        ui.box_framed(0.020f, dy + 0.055f, 0.28f, 0.026f, 0.0025f, 0.96f, 0.76f, 0.22f, 0.90f, 0.05f, 0.03f, 0.03f, 0.92f);
        ui.quad(0.022f, dy + 0.058f, 0.276f * crumb_f, 0.020f, bar_r, bar_g, bar_b, 0.96f);

        ui.text(0.020f, dy + 0.098f, 0.020f, "LIVES:", 1.0f, 0.84f, 0.28f);
        for (int lv = 0; lv < world.lives && lv < 8; ++lv) {
            f32 lx = 0.115f + static_cast<f32>(lv) * 0.026f;
            ui.dot(lx, dy + 0.108f, 0.015f, 0.74f, 0.42f, 0.18f, 1.0f);
            ui.dot(lx, dy + 0.108f, 0.007f, 1.00f, 0.86f, 0.24f, 1.0f);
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

    // RIGHT WING: Friendship Arsenal 4-Weapon Ammo Cards!
    {
        struct WCard { const char* tag; char ammo[16]; bool active; f32 r, g, b; };
        WCard cards[4] = {
            {"1 FLUTE",  "INF", world.active_weapon == WeaponSlot::ChristmasFlute,       1.00f, 0.82f, 0.24f},
            {"2 CANDY",  "",    world.active_weapon == WeaponSlot::CandyThrower,         0.98f, 0.22f, 0.30f},
            {"3 POPPER", "",    world.active_weapon == WeaponSlot::PartyPopper,          1.00f, 0.38f, 0.88f},
            {"4 CREAM",  "",    world.active_weapon == WeaponSlot::WhippedCreamLauncher, 0.96f, 0.98f, 1.00f},
        };
        std::snprintf(cards[1].ammo, sizeof(cards[1].ammo), "%d", world.ammo_candy);
        std::snprintf(cards[2].ammo, sizeof(cards[2].ammo), "%d", world.ammo_confetti);
        std::snprintf(cards[3].ammo, sizeof(cards[3].ammo), "%d", world.ammo_cream);

        for (int k = 0; k < 4; ++k) {
            f32 cx = 0.605f + static_cast<f32>(k) * 0.095f;
            f32 cw = 0.088f;
            f32 cy = dy + 0.022f;
            f32 ch = 0.105f;
            if (cards[k].active) {
                ui.box_framed(cx, cy, cw, ch, 0.0035f, 1.0f, 0.84f, 0.24f, 1.0f, 0.42f, 0.08f, 0.12f, 0.96f);
            } else {
                ui.box_framed(cx, cy, cw, ch, 0.0020f, 0.42f, 0.34f, 0.24f, 0.75f, 0.07f, 0.05f, 0.06f, 0.85f);
            }
            ui.text_centered(cx + cw * 0.5f, cy + 0.015f, 0.016f, cards[k].tag, cards[k].r, cards[k].g, cards[k].b);
            ui.text_centered(cx + cw * 0.5f, cy + 0.052f, 0.032f, cards[k].ammo, 1.0f, 1.0f, 1.0f);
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

    // ==================== 4B. CLASSIC DOOM AUTOMAP OVERLAY ('M' TOGGLE) ====================
    if (world.automap_open && !ui_state.menu_open) {
        const f32 mx0 = 0.695f, my0 = 0.074f, mw = 0.288f, mh = 0.420f;
        ui.box_framed(mx0, my0, mw, mh, 0.003f, 0.96f, 0.76f, 0.22f, 0.95f, 0.03f, 0.07f, 0.14f, 0.84f);
        ui.text_centered(mx0 + mw * 0.5f, my0 + 0.010f, 0.016f, "DOOM AUTOMAP [M]", 1.0f, 0.88f, 0.36f);

        // Compute tight bounding box of the level in X/Z so every mega-map fills the automap cleanly!
        f32 min_x = -110.0f, max_x = 110.0f, min_z = -115.0f, max_z = 105.0f;
        if (world.level.level_index == 1u) { min_x = -110.0f; max_x = 110.0f; min_z = -210.0f; max_z = 38.0f; }
        else if (is_6dof) { min_x = -136.0f; max_x = 136.0f; min_z = -186.0f; max_z = 186.0f; }

        const f32 ix0 = mx0 + 0.012f, iy0 = my0 + 0.038f, iw = mw - 0.024f, ih = mh - 0.068f;
        auto to_map = [&](f32 wx, f32 wz, f32& sx, f32& sy) {
            sx = ix0 + clamp_val((wx - min_x) / (max_x - min_x), 0.0f, 1.0f) * iw;
            sy = iy0 + clamp_val((wz - min_z) / (max_z - min_z), 0.0f, 1.0f) * ih;
        };

        // Draw walls, maze partitions & solid buildings!
        for (const auto& b : world.level.colliders) {
            f32 bh = b.max.y - b.min.y;
            if (bh < 2.2f || (b.max.x - b.min.x > 160.0f && b.max.z - b.min.z > 160.0f)) continue;
            f32 x0, y0, x1, y1;
            to_map(b.min.x, b.min.z, x0, y0);
            to_map(b.max.x, b.max.z, x1, y1);
            f32 rw2 = max_val(x1 - x0, 0.0022f);
            f32 rh2 = max_val(y1 - y0, 0.0022f);
            ui.quad(x0, y0, rw2, rh2, 0.34f, 0.68f, 0.92f, 0.68f);
        }
        // Locked Holiday Doors (bright glowing color bars until unlocked!)
        for (std::size_t d = 0; d < world.level.locked_doors.size() && d < world.door_open_t.size(); ++d) {
            if (world.door_open_t[d] >= 0.72f) continue;
            const auto& ld = world.level.locked_doors[d];
            Vec3 col = key_color_rgb(ld.color);
            f32 x0, y0, x1, y1;
            to_map(ld.closed_box.min.x, ld.closed_box.min.z, x0, y0);
            to_map(ld.closed_box.max.x, ld.closed_box.max.z, x1, y1);
            ui.quad(x0 - 0.002f, y0 - 0.002f, max_val(x1 - x0, 0.006f) + 0.004f, max_val(y1 - y0, 0.006f) + 0.004f, col.x, col.y, col.z, 1.0f);
        }
        // Remaining Holiday Keys (pulsing dots!) & Optional Findable Bubble-Blower Jetpacks (cyan-pink dots!)
        for (const auto& pk : world.pickups) {
            if (!pk.active || pk.kind != PickupKind::BubbleJetpack) continue;
            f32 jx, jy;
            to_map(pk.base_pos.x, pk.base_pos.z, jx, jy);
            ui.dot(jx, jy, 0.0075f, 0.96f, 0.32f, 0.94f, 1.0f);
            ui.dot(jx, jy, 0.0040f, 0.22f, 0.96f, 1.00f, 1.0f);
        }
        for (std::size_t k = 0; k < world.level.keys.size() && k < world.key_collected.size(); ++k) {
            if (world.key_collected[k]) continue;
            Vec3 col = key_color_rgb(world.level.keys[k].color);
            f32 kx, ky;
            to_map(world.level.keys[k].pos.x, world.level.keys[k].pos.z, kx, ky);
            ui.dot(kx, ky, 0.008f, col.x, col.y, col.z, 1.0f);
        }
        // Exit Gate / North Pole Map Piece Star!
        Vec3 goal = world.level.has_exit ? world.level.exit_pos : world.level.map_piece_pos;
        f32 gx, gy;
        to_map(goal.x, goal.z, gx, gy);
        ui.dot(gx, gy, 0.009f, 0.25f, 1.0f, 0.55f, 1.0f);
        // Player Position + Facing Direction Dot!
        Vec3 ppos = is_6dof ? world.dof6.pos : world.fps.pos;
        Vec3 pfwd = world.curr_cam_rot.forward();
        f32 px, py, fx, fy;
        to_map(ppos.x, ppos.z, px, py);
        to_map(ppos.x + pfwd.x * 14.0f, ppos.z + pfwd.z * 14.0f, fx, fy);
        ui.dot(fx, fy, 0.0045f, 1.0f, 0.96f, 0.30f, 1.0f);
        ui.dot(px, py, 0.0080f, 1.0f, 1.0f, 1.0f, 1.0f);
        ui.text_centered(mx0 + mw * 0.5f, my0 + mh - 0.022f, 0.012f, "WHITE:YOU | GRN:EXIT | DOTS:KEYS", 0.78f, 0.90f, 1.0f);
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

    char rows[18][96];
    i32 count = page_item_count(ui_state.page);

    if (ui_state.page == MenuPage::Main) {
        std::snprintf(rows[0], sizeof(rows[0]), "RESUME CHRISTMAS DREAMS");
        std::snprintf(rows[1], sizeof(rows[1]), "1. DIFFICULTY LEVEL : < %s >", difficulty_label(cfg.difficulty));
        std::snprintf(rows[2], sizeof(rows[2]), "JUMP TO LEVEL (1-10): < %s > (ENTER)", level_name_short(cfg.active_level));
        std::snprintf(rows[3], sizeof(rows[3]), "2. CONTROLS (KEYBINDS / CONTROLLER / TOUCH) ->");
        std::snprintf(rows[4], sizeof(rows[4]), "3. ADVANCED OPTIONS (SOUND / VIDEO / C64 FX) ->");
        std::snprintf(rows[5], sizeof(rows[5]), "4. PARTYMATCH SETUP (16P ARENA / RULES / NET) ->");
        std::snprintf(rows[6], sizeof(rows[6]), "SAVE SETTINGS TO CONFIG.INI");
        std::snprintf(rows[7], sizeof(rows[7]), "QUIT TO DESKTOP");
    } else if (ui_state.page == MenuPage::PartyMatch) {
        std::snprintf(rows[0], sizeof(rows[0]), "PARTYMATCH MODE     : < %s >",
                      cfg.dm_mode == DeathmatchMode::TimedJoyTag ? "TIMED JOY-TAG (DEFAULT)" : "LAST SERIOUS COOKIE");
        std::snprintf(rows[1], sizeof(rows[1]), "PARTYMATCH ARENA    : < %s >", level_name_short(cfg.pm_arena_level));
        std::snprintf(rows[2], sizeof(rows[2]), "MAX PLAYERS         : < %u PLAYERS >", cfg.dm_max_players);
        std::snprintf(rows[3], sizeof(rows[3]), "MATCH TIME LIMIT    : < %u MIN >", cfg.dm_time_limit_sec / 60u);
        std::snprintf(rows[4], sizeof(rows[4]), "BONUS PICKUP RULES  : < %s >", pickup_rule_label(cfg.pm_pickup_rules));
        std::snprintf(rows[5], sizeof(rows[5]), "SLOW-NET PROFILE    : < %s >",
                      cfg.net_profile == NetProfile::SlowNet20Hz ? "SLOW-NET 20HZ (<6.5KB/S)"
                      : (cfg.net_profile == NetProfile::Normal30Hz ? "NORMAL 30HZ" : "AUTO ADAPTIVE"));
        std::snprintf(rows[6], sizeof(rows[6]), "UDP PORT            : < %u >", static_cast<unsigned>(cfg.udp_port));
        std::snprintf(rows[7], sizeof(rows[7]), "PLAY SELECTED PARTYMATCH ARENA NOW!");
        std::snprintf(rows[8], sizeof(rows[8]), "<- BACK TO MAIN MENU");
    } else if (ui_state.page == MenuPage::Controls) {
        std::snprintf(rows[0],  sizeof(rows[0]),  "CONTROL PROFILE     : < %s >", control_device_label(cfg.control_device));
        std::snprintf(rows[1],  sizeof(rows[1]),  "TOUCH HUD OVERLAY   : < %s >", cfg.touch_hud_overlay ? "ON" : "OFF");
        std::snprintf(rows[2],  sizeof(rows[2]),  "LOOK SENSITIVITY    : < %.2fX >", cfg.mouse_sens_fps / 0.0022f);
        std::snprintf(rows[3],  sizeof(rows[3]),  "INVERT PITCH        : < %s >", cfg.invert_pitch_fps ? "ON" : "OFF");
        std::snprintf(rows[4],  sizeof(rows[4]),  "6DOF HORIZON ASSIST : < %s >",
                      cfg.dof6_horizon_assist == HorizonAssist::Off ? "OFF"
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
            std::snprintf(rows[5 + b], sizeof(rows[5 + b]), "%s  : [ %s ]", bnames[b], label);
        }
        std::snprintf(rows[15], sizeof(rows[15]), "RESET CONTROLS TO DEFAULTS");
        std::snprintf(rows[16], sizeof(rows[16]), "<- BACK TO MAIN MENU");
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
            std::snprintf(rows[6], sizeof(rows[6]), "   CUSTOM WIDTH     : [ %s_ ] (TYPE DIGITS + ENTER)", ui_state.edit_buf);
        } else {
            std::snprintf(rows[6], sizeof(rows[6]), "   CUSTOM WIDTH     : [ %u ] (ENTER TO TYPE)", cfg.window_width);
        }
        if (ui_state.typing_field == 2) {
            std::snprintf(rows[7], sizeof(rows[7]), "   CUSTOM HEIGHT    : [ %s_ ] (TYPE DIGITS + ENTER)", ui_state.edit_buf);
        } else {
            std::snprintf(rows[7], sizeof(rows[7]), "   CUSTOM HEIGHT    : [ %u ] (ENTER TO TYPE)", cfg.window_height);
        }
        std::snprintf(rows[8],  sizeof(rows[8]),  "   HDR OUTPUT       : < %s >",
                      cfg.hdr_mode == HdrMode::Sdr ? "SDR" : (cfg.hdr_mode == HdrMode::Hdr10 ? "HDR10 / EDR" : "AUTO"));
        std::snprintf(rows[9],  sizeof(rows[9]),  "C. GRAPHICS QUALITY : < %s >", graphics_quality_label(cfg.graphics_quality));
        std::snprintf(rows[10], sizeof(rows[10]), "   DEMOSCENE C64 FX : < %s >", demoscene_fx_label(cfg.demoscene_fx));
        std::snprintf(rows[11], sizeof(rows[11]), "   ANAMORPHIC FLARE : < %s >", cfg.anamorphic_flares ? "ON" : "OFF");
        std::snprintf(rows[12], sizeof(rows[12]), "   FIELD OF VIEW    : < %.0f DEG >", cfg.fov_fps);
        if (cfg.fps_cap == 0) {
            std::snprintf(rows[13], sizeof(rows[13]), "   FPS CAP          : < UNCAPPED >");
        } else {
            std::snprintf(rows[13], sizeof(rows[13]), "   FPS CAP          : < %u FPS >", cfg.fps_cap);
        }
        std::snprintf(rows[14], sizeof(rows[14]), "   CAMERA VIEW      : < %s > [V]",
                      cfg.third_person ? "3RD-PERSON" : "1ST-PERSON");
        std::snprintf(rows[15], sizeof(rows[15]), "APPLY VIDEO & SAVE CONFIG.INI");
        std::snprintf(rows[16], sizeof(rows[16]), "<- BACK TO MAIN MENU");
    }

    const f32 list_top = 0.215f;
    const f32 row_h    = 0.60f / static_cast<f32>(count);
    const f32 font_h   = clamp_val(row_h * 0.56f, 0.015f, 0.025f);

    for (i32 r = 0; r < count; ++r) {
        f32 ry = list_top + static_cast<f32>(r) * row_h;
        bool sel = (r == ui_state.cursor);
        if (sel) {
            ui.box_framed(0.19f, ry, 0.62f, row_h * 0.86f, 0.0025f, 1.0f, 0.84f, 0.24f, 1.0f, 0.42f, 0.08f, 0.14f, 0.94f);
            ui.text(0.205f, ry + row_h * 0.16f, font_h, ">", 1.0f, 0.88f, 0.24f);
            ui.text(0.228f, ry + row_h * 0.16f, font_h, rows[r], 1.0f, 0.98f, 0.92f);
        } else {
            ui.quad(0.19f, ry, 0.62f, row_h * 0.86f, 0.08f, 0.13f, 0.24f, 0.45f);
            ui.text(0.228f, ry + row_h * 0.16f, font_h, rows[r], 0.78f, 0.88f, 0.98f);
        }
    }

    // Bottom Menu Footer / Saved Status!
    if (ui_state.saved_flash > 0.0f && ui_state.status_msg[0]) {
        ui.text_centered(0.50f, 0.835f, 0.022f, ui_state.status_msg, 0.24f, 1.00f, 0.54f);
    } else {
        ui.text_centered(0.50f, 0.838f, 0.017f, "ARROWS / MOUSE: NAVIGATE  |  LEFT/RIGHT: CHANGE  |  ENTER: SELECT  |  ESC: BACK", 0.76f, 0.86f, 0.96f);
    }
}

}  // namespace cd
