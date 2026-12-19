#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#pragma warning(push, 0)
#include <objbase.h>
#include <hstring.h>
#include <roapi.h>
#include <windows.gaming.input.h>
#pragma warning(pop)
#include <cmath>
#include <cstdio>
#include <cstring>

#include "platform/platform.h"

namespace cd {

namespace {

using FnXInputGetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using FnXInputSetState = DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*);
using FnXInputEnable   = void(WINAPI*)(BOOL);

using FnRoInitialize          = HRESULT(WINAPI*)(RO_INIT_TYPE);
using FnRoGetActivationFactory = HRESULT(WINAPI*)(HSTRING, REFIID, void**);
using FnWindowsCreateString   = HRESULT(WINAPI*)(PCNZWCH, UINT32, HSTRING*);
using FnWindowsDeleteString   = HRESULT(WINAPI*)(HSTRING);

struct PadCandidate {
    bool valid   = false;
    bool active  = false;
    bool changed = false;
    u8   backend = 0;  // 1=XInput, 2=WGI, 3=WinMM
    u8   slot    = 0;
    char label[24] = {};
    f32  lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
    f32  lt = 0.0f, rt = 0.0f;
    bool a = false, b = false, x = false, y = false;
    bool lb = false, rb = false, l3 = false, r3 = false;
    bool start = false, back = false;
    bool dup = false, ddown = false, dleft = false, dright = false;
};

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
    int                 wheel_accum   = 0;

    // Layer 1: Dynamic XInput (xinput1_4.dll -> xinput1_3.dll -> xinput9_1_0.dll, ALL 4 slots!)
    bool             xinput_init     = false;
    HMODULE          xinput_dll      = nullptr;
    FnXInputGetState fn_xi_get       = nullptr;
    FnXInputSetState fn_xi_set       = nullptr;
    FnXInputEnable   fn_xi_enable    = nullptr;
    char             xinput_tag[8]   = "XI14";
    bool             xi_seen[4]      = {};
    DWORD            xi_pkt[4]       = {};
    int              xi_probe_cd     = 0;

    // Layer 2: Dynamic Windows.Gaming.Input (Windows 10/11 native GIP/ROG Ally/Xbox/BT, ALL pads!)
    bool    wgi_init    = false;
    HMODULE combase_dll = nullptr;
    ABI::Windows::Gaming::Input::IGamepadStatics* wgi_statics = nullptr;
    bool    wgi_seen[8] = {};
    UINT64  wgi_ts[8]   = {};

    // Layer 3: WinMM joyGetPosEx (ALL 16 slots, smart Xbox/ROG Ally + DualSense + Switch + HID!)
    bool    winmm_seen[16] = {};
    DWORD   winmm_sig[16]  = {};
    int     winmm_probe_cd = 0;

    // Activity-driven multi-backend selection (eliminates phantom Slot 0 lockouts forever!)
    u8      active_backend = 0;  // 0=none, 1=XInput, 2=WGI, 3=WinMM
    u8      active_slot    = 0;
    bool    prev_a = false, prev_b = false, prev_x = false, prev_y = false;
    bool    prev_lb = false, prev_rb = false, prev_r3 = false;
    bool    prev_start = false, prev_back = false;
    bool    prev_dup = false, prev_ddown = false, prev_dleft = false, prev_dright = false;
    f64     stick_nav_next_t = 0.0;
};

Win32State g_w32{};

