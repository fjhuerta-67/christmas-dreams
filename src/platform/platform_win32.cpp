#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "platform/platform.h"

namespace cd {

namespace {

struct Win32State {
    PlatformWindow*     win   = nullptr;
    PlatformInputState* input = nullptr;
    bool                cursor_hidden = false;
    bool                is_fullscreen = false;
    LONG                saved_style   = WS_OVERLAPPEDWINDOW;
    LONG                saved_exstyle = 0;
    WINDOWPLACEMENT     saved_wp{sizeof(WINDOWPLACEMENT)};
    LARGE_INTEGER       qpc_freq{};
    LARGE_INTEGER       qpc_start{};
};

Win32State g_w32{};

void set_mouse_lock_impl(HWND hwnd, bool lock) {
    if (!g_w32.input) return;
    g_w32.input->mouse_locked = lock;
    if (lock) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        POINT tl{rc.left, rc.top};
        POINT br{rc.right, rc.bottom};
        ClientToScreen(hwnd, &tl);
        ClientToScreen(hwnd, &br);
        RECT clip{tl.x, tl.y, br.x, br.y};
        ClipCursor(&clip);
        if (!g_w32.cursor_hidden) {
            ShowCursor(FALSE);
            g_w32.cursor_hidden = true;
        }
    } else {
        ClipCursor(nullptr);
        if (g_w32.cursor_hidden) {
            ShowCursor(TRUE);
            g_w32.cursor_hidden = false;
        }
    }
}

KeyCode win_vk_to_keycode(WPARAM wp) {
    if (wp >= 'A' && wp <= 'Z') return static_cast<KeyCode>(static_cast<u32>(KeyCode::A) + static_cast<u32>(wp - 'A'));
    if (wp >= '0' && wp <= '9') return static_cast<KeyCode>(static_cast<u32>(KeyCode::Num0) + static_cast<u32>(wp - '0'));
    if (wp >= VK_NUMPAD0 && wp <= VK_NUMPAD9) return static_cast<KeyCode>(static_cast<u32>(KeyCode::Num0) + static_cast<u32>(wp - VK_NUMPAD0));
    switch (wp) {
        case VK_SPACE:   return KeyCode::Space;
        case VK_SHIFT:
        case VK_LSHIFT:  return KeyCode::LShift;
        case VK_CONTROL:
        case VK_LCONTROL:return KeyCode::LCtrl;
        case VK_TAB:     return KeyCode::Tab;
        case VK_UP:      return KeyCode::Up;
        case VK_DOWN:    return KeyCode::Down;
        case VK_LEFT:    return KeyCode::Left;
        case VK_RIGHT:   return KeyCode::Right;
        default:         return KeyCode::None;
    }
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE:
            if (g_w32.win) g_w32.win->should_close = true;
            return 0;
        case WM_DESTROY:
            set_mouse_lock_impl(hwnd, false);
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            if (g_w32.win) {
                g_w32.win->width   = LOWORD(lp);
                g_w32.win->height  = HIWORD(lp);
                g_w32.win->resized = true;
            }
            return 0;
        case WM_KILLFOCUS:
            set_mouse_lock_impl(hwnd, false);
            return 0;
        case WM_MOUSEMOVE:
            if (g_w32.input && g_w32.win && g_w32.win->width > 0 && g_w32.win->height > 0) {
                g_w32.input->menu_ev.mouse_x_01 = static_cast<f32>(static_cast<short>(LOWORD(lp))) / static_cast<f32>(g_w32.win->width);
                g_w32.input->menu_ev.mouse_y_01 = static_cast<f32>(static_cast<short>(HIWORD(lp))) / static_cast<f32>(g_w32.win->height);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (g_w32.input) {
                g_w32.input->key_down[static_cast<u32>(KeyCode::MouseLeft)] = true;
                g_w32.input->menu_ev.any_key = KeyCode::MouseLeft;
                g_w32.input->menu_ev.mouse_click = true;
                if (g_w32.input->mouse_locked) {
                    g_w32.input->mouse_left = true;
                }
            }
            return 0;
        case WM_LBUTTONUP:
            if (g_w32.input) {
                g_w32.input->key_down[static_cast<u32>(KeyCode::MouseLeft)] = false;
                g_w32.input->mouse_left = false;
            }
            return 0;
        case WM_RBUTTONDOWN:
            if (g_w32.input) {
                g_w32.input->key_down[static_cast<u32>(KeyCode::MouseRight)] = true;
                g_w32.input->menu_ev.any_key = KeyCode::MouseRight;
            }
            return 0;
        case WM_RBUTTONUP:
            if (g_w32.input) {
                g_w32.input->key_down[static_cast<u32>(KeyCode::MouseRight)] = false;
            }
            return 0;
        case WM_SYSKEYDOWN:
            if (g_w32.input && wp == VK_RETURN && ((lp & (1 << 29)) != 0) && ((lp & (1 << 30)) == 0)) {
                g_w32.input->req_toggle_fullscreen = true;  // Alt+Enter -> Borderless Fullscreen (Direct Flip!)
                return 0;
            }
            return DefWindowProcA(hwnd, msg, wp, lp);
        case WM_SYSCHAR:
            if (wp == VK_RETURN && ((lp & (1 << 29)) != 0)) return 0;  // Silence Windows Alt+Enter beep
            return DefWindowProcA(hwnd, msg, wp, lp);
        case WM_KEYDOWN:
            if (g_w32.input && ((lp & (1 << 30)) == 0)) {
                KeyCode kc = win_vk_to_keycode(wp);
                if (kc != KeyCode::None) g_w32.input->menu_ev.any_key = kc;
                if (kc >= KeyCode::Num0 && kc <= KeyCode::Num9) {
                    g_w32.input->menu_ev.typed_digit = static_cast<char>('0' + (static_cast<int>(kc) - static_cast<int>(KeyCode::Num0)));
                }
                if (wp == '1') g_w32.input->req_weapon      = 0;  // 1: Flute
                if (wp == '2') g_w32.input->req_weapon      = 1;  // 2: CandyThrower
                if (wp == '3') g_w32.input->req_weapon      = 2;  // 3: Party Popper
                if (wp == '4') g_w32.input->req_weapon      = 3;  // 4: Confetti Grenade Launcher
                if (wp == '5') g_w32.input->req_weapon      = 4;  // 5: Whipped Cream BFG
                if (wp == VK_TAB)    g_w32.input->req_toggle_mode       = true;
                if (wp == VK_F1)     g_w32.input->req_mode_fps          = true;
                if (wp == VK_F2)     g_w32.input->req_mode_6dof         = true;
                if (wp == VK_OEM_4)  g_w32.input->req_level_step        = -1;  // '[' Prev Level
                if (wp == VK_OEM_6)  g_w32.input->req_level_step        =  1;  // ']' Next Level
                if (wp == VK_F4)     g_w32.input->req_fx_toggle         =  8;  // F4 -> Cycle All 7 Reality-Bending FX Modes!
                if (wp == VK_F5)     g_w32.input->req_fx_toggle         =  1;  // F5 -> 8-Bit Mode!
                if (wp == VK_F6)     g_w32.input->req_fx_toggle         =  2;  // F6 -> Old CRT TV Mode!
                if (wp == VK_F7)     g_w32.input->req_fx_toggle         =  3;  // F7 -> Hallucination Mode!
                if (wp == VK_F8)     g_w32.input->req_fx_toggle         =  4;  // F8 -> Lower 3D Disco Ball!
                if (wp == VK_F9)     g_w32.input->req_ending_video      = true; // F9 -> Watch Old-School Cartoon Ending!
                if (wp == VK_F11)    g_w32.input->req_toggle_fullscreen = true; // F11 -> Borderless Fullscreen!
                if (wp == 'M')       g_w32.input->req_toggle_map        = true; // M -> Toggle Doom Automap!
                if (wp == 'V')       g_w32.input->req_toggle_camera     = true; // V -> Toggle 1st-Person <-> 3rd-Person!
                if (wp == 'Z')       g_w32.input->req_zoom_cycle        = true; // Z -> Cycle Sniper Scope Zoom (2.5x / 5x)!
                if (wp == 'N')       g_w32.input->req_new_seed          = true;
                if (wp == VK_ESCAPE || wp == VK_F10) g_w32.input->menu_ev.toggle_menu = true;
                if (wp == VK_UP)     g_w32.input->menu_ev.nav_up      = true;
                if (wp == VK_DOWN)   g_w32.input->menu_ev.nav_down    = true;
                if (wp == VK_LEFT)   g_w32.input->menu_ev.nav_left    = true;
                if (wp == VK_RIGHT)  g_w32.input->menu_ev.nav_right   = true;
                if (wp == VK_RETURN) g_w32.input->menu_ev.nav_enter   = true;
                if (wp == VK_BACK)   g_w32.input->menu_ev.backspace   = true;
            }
            return 0;
        case WM_INPUT: {
            if (g_w32.input && g_w32.input->mouse_locked) {
                UINT sz = 0;
                GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, nullptr, &sz, sizeof(RAWINPUTHEADER));
                if (sz > 0 && sz <= 128) {
                    alignas(8) u8 buf[128];
                    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, buf, &sz, sizeof(RAWINPUTHEADER)) == sz) {
                        const auto* raw = reinterpret_cast<const RAWINPUT*>(buf);
                        if (raw->header.dwType == RIM_TYPEMOUSE) {
                            g_w32.input->raw_mouse_dx += static_cast<f32>(raw->data.mouse.lLastX);
                            g_w32.input->raw_mouse_dy += static_cast<f32>(raw->data.mouse.lLastY);
                        }
                    }
                }
            }
            return 0;
        }
        default:
            return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

}  // namespace

