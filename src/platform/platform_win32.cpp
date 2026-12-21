#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#ifndef _NTDEF_
typedef LONG NTSTATUS;
#endif
#include <mmsystem.h>
#include <xinput.h>
#pragma warning(push, 0)
#include <objbase.h>
#include <hstring.h>
#include <roapi.h>
#include <windows.gaming.input.h>
#include <hidusage.h>
#include <hidpi.h>
#pragma warning(pop)
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "platform/platform.h"

namespace cd {

namespace {

using FnXInputGetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using FnXInputSetState = DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*);
using FnXInputEnable   = void(WINAPI*)(BOOL);

using FnRoInitialize           = HRESULT(WINAPI*)(RO_INIT_TYPE);
using FnRoGetActivationFactory = HRESULT(WINAPI*)(HSTRING, REFIID, void**);
using FnWindowsCreateString    = HRESULT(WINAPI*)(PCNZWCH, UINT32, HSTRING*);
using FnWindowsDeleteString    = HRESULT(WINAPI*)(HSTRING);

using FnHidP_GetCaps       = NTSTATUS(__stdcall*)(PHIDP_PREPARSED_DATA, PHIDP_CAPS);
using FnHidP_GetButtonCaps = NTSTATUS(__stdcall*)(HIDP_REPORT_TYPE, PHIDP_BUTTON_CAPS, PUSHORT, PHIDP_PREPARSED_DATA);
using FnHidP_GetValueCaps  = NTSTATUS(__stdcall*)(HIDP_REPORT_TYPE, PHIDP_VALUE_CAPS, PUSHORT, PHIDP_PREPARSED_DATA);
using FnHidP_GetUsages     = NTSTATUS(__stdcall*)(HIDP_REPORT_TYPE, USAGE, USHORT, PUSAGE, PULONG, PHIDP_PREPARSED_DATA, PCHAR, ULONG);
using FnHidP_GetUsageValue = NTSTATUS(__stdcall*)(HIDP_REPORT_TYPE, USAGE, USHORT, USAGE, PULONG, PHIDP_PREPARSED_DATA, PCHAR, ULONG);

using WgiGamepadHandler = ABI::Windows::Foundation::IEventHandler<ABI::Windows::Gaming::Input::Gamepad*>;

// File-scope atomic counter so late WinRT callbacks during shutdown never touch destroyed state.
volatile LONG g_wgi_events = 0;

class NoopWgiPadHandler final : public WgiGamepadHandler {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        static const IID kIidAgileObject = {
            0x94EA2B94u, 0xE9CCu, 0x49E0u, {0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90}
        };
        if (IsEqualGUID(riid, __uuidof(IUnknown)) ||
            IsEqualGUID(riid, __uuidof(WgiGamepadHandler)) ||
            IsEqualGUID(riid, kIidAgileObject)) {
            *ppv = static_cast<WgiGamepadHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&ref_count_));
    }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(InterlockedDecrement(&ref_count_));
        if (r == 0u) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(IInspectable*, ABI::Windows::Gaming::Input::IGamepad*) override {
        InterlockedIncrement(&g_wgi_events);
        return S_OK;
    }
private:
    volatile LONG ref_count_ = 1;
};

constexpr int kMaxRawHidPads  = 8;
constexpr int kMaxRawHidAxes  = 16;

struct RawHidAxis {
    USAGE page = 0;
    USAGE usage = 0;
    LONG  log_min = 0;
    LONG  log_max = 65535;
    USHORT bit_size = 16;
};

struct RawHidPad {
    HANDLE   handle = nullptr;
    u16      vid = 0;
    u16      pid = 0;
    u16      num_buttons = 0;
    u8*      preparsed = nullptr;
    UINT     preparsed_sz = 0;
    RawHidAxis axes[kMaxRawHidAxes]{};
    int      axis_count = 0;
    bool     has_hat = false;
    LONG     hat_min = 0;
    LONG     hat_max = 7;
    USHORT   hat_bits = 4;
    bool     has_rx = false;
    bool     has_ry = false;
    bool     has_z = false;
    bool     has_rz = false;
    bool     has_sim_lt = false;
    bool     has_sim_rt = false;
    bool     has_ac_back = false;

    u32      pkt_count = 0;
    u32      last_sig = 0;
    bool     changed = false;
    bool     has_state = false;
    u32      btn_mask = 0;  // bit (usage-1) for page 0x09 usages 1..32
    bool     ac_back = false;
    int      hat_dir = -1;  // 0..7 or -1 centered
    f32      ax_x = 0.0f, ax_y = 0.0f, ax_z = 0.0f;
    f32      ax_rx = 0.0f, ax_ry = 0.0f, ax_rz = 0.0f;
    f32      sim_lt = 0.0f, sim_rt = 0.0f;
};

struct PadCandidate {
    bool valid     = false;
    bool active    = false;
    bool ever_live = false;
    bool changed   = false;
    u8   backend   = 0;  // 1=XInput, 2=WGI, 3=RawHID, 4=WinMM
    u8   slot      = 0;
    u16  vid       = 0;
    u16  pid       = 0;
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

    // Layer 1: Dynamic XInput (xinput1_4.dll primary, optional xinput9_1_0.dll fallback if 0 slots)
    bool             xinput_init     = false;
    HMODULE          xinput_dll      = nullptr;
    FnXInputGetState fn_xi_get       = nullptr;
    FnXInputSetState fn_xi_set       = nullptr;
    FnXInputEnable   fn_xi_enable    = nullptr;
    char             xinput_tag[8]   = "XI14";
    HMODULE          xinput_alt_dll  = nullptr;
    FnXInputGetState fn_xi_alt_get   = nullptr;
    FnXInputSetState fn_xi_alt_set   = nullptr;
    bool             xi_using_alt    = false;
    bool             xi_seen[8]      = {};  // 0..3 primary DLL, 4..7 xinput9_1_0 fallback
    u32              xi_sig[8]       = {};
    int              xi_probe_cd     = 0;

    // Layer 2: Dynamic Windows.Gaming.Input (subscribed to GamepadAdded/Removed so Win32 enumerates reliably!)
    bool                   wgi_init        = false;
    HRESULT                wgi_hr          = S_OK;
    HMODULE                combase_dll     = nullptr;
    ABI::Windows::Gaming::Input::IGamepadStatics* wgi_statics = nullptr;
    NoopWgiPadHandler*     wgi_handler     = nullptr;
    EventRegistrationToken wgi_add_tok{};
    EventRegistrationToken wgi_rem_tok{};
    bool                   wgi_has_add_tok = false;
    bool                   wgi_has_rem_tok = false;
    bool                   wgi_seen[8]     = {};
    u32                    wgi_sig[8]      = {};