void init_win32_gamepad_backends() {
    if (!g_w32.xinput_init) {
        g_w32.xinput_init = true;
        const char* dlls[3] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"};
        const char* tags[3] = {"XI14", "XI13", "XI91"};
        for (int i = 0; i < 3; ++i) {
            HMODULE m = LoadLibraryA(dlls[i]);
            if (!m) continue;
            auto g = reinterpret_cast<FnXInputGetState>(GetProcAddress(m, "XInputGetState"));
            if (!g) { FreeLibrary(m); continue; }
            g_w32.xinput_dll   = m;
            g_w32.fn_xi_get    = g;
            g_w32.fn_xi_set    = reinterpret_cast<FnXInputSetState>(GetProcAddress(m, "XInputSetState"));
            g_w32.fn_xi_enable = reinterpret_cast<FnXInputEnable>(GetProcAddress(m, "XInputEnable"));
            std::snprintf(g_w32.xinput_tag, sizeof(g_w32.xinput_tag), "%s", tags[i]);
            if (g_w32.fn_xi_enable) g_w32.fn_xi_enable(TRUE);
            break;
        }
    }
    if (!g_w32.wgi_init) {
        g_w32.wgi_init = true;
        HMODULE cb = LoadLibraryA("combase.dll");
        if (cb) {
            auto p_ro_init = reinterpret_cast<FnRoInitialize>(GetProcAddress(cb, "RoInitialize"));
            auto p_ro_act  = reinterpret_cast<FnRoGetActivationFactory>(GetProcAddress(cb, "RoGetActivationFactory"));
            auto p_w_new   = reinterpret_cast<FnWindowsCreateString>(GetProcAddress(cb, "WindowsCreateString"));
            auto p_w_del   = reinterpret_cast<FnWindowsDeleteString>(GetProcAddress(cb, "WindowsDeleteString"));
            if (p_ro_init && p_ro_act && p_w_new && p_w_del) {
                HRESULT hr = p_ro_init(RO_INIT_MULTITHREADED);
                if (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE) {
                    static const wchar_t kWgiCls[] = L"Windows.Gaming.Input.Gamepad";
                    HSTRING hs = nullptr;
                    if (SUCCEEDED(p_w_new(kWgiCls, static_cast<UINT32>((sizeof(kWgiCls) / sizeof(wchar_t)) - 1u), &hs)) && hs) {
                        static const IID kIidGamepadStatics = {
                            0x8BBCE529u, 0xD49Cu, 0x39E9u, {0x95, 0x60, 0xE4, 0x7D, 0xDE, 0x96, 0xB7, 0xC8}
                        };
                        void* raw_factory = nullptr;
                        if (SUCCEEDED(p_ro_act(hs, kIidGamepadStatics, &raw_factory)) && raw_factory) {
                            g_w32.wgi_statics = static_cast<ABI::Windows::Gaming::Input::IGamepadStatics*>(raw_factory);
                            g_w32.combase_dll = cb;
                        }
                        p_w_del(hs);
                    }
                }
            }
            if (!g_w32.wgi_statics) FreeLibrary(cb);
        }
    }
}

void shutdown_win32_gamepad_backends() {
    if (g_w32.wgi_statics) { g_w32.wgi_statics->Release(); g_w32.wgi_statics = nullptr; }
    if (g_w32.combase_dll) { FreeLibrary(g_w32.combase_dll); g_w32.combase_dll = nullptr; }
    if (g_w32.xinput_dll)  { FreeLibrary(g_w32.xinput_dll);  g_w32.xinput_dll  = nullptr; }
    g_w32.fn_xi_get = nullptr;
    g_w32.fn_xi_set = nullptr;
    g_w32.fn_xi_enable = nullptr;
    g_w32.xinput_init = false;
    g_w32.wgi_init    = false;
}

inline void apply_radial_deadzone(f32 ix, f32 iy, f32 dz, bool cubic_curve, f32& ox, f32& oy) {
    f32 mag = std::sqrt(ix * ix + iy * iy);
    if (mag <= dz) { ox = 0.0f; oy = 0.0f; return; }
    f32 norm = clamp_val((mag - dz) / (1.0f - dz), 0.0f, 1.0f);
    f32 gain = cubic_curve ? ((0.55f * norm + 0.45f * norm * norm) * (norm > 0.88f ? (1.0f + (norm - 0.88f) * 1.85f) : 1.0f)) : norm;
    ox = (ix / mag) * gain;
    oy = (iy / mag) * gain;
}

inline f32 norm_joy_axis(DWORD val, UINT mn, UINT mx) {
    if (mx <= mn) return 0.0f;
    if (val <= mn) return -1.0f;
    if (val >= mx) return 1.0f;
    f32 t = static_cast<f32>(static_cast<f64>(val - mn) / static_cast<f64>(mx - mn));
    return clamp_val(t * 2.0f - 1.0f, -1.0f, 1.0f);
}

inline bool candidate_has_controls(const PadCandidate& c) {
    return (std::fabs(c.lx) > 0.20f) || (std::fabs(c.ly) > 0.20f) ||
           (std::fabs(c.rx) > 0.20f) || (std::fabs(c.ry) > 0.20f) ||
           (c.lt > 0.15f) || (c.rt > 0.15f) ||
           c.a || c.b || c.x || c.y || c.lb || c.rb || c.l3 || c.r3 ||
           c.start || c.back || c.dup || c.ddown || c.dleft || c.dright;
}

inline bool candidate_has_digital(const PadCandidate& c) {
    return c.a || c.b || c.x || c.y || c.lb || c.rb || c.l3 || c.r3 ||
           c.start || c.back || c.dup || c.ddown || c.dleft || c.dright;
}

void consider_candidate(const PadCandidate& c, PadCandidate& best_active, PadCandidate& best_pref, PadCandidate& best_any) {
    if (!c.valid) return;
    if (!best_any.valid) best_any = c;
    if (c.backend == g_w32.active_backend && c.slot == g_w32.active_slot) best_pref = c;
    if (c.active) {
        if (!best_active.valid) {
            best_active = c;
        } else if (c.backend < best_active.backend) {
            // Higher-fidelity backend (XInput > WGI > WinMM) wins if both are live simultaneously!
            best_active = c;
        } else if (c.backend == best_active.backend &&
                   c.backend == g_w32.active_backend && c.slot == g_w32.active_slot) {
            best_active = c;
        }
    }
}

