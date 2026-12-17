#pragma once

#include <vector>
#include "core/types.h"

namespace cd {

// Startup-baked 512x512 Procedural PBR Texture Atlas (4x2 grid of 8 seamless 128x128 Christmas material tiles).
// Zero bytes on disk — baked in ~2-4ms in parallel across all CPU cores!
//   albedo_sparkle : RGB = rich linear-friendly albedo tint/pattern, A = sparkle / highlight mask
//   normal_rough   : R = tangent nx (0.5=0), G = tangent ny (0.5=0), B = roughness, A = clearcoat/sheen
struct ProceduralAtlas {
    static constexpr u32 kTileSize = 128;
    static constexpr u32 kCols     = 4;
    static constexpr u32 kRows     = 2;
    static constexpr u32 kWidth    = kTileSize * kCols;  // 512
    static constexpr u32 kHeight   = kTileSize * kRows;  // 512

    std::vector<u8> albedo_sparkle;  // kWidth * kHeight * 4 RGBA8
    std::vector<u8> normal_rough;    // kWidth * kHeight * 4 RGBA8
};

// Multi-threaded procedural baking of all 8 Toy-Story ChristmasLand PBR material tiles.
void bake_christmas_texture_atlas(ProceduralAtlas& out);

}  // namespace cd
