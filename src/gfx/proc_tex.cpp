#include "gfx/proc_tex.h"

#include <cmath>
#include "core/jobs.h"
#include "core/math.h"

namespace cd {

namespace {

inline f32 clamp01(f32 x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
inline f32 lerpf(f32 a, f32 b, f32 t) { return a + (b - a) * t; }
inline u8  to_u8(f32 x) { return static_cast<u8>(clamp01(x) * 255.0f + 0.5f); }
inline f32 smoothstep_f(f32 e0, f32 e1, f32 x) {
    f32 t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

inline u32 hash2u(int x, int y, u32 seed) {
    u32 h = static_cast<u32>(x) * 374761393u + static_cast<u32>(y) * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

inline f32 hash2f(int x, int y, u32 seed) {
    return static_cast<f32>(hash2u(x, y, seed) & 0x00FFFFFFu) / 16777216.0f;
}

// Seamless periodic value noise on [0, period) so every 128x128 tile wraps with ZERO seams!
f32 periodic_noise(f32 u, f32 v, int period, u32 seed) {
    f32 x = u * static_cast<f32>(period);
    f32 y = v * static_cast<f32>(period);
    int x0 = static_cast<int>(std::floor(x));
    int y0 = static_cast<int>(std::floor(y));
    f32 fx = x - static_cast<f32>(x0);
    f32 fy = y - static_cast<f32>(y0);
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);

    auto modp = [period](int k) {
        int m = k % period;
        return m < 0 ? m + period : m;
    };
    int ix0 = modp(x0), ix1 = modp(x0 + 1);
    int iy0 = modp(y0), iy1 = modp(y0 + 1);

    f32 n00 = hash2f(ix0, iy0, seed);
    f32 n10 = hash2f(ix1, iy0, seed);
    f32 n01 = hash2f(ix0, iy1, seed);
    f32 n11 = hash2f(ix1, iy1, seed);
    f32 nx0 = n00 + (n10 - n00) * fx;
    f32 nx1 = n01 + (n11 - n01) * fx;
    return nx0 + (nx1 - nx0) * fy;
}

f32 periodic_fbm(f32 u, f32 v, int base_period, u32 seed) {
    return periodic_noise(u, v, base_period, seed) * 0.55f +
           periodic_noise(u, v, base_period * 2, seed + 17u) * 0.30f +
           periodic_noise(u, v, base_period * 4, seed + 53u) * 0.15f;
}

// True seamless periodic Voronoi crack distance (edge distance f2 - f1) — baked ONCE at startup!
f32 periodic_voronoi_edge(f32 u, f32 v, int period, u32 seed) {
    f32 x = u * static_cast<f32>(period);
    f32 y = v * static_cast<f32>(period);
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    f32 fx = x - static_cast<f32>(ix);
    f32 fy = y - static_cast<f32>(iy);

    auto modp = [period](int k) {
        int m = k % period;
        return m < 0 ? m + period : m;
    };

    f32 f1 = 8.0f, f2 = 8.0f;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            int cx = modp(ix + dx);
            int cy = modp(iy + dy);
            f32 px = static_cast<f32>(dx) + 0.15f + 0.70f * hash2f(cx, cy, seed);
            f32 py = static_cast<f32>(dy) + 0.15f + 0.70f * hash2f(cx, cy, seed + 91u);
            f32 ddx = px - fx;
            f32 ddy = py - fy;
            f32 d = std::sqrt(ddx * ddx + ddy * ddy);
            if (d < f1) {
                f2 = f1;
                f1 = d;
            } else if (d < f2) {
                f2 = d;
            }
        }
    }
    return f2 - f1;
}

// 6-point snowflake distance mask for festive ornament filigree & wrapping paper!
f32 snowflake_mask(f32 lx, f32 ly) {
    f32 r = std::sqrt(lx * lx + ly * ly);
    if (r > 0.44f) return 0.0f;
    f32 ang = std::atan2(ly, lx);
    // Fold into 60-degree wedge
    f32 sector = kPi / 3.0f;
    f32 a = std::fabs(std::fmod(ang + kPi, sector) - sector * 0.5f);
    f32 px = r * std::cos(a);
    f32 py = r * std::sin(a);
    // Main crystal spine + angled crystal branches
    f32 spine = smoothstep_f(0.038f, 0.014f, py) * smoothstep_f(0.42f, 0.34f, px);
    f32 b1 = smoothstep_f(0.028f, 0.010f, std::fabs(py - (px - 0.14f) * 0.78f)) *
             smoothstep_f(0.11f, 0.15f, px) * smoothstep_f(0.32f, 0.27f, px);
    f32 b2 = smoothstep_f(0.024f, 0.008f, std::fabs(py - (px - 0.25f) * 0.82f)) *
             smoothstep_f(0.22f, 0.26f, px) * smoothstep_f(0.38f, 0.34f, px);
    f32 core = smoothstep_f(0.085f, 0.055f, r);
    return clamp01(max_val(max_val(spine, core), max_val(b1, b2)));
}

void bake_single_tile(u32 tile_id, ProceduralAtlas& out) {
    constexpr u32 S = ProceduralAtlas::kTileSize;
    f32 heights[S * S];
    f32 roughs[S * S];
    f32 coats[S * S];

    const u32 tx0 = (tile_id % ProceduralAtlas::kCols) * S;
    const u32 ty0 = (tile_id / ProceduralAtlas::kCols) * S;

    for (u32 y = 0; y < S; ++y) {
        f32 v = (static_cast<f32>(y) + 0.5f) / static_cast<f32>(S);
        for (u32 x = 0; x < S; ++x) {
            f32 u = (static_cast<f32>(x) + 0.5f) / static_cast<f32>(S);
            Vec3 col = {1.0f, 1.0f, 1.0f};
            f32 sparkle = 0.0f;
            f32 h = 0.5f;
            f32 rough = 0.45f;
            f32 coat = 0.0f;

            if (tile_id == 0u) {
                // MAT_GINGERBREAD: Baked gingerbread cookie bricks, royal-icing scalloped mortar & candy sprinkles!
                f32 rows = 4.0f;
                f32 cols = 2.0f;
                int row_i = static_cast<int>(std::floor(v * rows));
                f32 bx = std::fmod(u * cols + (row_i & 1 ? 0.5f : 0.0f), 1.0f);
                f32 by = std::fmod(v * rows, 1.0f);
                f32 mx = smoothstep_f(0.03f, 0.09f, bx) * smoothstep_f(0.03f, 0.09f, 1.0f - bx);
                f32 my = smoothstep_f(0.05f, 0.14f, by) * smoothstep_f(0.05f, 0.14f, 1.0f - by);
                f32 brick = mx * my;

                f32 crumb = periodic_fbm(u, v, 8, 101u);
                f32 pores = periodic_noise(u, v, 32, 202u);
                f32 toast = 0.72f + 0.34f * crumb;
                Vec3 cookie = {0.92f * toast, 0.76f * toast, 0.58f * toast};
                cookie = cookie * (0.80f + 0.25f * smoothstep_f(0.25f, 0.75f, pores));

                // Creamy white piped icing mortar!
                Vec3 icing = {1.0f, 0.98f, 0.95f};
                col = lerp(icing, cookie, brick);
                h = lerpf(0.86f, 0.35f + crumb * 0.28f + pores * 0.18f, brick);
                rough = lerpf(0.18f, 0.74f + (1.0f - pores) * 0.16f, brick);
                coat = lerpf(0.72f, 0.05f, brick);

                // Festive sugar sprinkles & crystal dust!
                f32 sp_h = hash2f(static_cast<int>(x / 2), static_cast<int>(y / 2), 777u);
                if (sp_h > 0.972f && brick < 0.75f) {
                    u32 sc = hash2u(static_cast<int>(x / 2), static_cast<int>(y / 2), 888u) % 3u;
                    col = (sc == 0u) ? Vec3{1.0f, 0.14f, 0.20f}
                        : (sc == 1u) ? Vec3{0.15f, 0.92f, 0.34f}
                                     : Vec3{1.0f, 0.85f, 0.18f};
                    h = 0.96f;
                    rough = 0.12f;
                    coat = 0.95f;
                }
                sparkle = (hash2f(static_cast<int>(x), static_cast<int>(y), 333u) > 0.965f) ? 0.9f : 0.0f;
            } else if (tile_id == 1u) {
                // MAT_ICING_CREAM: Lush scalloped piped whipped-cream waves & sugar sheen!
                f32 n = periodic_fbm(u, v, 6, 411u);
                f32 wave = 0.5f + 0.5f * std::sin((u + v) * kTwoPi * 3.0f + n * 3.2f);
                f32 rib  = 0.5f + 0.5f * std::cos((u - v) * kTwoPi * 4.0f + n * 2.0f);
                f32 swirl = wave * 0.65f + rib * 0.35f;
                col = lerp(Vec3{0.88f, 0.91f, 0.96f}, Vec3{1.0f, 0.99f, 0.98f}, swirl);
                h = 0.25f + swirl * 0.70f;
                rough = 0.14f + (1.0f - swirl) * 0.08f;
                coat = 0.85f;
                sparkle = (hash2f(static_cast<int>(x), static_cast<int>(y), 419u) > 0.975f) ? 0.85f : 0.0f;
            } else if (tile_id == 2u) {
                // MAT_CANDY_CANE: Razor-sharp diagonal cherry-red, sugar-white & mint-green peppermint stripes!
                f32 phase = (u * 2.0f + v * 2.0f) * kTwoPi;
                f32 s = std::sin(phase);
                f32 band = smoothstep_f(-0.08f, 0.08f, s);
                f32 mint = smoothstep_f(0.84f, 0.94f, std::sin(phase * 2.0f + kHalfPi));
                Vec3 cherry = {0.96f, 0.04f, 0.11f};
                Vec3 white  = {1.00f, 0.98f, 0.97f};
                Vec3 green  = {0.10f, 0.84f, 0.38f};
                col = lerp(cherry, white, band);
                col = lerp(col, green, mint * 0.70f);
                h = 0.50f + 0.16f * std::cos(phase) + 0.08f * mint;
                rough = 0.05f;
                coat = 1.0f;
                sparkle = smoothstep_f(0.92f, 1.0f, std::fabs(std::cos(phase))) * 0.35f;
            } else if (tile_id == 3u) {
                // MAT_POWDER_SNOW: Soft wind-carved snow dunes + crisp cyan troughs + dazzling diamond sparkle mask!
                f32 d1 = periodic_fbm(u, v, 4, 501u);
                f32 rip = 0.5f + 0.5f * std::sin(u * kTwoPi * 2.0f + v * kTwoPi * 1.0f + d1 * 3.8f);
                f32 micro = periodic_noise(u, v, 24, 521u);
                col = lerp(Vec3{0.76f, 0.89f, 1.00f}, Vec3{1.00f, 1.00f, 1.00f}, rip * 0.72f + micro * 0.28f);
                h = 0.22f + rip * 0.58f + micro * 0.18f;
                rough = 0.32f + (1.0f - micro) * 0.14f;
                coat = 0.20f;
                f32 sh = hash2f(static_cast<int>(x), static_cast<int>(y), 599u);
                sparkle = (sh > 0.935f) ? ((sh - 0.935f) / 0.065f) : 0.0f;
            } else if (tile_id == 4u) {
                // MAT_GLACIAL_ICE: Carved igloo ice-block masonry + TRUE periodic Voronoi crystal fractures!
                f32 rows = 4.0f, cols = 2.0f;
                int row_i = static_cast<int>(std::floor(v * rows));
                f32 bx = std::fmod(u * cols + (row_i & 1 ? 0.5f : 0.0f), 1.0f);
                f32 by = std::fmod(v * rows, 1.0f);
                f32 seam = smoothstep_f(0.02f, 0.08f, bx) * smoothstep_f(0.02f, 0.08f, 1.0f - bx) *
                           smoothstep_f(0.04f, 0.12f, by) * smoothstep_f(0.04f, 0.12f, 1.0f - by);

                f32 v_edge = periodic_voronoi_edge(u, v, 5, 607u);
                f32 crack = smoothstep_f(0.02f, 0.12f, v_edge);
                f32 depth = periodic_fbm(u, v, 6, 613u);

                Vec3 deep_ice = {0.42f + 0.18f * depth, 0.84f + 0.10f * depth, 1.00f};
                Vec3 frost    = {0.94f, 0.98f, 1.00f};
                f32 mask = seam * (0.40f + 0.60f * crack);
                col = lerp(frost, deep_ice, mask);
                h = 0.30f + seam * 0.45f + crack * 0.22f;
                rough = lerpf(0.32f, 0.04f, mask);
                coat = 1.0f;
                sparkle = (1.0f - crack) * 0.55f;
            } else if (tile_id == 5u) {
                // MAT_ORNAMENT_BRASS: Micro-brushed gold/chrome + etched 6-point Christmas snowflake filigree!
                f32 brush = periodic_noise(u * 0.25f, v, 32, 701u);
                f32 lx = std::fmod(u * 2.0f, 1.0f) - 0.5f;
                f32 ly = std::fmod(v * 2.0f, 1.0f) - 0.5f;
                f32 flake = snowflake_mask(lx, ly);
                f32 val = 0.86f + 0.14f * brush + 0.12f * flake;
                col = {clamp01(val), clamp01(val * 0.98f), clamp01(val * 0.94f)};
                h = 0.50f + brush * 0.12f + flake * 0.36f;
                rough = 0.07f + brush * 0.06f + flake * 0.10f;
                coat = 0.95f;
                sparkle = flake * 0.65f;
            } else if (tile_id == 6u) {
                // MAT_VELVET_WOOL: Plush woven holiday velvet + festive tartan plaid with woven metallic gold threads!
                f32 wx = 0.5f + 0.5f * std::sin(u * kTwoPi * 24.0f);
                f32 wy = 0.5f + 0.5f * std::sin(v * kTwoPi * 24.0f);
                f32 weave = wx * 0.5f + wy * 0.5f;

                f32 stripe_x = smoothstep_f(0.86f, 0.95f, std::fabs(std::cos(u * kTwoPi * 2.0f)));
                f32 stripe_y = smoothstep_f(0.86f, 0.95f, std::fabs(std::cos(v * kTwoPi * 2.0f)));
                f32 gold_line = clamp01(stripe_x + stripe_y);
                f32 dark_band = smoothstep_f(0.45f, 0.65f, std::fabs(std::sin(u * kTwoPi * 2.0f))) *
                                smoothstep_f(0.45f, 0.65f, std::fabs(std::sin(v * kTwoPi * 2.0f)));

                Vec3 cloth = Vec3{0.84f, 0.84f, 0.84f} + Vec3{0.16f, 0.16f, 0.16f} * weave;
                cloth = cloth * (0.76f + 0.24f * dark_band);
                // Subtle gold plaid weave baked into the high-saturation ribbon/wool multiplier!
                col = lerp(cloth, Vec3{1.0f, 0.94f, 0.62f}, gold_line * 0.42f);
                h = 0.42f + weave * 0.34f + gold_line * 0.22f;
                rough = lerpf(0.82f, 0.28f, gold_line);
                coat = 0.92f;  // Packed into A channel -> interpreted as Velvet Sheen for mat==6!
                sparkle = gold_line * 0.55f;
            } else {
                // MAT_TOY_ENAMEL (7): Crisp Satin Christmas Gift Wrap — subtle diagonal satin sheen,
                // delicate 6-point golden snowflakes & neat festive polka dots!
                f32 diag_sheen = 0.5f + 0.5f * std::sin((u + v) * kTwoPi * 4.0f);
                f32 sheen_band = smoothstep_f(0.35f, 0.65f, diag_sheen);

                f32 gx = std::fmod(u * 2.0f, 1.0f) - 0.5f;
                f32 gy = std::fmod(v * 2.0f, 1.0f) - 0.5f;
                f32 flake = snowflake_mask(gx * 1.25f, gy * 1.25f);

                f32 dx = std::fmod(u * 2.0f + 0.5f, 1.0f) - 0.5f;
                f32 dy = std::fmod(v * 2.0f + 0.5f, 1.0f) - 0.5f;
                f32 polka = smoothstep_f(0.095f, 0.065f, std::sqrt(dx * dx + dy * dy));

                f32 gold_motif = clamp01(flake * 0.95f + polka * 0.80f);
                // Clean bright white-satin base so vibrant red/green/blue gift colors stay pure & rich!
                f32 base_l = 0.90f + 0.10f * sheen_band;
                col = {base_l, base_l, base_l};
                h = 0.50f + gold_motif * 0.16f + sheen_band * 0.06f;
                rough = lerpf(0.26f, 0.14f, gold_motif);
                coat = 0.35f;
                sparkle = gold_motif;  // Drives crisp golden foil snowflake & dot motif in shader!
            }

            heights[y * S + x] = h;
            roughs[y * S + x]  = rough;
            coats[y * S + x]   = coat;

            std::size_t dst = (static_cast<std::size_t>(ty0 + y) * ProceduralAtlas::kWidth + (tx0 + x)) * 4u;
            out.albedo_sparkle[dst + 0] = to_u8(col.x);
            out.albedo_sparkle[dst + 1] = to_u8(col.y);
            out.albedo_sparkle[dst + 2] = to_u8(col.z);
            out.albedo_sparkle[dst + 3] = to_u8(sparkle);
        }
    }

    // Pass 2: Seamless toroidal Sobel filter -> crisp tactile tangent-space normal map!
    const f32 strength = (tile_id == 0u || tile_id == 1u || tile_id == 4u) ? 3.2f : 2.1f;
    for (u32 y = 0; y < S; ++y) {
        u32 ym = (y + S - 1u) % S;
        u32 yp = (y + 1u) % S;
        for (u32 x = 0; x < S; ++x) {
            u32 xm = (x + S - 1u) % S;
            u32 xp = (x + 1u) % S;

            f32 tl = heights[ym * S + xm], t = heights[ym * S + x], tr = heights[ym * S + xp];
            f32 l  = heights[y  * S + xm],                          r  = heights[y  * S + xp];
            f32 bl = heights[yp * S + xm], b = heights[yp * S + x], br = heights[yp * S + xp];

            f32 gx = (tr + 2.0f * r + br) - (tl + 2.0f * l + bl);
            f32 gy = (bl + 2.0f * b + br) - (tl + 2.0f * t + tr);
            Vec3 n = normalize_or(Vec3{-gx * strength, -gy * strength, 1.0f}, Vec3{0.0f, 0.0f, 1.0f});

            std::size_t dst = (static_cast<std::size_t>(ty0 + y) * ProceduralAtlas::kWidth + (tx0 + x)) * 4u;
            out.normal_rough[dst + 0] = to_u8(n.x * 0.5f + 0.5f);
            out.normal_rough[dst + 1] = to_u8(n.y * 0.5f + 0.5f);
            out.normal_rough[dst + 2] = to_u8(roughs[y * S + x]);
            out.normal_rough[dst + 3] = to_u8(coats[y * S + x]);
        }
    }
}

}  // namespace

void bake_christmas_texture_atlas(ProceduralAtlas& out) {
    const std::size_t bytes = static_cast<std::size_t>(ProceduralAtlas::kWidth) * ProceduralAtlas::kHeight * 4u;
    out.albedo_sparkle.resize(bytes);
    out.normal_rough.resize(bytes);

    // Multi-threaded: bake all 8 seamless Christmas PBR tiles concurrently across all CPU cores!
    parallel_for(8u, [&](u32 tile_id) {
        bake_single_tile(tile_id, out);
    });
}

void build_pbr_texture_array_mips(const ProceduralAtlas& atlas, PbrTextureArrayMips& out) {
    constexpr u32 S = PbrTextureArrayMips::kBaseSize;
    constexpr u32 M = PbrTextureArrayMips::kMipLevels;

    // Multi-threaded: extract all 8 seamless 128x128 layers and build 8 mip levels (128..1) in parallel!
    parallel_for(PbrTextureArrayMips::kLayers, [&](u32 layer) {
        const u32 tx0 = (layer % ProceduralAtlas::kCols) * S;
        const u32 ty0 = (layer / ProceduralAtlas::kCols) * S;

        out.albedo_mips[layer][0].resize(static_cast<std::size_t>(S) * S * 4u);
        out.normal_mips[layer][0].resize(static_cast<std::size_t>(S) * S * 4u);
        for (u32 y = 0; y < S; ++y) {
            const std::size_t src_row = (static_cast<std::size_t>(ty0 + y) * ProceduralAtlas::kWidth + tx0) * 4u;
            const std::size_t dst_row = static_cast<std::size_t>(y) * S * 4u;
            for (u32 b = 0; b < S * 4u; ++b) {
                out.albedo_mips[layer][0][dst_row + b] = atlas.albedo_sparkle[src_row + b];
                out.normal_mips[layer][0][dst_row + b] = atlas.normal_rough[src_row + b];
            }
        }

        // Downsample 2x2 per level (128 -> 64 -> 32 -> 16 -> 8 -> 4 -> 2 -> 1) with Toksvig normal-to-roughness AA!
        for (u32 mip = 1u; mip < M; ++mip) {
            const u32 pw = max_val(1u, S >> (mip - 1u));
            const u32 cw = max_val(1u, S >> mip);
            const auto& prev_alb = out.albedo_mips[layer][mip - 1u];
            const auto& prev_nrm = out.normal_mips[layer][mip - 1u];
            auto& cur_alb = out.albedo_mips[layer][mip];
            auto& cur_nrm = out.normal_mips[layer][mip];
            cur_alb.resize(static_cast<std::size_t>(cw) * cw * 4u);
            cur_nrm.resize(static_cast<std::size_t>(cw) * cw * 4u);

            for (u32 y = 0; y < cw; ++y) {
                for (u32 x = 0; x < cw; ++x) {
                    u32 sum_a[4] = {0, 0, 0, 0};
                    f32 ax = 0.0f, ay = 0.0f, az = 0.0f, r_sum = 0.0f, c_sum = 0.0f;
                    for (u32 dy = 0; dy < 2u; ++dy) {
                        for (u32 dx = 0; dx < 2u; ++dx) {
                            u32 sx = min_val(x * 2u + dx, pw - 1u);
                            u32 sy = min_val(y * 2u + dy, pw - 1u);
                            std::size_t si = (static_cast<std::size_t>(sy) * pw + sx) * 4u;
                            for (int ch = 0; ch < 4; ++ch) sum_a[ch] += prev_alb[si + ch];

                            f32 nx = (static_cast<f32>(prev_nrm[si + 0]) / 255.0f) * 2.0f - 1.0f;
                            f32 ny = (static_cast<f32>(prev_nrm[si + 1]) / 255.0f) * 2.0f - 1.0f;
                            f32 nz = std::sqrt(max_val(0.01f, 1.0f - nx * nx - ny * ny));
                            ax += nx; ay += ny; az += nz;
                            r_sum += static_cast<f32>(prev_nrm[si + 2]) / 255.0f;
                            c_sum += static_cast<f32>(prev_nrm[si + 3]) / 255.0f;
                        }
                    }
                    std::size_t di = (static_cast<std::size_t>(y) * cw + x) * 4u;
                    for (int ch = 0; ch < 4; ++ch) {
                        cur_alb[di + ch] = static_cast<u8>((sum_a[ch] + 2u) >> 2u);
                    }
                    ax *= 0.25f; ay *= 0.25f; az *= 0.25f;
                    f32 alen = std::sqrt(ax * ax + ay * ay + az * az);
                    f32 inv_l = (alen > 1e-4f) ? (1.0f / alen) : 1.0f;
                    f32 avg_r = r_sum * 0.25f;
                    f32 toksvig = clamp01((1.0f - min_val(alen, 1.0f)) * 0.45f);
                    f32 eff_r = clamp01(std::sqrt(avg_r * avg_r + toksvig));
                    cur_nrm[di + 0] = to_u8((ax * inv_l) * 0.5f + 0.5f);
                    cur_nrm[di + 1] = to_u8((ay * inv_l) * 0.5f + 0.5f);
                    cur_nrm[di + 2] = to_u8(eff_r);
                    cur_nrm[di + 3] = to_u8(c_sum * 0.25f);
                }
            }
        }
    });
}

}  // namespace cd