    // Layer 3: Dynamic Raw Input HID (hid.dll, RIM_TYPEHID for Gamepad/Joystick — catches ROG Ally 0B05:1B4C!)
    bool                 hid_init      = false;
    bool                 hid_enum_done = false;
    HMODULE              hid_dll       = nullptr;
    FnHidP_GetCaps       fn_hid_caps   = nullptr;
    FnHidP_GetButtonCaps fn_hid_bcaps  = nullptr;
    FnHidP_GetValueCaps  fn_hid_vcaps  = nullptr;
    FnHidP_GetUsages     fn_hid_usages = nullptr;
    FnHidP_GetUsageValue fn_hid_uval   = nullptr;
    RawHidPad            raw_pads[kMaxRawHidPads]{};
    u32                  raw_pkt_total = 0;

    // Layer 4: WinMM joyGetPosEx (ALL 16 slots, cached caps, polled unconditionally)
    bool     winmm_seen[16]     = {};
    bool     winmm_has_caps[16] = {};
    JOYCAPSA winmm_caps[16]{};
    DWORD    winmm_sig[16]      = {};
    int      winmm_probe_cd     = 0;

    // Multi-backend selection (only real post-deadzone input earns ever_live; dead/noisy slots never lock out live ones!)
    bool    ever_live[5][16] = {};
    u8      active_backend   = 0;  // 0=none, 1=XInput, 2=WGI, 3=RawHID, 4=WinMM
    u8      active_slot      = 0;
    bool    prev_a = false, prev_b = false, prev_x = false, prev_y = false;
    bool    prev_lb = false, prev_rb = false, prev_r3 = false;
    bool    prev_start = false, prev_back = false;
    bool    prev_dup = false, prev_ddown = false, prev_dleft = false, prev_dright = false;
    f64     stick_nav_next_t = 0.0;
};

Win32State g_w32{};

void free_raw_hid_slot(int idx) {
    if (idx < 0 || idx >= kMaxRawHidPads) return;
    if (g_w32.raw_pads[idx].preparsed) {
        HeapFree(GetProcessHeap(), 0, g_w32.raw_pads[idx].preparsed);
    }
    g_w32.raw_pads[idx] = RawHidPad{};
    g_w32.ever_live[3][idx] = false;
}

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
        if (std::strcmp(g_w32.xinput_tag, "XI91") != 0) {
            HMODULE alt = LoadLibraryA("xinput9_1_0.dll");
            if (alt) {
                auto ag = reinterpret_cast<FnXInputGetState>(GetProcAddress(alt, "XInputGetState"));
                if (ag && ag != g_w32.fn_xi_get) {
                    g_w32.xinput_alt_dll = alt;
                    g_w32.fn_xi_alt_get  = ag;
                    g_w32.fn_xi_alt_set  = reinterpret_cast<FnXInputSetState>(GetProcAddress(alt, "XInputSetState"));
                } else {
                    FreeLibrary(alt);
                }
            }
        }
    }
    if (!g_w32.wgi_init) {
        g_w32.wgi_init = true;
        g_w32.wgi_hr   = E_FAIL;
        HMODULE cb = LoadLibraryA("combase.dll");
        if (cb) {
            auto p_ro_init = reinterpret_cast<FnRoInitialize>(GetProcAddress(cb, "RoInitialize"));
            auto p_ro_act  = reinterpret_cast<FnRoGetActivationFactory>(GetProcAddress(cb, "RoGetActivationFactory"));
            auto p_w_new   = reinterpret_cast<FnWindowsCreateString>(GetProcAddress(cb, "WindowsCreateString"));
            auto p_w_del   = reinterpret_cast<FnWindowsDeleteString>(GetProcAddress(cb, "WindowsDeleteString"));
            if (p_ro_init && p_ro_act && p_w_new && p_w_del) {
                HRESULT hr = p_ro_init(RO_INIT_MULTITHREADED);
                g_w32.wgi_hr = hr;
                if (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE) {
                    static const wchar_t kWgiCls[] = L"Windows.Gaming.Input.Gamepad";
                    HSTRING hs = nullptr;
                    hr = p_w_new(kWgiCls, static_cast<UINT32>((sizeof(kWgiCls) / sizeof(wchar_t)) - 1u), &hs);
                    g_w32.wgi_hr = hr;
                    if (SUCCEEDED(hr) && hs) {
                        static const IID kIidGamepadStatics = {
                            0x8BBCE529u, 0xD49Cu, 0x39E9u, {0x95, 0x60, 0xE4, 0x7D, 0xDE, 0x96, 0xB7, 0xC8}
                        };
                        void* raw_factory = nullptr;
                        hr = p_ro_act(hs, kIidGamepadStatics, &raw_factory);
                        g_w32.wgi_hr = hr;
                        if (SUCCEEDED(hr) && raw_factory) {
                            g_w32.wgi_statics = static_cast<ABI::Windows::Gaming::Input::IGamepadStatics*>(raw_factory);
                            g_w32.combase_dll = cb;
                            g_w32.wgi_handler = new NoopWgiPadHandler();
                            HRESULT ha = g_w32.wgi_statics->add_GamepadAdded(g_w32.wgi_handler, &g_w32.wgi_add_tok);
                            if (SUCCEEDED(ha)) g_w32.wgi_has_add_tok = true;
                            HRESULT hr2 = g_w32.wgi_statics->add_GamepadRemoved(g_w32.wgi_handler, &g_w32.wgi_rem_tok);
                            if (SUCCEEDED(hr2)) g_w32.wgi_has_rem_tok = true;
                            g_w32.wgi_hr = SUCCEEDED(ha) ? S_OK : ha;
                        }
                        p_w_del(hs);
                    }
                }
            }
            if (!g_w32.wgi_statics) FreeLibrary(cb);
        }
    }
    if (!g_w32.hid_init) {
        g_w32.hid_init = true;
        HMODULE hm = LoadLibraryA("hid.dll");
        if (hm) {
            auto fc  = reinterpret_cast<FnHidP_GetCaps>(GetProcAddress(hm, "HidP_GetCaps"));
            auto fbc = reinterpret_cast<FnHidP_GetButtonCaps>(GetProcAddress(hm, "HidP_GetButtonCaps"));
            auto fvc = reinterpret_cast<FnHidP_GetValueCaps>(GetProcAddress(hm, "HidP_GetValueCaps"));
            auto fu  = reinterpret_cast<FnHidP_GetUsages>(GetProcAddress(hm, "HidP_GetUsages"));
            auto fuv = reinterpret_cast<FnHidP_GetUsageValue>(GetProcAddress(hm, "HidP_GetUsageValue"));
            if (fc && fbc && fvc && fu && fuv) {
                g_w32.hid_dll       = hm;
                g_w32.fn_hid_caps   = fc;
                g_w32.fn_hid_bcaps  = fbc;
                g_w32.fn_hid_vcaps  = fvc;
                g_w32.fn_hid_usages = fu;
                g_w32.fn_hid_uval   = fuv;
            } else {
                FreeLibrary(hm);
            }
        }
    }
}

