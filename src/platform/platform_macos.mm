#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#import <GameController/GameController.h>
#import <QuartzCore/CAMetalLayer.h>
#include <cmath>
#include <cstdio>
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <sys/stat.h>

#include "platform/platform.h"

namespace {

cd::PlatformWindow*       g_win   = nullptr;
cd::PlatformInputState*   g_input = nullptr;
bool                      g_cursor_hidden = false;
mach_timebase_info_data_t g_tb{};
uint64_t                  g_t0 = 0;
cd::f32                   g_mac_wheel_accum = 0.0f;

struct MacPadEdgeState {
    bool prev_a = false, prev_b = false, prev_x = false, prev_y = false;
    bool prev_lb = false, prev_rb = false, prev_r3 = false;
    bool prev_start = false, prev_back = false;
    bool prev_dup = false, prev_ddown = false, prev_dleft = false, prev_dright = false;
    cd::f64 stick_nav_next_t = 0.0;
};
MacPadEdgeState g_mac_pad{};

inline void mac_radial_deadzone(cd::f32 ix, cd::f32 iy, cd::f32 dz, bool cubic_curve, cd::f32& ox, cd::f32& oy) {
    cd::f32 mag = std::sqrt(ix * ix + iy * iy);
    if (mag <= dz) { ox = 0.0f; oy = 0.0f; return; }
    cd::f32 norm = cd::clamp_val((mag - dz) / (1.0f - dz), 0.0f, 1.0f);
    cd::f32 gain = cubic_curve ? ((0.55f * norm + 0.45f * norm * norm) * (norm > 0.88f ? (1.0f + (norm - 0.88f) * 1.85f) : 1.0f)) : norm;
    ox = (ix / mag) * gain;
    oy = (iy / mag) * gain;
}

void poll_macos_gamepad(cd::PlatformInputState& input) {
    input.pad_connected = false;
    input.pad_label[0]  = '\0';
    input.pad_lx = input.pad_ly = input.pad_rx = input.pad_ry = 0.0f;
    input.pad_lt = input.pad_rt = 0.0f;
    input.pad_a = input.pad_b = input.pad_x = input.pad_y = false;
    input.pad_lb = input.pad_rb = input.pad_l3 = input.pad_r3 = false;
    input.pad_start = input.pad_back = false;
    input.pad_a_edge = input.pad_lb_edge = input.pad_rb_edge = false;

    bool dup = false, ddown = false, dleft = false, dright = false;
    cd::f32 raw_lx = 0.0f, raw_ly = 0.0f, raw_rx = 0.0f, raw_ry = 0.0f;

    NSArray<GCController*>* ctrls = [GCController controllers];
    for (GCController* ctrl in ctrls) {
        GCExtendedGamepad* gp = ctrl.extendedGamepad;
        if (!gp) continue;
        input.pad_connected = true;
        const char* vname = ctrl.vendorName ? [ctrl.vendorName UTF8String] : nullptr;
        if (vname && vname[0]) {
            std::snprintf(input.pad_label, sizeof(input.pad_label), "%.20s", vname);
        } else {
            std::snprintf(input.pad_label, sizeof(input.pad_label), "MAC GAMEPAD");
        }
        raw_lx = gp.leftThumbstick.xAxis.value;
        raw_ly = gp.leftThumbstick.yAxis.value;
        raw_rx = gp.rightThumbstick.xAxis.value;
        raw_ry = gp.rightThumbstick.yAxis.value;
        input.pad_lt = gp.leftTrigger.value;
        input.pad_rt = gp.rightTrigger.value;
        input.pad_a  = gp.buttonA.isPressed;
        input.pad_b  = gp.buttonB.isPressed;
        input.pad_x  = gp.buttonX.isPressed;
        input.pad_y  = gp.buttonY.isPressed;
        input.pad_lb = gp.leftShoulder.isPressed;
        input.pad_rb = gp.rightShoulder.isPressed;
        input.pad_l3 = gp.leftThumbstickButton ? gp.leftThumbstickButton.isPressed : false;
        input.pad_r3 = gp.rightThumbstickButton ? gp.rightThumbstickButton.isPressed : false;
        input.pad_start = gp.buttonMenu.isPressed;
        input.pad_back  = gp.buttonOptions ? gp.buttonOptions.isPressed : false;
        dup    = gp.dpad.up.isPressed;
        ddown  = gp.dpad.down.isPressed;
        dleft  = gp.dpad.left.isPressed;
        dright = gp.dpad.right.isPressed;
        break;
    }

    if (input.pad_connected) {
        mac_radial_deadzone(raw_lx, raw_ly, 0.16f, false, input.pad_lx, input.pad_ly);
        mac_radial_deadzone(raw_rx, raw_ry, 0.16f, true,  input.pad_rx, input.pad_ry);

        bool e_a     = input.pad_a     && !g_mac_pad.prev_a;
        bool e_b     = input.pad_b     && !g_mac_pad.prev_b;
        bool e_x     = input.pad_x     && !g_mac_pad.prev_x;
        bool e_y     = input.pad_y     && !g_mac_pad.prev_y;
        bool e_lb    = input.pad_lb    && !g_mac_pad.prev_lb;
        bool e_rb    = input.pad_rb    && !g_mac_pad.prev_rb;
        bool e_r3    = input.pad_r3    && !g_mac_pad.prev_r3;
        bool e_start = input.pad_start && !g_mac_pad.prev_start;
        bool e_back  = input.pad_back  && !g_mac_pad.prev_back;
        bool e_du    = dup             && !g_mac_pad.prev_dup;
        bool e_dd    = ddown           && !g_mac_pad.prev_ddown;
        bool e_dl    = dleft           && !g_mac_pad.prev_dleft;
        bool e_dr    = dright          && !g_mac_pad.prev_dright;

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

        cd::f64 now = cd::platform_time_sec();
        if (std::fabs(input.pad_ly) > 0.55f || std::fabs(input.pad_lx) > 0.55f) {
            if (now >= g_mac_pad.stick_nav_next_t) {
                if (input.pad_ly >  0.55f) input.menu_ev.nav_up    = true;
                if (input.pad_ly < -0.55f) input.menu_ev.nav_down  = true;
                if (input.pad_lx < -0.55f) input.menu_ev.nav_left  = true;
                if (input.pad_lx >  0.55f) input.menu_ev.nav_right = true;
                g_mac_pad.stick_nav_next_t = now + 0.22;
            }
        } else {
            g_mac_pad.stick_nav_next_t = 0.0;
        }
    }

    g_mac_pad.prev_a     = input.pad_a;
    g_mac_pad.prev_b     = input.pad_b;
    g_mac_pad.prev_x     = input.pad_x;
    g_mac_pad.prev_y     = input.pad_y;
    g_mac_pad.prev_lb    = input.pad_lb;
    g_mac_pad.prev_rb    = input.pad_rb;
    g_mac_pad.prev_r3    = input.pad_r3;
    g_mac_pad.prev_start = input.pad_start;
    g_mac_pad.prev_back  = input.pad_back;
    g_mac_pad.prev_dup   = dup;
    g_mac_pad.prev_ddown = ddown;
    g_mac_pad.prev_dleft = dleft;
    g_mac_pad.prev_dright = dright;
}

void mac_set_mouse_lock(bool lock) {
    if (!g_input) return;
    g_input->mouse_locked = lock;
    if (lock) {
        CGAssociateMouseAndMouseCursorPosition(false);
        if (!g_cursor_hidden) {
            [NSCursor hide];
            g_cursor_hidden = true;
        }
    } else {
        CGAssociateMouseAndMouseCursorPosition(true);
        if (g_cursor_hidden) {
            [NSCursor unhide];
            g_cursor_hidden = false;
        }
    }
}

cd::KeyCode mac_vk_to_keycode(unsigned short code) {
    using cd::KeyCode;
    switch (code) {
        case 0x00: return KeyCode::A; case 0x0B: return KeyCode::B; case 0x08: return KeyCode::C;
        case 0x02: return KeyCode::D; case 0x0E: return KeyCode::E; case 0x03: return KeyCode::F;
        case 0x05: return KeyCode::G; case 0x04: return KeyCode::H; case 0x22: return KeyCode::I;
        case 0x26: return KeyCode::J; case 0x28: return KeyCode::K; case 0x25: return KeyCode::L;
        case 0x2E: return KeyCode::M; case 0x2D: return KeyCode::N; case 0x1F: return KeyCode::O;
        case 0x23: return KeyCode::P; case 0x0C: return KeyCode::Q; case 0x0F: return KeyCode::R;
        case 0x01: return KeyCode::S; case 0x11: return KeyCode::T; case 0x20: return KeyCode::U;
        case 0x09: return KeyCode::V; case 0x0D: return KeyCode::W; case 0x07: return KeyCode::X;
        case 0x10: return KeyCode::Y; case 0x06: return KeyCode::Z;
        case 0x1D: return KeyCode::Num0; case 0x12: return KeyCode::Num1; case 0x13: return KeyCode::Num2;
        case 0x14: return KeyCode::Num3; case 0x15: return KeyCode::Num4; case 0x17: return KeyCode::Num5;
        case 0x16: return KeyCode::Num6; case 0x1A: return KeyCode::Num7; case 0x1C: return KeyCode::Num8;
        case 0x19: return KeyCode::Num9;
        case 0x31: return KeyCode::Space;
        case 0x30: return KeyCode::Tab;
        case 0x7E: return KeyCode::Up;
        case 0x7D: return KeyCode::Down;
        case 0x7B: return KeyCode::Left;
        case 0x7C: return KeyCode::Right;
        default:   return KeyCode::None;
    }
}

void mac_sync_aliases() {
    if (!g_input) return;
    using cd::KeyCode;
    g_input->key_w     = g_input->is_bound_down(KeyCode::W);
    g_input->key_a     = g_input->is_bound_down(KeyCode::A);
    g_input->key_s     = g_input->is_bound_down(KeyCode::S);
    g_input->key_d     = g_input->is_bound_down(KeyCode::D);
    g_input->key_q     = g_input->is_bound_down(KeyCode::Q);
    g_input->key_e     = g_input->is_bound_down(KeyCode::E);
    g_input->key_r     = g_input->is_bound_down(KeyCode::R);
    g_input->key_space = g_input->is_bound_down(KeyCode::Space);
    g_input->key_shift = g_input->is_bound_down(KeyCode::LShift);
    g_input->key_ctrl  = g_input->is_bound_down(KeyCode::LCtrl);
}

void mac_set_key(unsigned short code, bool down, bool is_repeat) {
    if (!g_input) return;
    cd::KeyCode kc = mac_vk_to_keycode(code);
    if (kc != cd::KeyCode::None) {
        g_input->key_down[static_cast<cd::u32>(kc)] = down;
        if (down && !is_repeat) g_input->menu_ev.any_key = kc;
    }
    mac_sync_aliases();

    if (!down || is_repeat) return;

    // Digit typing for Custom Resolution input in Config Menu!
    if (kc >= cd::KeyCode::Num0 && kc <= cd::KeyCode::Num9) {
        g_input->menu_ev.typed_digit = static_cast<char>('0' + (static_cast<int>(kc) - static_cast<int>(cd::KeyCode::Num0)));
    }

    switch (code) {
        case 0x12: g_input->req_weapon      = 0; break;  // 1: Flute
        case 0x13: g_input->req_weapon      = 1; break;  // 2: CandyThrower
        case 0x14: g_input->req_weapon      = 2; break;  // 3: Party Popper
        case 0x15: g_input->req_weapon      = 3; break;  // 4: Confetti Grenade Launcher
        case 0x17: g_input->req_weapon      = 4; break;  // 5: Whipped Cream BFG
        case 0x30: g_input->req_toggle_mode = true; break;  // Tab
        case 0x7A: g_input->req_mode_fps    = true; break;  // F1
        case 0x78: g_input->req_mode_6dof   = true; break;  // F2
        case 0x21: g_input->req_level_step  = -1; break;    // '[' Previous Level (L1..L10)
        case 0x1E: g_input->req_level_step  =  1; break;    // ']' Next Level (L1..L10)
        case 0x76: g_input->req_fx_toggle   =  8; break;    // F4 -> Cycle All 7 Reality-Bending FX Modes!
        case 0x60: g_input->req_fx_toggle   =  1; break;    // F5 -> 8-Bit Mode!
        case 0x61: g_input->req_fx_toggle   =  2; break;    // F6 -> Old CRT TV Mode!
        case 0x62: g_input->req_fx_toggle   =  3; break;    // F7 -> Hallucination Mode!
        case 0x64: g_input->req_fx_toggle         =  4; break;    // F8 -> Lower 3D Disco Ball!
        case 0x65: g_input->req_ending_video      = true; break;  // F9 -> Watch Old-School Cartoon Ending!
        case 0x67: g_input->req_toggle_fullscreen = true; break;  // F11 -> Toggle Native Metal Fullscreen!
        case 0x6F: g_input->req_secret_credits    = true; break;  // F12 -> Hidden CDInteractive Credits!
        case 0x2E: g_input->req_toggle_map        = true; break;  // M -> Toggle Doom Automap!
        case 0x23: g_input->req_guide_ping        = true; break;  // P -> 6DoF 3D Guide Pulse!
        case 0x09: g_input->req_toggle_camera     = true; break;  // V -> Toggle 1st-Person <-> 3rd-Person!
        case 0x06: g_input->req_zoom_cycle        = true; break;  // Z -> Cycle Sniper Scope Zoom (2.5x / 5x)!
        case 0x05: g_input->req_belt_cycle       += 1;    break;  // G -> Cycle Duke-3D Utility Belt!
        case 0x03: g_input->req_belt_use          = true; break;  // F -> Activate Selected Belt Item!
        case 0x04: g_input->req_belt_milk         = true; break;  // H -> Quick-Sip Portable Milk Flask!
        case 0x2D: g_input->req_new_seed    = true; break;  // N
        case 0x35: g_input->menu_ev.toggle_menu = true; break;  // Escape -> Config Menu!
        case 0x6D: g_input->menu_ev.toggle_menu = true; break;  // F10 -> Config Menu!
        case 0x7E: g_input->menu_ev.nav_up      = true; break;  // Up
        case 0x7D: g_input->menu_ev.nav_down    = true; break;  // Down
        case 0x7B: g_input->menu_ev.nav_left    = true; break;  // Left
        case 0x7C: g_input->menu_ev.nav_right   = true; break;  // Right
        case 0x24: g_input->menu_ev.nav_enter   = true; break;  // Return
        case 0x4C: g_input->menu_ev.nav_enter   = true; break;  // Numpad Enter
        case 0x33: g_input->menu_ev.backspace   = true; break;  // Delete / Backspace
        default: break;
    }
}

}  // namespace

