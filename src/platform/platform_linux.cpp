#if defined(__linux__) && !defined(__ANDROID__)

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "platform/platform.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#undef None
#undef Bool
#undef Status
#include <fcntl.h>
#include <linux/input.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace cd {

namespace {

constexpr int kMaxLinuxPads = 4;

struct LinuxPadSlot {
    int  fd       = -1;
    int  dev_num  = -1;
    bool is_evdev = false;
    bool is_sony  = false;
    char name[24] = {};
    f32  axes[12] = {};
    bool btns[20] = {};
    bool dpad[4]  = {};  // U, D, L, R (evdev digital dpad fallback)
    int  abs_min[8] = {};  // X, Y, Z(LT), RX, RY, RZ(RT), HAT0X, HAT0Y
    int  abs_max[8] = {};
    bool had_event  = false;
};

struct LinuxState {
    Display*  dpy       = nullptr;
    Window    win       = 0;
    Atom      wm_delete = 0;
    Cursor    blank_cur = 0;
    bool      locked    = false;
    bool      warping   = false;
    int       last_mx   = -1;
    int       last_my   = -1;
    f64       start_t   = 0.0;

    // Multi-device Hot-Swap Linux / Steam Deck / ROG Ally (Bazzite/SteamOS) Gamepad Stack (joydev + evdev fallback!)
    LinuxPadSlot pads[kMaxLinuxPads]{};
    int       active_pad   = -1;
    int       pad_probe_cd = 0;
    bool      prev_a = false, prev_b = false, prev_x = false, prev_y = false;
    bool      prev_lb = false, prev_rb = false, prev_r3 = false;
    bool      prev_start = false, prev_back = false;
    bool      prev_dup = false, prev_ddown = false, prev_dleft = false, prev_dright = false;
    f64       stick_nav_next_t = 0.0;
};

LinuxState g_lin{};

f64 raw_mono_sec() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<f64>(ts.tv_sec) + static_cast<f64>(ts.tv_nsec) * 1e-9;
}

KeyCode keysym_to_keycode(KeySym ks) {
    if (ks >= XK_a && ks <= XK_z) return static_cast<KeyCode>(static_cast<u32>(KeyCode::A) + static_cast<u32>(ks - XK_a));
    if (ks >= XK_A && ks <= XK_Z) return static_cast<KeyCode>(static_cast<u32>(KeyCode::A) + static_cast<u32>(ks - XK_A));
    if (ks >= XK_0 && ks <= XK_9) return static_cast<KeyCode>(static_cast<u32>(KeyCode::Num0) + static_cast<u32>(ks - XK_0));
    switch (ks) {
        case XK_space:     return KeyCode::Space;
        case XK_Shift_L:
        case XK_Shift_R:   return KeyCode::LShift;
        case XK_Control_L:
        case XK_Control_R: return KeyCode::LCtrl;
        case XK_Tab:       return KeyCode::Tab;
        case XK_Up:        return KeyCode::Up;
        case XK_Down:      return KeyCode::Down;
        case XK_Left:      return KeyCode::Left;
        case XK_Right:     return KeyCode::Right;
        default:           return KeyCode::None;
    }
}

void sync_legacy_keys(PlatformInputState& in) {
    in.key_w      = in.is_bound_down(KeyCode::W);
    in.key_a      = in.is_bound_down(KeyCode::A);
    in.key_s      = in.is_bound_down(KeyCode::S);
    in.key_d      = in.is_bound_down(KeyCode::D);
    in.key_q      = in.is_bound_down(KeyCode::Q);
    in.key_e      = in.is_bound_down(KeyCode::E);
    in.key_r      = in.is_bound_down(KeyCode::R);
    in.key_space  = in.is_bound_down(KeyCode::Space);
    in.key_ctrl   = in.is_bound_down(KeyCode::LCtrl);
    in.key_shift  = in.is_bound_down(KeyCode::LShift);
    in.mouse_left = in.is_bound_down(KeyCode::MouseLeft);
}

void apply_deadzone(f32 ix, f32 iy, f32 dz, bool look_curve, f32& ox, f32& oy) {
    f32 m = std::sqrt(ix * ix + iy * iy);
    if (m <= dz) { ox = 0.0f; oy = 0.0f; return; }
    f32 n = clamp_val((m - dz) / (1.0f - dz), 0.0f, 1.0f);
    // Console-FPS dual-zone look curve: silky precision at small tilts + crisp 1.22x outer-rim turnaround boost!
    f32 g = look_curve ? ((0.55f * n + 0.45f * n * n) * (n > 0.88f ? (1.0f + (n - 0.88f) * 1.85f) : 1.0f)) : n;
    ox = (ix / m) * g;
    oy = (iy / m) * g;
}

