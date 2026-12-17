#pragma once

#include <vector>
#include "core/config.h"
#include "core/math.h"
#include "platform/platform.h"
#include "sim/level_gen.h"

namespace cd {

struct RendererMetal {
    void* impl            = nullptr;
    u32   output_mode     = 0;  // 0=SDR sRGB, 2=HDR-EDR Extended Linear
    char  gpu_name[128]   = {};
    char  last_error[512] = {};

    bool init(const PlatformWindow& win, const Config& cfg);
    void shutdown();

    bool upload_static_level(const std::vector<GreyboxVertex>& verts, const std::vector<u32>& indices);
    bool draw_frame(
        const PlatformWindow& win,
        const Config& cfg,
        LevelMode mode,
        const Vec3& cam_pos,
        const Quat& cam_rot,
        f32 sim_time,
        const std::vector<GreyboxVertex>& dyn_verts,
        const std::vector<u32>& dyn_indices);

    const char* output_mode_label() const;
};

}  // namespace cd