void shutdown_win32_gamepad_backends() {
    for (int i = 0; i < kMaxRawHidPads; ++i) free_raw_hid_slot(i);
    if (g_w32.hid_dll) { FreeLibrary(g_w32.hid_dll); g_w32.hid_dll = nullptr; }
    g_w32.fn_hid_caps = nullptr; g_w32.fn_hid_bcaps = nullptr; g_w32.fn_hid_vcaps = nullptr;
    g_w32.fn_hid_usages = nullptr; g_w32.fn_hid_uval = nullptr;
    g_w32.hid_init      = false;
    g_w32.hid_enum_done = false;
    if (g_w32.wgi_statics) {
        if (g_w32.wgi_has_add_tok) { g_w32.wgi_statics->remove_GamepadAdded(g_w32.wgi_add_tok); g_w32.wgi_has_add_tok = false; }
        if (g_w32.wgi_has_rem_tok) { g_w32.wgi_statics->remove_GamepadRemoved(g_w32.wgi_rem_tok); g_w32.wgi_has_rem_tok = false; }
        g_w32.wgi_statics->Release();
        g_w32.wgi_statics = nullptr;
    }
    if (g_w32.wgi_handler) { g_w32.wgi_handler->Release(); g_w32.wgi_handler = nullptr; }
    if (g_w32.combase_dll) { FreeLibrary(g_w32.combase_dll); g_w32.combase_dll = nullptr; }
    if (g_w32.xinput_alt_dll) { FreeLibrary(g_w32.xinput_alt_dll); g_w32.xinput_alt_dll = nullptr; }
    if (g_w32.xinput_dll)     { FreeLibrary(g_w32.xinput_dll);     g_w32.xinput_dll     = nullptr; }
    g_w32.fn_xi_get = nullptr; g_w32.fn_xi_set = nullptr; g_w32.fn_xi_enable = nullptr;
    g_w32.fn_xi_alt_get = nullptr; g_w32.fn_xi_alt_set = nullptr;
    g_w32.xinput_init = false;
    g_w32.wgi_init    = false;
}

LONG hid_decode_signed(ULONG raw, USHORT bit_size, LONG log_min) {
    if (log_min < 0 && bit_size > 0u && bit_size < 32u) {
        ULONG sign_bit = 1UL << (bit_size - 1u);
        if (raw & sign_bit) return static_cast<LONG>(raw | (~0UL << bit_size));
    }
    return static_cast<LONG>(raw);
}

f32 hid_norm_axis(LONG val, LONG mn, LONG mx, USHORT bit_size, bool to_01) {
    LONG eff_max = mx;
    if (eff_max <= mn) {
        if (mn == 0 && bit_size > 0u && bit_size < 32u) eff_max = static_cast<LONG>((1UL << bit_size) - 1UL);
        else return 0.0f;
    }
    f64 t = static_cast<f64>(val - mn) / static_cast<f64>(eff_max - mn);
    f32 f = clamp_val(static_cast<f32>(t), 0.0f, 1.0f);
    return to_01 ? f : (f * 2.0f - 1.0f);
}

int find_or_add_raw_hid_pad(HANDLE hdev) {
    if (!hdev || !g_w32.fn_hid_caps) return -1;
    int free_idx = -1;
    for (int i = 0; i < kMaxRawHidPads; ++i) {
        if (g_w32.raw_pads[i].handle == hdev) return i;
        if (free_idx < 0 && !g_w32.raw_pads[i].handle) free_idx = i;
    }
    if (free_idx < 0) return -1;

    RID_DEVICE_INFO di{};
    di.cbSize = sizeof(di);
    UINT di_sz = sizeof(di);
    if (GetRawInputDeviceInfoA(hdev, RIDI_DEVICEINFO, &di, &di_sz) == static_cast<UINT>(-1) ||
        di.dwType != RIM_TYPEHID || di.hid.usUsagePage != 0x01u ||
        (di.hid.usUsage != 0x04u && di.hid.usUsage != 0x05u)) {
        return -1;
    }
    UINT pp_sz = 0;
    if (GetRawInputDeviceInfoA(hdev, RIDI_PREPARSEDDATA, nullptr, &pp_sz) != 0u || pp_sz == 0u || pp_sz > 65536u) {
        return -1;
    }
    auto* pp = static_cast<u8*>(HeapAlloc(GetProcessHeap(), 0, pp_sz));
    if (!pp) return -1;
    if (GetRawInputDeviceInfoA(hdev, RIDI_PREPARSEDDATA, pp, &pp_sz) == static_cast<UINT>(-1)) {
        HeapFree(GetProcessHeap(), 0, pp);
        return -1;
    }
    auto php = reinterpret_cast<PHIDP_PREPARSED_DATA>(pp);
    HIDP_CAPS caps{};
    if (g_w32.fn_hid_caps(php, &caps) != HIDP_STATUS_SUCCESS) {
        HeapFree(GetProcessHeap(), 0, pp);
        return -1;
    }

    RawHidPad& pad = g_w32.raw_pads[free_idx];
    pad = RawHidPad{};
    pad.handle       = hdev;
    pad.vid          = static_cast<u16>(di.hid.dwVendorId & 0xFFFFu);
    pad.pid          = static_cast<u16>(di.hid.dwProductId & 0xFFFFu);
    pad.preparsed    = pp;
    pad.preparsed_sz = pp_sz;

    if (caps.NumberInputButtonCaps > 0u) {
        USHORT bc_len = caps.NumberInputButtonCaps;
        auto* bc = static_cast<HIDP_BUTTON_CAPS*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(HIDP_BUTTON_CAPS) * bc_len));
        if (bc) {
            if (g_w32.fn_hid_bcaps(HidP_Input, bc, &bc_len, php) == HIDP_STATUS_SUCCESS) {
                for (USHORT i = 0; i < bc_len; ++i) {
                    USAGE u0 = bc[i].IsRange ? bc[i].Range.UsageMin : bc[i].NotRange.Usage;
                    USAGE u1 = bc[i].IsRange ? bc[i].Range.UsageMax : bc[i].NotRange.Usage;
                    if (bc[i].UsagePage == 0x09u && u1 >= u0) {
                        u32 cnt = static_cast<u32>(u1 - u0 + 1u);
                        pad.num_buttons = static_cast<u16>(min_val(static_cast<u32>(pad.num_buttons) + cnt, 64u));
                    } else if (bc[i].UsagePage == 0x0Cu && u0 <= 0x0224u && u1 >= 0x0224u) {
                        pad.has_ac_back = true;
                    }
                }
            }
            HeapFree(GetProcessHeap(), 0, bc);
        }
    }
    if (caps.NumberInputValueCaps > 0u) {
        USHORT vc_len = caps.NumberInputValueCaps;
        auto* vc = static_cast<HIDP_VALUE_CAPS*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(HIDP_VALUE_CAPS) * vc_len));
        if (vc) {
            if (g_w32.fn_hid_vcaps(HidP_Input, vc, &vc_len, php) == HIDP_STATUS_SUCCESS) {
                for (USHORT i = 0; i < vc_len; ++i) {
                    USAGE u0 = vc[i].IsRange ? vc[i].Range.UsageMin : vc[i].NotRange.Usage;
                    USAGE u1 = vc[i].IsRange ? vc[i].Range.UsageMax : vc[i].NotRange.Usage;
                    for (USAGE u = u0; u <= u1; ++u) {
                        if (vc[i].UsagePage == 0x01u && u == 0x39u) {
                            pad.has_hat  = true;
                            pad.hat_min  = vc[i].LogicalMin;
                            pad.hat_max  = vc[i].LogicalMax;
                            pad.hat_bits = vc[i].BitSize;
                        } else if ((vc[i].UsagePage == 0x01u && u >= 0x30u && u <= 0x35u) ||
                                   (vc[i].UsagePage == 0x02u && (u == 0xC4u || u == 0xC5u))) {
                            if (pad.axis_count < kMaxRawHidAxes) {
                                RawHidAxis& ax = pad.axes[pad.axis_count++];
                                ax.page     = vc[i].UsagePage;
                                ax.usage    = u;
                                ax.log_min  = vc[i].LogicalMin;
                                ax.log_max  = vc[i].LogicalMax;
                                ax.bit_size = vc[i].BitSize;
                                if (u == 0x32u) pad.has_z  = true;
                                if (u == 0x33u) pad.has_rx = true;
                                if (u == 0x34u) pad.has_ry = true;
                                if (u == 0x35u) pad.has_rz = true;
                                if (vc[i].UsagePage == 0x02u && u == 0xC5u) pad.has_sim_lt = true;
                                if (vc[i].UsagePage == 0x02u && u == 0xC4u) pad.has_sim_rt = true;
                            }
                        }
                        if (u == 0xFFFFu) break;
                    }
                }
            }
            HeapFree(GetProcessHeap(), 0, vc);
        }
    }
    return free_idx;
}