@interface CDMetalView : NSView
@end

@implementation CDMetalView
- (CALayer*)makeBackingLayer {
    return [CAMetalLayer layer];
}
- (BOOL)wantsUpdateLayer { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (void)keyDown:(NSEvent*)event {
    if (!event.isARepeat && (event.modifierFlags & NSEventModifierFlagOption) &&
        (event.keyCode == 0x24 || event.keyCode == 0x4C)) {
        if (g_input) g_input->req_toggle_fullscreen = true;
        return;
    }
    if (g_input && !event.isARepeat && event.characters && event.characters.length > 0) {
        unichar uc = [event.characters characterAtIndex:0];
        if (uc >= 0x21 && uc <= 0x7E) {
            g_input->menu_ev.typed_net_char = static_cast<char>(uc);
        }
    }
    mac_set_key(event.keyCode, true, event.isARepeat);
}
- (void)keyUp:(NSEvent*)event {
    mac_set_key(event.keyCode, false, false);
}
- (void)flagsChanged:(NSEvent*)event {
    if (!g_input) return;
    NSEventModifierFlags f = event.modifierFlags;
    bool sh = (f & NSEventModifierFlagShift) != 0;
    bool ct = (f & NSEventModifierFlagControl) != 0;
    if (sh && !g_input->key_down[static_cast<cd::u32>(cd::KeyCode::LShift)]) g_input->menu_ev.any_key = cd::KeyCode::LShift;
    if (ct && !g_input->key_down[static_cast<cd::u32>(cd::KeyCode::LCtrl)])  g_input->menu_ev.any_key = cd::KeyCode::LCtrl;
    g_input->key_down[static_cast<cd::u32>(cd::KeyCode::LShift)] = sh;
    g_input->key_down[static_cast<cd::u32>(cd::KeyCode::LCtrl)]  = ct;
    mac_sync_aliases();
}
- (void)updateCursor01:(NSEvent*)event {
    if (!g_input) return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSRect b = self.bounds;
    if (b.size.width > 1 && b.size.height > 1) {
        g_input->menu_ev.mouse_x_01 = static_cast<cd::f32>(p.x / b.size.width);
        g_input->menu_ev.mouse_y_01 = static_cast<cd::f32>(1.0 - (p.y / b.size.height));
    }
}
- (void)mouseDown:(NSEvent*)event {
    if (!g_input) return;
    [self updateCursor01:event];
    g_input->key_down[static_cast<cd::u32>(cd::KeyCode::MouseLeft)] = true;
    g_input->menu_ev.any_key = cd::KeyCode::MouseLeft;
    g_input->menu_ev.mouse_click = true;
    if (g_input->mouse_locked) {
        g_input->mouse_left = true;
    }
}
- (void)mouseUp:(NSEvent*)event {
    (void)event;
    if (!g_input) return;
    g_input->key_down[static_cast<cd::u32>(cd::KeyCode::MouseLeft)] = false;
    g_input->mouse_left = false;
}
- (void)rightMouseDown:(NSEvent*)event {
    (void)event;
    if (!g_input) return;
    g_input->key_down[static_cast<cd::u32>(cd::KeyCode::MouseRight)] = true;
    g_input->menu_ev.any_key = cd::KeyCode::MouseRight;
}
- (void)rightMouseUp:(NSEvent*)event {
    (void)event;
    if (g_input) g_input->key_down[static_cast<cd::u32>(cd::KeyCode::MouseRight)] = false;
}
- (void)mouseMoved:(NSEvent*)event {
    if (!g_input) return;
    [self updateCursor01:event];
    if (g_input->mouse_locked) {
        g_input->raw_mouse_dx += static_cast<cd::f32>(event.deltaX);
        g_input->raw_mouse_dy += static_cast<cd::f32>(event.deltaY);
    }
}
- (void)mouseDragged:(NSEvent*)event {
    [self mouseMoved:event];
}
- (void)rightMouseDragged:(NSEvent*)event {
    [self mouseMoved:event];
}
- (void)scrollWheel:(NSEvent*)event {
    if (!g_input) return;
    if (event.hasPreciseScrollingDeltas) {
        g_mac_wheel_accum += static_cast<cd::f32>(event.scrollingDeltaY);
        const cd::f32 kStep = 14.0f;
        while (g_mac_wheel_accum >= kStep) {
            g_mac_wheel_accum -= kStep;
            g_input->req_weapon_delta += 1;
            g_input->menu_ev.nav_up    = true;
        }
        while (g_mac_wheel_accum <= -kStep) {
            g_mac_wheel_accum += kStep;
            g_input->req_weapon_delta -= 1;
            g_input->menu_ev.nav_down  = true;
        }
    } else {
        cd::f32 dy = static_cast<cd::f32>(event.scrollingDeltaY);
        if (dy > 0.05f) {
            g_input->req_weapon_delta += 1;
            g_input->menu_ev.nav_up    = true;
        } else if (dy < -0.05f) {
            g_input->req_weapon_delta -= 1;
            g_input->menu_ev.nav_down  = true;
        }
    }
}
@end

@interface CDWindowDelegate : NSObject<NSWindowDelegate>
@end

@implementation CDWindowDelegate
- (void)windowWillClose:(NSNotification*)notification {
    (void)notification;
    mac_set_mouse_lock(false);
    if (g_win) g_win->should_close = true;
}
- (void)windowDidResignKey:(NSNotification*)notification {
    (void)notification;
    mac_set_mouse_lock(false);
}
- (void)windowDidResize:(NSNotification*)notification {
    NSWindow* w = notification.object;
    if (g_win && w && w.contentView) {
        NSRect backing = [w.contentView convertRectToBacking:w.contentView.bounds];
        g_win->width      = static_cast<cd::u32>(backing.size.width > 1 ? backing.size.width : 1);
        g_win->height     = static_cast<cd::u32>(backing.size.height > 1 ? backing.size.height : 1);
        g_win->fullscreen = (([w styleMask] & NSWindowStyleMaskFullScreen) != 0);
        g_win->resized    = true;
        CAMetalLayer* layer = (CAMetalLayer*)w.contentView.layer;
        if (layer) {
            layer.drawableSize = backing.size;
        }
    }
}
- (void)windowDidEnterFullScreen:(NSNotification*)notification {
    [self windowDidResize:notification];
}
- (void)windowDidExitFullScreen:(NSNotification*)notification {
    [self windowDidResize:notification];
}
@end

namespace {
NSWindow*         g_nswin = nil;
CDWindowDelegate* g_wdel  = nil;
}  // namespace

namespace cd {

bool platform_create_window(PlatformWindow& win, const char* title, u32 width, u32 height) {
    mach_timebase_info(&g_tb);
    g_t0 = mach_absolute_time();

    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

    NSMenu* menubar  = [[NSMenu alloc] init];
    NSMenuItem* item = [[NSMenuItem alloc] init];
    [menubar addItem:item];
    NSMenu* appMenu = [[NSMenu alloc] init];
    [appMenu addItemWithTitle:@"Quit Christmas Dreams"
                       action:@selector(terminate:)
                keyEquivalent:@"q"];
    [item setSubmenu:appMenu];
    [NSApp setMainMenu:menubar];
    [NSApp finishLaunching];

    // Clamp initial Cocoa point window sensibly to screen visible frame while honoring high-res backing!
    NSScreen* scr = [NSScreen mainScreen];
    CGFloat scale = scr ? scr.backingScaleFactor : 1.0;
    CGFloat pt_w = static_cast<CGFloat>(width) / (width > 1920 ? scale : 1.0);
    CGFloat pt_h = static_cast<CGFloat>(height) / (height > 1080 ? scale : 1.0);
    if (scr) {
        NSRect vf = scr.visibleFrame;
        if (pt_w > vf.size.width * 0.94)  pt_w = vf.size.width * 0.94;
        if (pt_h > vf.size.height * 0.92) pt_h = vf.size.height * 0.92;
    }

    NSRect rect = NSMakeRect(0, 0, pt_w, pt_h);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                              NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
    g_nswin = [[NSWindow alloc] initWithContentRect:rect
                                          styleMask:style
                                            backing:NSBackingStoreBuffered
                                              defer:NO];
    if (!g_nswin) return false;

    CDMetalView* view = [[CDMetalView alloc] initWithFrame:rect];
    view.wantsLayer = YES;
    g_nswin.contentView = view;
    g_nswin.acceptsMouseMovedEvents = YES;
    g_nswin.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    g_nswin.title = [NSString stringWithUTF8String:title ? title : "Christmas Dreams"];

    g_wdel = [[CDWindowDelegate alloc] init];
    g_nswin.delegate = g_wdel;
    [g_nswin center];
    [g_nswin makeKeyAndOrderFront:nil];
    [g_nswin makeFirstResponder:view];
    [NSApp activateIgnoringOtherApps:YES];

    NSRect backing = [view convertRectToBacking:view.bounds];
    CAMetalLayer* layer = (CAMetalLayer*)view.layer;
    layer.drawableSize = backing.size;

    win.native_handle   = (__bridge void*)layer;
    win.native_instance = (__bridge void*)g_nswin;
    win.width           = static_cast<u32>(backing.size.width > 1 ? backing.size.width : width);
    win.height          = static_cast<u32>(backing.size.height > 1 ? backing.size.height : height);
    win.resized         = false;
    win.should_close    = false;
    g_win               = &win;
    return true;
}

void platform_destroy_window(PlatformWindow& win) {
    mac_set_mouse_lock(false);
    if (g_nswin) {
        g_nswin.delegate = nil;
        [g_nswin close];
        g_nswin = nil;
    }
    g_wdel = nil;
    win.native_handle   = nullptr;
    win.native_instance = nullptr;
    g_win               = nullptr;
    g_input             = nullptr;
}

void platform_set_mouse_lock(PlatformWindow& win, PlatformInputState& input, bool lock) {
    (void)win;
    g_input = &input;
    mac_set_mouse_lock(lock);
}

void platform_resize_window(PlatformWindow& win, u32 width, u32 height) {
    if (!g_nswin) return;
    if (([g_nswin styleMask] & NSWindowStyleMaskFullScreen) != 0) {
        win.resized = true;  // Stay in native Metal Direct-to-Display Fullscreen; internal 3D target uses cfg res!
        return;
    }
    NSScreen* scr = g_nswin.screen ? g_nswin.screen : [NSScreen mainScreen];
    CGFloat scale = scr ? scr.backingScaleFactor : 1.0;
    CGFloat pt_w = static_cast<CGFloat>(width) / scale;
    CGFloat pt_h = static_cast<CGFloat>(height) / scale;
    if (scr) {
        NSRect vf = scr.visibleFrame;
        if (pt_w > vf.size.width * 0.96)  pt_w = vf.size.width * 0.96;
        if (pt_h > vf.size.height * 0.94) pt_h = vf.size.height * 0.94;
    }
    [g_nswin setContentSize:NSMakeSize(pt_w, pt_h)];
    [g_nswin center];
    win.resized = true;
}

void platform_set_fullscreen(PlatformWindow& win, bool fullscreen) {
    if (!g_nswin) return;
    bool cur_fs = (([g_nswin styleMask] & NSWindowStyleMaskFullScreen) != 0);
    if (cur_fs != fullscreen) {
        [g_nswin toggleFullScreen:nil];
    }
    win.fullscreen = fullscreen;
    win.resized    = true;
}

void platform_poll_events(PlatformWindow& win, PlatformInputState& input) {
    g_win   = &win;
    g_input = &input;

    input.raw_mouse_dx     = 0.0f;
    input.raw_mouse_dy     = 0.0f;
    input.req_weapon       = -1;
    input.req_weapon_delta = 0;
    input.req_belt_cycle   = 0;
    input.req_belt_use     = false;
    input.req_belt_milk    = false;
    input.req_belt_tap     = -1;
    input.req_zoom_cycle   = false;
    input.req_toggle_mode  = false;
    input.req_mode_fps     = false;
    input.req_mode_6dof    = false;
    input.req_level_step   = 0;
    input.req_fx_toggle    = 0;
    input.req_toggle_map        = false;
    input.req_guide_ping        = false;
    input.req_toggle_camera     = false;
    input.req_toggle_fullscreen = false;
    input.req_ending_video      = false;
    input.req_secret_credits    = false;
    input.req_new_seed          = false;
    input.req_quit         = false;

    f32 keep_mx = input.menu_ev.mouse_x_01;
    f32 keep_my = input.menu_ev.mouse_y_01;
    input.menu_ev = MenuEvents{};
    input.menu_ev.mouse_x_01 = keep_mx;
    input.menu_ev.mouse_y_01 = keep_my;

    @autoreleasepool {
        NSEvent* event = nil;
        while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                           untilDate:[NSDate distantPast]
                                              inMode:NSDefaultRunLoopMode
                                             dequeue:YES]) != nil) {
            [NSApp sendEvent:event];
        }
        [NSApp updateWindows];
        poll_macos_gamepad(input);
    }
}

