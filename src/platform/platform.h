#pragma once

#include "core/types.h"

namespace cd {

struct PlatformInputState {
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
    i32  req_weapon      = -1;     // Keys '1'..'4' -> 0..3 Friendship Arsenal
    bool req_toggle_mode = false;  // Key 'Tab' -> toggle strictly between FPS & 6DoF
    bool req_mode_fps    = false;  // Key 'F1'
    bool req_mode_6dof   = false;  // Key 'F2'
    bool req_new_seed    = false;  // Key 'N'
    bool req_quit        = false;
    bool mouse_locked    = false;
};

struct PlatformWindow {
    void* native_handle   = nullptr;  // HWND on Windows, CAMetalLayer* on macOS
    void* native_instance = nullptr;  // HINSTANCE on Windows, NSWindow* on macOS
    u32   width           = 1280;
    u32   height          = 720;
    bool  resized         = false;
    bool  should_close    = false;
};

bool platform_create_window(PlatformWindow& win, const char* title, u32 width, u32 height);
void platform_destroy_window(PlatformWindow& win);
void platform_poll_events(PlatformWindow& win, PlatformInputState& input);
void platform_set_title(PlatformWindow& win, const char* title);
f64  platform_time_sec();
u64  platform_exe_size_bytes();

}  // namespace cd
