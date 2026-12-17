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
    LARGE_INTEGER       qpc_freq{};
    LARGE_INTEGER       qpc_start{};
};

Win32State g_w32{};

void set_mouse_lock(HWND hwnd, bool lock) {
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

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE:
            if (g_w32.win) g_w32.win->should_close = true;
            return 0;
        case WM_DESTROY:
            set_mouse_lock(hwnd, false);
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
            set_mouse_lock(hwnd, false);
            return 0;
        case WM_LBUTTONDOWN:
            if (g_w32.input) {
                if (!g_w32.input->mouse_locked) {
                    set_mouse_lock(hwnd, true);
                } else {
                    g_w32.input->mouse_left = true;
                }
            }
            return 0;
        case WM_LBUTTONUP:
            if (g_w32.input) g_w32.input->mouse_left = false;
            return 0;
        case WM_KEYDOWN:
            if (g_w32.input && ((lp & (1 << 30)) == 0)) {
                if (wp == '1') g_w32.input->req_weapon      = 0;
                if (wp == '2') g_w32.input->req_weapon      = 1;
                if (wp == '3') g_w32.input->req_weapon      = 2;
                if (wp == '4') g_w32.input->req_weapon      = 3;
                if (wp == VK_TAB) g_w32.input->req_toggle_mode = true;
                if (wp == VK_F1)  g_w32.input->req_mode_fps    = true;
                if (wp == VK_F2)  g_w32.input->req_mode_6dof   = true;
                if (wp == 'N')    g_w32.input->req_new_seed    = true;
                if (wp == VK_ESCAPE) {
                    if (g_w32.input->mouse_locked) {
                        set_mouse_lock(hwnd, false);
                    } else {
                        g_w32.input->req_quit = true;
                    }
                }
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

    // Register Raw Mouse Input for crisp zero-acceleration FPS & 6DoF control.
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

void platform_poll_events(PlatformWindow& win, PlatformInputState& input) {
    g_w32.win   = &win;
    g_w32.input = &input;

    input.raw_mouse_dx    = 0.0f;
    input.raw_mouse_dy    = 0.0f;
    input.req_weapon      = -1;
    input.req_toggle_mode = false;
    input.req_mode_fps    = false;
    input.req_mode_6dof   = false;
    input.req_new_seed    = false;
    input.req_quit        = false;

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
    input.key_w     = down('W');
    input.key_a     = down('A');
    input.key_s     = down('S');
    input.key_d     = down('D');
    input.key_q     = down('Q');
    input.key_e     = down('E');
    input.key_r     = down('R');
    input.key_space = down(VK_SPACE);
    input.key_ctrl  = down(VK_CONTROL);
    input.key_shift = down(VK_SHIFT);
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
