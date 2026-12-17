#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <sys/stat.h>

#include "platform/platform.h"

namespace {

cd::PlatformWindow*     g_win   = nullptr;
cd::PlatformInputState* g_input = nullptr;
bool                    g_cursor_hidden = false;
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

void mac_set_key(unsigned short code, bool down, bool is_repeat) {
    if (!g_input) return;
    switch (code) {
        case 0x0D: g_input->key_w     = down; break;  // W
        case 0x00: g_input->key_a     = down; break;  // A
        case 0x01: g_input->key_s     = down; break;  // S
        case 0x02: g_input->key_d     = down; break;  // D
        case 0x0C: g_input->key_q     = down; break;  // Q
        case 0x0E: g_input->key_e     = down; break;  // E
        case 0x0F: g_input->key_r     = down; break;  // R
        case 0x31: g_input->key_space = down; break;  // Space
        case 0x12: if (down && !is_repeat) g_input->req_weapon      = 0; break;  // 1: Flute
        case 0x13: if (down && !is_repeat) g_input->req_weapon      = 1; break;  // 2: CandyThrower
        case 0x14: if (down && !is_repeat) g_input->req_weapon      = 2; break;  // 3: Party Popper
        case 0x15: if (down && !is_repeat) g_input->req_weapon      = 3; break;  // 4: Whipped Cream BFG
        case 0x30: if (down && !is_repeat) g_input->req_toggle_mode = true; break;  // Tab: FPS <-> 6DoF
        case 0x7A: if (down && !is_repeat) g_input->req_mode_fps    = true; break;  // F1: FPS
        case 0x78: if (down && !is_repeat) g_input->req_mode_6dof   = true; break;  // F2: 6DoF
        case 0x2D: if (down && !is_repeat) g_input->req_new_seed    = true; break;  // N: New Seed
        case 0x35:  // Escape
            if (down && !is_repeat) {
                if (g_input->mouse_locked) {
                    mac_set_mouse_lock(false);
                } else {
                    g_input->req_quit = true;
                }
            }
            break;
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
    mac_set_key(event.keyCode, true, event.isARepeat);
}
- (void)keyUp:(NSEvent*)event {
    mac_set_key(event.keyCode, false, false);
}
- (void)flagsChanged:(NSEvent*)event {
    if (!g_input) return;
    NSEventModifierFlags f = event.modifierFlags;
    g_input->key_shift = (f & NSEventModifierFlagShift) != 0;
    g_input->key_ctrl  = (f & NSEventModifierFlagControl) != 0;
}
- (void)mouseDown:(NSEvent*)event {
    (void)event;
    if (!g_input) return;
    if (!g_input->mouse_locked) {
        mac_set_mouse_lock(true);
    } else {
        g_input->mouse_left = true;
    }
}
- (void)mouseUp:(NSEvent*)event {
    (void)event;
    if (g_input) g_input->mouse_left = false;
}
- (void)mouseMoved:(NSEvent*)event {
    if (g_input && g_input->mouse_locked) {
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
        g_win->width   = static_cast<cd::u32>(backing.size.width > 1 ? backing.size.width : 1);
        g_win->height  = static_cast<cd::u32>(backing.size.height > 1 ? backing.size.height : 1);
        g_win->resized = true;
        CAMetalLayer* layer = (CAMetalLayer*)w.contentView.layer;
        if (layer) {
            layer.drawableSize = backing.size;
        }
    }
}
@end

namespace {
NSWindow*         g_nswin  = nil;
CDWindowDelegate* g_wdel   = nil;
}  // namespace

namespace cd {

bool platform_create_window(PlatformWindow& win, const char* title, u32 width, u32 height) {
    mach_timebase_info(&g_tb);
    g_t0 = mach_absolute_time();

    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

    // Minimal menu bar so Cmd+Q works cleanly on macOS.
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

    NSRect rect = NSMakeRect(0, 0, width, height);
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

void platform_poll_events(PlatformWindow& win, PlatformInputState& input) {
    g_win   = &win;
    g_input = &input;

    input.raw_mouse_dx    = 0.0f;
    input.raw_mouse_dy    = 0.0f;
    input.req_weapon      = -1;
    input.req_toggle_mode = false;
    input.req_mode_fps    = false;
    input.req_mode_6dof   = false;
    input.req_new_seed    = false;
    input.req_quit        = false;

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
