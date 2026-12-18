#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>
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
        case 0x2E: g_input->req_toggle_map        = true; break;  // M -> Toggle Doom Automap!
        case 0x09: g_input->req_toggle_camera     = true; break;  // V -> Toggle 1st-Person <-> 3rd-Person!
        case 0x06: g_input->req_zoom_cycle        = true; break;  // Z -> Cycle Sniper Scope Zoom (2.5x / 5x)!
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

    @autoreleasepool {
        NSEvent* event = nil;
        while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                           untilDate:[NSDate distantPast]
                                              inMode:NSDefaultRunLoopMode
                                             dequeue:YES]) != nil) {
            [NSApp sendEvent:event];
        }
        [NSApp updateWindows];
    }
}

void platform_set_title(PlatformWindow& win, const char* title) {
    (void)win;
    if (g_nswin && title) {
        g_nswin.title = [NSString stringWithUTF8String:title];
    }
}

f64 platform_time_sec() {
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