void poll_windows_gamepad(PlatformInputState& input) {
    init_win32_gamepad_backends();

    input.pad_connected = false;
    input.pad_label[0]  = '\0';
    input.pad_lx = input.pad_ly = input.pad_rx = input.pad_ry = 0.0f;
    input.pad_lt = input.pad_rt = 0.0f;
    input.pad_a = input.pad_b = input.pad_x = input.pad_y = false;
    input.pad_lb = input.pad_rb = input.pad_l3 = input.pad_r3 = false;
    input.pad_start = input.pad_back = false;
    input.pad_a_edge = input.pad_lb_edge = input.pad_rb_edge = false;

    PadCandidate best_active{}, best_pref{}, best_any{};

    // Layer 1: Dynamic XInput (xinput1_4.dll -> xinput1_3.dll -> xinput9_1_0.dll) — scan ALL 4 slots!
    const bool probe_all_xi = (--g_w32.xi_probe_cd <= 0);
    if (probe_all_xi) g_w32.xi_probe_cd = 15;
    if (g_w32.fn_xi_get) {
        for (DWORD slot = 0; slot < 4u; ++slot) {
            if (!g_w32.xi_seen[slot] && !probe_all_xi) continue;
            XINPUT_STATE xs{};
            if (g_w32.fn_xi_get(slot, &xs) == ERROR_SUCCESS) {
                const auto& gp = xs.Gamepad;
                PadCandidate c{};
                c.valid   = true;
                c.backend = 1;
                c.slot    = static_cast<u8>(slot);
                c.changed = g_w32.xi_seen[slot] && (xs.dwPacketNumber != g_w32.xi_pkt[slot]);
                g_w32.xi_seen[slot] = true;
                g_w32.xi_pkt[slot]  = xs.dwPacketNumber;
                std::snprintf(c.label, sizeof(c.label), "%s P%u", g_w32.xinput_tag, static_cast<unsigned>(slot + 1u));
                c.lx = clamp_val(static_cast<f32>(gp.sThumbLX) / 32767.0f, -1.0f, 1.0f);
                c.ly = clamp_val(static_cast<f32>(gp.sThumbLY) / 32767.0f, -1.0f, 1.0f);
                c.rx = clamp_val(static_cast<f32>(gp.sThumbRX) / 32767.0f, -1.0f, 1.0f);
                c.ry = clamp_val(static_cast<f32>(gp.sThumbRY) / 32767.0f, -1.0f, 1.0f);
                c.lt = (gp.bLeftTrigger  > 30u) ? clamp_val(static_cast<f32>(gp.bLeftTrigger  - 30u) / 225.0f, 0.0f, 1.0f) : 0.0f;
                c.rt = (gp.bRightTrigger > 30u) ? clamp_val(static_cast<f32>(gp.bRightTrigger - 30u) / 225.0f, 0.0f, 1.0f) : 0.0f;
                WORD b = gp.wButtons;
                c.dup    = (b & 0x0001u) != 0u;
                c.ddown  = (b & 0x0002u) != 0u;
                c.dleft  = (b & 0x0004u) != 0u;
                c.dright = (b & 0x0008u) != 0u;
                c.start  = (b & 0x0010u) != 0u;
                c.back   = (b & 0x0020u) != 0u;
                c.l3     = (b & 0x0040u) != 0u;
                c.r3     = (b & 0x0080u) != 0u;
                c.lb     = (b & 0x0100u) != 0u;
                c.rb     = (b & 0x0200u) != 0u;
                c.a      = (b & 0x1000u) != 0u;
                c.b      = (b & 0x2000u) != 0u;
                c.x      = (b & 0x4000u) != 0u;
                c.y      = (b & 0x8000u) != 0u;
                c.active = c.changed || candidate_has_controls(c);
                consider_candidate(c, best_active, best_pref, best_any);
            } else {
                g_w32.xi_seen[slot] = false;
                g_w32.xi_pkt[slot]  = 0;
            }
        }
    }

    // Layer 2: Native Windows 10/11 Windows.Gaming.Input (catches ROG Ally / GIP / BT Xbox even when XInput stalls!)
    if (g_w32.wgi_statics) {
        ABI::Windows::Foundation::Collections::IVectorView<ABI::Windows::Gaming::Input::Gamepad*>* pads = nullptr;
        if (SUCCEEDED(g_w32.wgi_statics->get_Gamepads(&pads)) && pads) {
            UINT32 count = 0;
            if (SUCCEEDED(pads->get_Size(&count))) {
                if (count > 8u) count = 8u;
                for (UINT32 i = count; i < 8u; ++i) { g_w32.wgi_seen[i] = false; g_w32.wgi_ts[i] = 0; }
                for (UINT32 i = 0; i < count; ++i) {
                    ABI::Windows::Gaming::Input::IGamepad* pad = nullptr;
                    if (SUCCEEDED(pads->GetAt(i, &pad)) && pad) {
                        ABI::Windows::Gaming::Input::GamepadReading rd{};
                        if (SUCCEEDED(pad->GetCurrentReading(&rd))) {
                            PadCandidate c{};
                            c.valid   = true;
                            c.backend = 2;
                            c.slot    = static_cast<u8>(i);
                            c.changed = g_w32.wgi_seen[i] && (rd.Timestamp != g_w32.wgi_ts[i]);
                            g_w32.wgi_seen[i] = true;
                            g_w32.wgi_ts[i]   = rd.Timestamp;
                            std::snprintf(c.label, sizeof(c.label), "WGI PAD #%u", static_cast<unsigned>(i + 1u));
                            c.lx = clamp_val(static_cast<f32>(rd.LeftThumbstickX),  -1.0f, 1.0f);
                            c.ly = clamp_val(static_cast<f32>(rd.LeftThumbstickY),  -1.0f, 1.0f);
                            c.rx = clamp_val(static_cast<f32>(rd.RightThumbstickX), -1.0f, 1.0f);
                            c.ry = clamp_val(static_cast<f32>(rd.RightThumbstickY), -1.0f, 1.0f);
                            c.lt = clamp_val(static_cast<f32>(rd.LeftTrigger),       0.0f, 1.0f);
                            c.rt = clamp_val(static_cast<f32>(rd.RightTrigger),      0.0f, 1.0f);
                            u32 wb = static_cast<u32>(rd.Buttons);
                            c.start  = (wb & 0x0001u) != 0u;
                            c.back   = (wb & 0x0002u) != 0u;
                            c.a      = (wb & 0x0004u) != 0u;
                            c.b      = (wb & 0x0008u) != 0u;
                            c.x      = (wb & 0x0010u) != 0u;
                            c.y      = (wb & 0x0020u) != 0u;
                            c.dup    = (wb & 0x0040u) != 0u;
                            c.ddown  = (wb & 0x0080u) != 0u;
                            c.dleft  = (wb & 0x0100u) != 0u;
                            c.dright = (wb & 0x0200u) != 0u;
                            c.lb     = (wb & 0x0400u) != 0u;
                            c.rb     = (wb & 0x0800u) != 0u;
                            c.l3     = (wb & 0x1000u) != 0u;
                            c.r3     = (wb & 0x2000u) != 0u;
                            c.active = c.changed || candidate_has_controls(c);
                            consider_candidate(c, best_active, best_pref, best_any);
                        }
                        pad->Release();
                    }
                }
            }
            pads->Release();
        }
    }

    // Layer 3: WinMM DirectInput/HID Fallback (ALL 16 slots — PS5 DualSense, PS4 DS4, Switch Pro, ROG Ally HID, Generic USB/BT!)
    const bool probe_all_mm = (--g_w32.winmm_probe_cd <= 0);
    if (probe_all_mm) g_w32.winmm_probe_cd = 20;
    if (!best_active.valid) {
        for (UINT jid = 0; jid < 16u; ++jid) {
            if (!g_w32.winmm_seen[jid] && !probe_all_mm) continue;
            JOYINFOEX ji{};
            ji.dwSize  = sizeof(JOYINFOEX);
            ji.dwFlags = JOY_RETURNALL;
            if (joyGetPosEx(jid, &ji) == JOYERR_NOERROR) {
                JOYCAPSA caps{};
                if (joyGetDevCapsA(jid, &caps, sizeof(caps)) != JOYERR_NOERROR || caps.wNumButtons < 8u) {
                    g_w32.winmm_seen[jid] = false;
                    continue;
                }
                DWORD sig = (ji.dwXpos >> 8) ^ ((ji.dwYpos >> 8) << 8) ^ ((ji.dwZpos >> 8) << 16) ^
                            ((ji.dwRpos >> 8) << 24) ^ (ji.dwUpos >> 7) ^ (ji.dwVpos >> 5) ^
                            (ji.dwButtons * 2654435761u) ^ ji.dwPOV;
                PadCandidate c{};
                c.valid   = true;
                c.backend = 3;
                c.slot    = static_cast<u8>(jid);
                c.changed = g_w32.winmm_seen[jid] && (sig != g_w32.winmm_sig[jid]);
                g_w32.winmm_seen[jid] = true;
                g_w32.winmm_sig[jid]  = sig;

                const bool is_sony   = (caps.wMid == 0x054Cu);
                const bool is_switch = (caps.wMid == 0x057Eu);
                const bool is_xbox   = (caps.wMid == 0x045Eu || caps.wMid == 0x0B05u ||
                                        (caps.wNumButtons == 10u && (caps.wCaps & JOYCAPS_HASU) && (caps.wCaps & JOYCAPS_HASR)));
                if (is_sony)        std::snprintf(c.label, sizeof(c.label), "DUALSENSE #%u", static_cast<unsigned>(jid + 1u));
                else if (is_switch) std::snprintf(c.label, sizeof(c.label), "SWITCH PRO #%u", static_cast<unsigned>(jid + 1u));
                else if (is_xbox)   std::snprintf(c.label, sizeof(c.label), "XBOX HID #%u", static_cast<unsigned>(jid + 1u));
                else                std::snprintf(c.label, sizeof(c.label), "USB/HID #%u", static_cast<unsigned>(jid + 1u));

                c.lx =  norm_joy_axis(ji.dwXpos, caps.wXmin, caps.wXmax);
                c.ly = -norm_joy_axis(ji.dwYpos, caps.wYmin, caps.wYmax);
                DWORD bt = ji.dwButtons;
                if (is_xbox) {
                    // Xbox / ROG Ally WinMM HID layout: U/R = Right Stick, Z = Combined Triggers, 0..9 = A,B,X,Y,LB,RB,Back,Start,L3,R3!
                    if ((caps.wCaps & JOYCAPS_HASU) && (caps.wCaps & JOYCAPS_HASR)) {
                        c.rx =  norm_joy_axis(ji.dwUpos, caps.wUmin, caps.wUmax);
                        c.ry = -norm_joy_axis(ji.dwRpos, caps.wRmin, caps.wRmax);
                    }
                    if (caps.wCaps & JOYCAPS_HASZ) {
                        f32 trig = norm_joy_axis(ji.dwZpos, caps.wZmin, caps.wZmax);
                        c.lt = clamp_val( trig, 0.0f, 1.0f);
                        c.rt = clamp_val(-trig, 0.0f, 1.0f);
                    }
                    c.a     = (bt & (1u << 0)) != 0u;
                    c.b     = (bt & (1u << 1)) != 0u;
                    c.x     = (bt & (1u << 2)) != 0u;
                    c.y     = (bt & (1u << 3)) != 0u;
                    c.lb    = (bt & (1u << 4)) != 0u;
                    c.rb    = (bt & (1u << 5)) != 0u;
                    c.back  = (bt & (1u << 6)) != 0u;
                    c.start = (bt & (1u << 7)) != 0u;
                    c.l3    = (bt & (1u << 8)) != 0u;
                    c.r3    = (bt & (1u << 9)) != 0u;
                } else {
                    if ((caps.wCaps & JOYCAPS_HASZ) && (caps.wCaps & JOYCAPS_HASR)) {
                        c.rx =  norm_joy_axis(ji.dwZpos, caps.wZmin, caps.wZmax);
                        c.ry = -norm_joy_axis(ji.dwRpos, caps.wRmin, caps.wRmax);
                    } else if ((caps.wCaps & JOYCAPS_HASU) && (caps.wCaps & JOYCAPS_HASV)) {
                        c.rx =  norm_joy_axis(ji.dwUpos, caps.wUmin, caps.wUmax);
                        c.ry = -norm_joy_axis(ji.dwVpos, caps.wVmin, caps.wVmax);
                    }
                    if (is_sony || (!is_switch && caps.wNumButtons >= 12u)) {
                        c.x     = (bt & (1u << 0)) != 0u;
                        c.a     = (bt & (1u << 1)) != 0u;
                        c.b     = (bt & (1u << 2)) != 0u;
                        c.y     = (bt & (1u << 3)) != 0u;
                        c.lb    = (bt & (1u << 4)) != 0u;
                        c.rb    = (bt & (1u << 5)) != 0u;
                        c.lt    = ((bt & (1u << 6)) != 0u) ? 1.0f : 0.0f;
                        c.rt    = ((bt & (1u << 7)) != 0u) ? 1.0f : 0.0f;
                        c.back  = (bt & (1u << 8)) != 0u;
                        c.start = (bt & (1u << 9)) != 0u;
                        c.l3    = (bt & (1u << 10)) != 0u;
                        c.r3    = (bt & (1u << 11)) != 0u;
                    } else {
                        c.a     = (bt & (1u << 0)) != 0u;
                        c.b     = (bt & (1u << 1)) != 0u;
                        c.x     = (bt & (1u << 2)) != 0u;
                        c.y     = (bt & (1u << 3)) != 0u;
                        c.lb    = (bt & (1u << 4)) != 0u;
                        c.rb    = (bt & (1u << 5)) != 0u;
                        c.lt    = ((bt & (1u << 6)) != 0u) ? 1.0f : 0.0f;
                        c.rt    = ((bt & (1u << 7)) != 0u) ? 1.0f : 0.0f;
                        c.back  = (bt & (1u << 8)) != 0u;
                        c.start = (bt & (1u << 9)) != 0u;
                        c.l3    = (bt & (1u << 10)) != 0u;
                        c.r3    = (bt & (1u << 11)) != 0u;
                    }
                }
                if ((caps.wCaps & JOYCAPS_HASPOV) && ji.dwPOV != JOY_POVCENTERED && ji.dwPOV < 36000u) {
                    DWORD p = ji.dwPOV;
                    c.dup    = (p <= 4500u || p >= 31500u);
                    c.dright = (p >= 4500u && p <= 13500u);
                    c.ddown  = (p >= 13500u && p <= 22500u);
                    c.dleft  = (p >= 22500u && p <= 31500u);
                }
                // Only treat WinMM as active on actual change or digital press so static phantom axes never steal XInput/WGI!
                c.active = c.changed || candidate_has_digital(c);
                consider_candidate(c, best_active, best_pref, best_any);
            } else {
                g_w32.winmm_seen[jid] = false;
                g_w32.winmm_sig[jid]  = 0;
            }
        }
    }

    const PadCandidate& chosen = best_active.valid ? best_active : (best_pref.valid ? best_pref : best_any);
    bool dup = false, ddown = false, dleft = false, dright = false;

    if (chosen.valid) {
        g_w32.active_backend = chosen.backend;
        g_w32.active_slot    = chosen.slot;
        input.pad_connected  = true;
        std::snprintf(input.pad_label, sizeof(input.pad_label), "%s", chosen.label);
        apply_radial_deadzone(chosen.lx, chosen.ly, 0.16f, false, input.pad_lx, input.pad_ly);
        apply_radial_deadzone(chosen.rx, chosen.ry, 0.14f, true,  input.pad_rx, input.pad_ry);
        input.pad_lt    = chosen.lt;
        input.pad_rt    = chosen.rt;
        input.pad_a     = chosen.a;
        input.pad_b     = chosen.b;
        input.pad_x     = chosen.x;
        input.pad_y     = chosen.y;
        input.pad_lb    = chosen.lb;
        input.pad_rb    = chosen.rb;
        input.pad_l3    = chosen.l3;
        input.pad_r3    = chosen.r3;
        input.pad_start = chosen.start;
        input.pad_back  = chosen.back;
        dup    = chosen.dup;
        ddown  = chosen.ddown;
        dleft  = chosen.dleft;
        dright = chosen.dright;

        bool e_a     = input.pad_a     && !g_w32.prev_a;
        bool e_b     = input.pad_b     && !g_w32.prev_b;
        bool e_x     = input.pad_x     && !g_w32.prev_x;
        bool e_y     = input.pad_y     && !g_w32.prev_y;
        bool e_lb    = input.pad_lb    && !g_w32.prev_lb;
        bool e_rb    = input.pad_rb    && !g_w32.prev_rb;
        bool e_r3    = input.pad_r3    && !g_w32.prev_r3;
        bool e_start = input.pad_start && !g_w32.prev_start;
        bool e_back  = input.pad_back  && !g_w32.prev_back;
        bool e_du    = dup             && !g_w32.prev_dup;
        bool e_dd    = ddown           && !g_w32.prev_ddown;
        bool e_dl    = dleft           && !g_w32.prev_dleft;
        bool e_dr    = dright          && !g_w32.prev_dright;

        input.pad_a_edge  = e_a;
        input.pad_lb_edge = e_lb;
        input.pad_rb_edge = e_rb;

        if (e_start) input.menu_ev.toggle_menu = true;
        if (e_a)     input.menu_ev.nav_enter   = true;
        if (e_b)     input.menu_ev.nav_back    = true;
        if (e_du)    { input.menu_ev.nav_up    = true; input.req_fx_toggle = 8u; }
        if (e_dd)    { input.menu_ev.nav_down  = true; input.req_belt_use  = true; }
        if (e_dl)    { input.menu_ev.nav_left  = true; input.req_belt_cycle -= 1; }
        if (e_dr)    { input.menu_ev.nav_right = true; input.req_belt_cycle += 1; }
        if (e_y)     input.req_weapon_delta   += 1;
        if (e_x)     input.req_toggle_camera   = true;
        if (e_back) {
            if (input.pad_lb && input.pad_rb) input.req_secret_credits = true;
            else                              input.req_toggle_map     = true;
        }
        if (e_r3)    input.req_zoom_cycle      = true;

        // Smooth left-stick repeat for menu navigation (instant center reset for snappy flicks)!
        f64 now = platform_time_sec();
        if (std::fabs(input.pad_ly) > 0.50f || std::fabs(input.pad_lx) > 0.50f) {
            if (now >= g_w32.stick_nav_next_t) {
                if (input.pad_ly >  0.50f) input.menu_ev.nav_up    = true;
                if (input.pad_ly < -0.50f) input.menu_ev.nav_down  = true;
                if (input.pad_lx < -0.50f) input.menu_ev.nav_left  = true;
                if (input.pad_lx >  0.50f) input.menu_ev.nav_right = true;
                g_w32.stick_nav_next_t = now + 0.19;
            }
        } else {
            g_w32.stick_nav_next_t = 0.0;
        }
    } else {
        g_w32.active_backend = 0;
    }

    g_w32.prev_a     = input.pad_a;
    g_w32.prev_b     = input.pad_b;
    g_w32.prev_x     = input.pad_x;
    g_w32.prev_y     = input.pad_y;
    g_w32.prev_lb    = input.pad_lb;
    g_w32.prev_rb    = input.pad_rb;
    g_w32.prev_r3    = input.pad_r3;
    g_w32.prev_start = input.pad_start;
    g_w32.prev_back  = input.pad_back;
    g_w32.prev_dup   = dup;
    g_w32.prev_ddown = ddown;
    g_w32.prev_dleft = dleft;
    g_w32.prev_dright = dright;
}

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
        case VK_SPACE:    return KeyCode::Space;
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:   return KeyCode::LShift;
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL: return KeyCode::LCtrl;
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
            if (g_w32.input) {
                std::memset(g_w32.input->key_down, 0, sizeof(g_w32.input->key_down));
                g_w32.input->mouse_left = false;
            }
            return 0;
        case WM_SETFOCUS:
        case WM_DEVICECHANGE:
            if (g_w32.fn_xi_enable) g_w32.fn_xi_enable(TRUE);
            g_w32.xi_probe_cd    = 0;
            g_w32.winmm_probe_cd = 0;
            return DefWindowProcA(hwnd, msg, wp, lp);
        case WM_ACTIVATE:
            if (LOWORD(wp) != WA_INACTIVE) {
                if (g_w32.fn_xi_enable) g_w32.fn_xi_enable(TRUE);
                g_w32.xi_probe_cd    = 0;
                g_w32.winmm_probe_cd = 0;
            }
            return DefWindowProcA(hwnd, msg, wp, lp);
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
        case WM_MOUSEWHEEL:
            if (g_w32.input) {
                g_w32.wheel_accum += static_cast<int>(GET_WHEEL_DELTA_WPARAM(wp));
                while (g_w32.wheel_accum >= WHEEL_DELTA) {
                    g_w32.wheel_accum -= WHEEL_DELTA;
                    g_w32.input->req_weapon_delta += 1;
                    g_w32.input->menu_ev.nav_up    = true;
                }
                while (g_w32.wheel_accum <= -WHEEL_DELTA) {
                    g_w32.wheel_accum += WHEEL_DELTA;
                    g_w32.input->req_weapon_delta -= 1;
                    g_w32.input->menu_ev.nav_down  = true;
                }
            }
            return 0;
        case WM_SYSKEYDOWN:
            if (g_w32.input) {
                KeyCode kc = win_vk_to_keycode(wp);
                if (kc != KeyCode::None) g_w32.input->key_down[static_cast<u32>(kc)] = true;
                if (wp == VK_RETURN && ((lp & (1 << 29)) != 0) && ((lp & (1 << 30)) == 0)) {
                    g_w32.input->req_toggle_fullscreen = true;  // Alt+Enter -> Borderless Fullscreen (Direct Flip!)
                    return 0;
                }
            }
            return DefWindowProcA(hwnd, msg, wp, lp);
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (g_w32.input) {
                KeyCode kc = win_vk_to_keycode(wp);
                if (kc != KeyCode::None) g_w32.input->key_down[static_cast<u32>(kc)] = false;
            }
            return (msg == WM_KEYUP) ? 0 : DefWindowProcA(hwnd, msg, wp, lp);
        case WM_SYSCHAR:
            if (wp == VK_RETURN && ((lp & (1 << 29)) != 0)) return 0;  // Silence Windows Alt+Enter beep
            return DefWindowProcA(hwnd, msg, wp, lp);
        case WM_CHAR:
            if (g_w32.input) {
                char c = static_cast<char>(wp);
                if (c >= 0x21 && c <= 0x7E) {
                    g_w32.input->menu_ev.typed_net_char = c;
                }
            }
            return 0;
        case WM_KEYDOWN:
            if (g_w32.input) {
                KeyCode kc = win_vk_to_keycode(wp);
                if (kc != KeyCode::None) g_w32.input->key_down[static_cast<u32>(kc)] = true;
                if ((lp & (1 << 30)) == 0) {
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
                    if (wp == VK_F12)    g_w32.input->req_secret_credits    = true; // F12 -> Hidden CDInteractive Credits!
                    if (wp == 'M')       g_w32.input->req_toggle_map        = true; // M -> Toggle Doom Automap!
                    if (wp == 'V')       g_w32.input->req_toggle_camera     = true; // V -> Toggle 1st-Person <-> 3rd-Person!
                    if (wp == 'Z')       g_w32.input->req_zoom_cycle        = true; // Z -> Cycle Sniper Scope Zoom (2.5x / 5x)!
                    if (wp == 'G')       g_w32.input->req_belt_cycle       += 1;    // G -> Cycle Duke-3D Utility Belt!
                    if (wp == 'F')       g_w32.input->req_belt_use          = true; // F -> Activate Selected Belt Item!
                    if (wp == 'H')       g_w32.input->req_belt_milk         = true; // H -> Quick-Sip Portable Milk Flask!
                    if (wp == 'N')       g_w32.input->req_new_seed          = true;
                    if (wp == VK_ESCAPE || wp == VK_F10) g_w32.input->menu_ev.toggle_menu = true;
                    if (wp == VK_UP)     g_w32.input->menu_ev.nav_up      = true;
                    if (wp == VK_DOWN)   g_w32.input->menu_ev.nav_down    = true;
                    if (wp == VK_LEFT)   g_w32.input->menu_ev.nav_left    = true;
                    if (wp == VK_RIGHT)  g_w32.input->menu_ev.nav_right   = true;
                    if (wp == VK_RETURN) g_w32.input->menu_ev.nav_enter   = true;
                    if (wp == VK_BACK)   g_w32.input->menu_ev.backspace   = true;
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
    // Per-Monitor V2 DPI Awareness is declared natively in win32/christmas_dreams.manifest.
    QueryPerformanceFrequency(&g_w32.qpc_freq);
    QueryPerformanceCounter(&g_w32.qpc_start);

    HINSTANCE hinst = GetModuleHandleA(nullptr);
    WNDCLASSA wc{};
    wc.style         = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = hinst;
    wc.hIcon         = LoadIconA(hinst, MAKEINTRESOURCEA(101));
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
    shutdown_win32_gamepad_backends();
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

    input.raw_mouse_dx     = 0.0f;
    input.raw_mouse_dy     = 0.0f;
    input.req_weapon       = -1;
    input.req_weapon_delta = 0;
    input.req_belt_cycle   = 0;
    input.req_belt_use     = false;
    input.req_belt_milk    = false;
    input.req_belt_tap     = -1;
    input.req_zoom_cycle   = false;
    input.req_toggle_mode = false;
    input.req_mode_fps    = false;
    input.req_mode_6dof   = false;
    input.req_level_step  = 0;
    input.req_fx_toggle   = 0;
    input.req_toggle_map        = false;
    input.req_toggle_camera     = false;
    input.req_toggle_fullscreen = false;
    input.req_ending_video      = false;
    input.req_secret_credits    = false;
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

    // Focused-window keyboard state is tracked cleanly via WM_KEYDOWN / WM_KEYUP / WM_KILLFOCUS.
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

    poll_windows_gamepad(input);
}

void platform_set_title(PlatformWindow& win, const char* title) {
    if (win.native_handle && title) {
        SetWindowTextA(static_cast<HWND>(win.native_handle), title);
    }
}

void platform_set_rumble(f32 low_freq, f32 high_freq) {
    f32 lo = clamp_val(low_freq,  0.0f, 1.0f);
    f32 hi = clamp_val(high_freq, 0.0f, 1.0f);
    if (g_w32.active_backend == 1 && g_w32.fn_xi_set) {
        XINPUT_VIBRATION vib{};
        vib.wLeftMotorSpeed  = static_cast<WORD>(lo * 65535.0f);
        vib.wRightMotorSpeed = static_cast<WORD>(hi * 65535.0f);
        g_w32.fn_xi_set(static_cast<DWORD>(g_w32.active_slot), &vib);
    } else if (g_w32.active_backend == 2 && g_w32.wgi_statics) {
        ABI::Windows::Foundation::Collections::IVectorView<ABI::Windows::Gaming::Input::Gamepad*>* pads = nullptr;
        if (SUCCEEDED(g_w32.wgi_statics->get_Gamepads(&pads)) && pads) {
            UINT32 count = 0;
            if (SUCCEEDED(pads->get_Size(&count)) && static_cast<UINT32>(g_w32.active_slot) < count) {
                ABI::Windows::Gaming::Input::IGamepad* pad = nullptr;
                if (SUCCEEDED(pads->GetAt(static_cast<UINT32>(g_w32.active_slot), &pad)) && pad) {
                    ABI::Windows::Gaming::Input::GamepadVibration vib{};
                    vib.LeftMotor  = static_cast<double>(lo);
                    vib.RightMotor = static_cast<double>(hi);
                    pad->put_Vibration(vib);
                    pad->Release();
                }
            }
            pads->Release();
        }
    }
}

f64 platform_time_sec() {
    if (g_w32.qpc_freq.QuadPart == 0) {
        QueryPerformanceFrequency(&g_w32.qpc_freq);
        QueryPerformanceCounter(&g_w32.qpc_start);
    }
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