bool is_sony_pad_name(const char* name) {
    return std::strstr(name, "DualSense") || std::strstr(name, "DualShock") ||
           std::strstr(name, "Wireless Controller") || std::strstr(name, "Sony") ||
           std::strstr(name, "PS5") || std::strstr(name, "PS4");
}

bool ev_test_bit(const u8* bits, int bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0u;
}

f32 norm_evdev_abs(int val, int mn, int mx, bool trigger_01) {
    if (mx <= mn) return 0.0f;
    f32 t = clamp_val(static_cast<f32>(val - mn) / static_cast<f32>(mx - mn), 0.0f, 1.0f);
    return trigger_01 ? t : (t * 2.0f - 1.0f);
}

void close_linux_pad_slot(int idx) {
    if (idx < 0 || idx >= kMaxLinuxPads) return;
    if (g_lin.pads[idx].fd >= 0) close(g_lin.pads[idx].fd);
    g_lin.pads[idx] = LinuxPadSlot{};
    if (g_lin.active_pad == idx) g_lin.active_pad = -1;
}

bool linux_pad_already_open(bool is_evdev, int dev_num) {
    for (int i = 0; i < kMaxLinuxPads; ++i) {
        if (g_lin.pads[i].fd >= 0 && g_lin.pads[i].is_evdev == is_evdev && g_lin.pads[i].dev_num == dev_num) return true;
    }
    return false;
}

int find_free_linux_pad_slot() {
    for (int i = 0; i < kMaxLinuxPads; ++i) {
        if (g_lin.pads[i].fd < 0) return i;
    }
    return -1;
}

void probe_linux_gamepads() {
    // 1. Scan /dev/input/js0..15 (hot-plug friendly: keeps up to 4 real gamepads open simultaneously!)
    int js_open = 0;
    for (int i = 0; i < kMaxLinuxPads; ++i) {
        if (g_lin.pads[i].fd >= 0 && !g_lin.pads[i].is_evdev) ++js_open;
    }
    for (int d = 0; d < 16; ++d) {
        if (linux_pad_already_open(false, d)) continue;
        int slot = find_free_linux_pad_slot();
        if (slot < 0) break;
        char dev[32];
        std::snprintf(dev, sizeof(dev), "/dev/input/js%d", d);
        int fd = open(dev, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        u8 n_axes = 0, n_btns = 0;
        ioctl(fd, JSIOCGAXES, &n_axes);
        ioctl(fd, JSIOCGBUTTONS, &n_btns);
        if (n_axes < 4u || n_btns < 8u) { close(fd); continue; }
        char name[64] = "LINUX PAD";
        ioctl(fd, JSIOCGNAME(sizeof(name)), name);
        LinuxPadSlot& p = g_lin.pads[slot];
        p = LinuxPadSlot{};
        p.fd       = fd;
        p.dev_num  = d;
        p.is_evdev = false;
        p.is_sony  = is_sony_pad_name(name);
        p.axes[2]  = -1.0f;  // Triggers rest at -1 on joydev until first init event
        p.axes[5]  = -1.0f;
        std::snprintf(p.name, sizeof(p.name), "%.23s", name);
        ++js_open;
    }

    // 2. Fallback: Scan /dev/input/event0..31 (evdev) when no joydev pads exist (Flatpak / Bazzite / modern kernels!)
    if (js_open == 0) {
        for (int d = 0; d < 32; ++d) {
            if (linux_pad_already_open(true, d)) continue;
            int slot = find_free_linux_pad_slot();
            if (slot < 0) break;
            char dev[32];
            std::snprintf(dev, sizeof(dev), "/dev/input/event%d", d);
            int fd = open(dev, O_RDONLY | O_NONBLOCK);
            if (fd < 0) continue;
            u8 ev_bits[(EV_MAX + 7) / 8] = {};
            u8 key_bits[(KEY_MAX + 7) / 8] = {};
            u8 abs_bits[(ABS_MAX + 7) / 8] = {};
            if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) < 0 ||
                !ev_test_bit(ev_bits, EV_KEY) || !ev_test_bit(ev_bits, EV_ABS) ||
                ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0 ||
                ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) < 0 ||
                !ev_test_bit(key_bits, BTN_SOUTH) || !ev_test_bit(abs_bits, ABS_X) || !ev_test_bit(abs_bits, ABS_Y)) {
                close(fd);
                continue;
            }
            char name[64] = "EVDEV PAD";
            ioctl(fd, EVIOCGNAME(sizeof(name)), name);
            LinuxPadSlot& p = g_lin.pads[slot];
            p = LinuxPadSlot{};
            p.fd       = fd;
            p.dev_num  = d;
            p.is_evdev = true;
            p.is_sony  = is_sony_pad_name(name);
            std::snprintf(p.name, sizeof(p.name), "%.23s", name);
            const int codes[8] = {ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_HAT0X, ABS_HAT0Y};
            for (int k = 0; k < 8; ++k) {
                struct input_absinfo ai{};
                if (ioctl(fd, EVIOCGABS(codes[k]), &ai) == 0 && ai.maximum > ai.minimum) {
                    p.abs_min[k] = ai.minimum;
                    p.abs_max[k] = ai.maximum;
                } else {
                    p.abs_min[k] = -32768;
                    p.abs_max[k] =  32767;
                }
            }
        }
    }
}