bool platform_create_window(PlatformWindow& win, const char* title, u32 width, u32 height) {
    // Enable Per-Monitor DPI Awareness V2 dynamically (0 extra libs) so 4K/QHD Fullscreen uses exact physical pixels!
    if (HMODULE u32mod = GetModuleHandleA("user32.dll")) {
        using SetDpiCtxFn = BOOL(WINAPI*)(void*);
        if (auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(u32mod, "SetProcessDpiAwarenessContext"))) {
            fn(reinterpret_cast<void*>(static_cast<intptr_t>(-4)));  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
        } else {
            using SetDpiAwareFn = BOOL(WINAPI*)();
            if (auto fn2 = reinterpret_cast<SetDpiAwareFn>(GetProcAddress(u32mod, "SetProcessDPIAware"))) fn2();
        }
    }

    QueryPerformanceFrequency(&g_w32.qpc_freq);
    QueryPerformanceCounter(&g_w32.qpc_start);

    HINSTANCE hinst = GetModuleHandleA(nullptr);
    WNDCLASSA wc{};
    wc.style         = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = hinst;
    wc.hCursor       = LoadCursorA(nullptr, IDC_ARROW);
    wc.lpszClassName = "ChristmasDreamsWndClass";
    RegisterClassA(&wc);

    RECT rc{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

    HWND hwnd = CreateWindowExA(
        0,
        wc.lpszClassName,
        title,
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left,
        rc.bottom - rc.top,
        nullptr, nullptr, hinst, nullptr);
    if (!hwnd) return false;

    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage     = 0x02;
    rid.dwFlags     = 0;
    rid.hwndTarget  = hwnd;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));

    win.native_handle   = hwnd;
    win.native_instance = hinst;
    win.width           = width;
    win.height          = height;
    win.resized         = false;
    win.should_close    = false;
    g_w32.win           = &win;
    return true;
}

