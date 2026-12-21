#pragma once

#include "core/config.h"
#include "core/types.h"
#include "ui/hud_menu.h"

namespace cd {

struct PlatformInputState {
    // Full portable key table indexed by KeyCode (powers customizable controls on Mac & PC!).
    bool key_down[static_cast<u32>(KeyCode::Count)] = {};

    // Convenience aliases kept updated automatically alongside key_down[].
    bool key_w      = false;
    bool key_a      = false;
    bool key_s      = false;
    bool key_d      = false;
    bool key_q      = false;
    bool key_e      = false;
    bool key_r      = false;
    bool key_space  = false;
    bool key_ctrl   = false;
    bool key_shift  = false;
    bool mouse_left = false;

    // Raw mouse deltas accumulated since last poll (unscaled raw hardware counts).
    f32 raw_mouse_dx = 0.0f;
    f32 raw_mouse_dy = 0.0f;

    // Edge-triggered actions.
    i32  req_weapon       = -1;     // Keys '1'..'5' -> 0..4 Friendship Arsenal
    i32  req_weapon_delta = 0;      // Mouse Scroll Wheel / Gamepad Y / LB-RB -> cycle unlocked weapons!
    i32  req_belt_cycle   = 0;      // Key 'G' / Gamepad D-Pad Left-Right -> cycle Duke-3D Utility Belt!
    bool req_belt_use     = false;  // Key 'F' / Gamepad D-Pad Down -> activate selected Belt item!
    bool req_belt_milk    = false;  // Key 'H' -> 1-tap quick-sip Portable Warm Milk Flask!
    i32  req_belt_tap     = -1;     // Android Touch Screen direct tap on belt card 0..4 (-1 = none)!
    bool req_zoom_cycle   = false;  // Key 'Z' / Gamepad R3 -> cycle 1x -> 2.5x -> 5x Sniper Zoom!
    bool req_toggle_mode  = false;  // Key 'Tab' -> toggle strictly between FPS & 6DoF
    bool req_mode_fps     = false;  // Key 'F1'
    bool req_mode_6dof    = false;  // Key 'F2'
    i32  req_level_step   = 0;      // Keys '[' (-1) and ']' (+1) -> step through all 10 distinct mega-maps!
    u32  req_fx_toggle    = 0;      // Keys F4=8 (Cycle), F5=1 (8-Bit), F6=2 (CRT TV), F7=3 (Hallucination), F8=4 (Disco)!
    bool req_toggle_map        = false;  // Key 'M' / Gamepad Back -> toggle Doom-style Automap!
    bool req_guide_ping        = false;  // Key 'P' / Gamepad D-Pad Up -> trigger 6DoF 3D Guide Pulse!
    bool req_toggle_camera     = false;  // Key 'V' / Gamepad X -> toggle 1st-Person <-> 3rd-Person camera (FPS & 6DoF)!
    bool req_toggle_fullscreen = false;  // Key 'F11' or Alt+Enter -> toggle Fullscreen / Windowed!
    bool req_ending_video      = false;  // Key 'F9' -> Play Old-School Limited-Motion Cartoon Ending!
    bool req_secret_credits    = false;  // Hidden Key 'F12' (or LB+RB+Back) -> Secret CDInteractive Credits Hall of Fame!
    bool req_new_seed          = false;  // Key 'N'
    bool req_quit        = false;
    bool mouse_locked    = false;

    // Universal Plug-and-Play Gamepad State (Windows: Dual XInput + DirectInput/HID PS5/PS4/Switch; macOS: GameController)!
    bool pad_connected = false;
    char pad_label[24] = {};
    char pad_diag[128] = {};
    f32  pad_lx = 0.0f, pad_ly = 0.0f;  // Left stick:  +X right, +Y forward/up
    f32  pad_rx = 0.0f, pad_ry = 0.0f;  // Right stick: +X turn right, +Y pitch up
    f32  pad_lt = 0.0f, pad_rt = 0.0f;  // Triggers [0..1]: LT=Sniper Scope, RT=Fire
    bool pad_a  = false, pad_b  = false, pad_x  = false, pad_y  = false;
    bool pad_lb = false, pad_rb = false, pad_l3 = false, pad_r3 = false;
    bool pad_start   = false, pad_back    = false;
    bool pad_a_edge  = false, pad_lb_edge = false, pad_rb_edge = false;

    // Menu navigation, custom key-rebinding & custom-resolution typing events!
    MenuEvents menu_ev{};

    bool is_bound_down(KeyCode k) const {
        u32 idx = static_cast<u32>(k);
        return (idx > 0u && idx < static_cast<u32>(KeyCode::Count)) ? key_down[idx] : false;
    }
};

struct PendingSimInput {
    f32  look_dx       = 0.0f;
    f32  look_dy       = 0.0f;
    i32  select_weapon = -1;
    i32  weapon_cycle  = 0;
    i32  belt_cycle    = 0;
    bool belt_use      = false;
    bool belt_milk     = false;
    i32  belt_tap      = -1;
    bool zoom_cycle    = false;
    bool respawn       = false;

    void clear() { *this = PendingSimInput{}; }
};

struct PlatformWindow {
    void* native_handle   = nullptr;  // HWND on Windows, CAMetalLayer* on macOS
    void* native_instance = nullptr;  // HINSTANCE on Windows, NSWindow* on macOS
    u32   width           = 1280;
    u32   height          = 720;
    bool  fullscreen      = false;
    bool  resized         = false;
    bool  should_close    = false;
};

bool platform_create_window(PlatformWindow& win, const char* title, u32 width, u32 height);
void platform_destroy_window(PlatformWindow& win);
void platform_poll_events(PlatformWindow& win, PlatformInputState& input);
void platform_set_mouse_lock(PlatformWindow& win, PlatformInputState& input, bool lock);
void platform_resize_window(PlatformWindow& win, u32 width, u32 height);
void platform_set_fullscreen(PlatformWindow& win, bool fullscreen);
void platform_set_title(PlatformWindow& win, const char* title);
void platform_set_rumble(f32 low_freq, f32 high_freq);
f64  platform_time_sec();
u64  platform_exe_size_bytes();

}  // namespace cd