void poll_linux_gamepad(PlatformInputState& in) {
    in.pad_connected = false;
    in.pad_label[0]  = '\0';
    in.pad_lx = in.pad_ly = in.pad_rx = in.pad_ry = 0.0f;
    in.pad_lt = in.pad_rt = 0.0f;
    in.pad_a = in.pad_b = in.pad_x = in.pad_y = false;
    in.pad_lb = in.pad_rb = in.pad_l3 = in.pad_r3 = false;
    in.pad_start = in.pad_back = false;
    in.pad_a_edge = in.pad_lb_edge = in.pad_rb_edge = false;

    if (--g_lin.pad_probe_cd <= 0) {
        g_lin.pad_probe_cd = 45;  // Re-scan periodically for hot-plugged / mode-switched ROG Ally & Steam Deck pads!
        probe_linux_gamepads();
    }

    int best_active = -1;
    int first_open  = -1;

    for (int i = 0; i < kMaxLinuxPads; ++i) {
        LinuxPadSlot& p = g_lin.pads[i];
        if (p.fd < 0) continue;
        p.had_event = false;
        if (!p.is_evdev) {
            struct js_event ev{};
            ssize_t n = 0;
            while ((n = read(p.fd, &ev, sizeof(ev))) == static_cast<ssize_t>(sizeof(ev))) {
                bool is_init = (ev.type & JS_EVENT_INIT) != 0;
                u8 t = ev.type & ~JS_EVENT_INIT;
                if (t == JS_EVENT_AXIS && ev.number < 12) {
                    p.axes[ev.number] = clamp_val(static_cast<f32>(ev.value) / 32767.0f, -1.0f, 1.0f);
                    if (!is_init && std::fabs(p.axes[ev.number]) > 0.25f) p.had_event = true;
                } else if (t == JS_EVENT_BUTTON && ev.number < 20) {
                    p.btns[ev.number] = (ev.value != 0);
                    if (!is_init) p.had_event = true;
                }
            }
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                close_linux_pad_slot(i);
                g_lin.pad_probe_cd = 0;  // Immediately scan for the newly hot-swapped device!
                continue;
            }
        } else {
            struct input_event ev{};
            ssize_t n = 0;
            while ((n = read(p.fd, &ev, sizeof(ev))) == static_cast<ssize_t>(sizeof(ev))) {
                if (ev.type == EV_ABS) {
                    switch (ev.code) {
                        case ABS_X:     p.axes[0] = norm_evdev_abs(ev.value, p.abs_min[0], p.abs_max[0], false); if (std::fabs(p.axes[0]) > 0.25f) p.had_event = true; break;
                        case ABS_Y:     p.axes[1] = norm_evdev_abs(ev.value, p.abs_min[1], p.abs_max[1], false); if (std::fabs(p.axes[1]) > 0.25f) p.had_event = true; break;
                        case ABS_Z:     p.axes[2] = norm_evdev_abs(ev.value, p.abs_min[2], p.abs_max[2], true) * 2.0f - 1.0f; if (p.axes[2] > -0.5f) p.had_event = true; break;
                        case ABS_RX:    p.axes[3] = norm_evdev_abs(ev.value, p.abs_min[3], p.abs_max[3], false); if (std::fabs(p.axes[3]) > 0.25f) p.had_event = true; break;
                        case ABS_RY:    p.axes[4] = norm_evdev_abs(ev.value, p.abs_min[4], p.abs_max[4], false); if (std::fabs(p.axes[4]) > 0.25f) p.had_event = true; break;
                        case ABS_RZ:    p.axes[5] = norm_evdev_abs(ev.value, p.abs_min[5], p.abs_max[5], true) * 2.0f - 1.0f; if (p.axes[5] > -0.5f) p.had_event = true; break;
                        case ABS_HAT0X: p.axes[6] = static_cast<f32>(clamp_val(ev.value, -1, 1)); p.had_event = true; break;
                        case ABS_HAT0Y: p.axes[7] = static_cast<f32>(clamp_val(ev.value, -1, 1)); p.had_event = true; break;
                        default: break;
                    }
                } else if (ev.type == EV_KEY) {
                    bool dn = (ev.value != 0);
                    p.had_event = true;
                    switch (ev.code) {
                        case BTN_SOUTH:  p.btns[0] = dn; break;
                        case BTN_EAST:   p.btns[1] = dn; break;
                        case BTN_NORTH:  p.btns[p.is_sony ? 3 : 2] = dn; break;
                        case BTN_WEST:   p.btns[p.is_sony ? 2 : 3] = dn; break;
                        case BTN_TL:     p.btns[4] = dn; break;
                        case BTN_TR:     p.btns[5] = dn; break;
                        case BTN_SELECT: p.btns[6] = dn; break;
                        case BTN_START:  p.btns[7] = dn; break;
                        case BTN_THUMBL: p.btns[9] = dn; break;
                        case BTN_THUMBR: p.btns[10] = dn; break;
                        case BTN_TL2:    if (dn) p.axes[2] = 1.0f; else if (p.axes[2] > 0.9f) p.axes[2] = -1.0f; break;
                        case BTN_TR2:    if (dn) p.axes[5] = 1.0f; else if (p.axes[5] > 0.9f) p.axes[5] = -1.0f; break;
                        case BTN_DPAD_UP:    p.dpad[0] = dn; break;
                        case BTN_DPAD_DOWN:  p.dpad[1] = dn; break;
                        case BTN_DPAD_LEFT:  p.dpad[2] = dn; break;
                        case BTN_DPAD_RIGHT: p.dpad[3] = dn; break;
                        default: break;
                    }
                }
            }
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                close_linux_pad_slot(i);
                g_lin.pad_probe_cd = 0;
                continue;
            }
        }
        if (first_open < 0) first_open = i;
        if (p.had_event) best_active = i;
    }

    if (best_active >= 0) {
        g_lin.active_pad = best_active;
    } else if (g_lin.active_pad < 0 || g_lin.pads[g_lin.active_pad].fd < 0) {
        g_lin.active_pad = first_open;
    }
    if (g_lin.active_pad < 0) return;

    const LinuxPadSlot& p = g_lin.pads[g_lin.active_pad];
    in.pad_connected = true;
    std::snprintf(in.pad_label, sizeof(in.pad_label), "%s", p.name);
    apply_deadzone(p.axes[0], -p.axes[1], 0.16f, false, in.pad_lx, in.pad_ly);
    apply_deadzone(p.axes[3], -p.axes[4], 0.14f, true,  in.pad_rx, in.pad_ry);
    in.pad_lt = clamp_val((p.axes[2] + 1.0f) * 0.5f, 0.0f, 1.0f);
    in.pad_rt = clamp_val((p.axes[5] + 1.0f) * 0.5f, 0.0f, 1.0f);

    if (!p.is_evdev && p.is_sony) {
        // Linux hid-playstation joydev mapping (DualSense / DualShock 4 — Bazzite HHD default on ROG Ally!):
        in.pad_a     = p.btns[0];
        in.pad_b     = p.btns[1];
        in.pad_y     = p.btns[2];
        in.pad_x     = p.btns[3];
        in.pad_lb    = p.btns[4];
        in.pad_rb    = p.btns[5];
        if (p.btns[6]) in.pad_lt = 1.0f;
        if (p.btns[7]) in.pad_rt = 1.0f;
        in.pad_back  = p.btns[8];
        in.pad_start = p.btns[9];
        in.pad_l3    = p.btns[11];
        in.pad_r3    = p.btns[12];
    } else {
        in.pad_a     = p.btns[0];
        in.pad_b     = p.btns[1];
        in.pad_x     = p.btns[2];
        in.pad_y     = p.btns[3];
        in.pad_lb    = p.btns[4];
        in.pad_rb    = p.btns[5];
        in.pad_back  = p.btns[6];
        in.pad_start = p.btns[7];
        in.pad_l3    = p.btns[9];
        in.pad_r3    = p.btns[10];
    }

    in.pad_a_edge  = in.pad_a  && !g_lin.prev_a;
    in.pad_lb_edge = in.pad_lb && !g_lin.prev_lb;
    in.pad_rb_edge = in.pad_rb && !g_lin.prev_rb;
    if (in.pad_start && !g_lin.prev_start) in.menu_ev.toggle_menu = true;
    if (in.pad_a_edge)                     in.menu_ev.nav_enter   = true;
    if (in.pad_b && !g_lin.prev_b)         in.menu_ev.nav_back    = true;
    if (in.pad_x && !g_lin.prev_x)         in.req_toggle_camera   = true;
    if (in.pad_y && !g_lin.prev_y)         in.req_weapon_delta   += 1;
    if (in.pad_r3 && !g_lin.prev_r3)       in.req_zoom_cycle      = true;
    if (in.pad_back && !g_lin.prev_back) {
        if (in.pad_lb && in.pad_rb) in.req_secret_credits = true;
        else                        in.req_toggle_map     = true;
    }
    const bool dup    = (p.axes[7] < -0.5f) || p.dpad[0];
    const bool ddown  = (p.axes[7] >  0.5f) || p.dpad[1];
    const bool dleft  = (p.axes[6] < -0.5f) || p.dpad[2];
    const bool dright = (p.axes[6] >  0.5f) || p.dpad[3];
    // Instant edge-triggered D-Pad response for razor-sharp Steam Deck / ROG Ally menu & Utility Belt navigation!
    if (dup    && !g_lin.prev_dup)    { in.menu_ev.nav_up    = true; in.req_guide_ping = true; }
    if (ddown  && !g_lin.prev_ddown)  { in.menu_ev.nav_down  = true; in.req_belt_use    = true; }
    if (dleft  && !g_lin.prev_dleft)  { in.menu_ev.nav_left  = true; in.req_belt_cycle -= 1; }
    if (dright && !g_lin.prev_dright) { in.menu_ev.nav_right = true; in.req_belt_cycle += 1; }

    f64 now = platform_time_sec();
    const bool stick_dir = (std::fabs(in.pad_ly) > 0.50f || std::fabs(in.pad_lx) > 0.50f);
    if (stick_dir) {
        if (now >= g_lin.stick_nav_next_t) {
            if (in.pad_ly >  0.50f) in.menu_ev.nav_up    = true;
            if (in.pad_ly < -0.50f) in.menu_ev.nav_down  = true;
            if (in.pad_lx < -0.50f) in.menu_ev.nav_left  = true;
            if (in.pad_lx >  0.50f) in.menu_ev.nav_right = true;
            g_lin.stick_nav_next_t = now + 0.19;
        }
    } else {
        g_lin.stick_nav_next_t = 0.0;  // Returning stick to center resets timer immediately for rapid flicks!
    }
    g_lin.prev_a = in.pad_a; g_lin.prev_b = in.pad_b; g_lin.prev_x = in.pad_x; g_lin.prev_y = in.pad_y;
    g_lin.prev_lb = in.pad_lb; g_lin.prev_rb = in.pad_rb; g_lin.prev_r3 = in.pad_r3;
    g_lin.prev_start = in.pad_start; g_lin.prev_back = in.pad_back;
    g_lin.prev_dup = dup; g_lin.prev_ddown = ddown; g_lin.prev_dleft = dleft; g_lin.prev_dright = dright;
}

}  // namespace

