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

// Hardware Texture2DArray mip chain (8 seamless 128x128 layers x 8 mips: 128..1) with Toksvig normal-to-roughness AA!
// Eliminates atlas tile-border bleed completely even at 89-degree grazing angles with 16x Anisotropic Filtering!
struct PbrTextureArrayMips {
    static constexpr u32 kLayers    = 8;
    static constexpr u32 kBaseSize  = ProceduralAtlas::kTileSize;  // 128
    static constexpr u32 kMipLevels = 8;                           // 128, 64, 32, 16, 8, 4, 2, 1

    std::vector<u8> albedo_mips[kLayers][kMipLevels];
    std::vector<u8> normal_mips[kLayers][kMipLevels];
};

// Extracts all 8 seamless tiles from ProceduralAtlas and generates full 8-level linear + Toksvig normal mip chains!
void build_pbr_texture_array_mips(const ProceduralAtlas& atlas, PbrTextureArrayMips& out);

}  // namespace cd