void platform_destroy_window(PlatformWindow& win) {
    if (win.native_handle) {
        DestroyWindow(static_cast<HWND>(win.native_handle));
        win.native_handle = nullptr;
    }
    g_w32.win   = nullptr;
    g_w32.input = nullptr;
}

void platform_set_mouse_lock(PlatformWindow& win, PlatformInputState& input, bool lock) {
    g_w32.input = &input;
    if (win.native_handle) {
        set_mouse_lock_impl(static_cast<HWND>(win.native_handle), lock);
    }
}

void platform_resize_window(PlatformWindow& win, u32 width, u32 height) {
    if (!win.native_handle || g_w32.is_fullscreen) {
        win.resized = true;
        return;
    }
    HWND hwnd = static_cast<HWND>(win.native_handle);
    RECT rc{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(hwnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
    win.width   = width;
    win.height  = height;
    win.resized = true;
}

void platform_set_fullscreen(PlatformWindow& win, bool fullscreen) {
    if (!win.native_handle) return;
    HWND hwnd = static_cast<HWND>(win.native_handle);
    if (fullscreen == g_w32.is_fullscreen) {
        win.fullscreen = fullscreen;
        return;
    }

    if (fullscreen) {
        g_w32.saved_wp.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(hwnd, &g_w32.saved_wp);
        g_w32.saved_style   = GetWindowLongA(hwnd, GWL_STYLE);
        g_w32.saved_exstyle = GetWindowLongA(hwnd, GWL_EXSTYLE);

        MONITORINFO mi{sizeof(MONITORINFO)};
        if (GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            if (IsZoomed(hwnd)) ShowWindow(hwnd, SW_RESTORE);
            LONG fs_style = (g_w32.saved_style & ~(WS_OVERLAPPEDWINDOW | WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME | WS_MAXIMIZE))
                          | WS_POPUP | WS_VISIBLE;
            LONG fs_ex    = g_w32.saved_exstyle & ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE);
            SetWindowLongA(hwnd, GWL_STYLE, fs_style);
            SetWindowLongA(hwnd, GWL_EXSTYLE, fs_ex);

            int w = mi.rcMonitor.right - mi.rcMonitor.left;
            int h = mi.rcMonitor.bottom - mi.rcMonitor.top;
            SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, w, h,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            UpdateWindow(hwnd);

            RECT rc{};
            GetClientRect(hwnd, &rc);
            int cw = rc.right - rc.left;
            int ch = rc.bottom - rc.top;
            win.width      = static_cast<u32>(cw > 1 ? cw : (w > 1 ? w : 1));
            win.height     = static_cast<u32>(ch > 1 ? ch : (h > 1 ? h : 1));
            win.fullscreen = true;
            win.resized    = true;
            g_w32.is_fullscreen = true;
            if (g_w32.input && g_w32.input->mouse_locked) set_mouse_lock_impl(hwnd, true);
        }
    } else {
        SetWindowLongA(hwnd, GWL_STYLE, (g_w32.saved_style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowLongA(hwnd, GWL_EXSTYLE, g_w32.saved_exstyle);
        SetWindowPlacement(hwnd, &g_w32.saved_wp);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        win.width      = static_cast<u32>((rc.right - rc.left) > 1 ? (rc.right - rc.left) : 1280);
        win.height     = static_cast<u32>((rc.bottom - rc.top) > 1 ? (rc.bottom - rc.top) : 720);
        win.fullscreen = false;
        win.resized    = true;
        g_w32.is_fullscreen = false;
        if (g_w32.input && g_w32.input->mouse_locked) set_mouse_lock_impl(hwnd, true);
    }
}

void platform_poll_events(PlatformWindow& win, PlatformInputState& input) {
    g_w32.win   = &win;
    g_w32.input = &input;

    input.raw_mouse_dx    = 0.0f;
    input.raw_mouse_dy    = 0.0f;
    input.req_weapon      = -1;
    input.req_zoom_cycle  = false;
    input.req_toggle_mode = false;
    input.req_mode_fps    = false;
    input.req_mode_6dof   = false;
    input.req_level_step  = 0;
    input.req_fx_toggle   = 0;
    input.req_toggle_map        = false;
    input.req_toggle_camera     = false;
    input.req_toggle_fullscreen = false;
    input.req_ending_video      = false;
    input.req_new_seed          = false;
    input.req_quit        = false;

    f32 keep_mx = input.menu_ev.mouse_x_01;
    f32 keep_my = input.menu_ev.mouse_y_01;
    input.menu_ev = MenuEvents{};
    input.menu_ev.mouse_x_01 = keep_mx;
    input.menu_ev.mouse_y_01 = keep_my;

    MSG msg{};
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            win.should_close = true;
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    auto down = [](int vk) -> bool { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    for (int ch = 'A'; ch <= 'Z'; ++ch) {
        input.key_down[static_cast<u32>(KeyCode::A) + static_cast<u32>(ch - 'A')] = down(ch);
    }
    for (int d = '0'; d <= '9'; ++d) {
        input.key_down[static_cast<u32>(KeyCode::Num0) + static_cast<u32>(d - '0')] = down(d);
    }
    input.key_down[static_cast<u32>(KeyCode::Space)]  = down(VK_SPACE);
    input.key_down[static_cast<u32>(KeyCode::LShift)] = down(VK_SHIFT);
    input.key_down[static_cast<u32>(KeyCode::LCtrl)]  = down(VK_CONTROL);
    input.key_down[static_cast<u32>(KeyCode::Tab)]    = down(VK_TAB);
    input.key_down[static_cast<u32>(KeyCode::Up)]     = down(VK_UP);
    input.key_down[static_cast<u32>(KeyCode::Down)]   = down(VK_DOWN);
    input.key_down[static_cast<u32>(KeyCode::Left)]   = down(VK_LEFT);
    input.key_down[static_cast<u32>(KeyCode::Right)]  = down(VK_RIGHT);

    input.key_w     = input.is_bound_down(KeyCode::W);
    input.key_a     = input.is_bound_down(KeyCode::A);
    input.key_s     = input.is_bound_down(KeyCode::S);
    input.key_d     = input.is_bound_down(KeyCode::D);
    input.key_q     = input.is_bound_down(KeyCode::Q);
    input.key_e     = input.is_bound_down(KeyCode::E);
    input.key_r     = input.is_bound_down(KeyCode::R);
    input.key_space = input.is_bound_down(KeyCode::Space);
    input.key_ctrl  = input.is_bound_down(KeyCode::LCtrl);
    input.key_shift = input.is_bound_down(KeyCode::LShift);
}

void platform_set_title(PlatformWindow& win, const char* title) {
    if (win.native_handle && title) {
        SetWindowTextA(static_cast<HWND>(win.native_handle), title);
    }
}

f64 platform_time_sec() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<f64>(now.QuadPart - g_w32.qpc_start.QuadPart) /
           static_cast<f64>(g_w32.qpc_freq.QuadPart);
}

u64 platform_exe_size_bytes() {
    char path[MAX_PATH];
    DWORD len = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return 0;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fad)) return 0;
    return (static_cast<u64>(fad.nFileSizeHigh) << 32) | static_cast<u64>(fad.nFileSizeLow);
}

}  // namespace cd

#endif  // _WIN32