bool platform_create_window(PlatformWindow& win, const char* title, u32 width, u32 height) {
    g_lin.start_t = raw_mono_sec();
    g_lin.dpy = XOpenDisplay(nullptr);
    if (!g_lin.dpy) return false;

    int scr = DefaultScreen(g_lin.dpy);
    Window root = RootWindow(g_lin.dpy, scr);
    XSetWindowAttributes swa{};
    swa.event_mask = ExposureMask | StructureNotifyMask | KeyPressMask | KeyReleaseMask |
                     ButtonPressMask | ButtonReleaseMask | PointerMotionMask | FocusChangeMask;
    g_lin.win = XCreateWindow(g_lin.dpy, root, 0, 0, width, height, 0, CopyFromParent,
                              InputOutput, CopyFromParent, CWEventMask, &swa);
    if (!g_lin.win) return false;

    g_lin.wm_delete = XInternAtom(g_lin.dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(g_lin.dpy, g_lin.win, &g_lin.wm_delete, 1);
    XStoreName(g_lin.dpy, g_lin.win, title ? title : "CDInteractive - Christmas Dreams");

    // Set WM_CLASS & procedural 32x32 _NET_WM_ICON (Gingerbread Hero with Santa Hat!) for SteamOS/KDE/GNOME taskbar!
    XClassHint ch{};
    char cls_name[] = "ChristmasDreams";
    ch.res_name  = cls_name;
    ch.res_class = cls_name;
    XSetClassHint(g_lin.dpy, g_lin.win, &ch);
    {
        unsigned long icon_data[2 + 32 * 32];
        icon_data[0] = 32;
        icon_data[1] = 32;
        for (int py = 0; py < 32; ++py) {
            f32 ny = (static_cast<f32>(py) + 0.5f) / 16.0f - 1.0f;
            for (int px = 0; px < 32; ++px) {
                f32 nx = (static_cast<f32>(px) + 0.5f) / 16.0f - 1.0f;
                f32 r2 = nx * nx + ny * ny;
                u32 argb = 0x00000000u;
                if (r2 <= 0.96f) {
                    argb = (r2 > 0.78f) ? (((px + py) & 4) ? 0xFFF2142Eu : 0xFFFFFAF5u) : 0xFF0E1D4Au;
                    f32 dh = std::hypot(nx, ny + 0.08f);
                    f32 db = std::hypot(nx * 1.15f, ny - 0.52f);
                    if (dh < 0.42f || db < 0.36f) argb = 0xFFC26B2Bu;  // Baked gingerbread hero
                    if (std::hypot(nx + 0.14f, ny + 0.14f) < 0.08f || std::hypot(nx - 0.14f, ny + 0.14f) < 0.08f) argb = 0xFF1A0E0Cu;
                    if (ny > -0.04f && ny < 0.18f && std::fabs(std::hypot(nx, ny + 0.05f) - 0.19f) < 0.05f) argb = 0xFFFFFDF8u;
                    if (std::hypot(nx, ny - 0.36f) < 0.08f) argb = 0xFF24E65Cu;  // Emerald gumdrop
                    if (std::hypot(nx, ny - 0.58f) < 0.08f) argb = 0xFFFFD424u;  // Gold gumdrop
                    if (ny < -0.34f && ny > -0.78f && std::fabs(nx - (-0.10f - (ny + 0.34f) * 0.65f)) < (0.34f + (ny + 0.34f) * 0.65f)) argb = 0xFFE61626u;
                    if (std::fabs(ny + 0.36f) < 0.09f && std::fabs(nx) < 0.38f) argb = 0xFFFFFFFFu;
                    if (std::hypot(nx - 0.32f, ny + 0.68f) < 0.13f) argb = 0xFFFFFFFFu;
                }
                icon_data[2 + py * 32 + px] = static_cast<unsigned long>(argb);
            }
        }
        Atom net_icon = XInternAtom(g_lin.dpy, "_NET_WM_ICON", False);
        XChangeProperty(g_lin.dpy, g_lin.win, net_icon, XA_CARDINAL, 32, PropModeReplace,
                        reinterpret_cast<const unsigned char*>(icon_data), 2 + 32 * 32);
    }

    // Invisible 1x1 cursor for clean FPS/6DoF mouse-lock!
    char zero = 0;
    XColor black{};
    Pixmap pm = XCreateBitmapFromData(g_lin.dpy, g_lin.win, &zero, 1, 1);
    g_lin.blank_cur = XCreatePixmapCursor(g_lin.dpy, pm, pm, &black, &black, 0, 0);
    XFreePixmap(g_lin.dpy, pm);

    XMapWindow(g_lin.dpy, g_lin.win);
    XFlush(g_lin.dpy);

    win.native_instance = g_lin.dpy;
    win.native_handle   = reinterpret_cast<void*>(static_cast<std::uintptr_t>(g_lin.win));
    win.width           = width;
    win.height          = height;
    win.fullscreen      = false;
    win.resized         = false;
    win.should_close    = false;
    return true;
}

void platform_destroy_window(PlatformWindow& win) {
    for (int i = 0; i < kMaxLinuxPads; ++i) close_linux_pad_slot(i);
    if (g_lin.dpy) {
        if (g_lin.blank_cur) { XFreeCursor(g_lin.dpy, g_lin.blank_cur); g_lin.blank_cur = 0; }
        if (g_lin.win) { XDestroyWindow(g_lin.dpy, g_lin.win); g_lin.win = 0; }
        XCloseDisplay(g_lin.dpy);
        g_lin.dpy = nullptr;
    }
    win.native_handle   = nullptr;
    win.native_instance = nullptr;
}

void platform_set_mouse_lock(PlatformWindow& win, PlatformInputState& input, bool lock) {
    g_lin.locked       = lock;
    input.mouse_locked = lock;
    if (!g_lin.dpy || !g_lin.win) return;
    if (lock) {
        XDefineCursor(g_lin.dpy, g_lin.win, g_lin.blank_cur);
        int cx = static_cast<int>(win.width / 2u);
        int cy = static_cast<int>(win.height / 2u);
        g_lin.warping = true;
        g_lin.last_mx = cx;
        g_lin.last_my = cy;
        XWarpPointer(g_lin.dpy, 0L, g_lin.win, 0, 0, 0, 0, cx, cy);
        XFlush(g_lin.dpy);
    } else {
        XUndefineCursor(g_lin.dpy, g_lin.win);
        XFlush(g_lin.dpy);
    }
}

void platform_resize_window(PlatformWindow& win, u32 width, u32 height) {
    if (!g_lin.dpy || !g_lin.win) return;
    XResizeWindow(g_lin.dpy, g_lin.win, width, height);
    XFlush(g_lin.dpy);
    win.width   = width;
    win.height  = height;
    win.resized = true;
}

void platform_set_fullscreen(PlatformWindow& win, bool fullscreen) {
    if (!g_lin.dpy || !g_lin.win || win.fullscreen == fullscreen) return;
    Atom wm_state = XInternAtom(g_lin.dpy, "_NET_WM_STATE", False);
    Atom fs_atom  = XInternAtom(g_lin.dpy, "_NET_WM_STATE_FULLSCREEN", False);
    XEvent ev{};
    ev.type                 = ClientMessage;
    ev.xclient.window       = g_lin.win;
    ev.xclient.message_type = wm_state;
    ev.xclient.format       = 32;
    ev.xclient.data.l[0]    = fullscreen ? 1 : 0;
    ev.xclient.data.l[1]    = static_cast<long>(fs_atom);
    XSendEvent(g_lin.dpy, DefaultRootWindow(g_lin.dpy), False,
               SubstructureNotifyMask | SubstructureRedirectMask, &ev);
    XFlush(g_lin.dpy);
    win.fullscreen = fullscreen;
    win.resized    = true;
}

void platform_set_title(PlatformWindow& win, const char* title) {
    (void)win;
    if (g_lin.dpy && g_lin.win && title) {
        XStoreName(g_lin.dpy, g_lin.win, title);
        XFlush(g_lin.dpy);
    }
}

void platform_set_rumble(f32 low_freq, f32 high_freq) {
    (void)low_freq;
    (void)high_freq;
}

void platform_poll_events(PlatformWindow& win, PlatformInputState& input) {
    input.raw_mouse_dx          = 0.0f;
    input.raw_mouse_dy          = 0.0f;
    input.req_weapon            = -1;
    input.req_weapon_delta      = 0;
    input.req_zoom_cycle        = false;
    input.req_toggle_mode       = false;
    input.req_mode_fps          = false;
    input.req_mode_6dof         = false;
    input.req_level_step        = 0;
    input.req_fx_toggle         = 0;
    input.req_toggle_map        = false;
    input.req_guide_ping        = false;
    input.req_toggle_camera     = false;
    input.req_toggle_fullscreen = false;
    input.req_ending_video      = false;
    input.req_secret_credits    = false;
    input.req_belt_cycle        = 0;
    input.req_belt_use          = false;
    input.req_belt_milk         = false;
    input.req_belt_tap          = -1;
    input.req_new_seed          = false;
    input.req_quit              = false;
    input.menu_ev               = MenuEvents{};
    if (win.width > 0 && win.height > 0 && g_lin.last_mx >= 0) {
        input.menu_ev.mouse_x_01 = clamp_val(static_cast<f32>(g_lin.last_mx) / static_cast<f32>(win.width),  0.0f, 1.0f);
        input.menu_ev.mouse_y_01 = clamp_val(static_cast<f32>(g_lin.last_my) / static_cast<f32>(win.height), 0.0f, 1.0f);
    }

    while (g_lin.dpy && XPending(g_lin.dpy) > 0) {
        XEvent ev{};
        XNextEvent(g_lin.dpy, &ev);
        if (ev.type == ClientMessage && static_cast<Atom>(ev.xclient.data.l[0]) == g_lin.wm_delete) {
            win.should_close = true;
            input.req_quit   = true;
        } else if (ev.type == ConfigureNotify) {
            u32 nw = static_cast<u32>(max_val(ev.xconfigure.width,  1));
            u32 nh = static_cast<u32>(max_val(ev.xconfigure.height, 1));
            if (nw != win.width || nh != win.height) {
                win.width   = nw;
                win.height  = nh;
                win.resized = true;
            }
        } else if (ev.type == KeyPress || ev.type == KeyRelease) {
            bool down = (ev.type == KeyPress);
            KeySym ks = XLookupKeysym(&ev.xkey, 0);
            KeyCode kc = keysym_to_keycode(ks);
            if (kc != KeyCode::None) input.key_down[static_cast<u32>(kc)] = down;
            if (down) {
                input.menu_ev.any_key = kc;
                char ch_buf[8] = {};
                if (XLookupString(&ev.xkey, ch_buf, sizeof(ch_buf) - 1, nullptr, nullptr) == 1) {
                    char ch = ch_buf[0];
                    if (ch >= '0' && ch <= '9') input.menu_ev.typed_digit = ch;
                    if (ch >= 0x21 && ch <= 0x7E) input.menu_ev.typed_net_char = ch;
                }
                if (ks == XK_Escape || ks == XK_F10) input.menu_ev.toggle_menu = true;
                else if (ks == XK_BackSpace)         input.menu_ev.backspace   = true;
                else if (ks == XK_Return)            input.menu_ev.nav_enter   = true;
                else if (ks == XK_Up || ks == XK_w)  input.menu_ev.nav_up      = true;
                else if (ks == XK_Down || ks == XK_s)input.menu_ev.nav_down    = true;
                else if (ks == XK_Left || ks == XK_a)input.menu_ev.nav_left    = true;
                else if (ks == XK_Right || ks == XK_d) input.menu_ev.nav_right = true;
                else if (ks == XK_1) input.req_weapon = 0;
                else if (ks == XK_2) input.req_weapon = 1;
                else if (ks == XK_3) input.req_weapon = 2;
                else if (ks == XK_4) input.req_weapon = 3;
                else if (ks == XK_5) input.req_weapon = 4;
                else if (ks == XK_z || ks == XK_Z) input.req_zoom_cycle        = true;
                else if (ks == XK_g || ks == XK_G) input.req_belt_cycle       += 1;
                else if (ks == XK_f || ks == XK_F) input.req_belt_use          = true;
                else if (ks == XK_h || ks == XK_H) input.req_belt_milk         = true;
                else if (ks == XK_m || ks == XK_M) input.req_toggle_map        = true;
                else if (ks == XK_p || ks == XK_P) input.req_guide_ping        = true;
                else if (ks == XK_v || ks == XK_V) input.req_toggle_camera     = true;
                else if (ks == XK_n || ks == XK_N) input.req_new_seed          = true;
                else if (ks == XK_bracketleft)     input.req_level_step       -= 1;
                else if (ks == XK_bracketright)    input.req_level_step       += 1;
                else if (ks == XK_F1)  input.req_mode_fps          = true;
                else if (ks == XK_F2)  input.req_mode_6dof         = true;
                else if (ks == XK_F4)  input.req_fx_toggle         = 8u;
                else if (ks == XK_F5)  input.req_fx_toggle         = 1u;
                else if (ks == XK_F6)  input.req_fx_toggle         = 2u;
                else if (ks == XK_F7)  input.req_fx_toggle         = 3u;
                else if (ks == XK_F8)  input.req_fx_toggle         = 4u;
                else if (ks == XK_F9)  input.req_ending_video      = true;
                else if (ks == XK_F11) input.req_toggle_fullscreen = true;
                else if (ks == XK_F12) input.req_secret_credits    = true;
            }
        } else if (ev.type == ButtonPress || ev.type == ButtonRelease) {
            bool down = (ev.type == ButtonPress);
            if (ev.xbutton.button == Button1) {
                input.key_down[static_cast<u32>(KeyCode::MouseLeft)] = down;
                if (down) input.menu_ev.mouse_click = true;
            } else if (ev.xbutton.button == Button3) {
                input.key_down[static_cast<u32>(KeyCode::MouseRight)] = down;
            } else if (down && ev.xbutton.button == Button4) {
                input.req_weapon_delta -= 1;
            } else if (down && ev.xbutton.button == Button5) {
                input.req_weapon_delta += 1;
            }
        } else if (ev.type == MotionNotify) {
            int mx = ev.xmotion.x;
            int my = ev.xmotion.y;
            if (g_lin.locked) {
                int cx = static_cast<int>(win.width / 2u);
                int cy = static_cast<int>(win.height / 2u);
                if (mx == cx && my == cy) {
                    g_lin.warping = false;
                } else if (!g_lin.warping) {
                    input.raw_mouse_dx += static_cast<f32>(mx - cx);
                    input.raw_mouse_dy += static_cast<f32>(my - cy);
                    g_lin.warping = true;
                    XWarpPointer(g_lin.dpy, 0L, g_lin.win, 0, 0, 0, 0, cx, cy);
                    XFlush(g_lin.dpy);
                }
            }
            g_lin.last_mx = mx;
            g_lin.last_my = my;
            if (win.width > 0 && win.height > 0) {
                input.menu_ev.mouse_x_01 = clamp_val(static_cast<f32>(mx) / static_cast<f32>(win.width),  0.0f, 1.0f);
                input.menu_ev.mouse_y_01 = clamp_val(static_cast<f32>(my) / static_cast<f32>(win.height), 0.0f, 1.0f);
            }
        } else if (ev.type == FocusOut && g_lin.locked) {
            platform_set_mouse_lock(win, input, false);
        }
    }

    sync_legacy_keys(input);
    poll_linux_gamepad(input);
}

f64 platform_time_sec() {
    return raw_mono_sec() - g_lin.start_t;
}

u64 platform_exe_size_bytes() {
    struct stat st{};
    if (stat("/proc/self/exe", &st) == 0) return static_cast<u64>(st.st_size);
    return 0ULL;
}

}  // namespace cd

#endif  // __linux__ && !__ANDROID__