void process_raw_hid_input(const RAWINPUT* raw, UINT total_sz, bool in_foreground) {
    if (!g_w32.hid_init) init_win32_gamepad_backends();
    if (!raw || raw->data.hid.dwSizeHid == 0u || raw->data.hid.dwCount == 0u) return;
    int idx = find_or_add_raw_hid_pad(raw->header.hDevice);
    if (idx < 0) return;
    RawHidPad& pad = g_w32.raw_pads[idx];
    auto php = reinterpret_cast<PHIDP_PREPARSED_DATA>(pad.preparsed);
    const UINT hdr_off = static_cast<UINT>(offsetof(RAWINPUT, data.hid.bRawData));
    for (DWORD r = 0; r < raw->data.hid.dwCount; ++r) {
        UINT rep_off = hdr_off + static_cast<UINT>(r) * raw->data.hid.dwSizeHid;
        if (rep_off + raw->data.hid.dwSizeHid > total_sz) break;
        ++g_w32.raw_pkt_total;
        if (!in_foreground) continue;
        PCHAR rep = const_cast<PCHAR>(reinterpret_cast<const char*>(raw) + rep_off);
        ULONG rep_len = raw->data.hid.dwSizeHid;

        USAGE ulist[32]{};
        ULONG ulen = 32u;
        if (g_w32.fn_hid_usages(HidP_Input, 0x09u, 0u, ulist, &ulen, php, rep, rep_len) == HIDP_STATUS_SUCCESS) {
            u32 mask = 0u;
            for (ULONG k = 0; k < ulen && k < 32u; ++k) {
                if (ulist[k] >= 1u && ulist[k] <= 32u) mask |= (1u << (ulist[k] - 1u));
            }
            pad.btn_mask = mask;
        }
        if (pad.has_ac_back) {
            ULONG clen = 8u;
            if (g_w32.fn_hid_usages(HidP_Input, 0x0Cu, 0u, ulist, &clen, php, rep, rep_len) == HIDP_STATUS_SUCCESS) {
                bool back = false;
                for (ULONG k = 0; k < clen && k < 8u; ++k) if (ulist[k] == 0x0224u) back = true;
                pad.ac_back = back;
            }
        }
        for (int a = 0; a < pad.axis_count; ++a) {
            const RawHidAxis& ax = pad.axes[a];
            ULONG rv = 0;
            if (g_w32.fn_hid_uval(HidP_Input, ax.page, 0u, ax.usage, &rv, php, rep, rep_len) != HIDP_STATUS_SUCCESS) continue;
            LONG sv = hid_decode_signed(rv, ax.bit_size, ax.log_min);
            if (ax.page == 0x02u) {
                f32 v01 = hid_norm_axis(sv, ax.log_min, ax.log_max, ax.bit_size, true);
                if (ax.usage == 0xC5u) pad.sim_lt = v01;
                if (ax.usage == 0xC4u) pad.sim_rt = v01;
            } else {
                f32 vf = hid_norm_axis(sv, ax.log_min, ax.log_max, ax.bit_size, false);
                switch (ax.usage) {
                    case 0x30u: pad.ax_x  = vf; break;
                    case 0x31u: pad.ax_y  = vf; break;
                    case 0x32u: pad.ax_z  = vf; break;
                    case 0x33u: pad.ax_rx = vf; break;
                    case 0x34u: pad.ax_ry = vf; break;
                    case 0x35u: pad.ax_rz = vf; break;
                    default: break;
                }
            }
        }
        if (pad.has_hat) {
            ULONG hv = 0;
            if (g_w32.fn_hid_uval(HidP_Input, 0x01u, 0u, 0x39u, &hv, php, rep, rep_len) == HIDP_STATUS_SUCCESS) {
                LONG sv = hid_decode_signed(hv, pad.hat_bits, pad.hat_min);
                if (sv >= pad.hat_min && sv <= pad.hat_min + 7) pad.hat_dir = static_cast<int>(sv - pad.hat_min);
                else pad.hat_dir = -1;
            }
        }
        auto q8 = [](f32 v) -> u32 { return static_cast<u32>(clamp_val(static_cast<int>((v + 1.0f) * 32.0f), 0, 64)); };
        u32 sig = pad.btn_mask ^ (pad.ac_back ? 0x80000000u : 0u) ^
                  (static_cast<u32>(pad.hat_dir + 2) << 24) ^
                  (q8(pad.ax_x) << 0) ^ (q8(pad.ax_y) << 6) ^ (q8(pad.ax_z) << 12) ^
                  (q8(pad.ax_rx) << 18) ^ (q8(pad.ax_ry) << 3) ^ (q8(pad.ax_rz) << 9) ^
                  (q8(pad.sim_lt * 2.0f - 1.0f) << 15) ^ (q8(pad.sim_rt * 2.0f - 1.0f) << 20);
        if (pad.pkt_count > 0u && sig != pad.last_sig) pad.changed = true;
        pad.last_sig  = sig;
        pad.has_state = true;
        ++pad.pkt_count;
    }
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

void consider_candidate(
    const PadCandidate& c,
    PadCandidate& best_live,
    PadCandidate& best_pref_live,
    PadCandidate& best_ever_live,
    PadCandidate& best_any) {
    if (!c.valid) return;
    const bool is_cur = (c.backend == g_w32.active_backend && c.slot == g_w32.active_slot);
    if (!best_any.valid || c.backend < best_any.backend) best_any = c;
    if (c.ever_live) {
        if (is_cur) best_pref_live = c;
        if (!best_ever_live.valid || c.backend < best_ever_live.backend) best_ever_live = c;
    }
    if (c.active) {
        if (!best_live.valid) {
            best_live = c;
        } else if (is_cur && best_live.backend >= c.backend) {
            best_live = c;
        } else if (c.backend < best_live.backend) {
            best_live = c;
        }
    }
}

u16 pack_diag_buttons(const PadCandidate& c) {
    u16 m = 0u;
    if (c.a)      m |= 1u << 0;
    if (c.b)      m |= 1u << 1;
    if (c.x)      m |= 1u << 2;
    if (c.y)      m |= 1u << 3;
    if (c.lb)     m |= 1u << 4;
    if (c.rb)     m |= 1u << 5;
    if (c.back)   m |= 1u << 6;
    if (c.start)  m |= 1u << 7;
    if (c.l3)     m |= 1u << 8;
    if (c.r3)     m |= 1u << 9;
    if (c.dup)    m |= 1u << 10;
    if (c.ddown)  m |= 1u << 11;
    if (c.dleft)  m |= 1u << 12;
    if (c.dright) m |= 1u << 13;
    return m;
}

// Coarse normalized control signature (~1/16 stick step + buttons) so 1-LSB jitter or stuck phantom axes never claim ever_live!
u32 pad_quant_sig(const PadCandidate& c) {
    auto q = [](f32 v) -> u32 { return static_cast<u32>(clamp_val(static_cast<int>(std::lround((v + 1.0f) * 16.0f)), 0, 32)); };
    return static_cast<u32>(pack_diag_buttons(c)) ^
           (q(c.lx) << 14) ^ (q(c.ly) << 19) ^ (q(c.rx) << 24) ^
           (q(c.ry) << 27) ^ (q(c.lt * 2.0f - 1.0f) * 2654435761u) ^ (q(c.rt * 2.0f - 1.0f) * 40503u);
}

void poll_windows_gamepad(PlatformInputState& input) {
    init_win32_gamepad_backends();

    input.pad_connected = false;
    input.pad_label[0]  = '\0';
    input.pad_diag[0]   = '\0';
    input.pad_lx = input.pad_ly = input.pad_rx = input.pad_ry = 0.0f;
    input.pad_lt = input.pad_rt = 0.0f;
    input.pad_a = input.pad_b = input.pad_x = input.pad_y = false;
    input.pad_lb = input.pad_rb = input.pad_l3 = input.pad_r3 = false;
    input.pad_start = input.pad_back = false;
    input.pad_a_edge = input.pad_lb_edge = input.pad_rb_edge = false;

    PadCandidate best_live{}, best_pref_live{}, best_ever_live{}, best_any{};
    int cnt_xi = 0, cnt_wgi = 0, cnt_raw = 0, cnt_mm = 0;

    // Layer 1: Dynamic XInput (scan primary DLL; also probe xinput9_1_0 whenever no primary slot is ever_live!)
    const bool probe_all_xi = (--g_w32.xi_probe_cd <= 0);
    if (probe_all_xi) g_w32.xi_probe_cd = 15;
    bool any_xi_live = false;
    auto scan_xinput = [&](FnXInputGetState fn, const char* tag, int base, bool force_probe) -> int {
        int found = 0;
        if (!fn) return 0;
        for (DWORD slot = 0; slot < 4u; ++slot) {
            int bi = base + static_cast<int>(slot);
            if (!g_w32.xi_seen[bi] && !force_probe) continue;
            XINPUT_STATE xs{};
            if (fn(slot, &xs) == ERROR_SUCCESS) {
                ++found;
                const auto& gp = xs.Gamepad;
                PadCandidate c{};
                c.valid   = true;
                c.backend = 1;
                c.slot    = static_cast<u8>(bi);  // 0..3 primary, 4..7 alt xinput9_1_0
                std::snprintf(c.label, sizeof(c.label), "%s P%u", tag, static_cast<unsigned>(slot + 1u));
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
                u32 sig  = pad_quant_sig(c);
                c.changed = g_w32.xi_seen[bi] && (sig != g_w32.xi_sig[bi]);
                g_w32.xi_seen[bi] = true;
                g_w32.xi_sig[bi]  = sig;
                // Require an actual quantized control change or digital press (never dwPacketNumber noise or stuck phantom drift!).
                bool has_ctrl = candidate_has_controls(c);
                if ((c.changed && has_ctrl) || candidate_has_digital(c)) g_w32.ever_live[1][bi] = true;
                c.ever_live = g_w32.ever_live[1][bi];
                c.active    = c.ever_live && has_ctrl;
                if (c.ever_live) any_xi_live = true;
                consider_candidate(c, best_live, best_pref_live, best_ever_live, best_any);
            } else {
                g_w32.xi_seen[bi]      = false;
                g_w32.xi_sig[bi]       = 0;
                g_w32.ever_live[1][bi] = false;
            }
        }
        return found;
    };
    cnt_xi = scan_xinput(g_w32.fn_xi_get, g_w32.xinput_tag, 0, probe_all_xi);
    if (g_w32.fn_xi_alt_get && (!any_xi_live || g_w32.xi_using_alt)) {
        int alt_cnt = scan_xinput(g_w32.fn_xi_alt_get, "XI91", 4, probe_all_xi && !any_xi_live);
        if (cnt_xi == 0) cnt_xi = alt_cnt;
    }

    // Layer 2: Native Windows.Gaming.Input (subscribed to GamepadAdded/Removed)
    if (g_w32.wgi_statics) {
        ABI::Windows::Foundation::Collections::IVectorView<ABI::Windows::Gaming::Input::Gamepad*>* pads = nullptr;
        if (SUCCEEDED(g_w32.wgi_statics->get_Gamepads(&pads)) && pads) {
            UINT32 count = 0;
            if (SUCCEEDED(pads->get_Size(&count))) {
                if (count > 8u) count = 8u;
                cnt_wgi = static_cast<int>(count);
                for (UINT32 i = count; i < 8u; ++i) {
                    g_w32.wgi_seen[i]     = false;
                    g_w32.wgi_sig[i]      = 0;
                    g_w32.ever_live[2][i] = false;
                }
                for (UINT32 i = 0; i < count; ++i) {
                    ABI::Windows::Gaming::Input::IGamepad* pad = nullptr;
                    if (SUCCEEDED(pads->GetAt(i, &pad)) && pad) {
                        ABI::Windows::Gaming::Input::GamepadReading rd{};
                        if (SUCCEEDED(pad->GetCurrentReading(&rd))) {
                            PadCandidate c{};
                            c.valid   = true;
                            c.backend = 2;
                            c.slot    = static_cast<u8>(i);
                            std::snprintf(c.label, sizeof(c.label), "WGI PAD %u", static_cast<unsigned>(i + 1u));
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
                            u32 sig = pad_quant_sig(c);
                            c.changed = g_w32.wgi_seen[i] && (sig != g_w32.wgi_sig[i]);
                            g_w32.wgi_seen[i] = true;
                            g_w32.wgi_sig[i]  = sig;
                            bool has_ctrl = candidate_has_controls(c);
                            if ((c.changed && has_ctrl) || candidate_has_digital(c)) g_w32.ever_live[2][i] = true;
                            c.ever_live = g_w32.ever_live[2][i];
                            c.active    = c.ever_live && has_ctrl;
                            consider_candidate(c, best_live, best_pref_live, best_ever_live, best_any);
                        }
                        pad->Release();
                    }
                }
            }
            pads->Release();
        }
    }

    // Layer 3: Raw Input HID (hid.dll, catches Xbox/ASUS ROG Ally 0B05:1B4C, DualSense, Switch, Generic HID!)
    if (!g_w32.hid_enum_done && g_w32.fn_hid_caps) {
        g_w32.hid_enum_done = true;
        UINT ndev = 0;
        if (GetRawInputDeviceList(nullptr, &ndev, sizeof(RAWINPUTDEVICELIST)) == 0u && ndev > 0u && ndev <= 256u) {
            auto* list = static_cast<RAWINPUTDEVICELIST*>(HeapAlloc(GetProcessHeap(), 0, sizeof(RAWINPUTDEVICELIST) * ndev));
            if (list) {
                if (GetRawInputDeviceList(list, &ndev, sizeof(RAWINPUTDEVICELIST)) != static_cast<UINT>(-1)) {
                    for (UINT d = 0; d < ndev; ++d) {
                        if (list[d].dwType == RIM_TYPEHID) find_or_add_raw_hid_pad(list[d].hDevice);
                    }
                }
                HeapFree(GetProcessHeap(), 0, list);
            }
        }
    }
    for (int i = 0; i < kMaxRawHidPads; ++i) {
        RawHidPad& rp = g_w32.raw_pads[i];
        if (!rp.handle) continue;
        ++cnt_raw;
        if (!rp.has_state) continue;
        PadCandidate c{};
        c.valid   = true;
        c.backend = 3;
        c.slot    = static_cast<u8>(i);
        c.vid     = rp.vid;
        c.pid     = rp.pid;
        c.changed = rp.changed;
        rp.changed = false;
        const bool is_ms     = (rp.vid == 0x045Eu);
        const bool is_asus   = (rp.vid == 0x0B05u);
        const bool is_sony   = (rp.vid == 0x054Cu);
        const bool is_switch = (rp.vid == 0x057Eu);
        const bool is_xbox   = is_ms || is_asus || (rp.has_rx && rp.has_ry && !is_sony && !is_switch);
        const char* rtag = is_ms ? "RAW XBOX" : (is_asus ? "RAW ASUS" : (is_sony ? "RAW SONY" : (is_switch ? "RAW NSW" : "RAW HID")));
        std::snprintf(c.label, sizeof(c.label), "%s %d", rtag, i + 1);

        c.lx =  rp.ax_x;
        c.ly = -rp.ax_y;
        if (is_xbox) {
            if (rp.has_rx && rp.has_ry) {
                c.rx =  rp.ax_rx;
                c.ry = -rp.ax_ry;
            } else if (rp.has_z && rp.has_rz) {
                c.rx =  rp.ax_z;
                c.ry = -rp.ax_rz;
            }
            if (rp.has_sim_lt || rp.has_sim_rt) {
                c.lt = rp.sim_lt;
                c.rt = rp.sim_rt;
            } else if (rp.has_z && rp.has_rz && rp.has_rx && rp.has_ry) {
                c.lt = clamp_val((rp.ax_z  + 1.0f) * 0.5f, 0.0f, 1.0f);
                c.rt = clamp_val((rp.ax_rz + 1.0f) * 0.5f, 0.0f, 1.0f);
            } else if (rp.has_z && rp.has_rx && rp.has_ry) {
                c.lt = clamp_val( rp.ax_z, 0.0f, 1.0f);
                c.rt = clamp_val(-rp.ax_z, 0.0f, 1.0f);
            }
        } else {
            if (rp.has_z && rp.has_rz) {
                c.rx =  rp.ax_z;
                c.ry = -rp.ax_rz;
            } else if (rp.has_rx && rp.has_ry) {
                c.rx =  rp.ax_rx;
                c.ry = -rp.ax_ry;
            }
            if (rp.has_sim_lt || rp.has_sim_rt) {
                c.lt = rp.sim_lt;
                c.rt = rp.sim_rt;
            } else if (rp.has_rx && rp.has_ry && rp.has_z && rp.has_rz) {
                c.lt = clamp_val((rp.ax_rx + 1.0f) * 0.5f, 0.0f, 1.0f);
                c.rt = clamp_val((rp.ax_ry + 1.0f) * 0.5f, 0.0f, 1.0f);
            }
        }

        auto btn = [&](int one_based) -> bool { return (rp.btn_mask & (1u << (one_based - 1))) != 0u; };
        if (is_xbox && rp.num_buttons >= 15u) {
            c.a = btn(1); c.b = btn(2); c.x = btn(4); c.y = btn(5);
            c.lb = btn(7); c.rb = btn(8);
            c.back = btn(11) || rp.ac_back; c.start = btn(12);
            c.l3 = btn(14); c.r3 = btn(15);
        } else if (is_xbox) {
            c.a = btn(1); c.b = btn(2); c.x = btn(3); c.y = btn(4);
            c.lb = btn(5); c.rb = btn(6);
            c.back = btn(7) || rp.ac_back; c.start = btn(8);
            c.l3 = btn(9); c.r3 = btn(10);
        } else if (is_sony) {
            c.x = btn(1); c.a = btn(2); c.b = btn(3); c.y = btn(4);
            c.lb = btn(5); c.rb = btn(6);
            if (btn(7)) c.lt = max_val(c.lt, 1.0f);
            if (btn(8)) c.rt = max_val(c.rt, 1.0f);
            c.back = btn(9); c.start = btn(10);
            c.l3 = btn(11); c.r3 = btn(12);
        } else {
            c.a = btn(1); c.b = btn(2); c.x = btn(3); c.y = btn(4);
            c.lb = btn(5); c.rb = btn(6);
            if (rp.num_buttons >= 12u) {
                if (btn(7)) c.lt = max_val(c.lt, 1.0f);
                if (btn(8)) c.rt = max_val(c.rt, 1.0f);
                c.back = btn(9); c.start = btn(10); c.l3 = btn(11); c.r3 = btn(12);
            } else {
                c.back = btn(7); c.start = btn(8); c.l3 = btn(9); c.r3 = btn(10);
            }
        }
        if (rp.hat_dir >= 0 && rp.hat_dir <= 7) {
            int h = rp.hat_dir;
            c.dup    = (h == 0 || h == 1 || h == 7);
            c.dright = (h == 1 || h == 2 || h == 3);
            c.ddown  = (h == 3 || h == 4 || h == 5);
            c.dleft  = (h == 5 || h == 6 || h == 7);
        }
        bool has_ctrl = candidate_has_controls(c);
        bool known_pad = is_ms || is_asus || is_sony || is_switch;
        if ((c.changed && has_ctrl) || (known_pad && candidate_has_digital(c))) {
            g_w32.ever_live[3][i] = true;
        }
        c.ever_live = g_w32.ever_live[3][i];
        c.active    = c.ever_live && has_ctrl;
        consider_candidate(c, best_live, best_pref_live, best_ever_live, best_any);
    }

    // Layer 4: WinMM joyGetPosEx (ALL 16 slots polled unconditionally with cached JOYCAPSA!)
    const bool probe_all_mm = (--g_w32.winmm_probe_cd <= 0);
    if (probe_all_mm) g_w32.winmm_probe_cd = 20;
    for (UINT jid = 0; jid < 16u; ++jid) {
        if (!g_w32.winmm_seen[jid] && !probe_all_mm) continue;
        JOYINFOEX ji{};
        ji.dwSize  = sizeof(JOYINFOEX);
        ji.dwFlags = JOY_RETURNALL;
        if (joyGetPosEx(jid, &ji) == JOYERR_NOERROR) {
            if (!g_w32.winmm_has_caps[jid]) {
                JOYCAPSA caps{};
                if (joyGetDevCapsA(jid, &caps, sizeof(caps)) != JOYERR_NOERROR || caps.wNumButtons < 8u) {
                    g_w32.winmm_seen[jid] = false;
                    continue;
                }
                g_w32.winmm_caps[jid]     = caps;
                g_w32.winmm_has_caps[jid] = true;
            }
            const JOYCAPSA& caps = g_w32.winmm_caps[jid];
            ++cnt_mm;
            PadCandidate c{};
            c.valid   = true;
            c.backend = 4;
            c.slot    = static_cast<u8>(jid);
            c.vid     = static_cast<u16>(caps.wMid);
            c.pid     = static_cast<u16>(caps.wPid);

            const bool is_sony   = (caps.wMid == 0x054Cu);
            const bool is_switch = (caps.wMid == 0x057Eu);
            const bool is_asus   = (caps.wMid == 0x0B05u);
            const bool is_ms     = (caps.wMid == 0x045Eu);
            const bool is_xbox   = is_ms || is_asus ||
                                   (caps.wNumButtons == 10u && (caps.wCaps & JOYCAPS_HASU) && (caps.wCaps & JOYCAPS_HASR));
            if (is_sony)        std::snprintf(c.label, sizeof(c.label), "MM SONY %u", static_cast<unsigned>(jid + 1u));
            else if (is_switch) std::snprintf(c.label, sizeof(c.label), "MM NSW %u",  static_cast<unsigned>(jid + 1u));
            else if (is_asus)   std::snprintf(c.label, sizeof(c.label), "MM ASUS %u", static_cast<unsigned>(jid + 1u));
            else if (is_ms || is_xbox) std::snprintf(c.label, sizeof(c.label), "MM XBOX %u", static_cast<unsigned>(jid + 1u));
            else                std::snprintf(c.label, sizeof(c.label), "MM HID %u",  static_cast<unsigned>(jid + 1u));

            c.lx =  norm_joy_axis(ji.dwXpos, caps.wXmin, caps.wXmax);
            c.ly = -norm_joy_axis(ji.dwYpos, caps.wYmin, caps.wYmax);
            DWORD bt = ji.dwButtons;
            if (is_xbox) {
                if ((caps.wCaps & JOYCAPS_HASU) && (caps.wCaps & JOYCAPS_HASR)) {
                    c.rx =  norm_joy_axis(ji.dwUpos, caps.wUmin, caps.wUmax);
                    c.ry = -norm_joy_axis(ji.dwRpos, caps.wRmin, caps.wRmax);
                }
                if (caps.wCaps & JOYCAPS_HASZ) {
                    f32 trig = norm_joy_axis(ji.dwZpos, caps.wZmin, caps.wZmax);
                    c.lt = clamp_val( trig, 0.0f, 1.0f);
                    c.rt = clamp_val(-trig, 0.0f, 1.0f);
                }
                c.a = (bt & (1u << 0)) != 0u; c.b = (bt & (1u << 1)) != 0u;
                c.x = (bt & (1u << 2)) != 0u; c.y = (bt & (1u << 3)) != 0u;
                c.lb = (bt & (1u << 4)) != 0u; c.rb = (bt & (1u << 5)) != 0u;
                c.back = (bt & (1u << 6)) != 0u; c.start = (bt & (1u << 7)) != 0u;
                c.l3 = (bt & (1u << 8)) != 0u; c.r3 = (bt & (1u << 9)) != 0u;
            } else {
                if ((caps.wCaps & JOYCAPS_HASZ) && (caps.wCaps & JOYCAPS_HASR)) {
                    c.rx =  norm_joy_axis(ji.dwZpos, caps.wZmin, caps.wZmax);
                    c.ry = -norm_joy_axis(ji.dwRpos, caps.wRmin, caps.wRmax);
                } else if ((caps.wCaps & JOYCAPS_HASU) && (caps.wCaps & JOYCAPS_HASV)) {
                    c.rx =  norm_joy_axis(ji.dwUpos, caps.wUmin, caps.wUmax);
                    c.ry = -norm_joy_axis(ji.dwVpos, caps.wVmin, caps.wVmax);
                }
                if (is_sony || (!is_switch && caps.wNumButtons >= 12u)) {
                    c.x = (bt & (1u << 0)) != 0u; c.a = (bt & (1u << 1)) != 0u;
                    c.b = (bt & (1u << 2)) != 0u; c.y = (bt & (1u << 3)) != 0u;
                    c.lb = (bt & (1u << 4)) != 0u; c.rb = (bt & (1u << 5)) != 0u;
                    c.lt = ((bt & (1u << 6)) != 0u) ? 1.0f : 0.0f;
                    c.rt = ((bt & (1u << 7)) != 0u) ? 1.0f : 0.0f;
                    c.back = (bt & (1u << 8)) != 0u; c.start = (bt & (1u << 9)) != 0u;
                    c.l3 = (bt & (1u << 10)) != 0u; c.r3 = (bt & (1u << 11)) != 0u;
                } else {
                    c.a = (bt & (1u << 0)) != 0u; c.b = (bt & (1u << 1)) != 0u;
                    c.x = (bt & (1u << 2)) != 0u; c.y = (bt & (1u << 3)) != 0u;
                    c.lb = (bt & (1u << 4)) != 0u; c.rb = (bt & (1u << 5)) != 0u;
                    c.lt = ((bt & (1u << 6)) != 0u) ? 1.0f : 0.0f;
                    c.rt = ((bt & (1u << 7)) != 0u) ? 1.0f : 0.0f;
                    c.back = (bt & (1u << 8)) != 0u; c.start = (bt & (1u << 9)) != 0u;
                    c.l3 = (bt & (1u << 10)) != 0u; c.r3 = (bt & (1u << 11)) != 0u;
                }
            }
            if ((caps.wCaps & JOYCAPS_HASPOV) && ji.dwPOV != JOY_POVCENTERED && ji.dwPOV < 36000u) {
                DWORD p = ji.dwPOV;
                c.dup    = (p <= 4500u || p >= 31500u);
                c.dright = (p >= 4500u && p <= 13500u);
                c.ddown  = (p >= 13500u && p <= 22500u);
                c.dleft  = (p >= 22500u && p <= 31500u);
            }
            DWORD sig = static_cast<DWORD>(pad_quant_sig(c));
            c.changed = g_w32.winmm_seen[jid] && (sig != g_w32.winmm_sig[jid]);
            g_w32.winmm_seen[jid] = true;
            g_w32.winmm_sig[jid]  = sig;
            bool has_ctrl = candidate_has_controls(c);
            if ((c.changed && has_ctrl) || candidate_has_digital(c)) g_w32.ever_live[4][jid] = true;
            c.ever_live = g_w32.ever_live[4][jid];
            c.active    = c.ever_live && has_ctrl;
            consider_candidate(c, best_live, best_pref_live, best_ever_live, best_any);
        } else {
            g_w32.winmm_seen[jid]     = false;
            g_w32.winmm_has_caps[jid] = false;
            g_w32.winmm_sig[jid]      = 0;
            g_w32.ever_live[4][jid]   = false;
        }
    }

    const PadCandidate& chosen = best_live.valid      ? best_live
                               : best_pref_live.valid ? best_pref_live
                               : best_ever_live.valid ? best_ever_live
                                                      : best_any;
    bool dup = false, ddown = false, dleft = false, dright = false;
    u16 diag_vid = chosen.valid ? chosen.vid : 0u;
    u16 diag_pid = chosen.valid ? chosen.pid : 0u;
    u16 diag_btn = chosen.valid ? pack_diag_buttons(chosen) : 0u;
    LONG wgi_ev  = InterlockedCompareExchange(&g_wgi_events, 0, 0);
    std::snprintf(input.pad_diag, sizeof(input.pad_diag),
                  "XI:%d WGI:%d(%04X/%ld) RAW:%d(%u) MM:%d %04X:%04X %s L%+.1f,%+.1f R%+.1f,%+.1f T%.1f,%.1f B%04X",
                  cnt_xi, cnt_wgi, static_cast<unsigned>(g_w32.wgi_hr & 0xFFFF), static_cast<long>(wgi_ev),
                  cnt_raw, static_cast<unsigned>(g_w32.raw_pkt_total), cnt_mm,
                  static_cast<unsigned>(diag_vid), static_cast<unsigned>(diag_pid),
                  (chosen.valid && chosen.ever_live) ? "LIVE" : "IDLE",
                  chosen.valid ? chosen.lx : 0.0f, chosen.valid ? chosen.ly : 0.0f,
                  chosen.valid ? chosen.rx : 0.0f, chosen.valid ? chosen.ry : 0.0f,
                  chosen.valid ? chosen.lt : 0.0f, chosen.valid ? chosen.rt : 0.0f,
                  static_cast<unsigned>(diag_btn));

    if (chosen.valid) {
        g_w32.active_backend = chosen.backend;
        g_w32.active_slot    = chosen.slot;
        g_w32.xi_using_alt   = (chosen.backend == 1u && chosen.slot >= 4u);
        input.pad_connected  = true;
        if (chosen.ever_live) std::snprintf(input.pad_label, sizeof(input.pad_label), "%s", chosen.label);
        else                  std::snprintf(input.pad_label, sizeof(input.pad_label), "%.15s (IDLE)", chosen.label);
        // Never feed stuck/phantom readings from an idle unverified slot (any backend)!
        const bool apply_axes = chosen.ever_live;
        if (apply_axes) {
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
        }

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
        if (e_du)    { input.menu_ev.nav_up    = true; input.req_guide_ping = true; input.req_fx_toggle = 8u; }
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
            g_w32.hid_enum_done  = false;
            for (int j = 0; j < 16; ++j) g_w32.winmm_has_caps[j] = false;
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
                    if (wp == 'P')       g_w32.input->req_guide_ping        = true; // P -> 6DoF 3D Guide Pulse!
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
        case WM_INPUT_DEVICE_CHANGE:
            if (wp == GIDC_REMOVAL) {
                HANDLE hdev = reinterpret_cast<HANDLE>(lp);
                for (int i = 0; i < kMaxRawHidPads; ++i) {
                    if (g_w32.raw_pads[i].handle == hdev) free_raw_hid_slot(i);
                }
            } else if (wp == GIDC_ARRIVAL) {
                if (!g_w32.hid_init) init_win32_gamepad_backends();
                find_or_add_raw_hid_pad(reinterpret_cast<HANDLE>(lp));
            }
            return 0;
        case WM_INPUT: {
            UINT sz = 0;
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, nullptr, &sz, sizeof(RAWINPUTHEADER));
            if (sz > 0u && sz <= 4096u) {
                alignas(8) u8 buf[4096];
                if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, buf, &sz, sizeof(RAWINPUTHEADER)) == sz) {
                    const auto* raw = reinterpret_cast<const RAWINPUT*>(buf);
                    if (raw->header.dwType == RIM_TYPEMOUSE) {
                        if (g_w32.input && g_w32.input->mouse_locked) {
                            g_w32.input->raw_mouse_dx += static_cast<f32>(raw->data.mouse.lLastX);
                            g_w32.input->raw_mouse_dy += static_cast<f32>(raw->data.mouse.lLastY);
                        }
                    } else if (raw->header.dwType == RIM_TYPEHID) {
                        process_raw_hid_input(raw, sz, GetForegroundWindow() == hwnd);
                    }
                }
            }
            return DefWindowProcA(hwnd, msg, wp, lp);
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

    RAWINPUTDEVICE rids[3]{};
    rids[0].usUsagePage = 0x01; rids[0].usUsage = 0x02; rids[0].dwFlags = 0;                                rids[0].hwndTarget = hwnd;  // Mouse
    rids[1].usUsagePage = 0x01; rids[1].usUsage = 0x04; rids[1].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY; rids[1].hwndTarget = hwnd;  // Joystick
    rids[2].usUsagePage = 0x01; rids[2].usUsage = 0x05; rids[2].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY; rids[2].hwndTarget = hwnd;  // Gamepad
    RegisterRawInputDevices(rids, 3, sizeof(RAWINPUTDEVICE));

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
    input.req_guide_ping        = false;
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
    FnXInputSetState fn_set = g_w32.xi_using_alt ? g_w32.fn_xi_alt_set : g_w32.fn_xi_set;
    if (g_w32.active_backend == 1 && fn_set) {
        XINPUT_VIBRATION vib{};
        vib.wLeftMotorSpeed  = static_cast<WORD>(lo * 65535.0f);
        vib.wRightMotorSpeed = static_cast<WORD>(hi * 65535.0f);
        fn_set(static_cast<DWORD>(g_w32.active_slot & 3u), &vib);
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
