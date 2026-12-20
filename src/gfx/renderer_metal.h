#pragma once

#include <vector>
#include "core/config.h"
#include "core/math.h"
#include "gfx/gpu_types.h"
#include "platform/platform.h"

namespace cd {

struct RendererMetal {
    static constexpr bool flip_y = false;
    void* impl            = nullptr;
    u32   output_mode     = 0;  // 0=SDR sRGB, 2=HDR-EDR Extended Linear
    char  gpu_name[128]   = {};
    char  last_error[512] = {};

    bool init(const PlatformWindow& win, const Config& cfg);
    void shutdown();

    bool upload_static_level(const std::vector<PbrVertex>& verts, const std::vector<u32>& indices);
    bool draw_frame(
        const PlatformWindow& win,
        const Config& cfg,
        const SceneUniforms& uniforms,
        const std::vector<PbrVertex>& dyn_verts,
        const std::vector<u32>& dyn_indices,
        const std::vector<UiVertex>& ui_verts,
        bool* submitted = nullptr);  // False when there is no drawable.

    const char* output_mode_label() const;
};

}  // namespace cd
