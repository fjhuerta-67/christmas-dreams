#pragma once

#include "core/math.h"

namespace cd {

// 8 Signature Procedural ChristmasLand PBR Materials (synthesized analytically on GPU — 0 texture bytes!).
enum MaterialId : u32 {
    MAT_GINGERBREAD    = 0,  // Baked cookie pores, Maillard browning, warm SSS, sugar crystals
    MAT_ICING_CREAM    = 1,  // Piped royal icing & whipped cream swirls, high creamy SSS, glossy clearcoat
    MAT_CANDY_CANE     = 2,  // Helical red/white peppermint stripes + glass clearcoat (RT reflections!)
    MAT_POWDER_SNOW    = 3,  // Wind-rippled dunes + sub-pixel HDR crystal micro-glints + cyan shadow SSS
    MAT_GLACIAL_ICE    = 4,  // Parallax internal Voronoi cracks + mirror RT reflections!
    MAT_ORNAMENT_BRASS = 5,  // Brushed metallic gold/chrome ornaments reflecting live Aurora & Moon!
    MAT_VELVET_WOOL    = 6,  // Cozy cross-weave fabric + Charlie/Sheen velvet grazing rim!
    MAT_TOY_ENAMEL     = 7,  // Pixar Toy-Story glossy enamel, button eyes & iridescent Pterodactyl sheen
};

// Tightly packed 48-byte 16-byte-aligned PBR vertex (identical in C++, Vulkan SPIR-V, and Apple Metal!).
struct PbrVertex {
    f32 px, py, pz, mat_id;
    f32 nx, ny, nz, emissive;
    f32 r, g, b, rough_hint;
};
static_assert(sizeof(PbrVertex) == 48, "PbrVertex must be 48 bytes");

// 32-byte 16-byte-aligned 2D UI vertex for zero-bloat Procedural Dashboard HUD & Config Menu!
// pos_uv.xy = normalized screen space [0..1] (0,0 = top-left, 1,1 = bottom-right).
struct UiVertex {
    f32 x, y, u, v;
    f32 r, g, b, a;
};
static_assert(sizeof(UiVertex) == 32, "UiVertex must be 32 bytes");

constexpr u32 kMaxGpuLights = 48;
constexpr u32 kMaxGpuSdfBoxes = 64;

// Universal 16-byte-aligned Scene Uniform Block (3,792 bytes — fits Metal 4 KB setBytes AND Vulkan UBO!).
struct SceneUniforms {
    Mat4 view_proj;
    Mat4 inv_view_proj;
    Vec4 cam_pos_time;                   // xyz = cam_pos, w = sim_time
    u32  flags_pad[4];                   // x: b0=6dof, b1..2=out, b3..15=peak10, b16=flares, b17=rt, b18=vk_uv, b19..20=qual, b21=fxaa, b22=rcas, b23..31=render_scale_pct
    u32  counts[4];                      // x = light_count, y = sdf_box_count, z = dyn_light_start, w = lvl|demo_fx
    Vec4 light_pos_rad[kMaxGpuLights];   // xyz = world pos, w = radius/halo scale
    Vec4 light_col_int[kMaxGpuLights];   // rgb = linear color, w = HDR intensity
    Vec4 sdf_center_mat[kMaxGpuSdfBoxes]; // xyz = center, w = material_id
    Vec4 sdf_halfext_pad[kMaxGpuSdfBoxes];// xyz = half extents, w = unused
    Vec4 fx_weights;                     // x = 8-bit mode [0..1], y = old CRT TV [0..1], z = hallucination [0..1], w = disco [0..1]
    Vec4 disco_pos_phase;                // xyz = lowering 3D Mirror Disco Ball world pos, w = spin/beat phase
};
static_assert(sizeof(SceneUniforms) == 3792, "SceneUniforms must be 3792 bytes (<= 4096)");

}  // namespace cd