void platform_set_title(PlatformWindow& win, const char* title) {
    (void)win;
    if (g_nswin && title) {
        g_nswin.title = [NSString stringWithUTF8String:title];
    }
}

void platform_set_rumble(f32 low_freq, f32 high_freq) {
    // Subtle haptic feedback via macOS NSHapticFeedbackManager when available (zero extra framework deps!)
    f32 peak = max_val(low_freq, high_freq);
    static f64 s_next_haptic = 0.0;
    if (peak >= 0.45f) {
        f64 now = platform_time_sec();
        if (now >= s_next_haptic) {
            s_next_haptic = now + 0.09;
            [[NSHapticFeedbackManager defaultPerformer] performFeedbackPattern:NSHapticFeedbackPatternGeneric
                                                               performanceTime:NSHapticFeedbackPerformanceTimeNow];
        }
    }
}

f64 platform_time_sec() {
    if (g_tb.denom == 0) {
        mach_timebase_info(&g_tb);
        g_t0 = mach_absolute_time();
    }
    uint64_t dt = mach_absolute_time() - g_t0;
    f64 ns = static_cast<f64>(dt) * static_cast<f64>(g_tb.numer) / static_cast<f64>(g_tb.denom);
    return ns * 1e-9;
}

u64 platform_exe_size_bytes() {
    char path[1024];
    uint32_t sz = sizeof(path);
    if (_NSGetExecutablePath(path, &sz) != 0) return 0;
    struct stat st{};
    if (stat(path, &st) != 0) return 0;
    return static_cast<u64>(st.st_size);
}

}  // namespace cd

#endif  // __APPLE__
