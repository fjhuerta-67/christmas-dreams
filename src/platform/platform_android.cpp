#ifdef __ANDROID__

#include <time.h>
#include "platform/platform.h"

namespace cd {

namespace {
f64 g_android_t0 = -1.0;

f64 raw_mono_sec() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<f64>(ts.tv_sec) + static_cast<f64>(ts.tv_nsec) * 1e-9;
}
}  // namespace

bool platform_create_window(PlatformWindow& win, const char* title, u32 width, u32 height) {
    (void)title;
    if (g_android_t0 < 0.0) g_android_t0 = raw_mono_sec();
    win.width      = width;
    win.height     = height;
    win.fullscreen = true;
    return win.native_handle != nullptr;
}

void platform_destroy_window(PlatformWindow& win) {
    win.native_handle = nullptr;
}

void platform_poll_events(PlatformWindow& win, PlatformInputState& input) {
    (void)win;
    (void)input;
}

void platform_set_mouse_lock(PlatformWindow& win, PlatformInputState& input, bool lock) {
    (void)win;
    input.mouse_locked = lock;
}

void platform_resize_window(PlatformWindow& win, u32 width, u32 height) {
    win.width   = width;
    win.height  = height;
    win.resized = true;
}

void platform_set_fullscreen(PlatformWindow& win, bool fullscreen) {
    win.fullscreen = fullscreen;
}

void platform_set_title(PlatformWindow& win, const char* title) {
    (void)win;
    (void)title;
}

void platform_set_rumble(f32 low_freq, f32 high_freq) {
    (void)low_freq;
    (void)high_freq;
}

f64 platform_time_sec() {
    if (g_android_t0 < 0.0) g_android_t0 = raw_mono_sec();
    return raw_mono_sec() - g_android_t0;
}

u64 platform_exe_size_bytes() {
    return 0ULL;
}

}  // namespace cd

#endif  // __ANDROID__
