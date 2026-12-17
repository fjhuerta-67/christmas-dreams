#include "sim/level_gen.h"

#include <cmath>
#include "core/jobs.h"
#include "core/rng.h"

namespace cd {

namespace {

constexpr u32 kMaxFastRtBoxes      = 24;
constexpr u32 kMaxGouraudStatLight = 20;  // Evaluated per-vertex (Gouraud) -> 20 rich lights for free!

struct MeshChunk {
    std::vector<PbrVertex> verts;
    std::vector<u32>       indices;
};

// Deterministically merges per-worker MeshChunks in fixed index order [0..N-1] (100% bit-exact!).
void merge_chunks(LevelData& out, const std::vector<MeshChunk>& chunks) {
    std::size_t extra_v = 0, extra_i = 0;
    for (const auto& c : chunks) {
        extra_v += c.verts.size();
        extra_i += c.indices.size();
    }
    out.vertices.reserve(out.vertices.size() + extra_v);
    out.indices.reserve(out.indices.size() + extra_i);

    for (const auto& c : chunks) {
        u32 base = static_cast<u32>(out.vertices.size());
        out.vertices.insert(out.vertices.end(), c.verts.begin(), c.verts.end());
        for (u32 idx : c.indices) {
            out.indices.push_back(base + idx);
        }
    }
}

void add_solid_box(
    LevelData& out,
    const Vec3& mn,
    const Vec3& mx,
    const Vec3& col,
    MaterialId mat,
    f32 emissive = 0.0f,
    bool register_rt = true) {
    out.colliders.push_back({mn, mx});
    if (register_rt && out.sdf_boxes.size() < kMaxFastRtBoxes) {
        out.sdf_boxes.push_back({(mn + mx) * 0.5f, (mx - mn) * 0.5f, mat});
    }
    mesh_add_box(out.vertices, out.indices, mn, mx, col, mat, emissive);
}

void add_collider_and_rt(LevelData& out, const Vec3& mn, const Vec3& mx, MaterialId mat, bool register_rt = true) {
    out.colliders.push_back({mn, mx});
    if (register_rt && out.sdf_boxes.size() < kMaxFastRtBoxes) {
        out.sdf_boxes.push_back({(mn + mx) * 0.5f, (mx - mn) * 0.5f, mat});
    }
}

void add_light(LevelData& out, const Vec3& pos, f32 radius, const Vec3& color, f32 intensity) {
    if (out.lights.size() < kMaxGouraudStatLight) {
        out.lights.push_back({pos, radius, color, intensity});
    }
}

struct Footprint {
    f32 x, z, r;
};

bool is_spot_clear(f32 x, f32 z, f32 min_r, const std::vector<Footprint>& taken) {
    // Keep the spawn-to-pavilion stair runway crystal clear!
    if (std::fabs(x) < 5.0f && z > 6.5f && z < 26.0f) return false;
    // Keep central pavilion & stairs footprint clear!
    if (std::fabs(x) < 8.4f && std::fabs(z) < 12.2f) return false;
    for (const auto& f : taken) {
        f32 dx = x - f.x;
        f32 dz = z - f.z;
        f32 rr = min_r + f.r;
        if (dx * dx + dz * dz < rr * rr) return false;
    }
    return true;
}

void generate_fps_outpost(Rng& rng, u64 seed, LevelData& out) {
    // Theme: Border of the North Pole — Toy-Story Christmas Wonderland under Polar Blue/Cyan Aurora!
    const Vec3 col_snow        = {0.90f, 0.95f, 1.00f};
    const Vec3 col_gingerbread = {0.58f, 0.29f, 0.13f};
    const Vec3 col_icing       = {0.98f, 0.97f, 0.96f};
    const Vec3 col_fairy_gold  = {1.00f, 0.74f, 0.24f};
    const Vec3 col_ribbon_red  = {0.92f, 0.06f, 0.14f};
    const Vec3 col_ribbon_gold = {1.00f, 0.80f, 0.20f};
    const Vec3 col_bulbs[4] = {
        {1.00f, 0.76f, 0.24f},  // Warm Gold
        {1.00f, 0.12f, 0.20f},  // Ruby Red
        {0.16f, 0.94f, 0.36f},  // Emerald Green
        {0.20f, 0.88f, 1.00f},  // Polar Cyan
    };

    constexpr f32 kHalf = 32.0f;
    std::vector<Footprint> taken;

    // 1. Subdivided 24x24 Gouraud-friendly snow village square (smooth pools of golden fairy light!)
    out.colliders.push_back({{-kHalf, -1.0f, -kHalf}, {kHalf, 0.0f, kHalf}});
    mesh_add_subdivided_snow_floor(out.vertices, out.indices, kHalf, kHalf, 0.0f, 24, 24, col_snow);

    // Subdivided perimeter Gingerbread cookie-brick walls (4 segments per side for lush Gouraud light gradients!)
    out.colliders.push_back({{-kHalf - 1.2f, 0.0f, -kHalf}, {-kHalf, 8.5f, kHalf}});
    out.colliders.push_back({{ kHalf, 0.0f, -kHalf}, { kHalf + 1.2f, 8.5f, kHalf}});
    out.colliders.push_back({{-kHalf, 0.0f, -kHalf - 1.2f}, {kHalf, 8.5f, -kHalf}});
    out.colliders.push_back({{-kHalf, 0.0f,  kHalf}, {kHalf, 8.5f,  kHalf + 1.2f}});
    for (int s = 0; s < 4; ++s) {
        f32 a = -kHalf + static_cast<f32>(s) * (kHalf * 0.5f);
        f32 b = a + kHalf * 0.5f;
        mesh_add_box(out.vertices, out.indices, {-kHalf - 1.2f, 0.0f, a}, {-kHalf, 8.5f, b}, col_gingerbread, MAT_GINGERBREAD);
        mesh_add_box(out.vertices, out.indices, { kHalf, 0.0f, a}, { kHalf + 1.2f, 8.5f, b}, col_gingerbread, MAT_GINGERBREAD);
        mesh_add_box(out.vertices, out.indices, {a, 0.0f, -kHalf - 1.2f}, {b, 8.5f, -kHalf}, col_gingerbread, MAT_GINGERBREAD);
        mesh_add_box(out.vertices, out.indices, {a, 0.0f,  kHalf}, {b, 8.5f,  kHalf + 1.2f}, col_gingerbread, MAT_GINGERBREAD);
    }

    // Thick snowy icing cap + festive crimson tartan ribbon band along all 4 village walls!
    mesh_add_box(out.vertices, out.indices, {-kHalf - 1.4f, 8.5f, -kHalf - 1.4f}, {-kHalf + 0.35f, 9.1f, kHalf + 1.4f}, col_icing, MAT_ICING_CREAM);
    mesh_add_box(out.vertices, out.indices, { kHalf - 0.35f, 8.5f, -kHalf - 1.4f}, { kHalf + 1.4f, 9.1f, kHalf + 1.4f}, col_icing, MAT_ICING_CREAM);
    mesh_add_box(out.vertices, out.indices, {-kHalf - 1.4f, 8.5f, -kHalf - 1.4f}, { kHalf + 1.4f, 9.1f, -kHalf + 0.35f}, col_icing, MAT_ICING_CREAM);
    mesh_add_box(out.vertices, out.indices, {-kHalf - 1.4f, 8.5f,  kHalf - 0.35f}, { kHalf + 1.4f, 9.1f,  kHalf + 1.4f}, col_icing, MAT_ICING_CREAM);

    mesh_add_box(out.vertices, out.indices, {-kHalf + 0.02f, 4.0f, -kHalf}, {-kHalf + 0.14f, 4.7f, kHalf}, col_ribbon_red, MAT_VELVET_WOOL, 0.15f);
    mesh_add_box(out.vertices, out.indices, { kHalf - 0.14f, 4.0f, -kHalf}, { kHalf - 0.02f, 4.7f, kHalf}, col_ribbon_red, MAT_VELVET_WOOL, 0.15f);
    mesh_add_box(out.vertices, out.indices, {-kHalf, 4.0f, -kHalf + 0.02f}, { kHalf, 4.7f, -kHalf + 0.14f}, col_ribbon_red, MAT_VELVET_WOOL, 0.15f);
    mesh_add_box(out.vertices, out.indices, {-kHalf, 4.0f,  kHalf - 0.14f}, { kHalf, 4.7f,  kHalf - 0.02f}, col_ribbon_red, MAT_VELVET_WOOL, 0.15f);

    // Colorful draped fairy-light bulbs around all 4 village walls!
    for (int i = -24; i <= 24; i += 8) {
        f32 p = static_cast<f32>(i);
        f32 sag = 7.4f - std::fabs(std::sin(p * 0.14f)) * 0.85f;
        Vec3 c = col_bulbs[(i / 8 + 8) % 4];
        mesh_add_sphere(out.vertices, out.indices, {p, sag, -kHalf + 0.45f}, {0.30f, 0.34f, 0.30f}, 7, 5, c, MAT_ORNAMENT_BRASS, 7.5f);
        mesh_add_sphere(out.vertices, out.indices, {p, sag,  kHalf - 0.45f}, {0.30f, 0.34f, 0.30f}, 7, 5, c, MAT_ORNAMENT_BRASS, 7.5f);
        mesh_add_sphere(out.vertices, out.indices, {-kHalf + 0.45f, sag, p}, {0.30f, 0.34f, 0.30f}, 7, 5, c, MAT_ORNAMENT_BRASS, 7.5f);
        mesh_add_sphere(out.vertices, out.indices, { kHalf - 0.45f, sag, p}, {0.30f, 0.34f, 0.30f}, 7, 5, c, MAT_ORNAMENT_BRASS, 7.5f);
    }

    // 2. Central Gingerbread Town-Square Pavilion + Stairs + Centerpiece Tree + Corner Candy Canes!
    add_solid_box(out, {-7.0f, 0.0f, -7.0f}, {7.0f, 2.0f, 7.0f}, col_gingerbread, MAT_GINGERBREAD, 0.0f, true);
    mesh_add_box(out.vertices, out.indices, {-7.3f, 1.98f, -7.3f}, {7.3f, 2.25f, 7.3f}, col_icing, MAT_ICING_CREAM);
    for (int s = 0; s < 5; ++s) {
        f32 h  = static_cast<f32>(s + 1) * 0.4f;
        f32 z0 = 7.0f + static_cast<f32>(4 - s) * 0.9f;
        add_solid_box(out, {-2.6f, 0.0f, z0}, {2.6f, h, z0 + 0.9f}, col_icing, MAT_ICING_CREAM, 0.0f, false);
        f32 z1 = -7.0f - static_cast<f32>(5 - s) * 0.9f;
        add_solid_box(out, {-2.6f, 0.0f, z1}, {2.6f, h, z1 + 0.9f}, col_icing, MAT_ICING_CREAM, 0.0f, false);
    }
    add_collider_and_rt(out, {-1.6f, 2.2f, -1.6f}, {1.6f, 9.5f, 1.6f}, MAT_VELVET_WOOL, true);
    add_light(out, {0.0f, 11.8f, 0.0f}, 42.0f, col_fairy_gold, 42.0f);
    add_light(out, {0.0f, 5.2f, 5.2f}, 24.0f, col_fairy_gold, 22.0f);

    // 3. Plan deterministic positions for Houses, Igloos, Welcome Arch & North Pole Lamps (register colliders/lights!)
    struct HouseSpot { f32 x, z, w, d, h, yaw; };
    HouseSpot houses[4] = {
        {-19.5f, -18.5f, 7.0f, 6.2f, 5.2f,  0.55f},
        { 19.5f, -18.5f, 7.2f, 6.0f, 5.4f, -0.55f},
        {-20.5f,  15.0f, 6.6f, 5.8f, 4.8f,  2.45f},
        { 20.5f,  15.0f, 6.8f, 5.8f, 5.0f, -2.45f},
    };
    for (int i = 0; i < 4; ++i) {
        houses[i].x += rng.range_f32(-1.2f, 1.2f);
        houses[i].z += rng.range_f32(-1.2f, 1.2f);
        f32 hr = max_val(houses[i].w, houses[i].d) * 0.52f;
        add_collider_and_rt(out, {houses[i].x - hr, 0.0f, houses[i].z - hr},
                                 {houses[i].x + hr, houses[i].h + 2.5f, houses[i].z + hr}, MAT_GINGERBREAD, true);
        add_light(out, {houses[i].x, houses[i].h + 1.0f, houses[i].z}, 28.0f, col_fairy_gold, 28.0f);
        taken.push_back({houses[i].x, houses[i].z, hr + 2.6f});
    }

    struct IglooSpot { f32 x, z, r, yaw; };
    IglooSpot igloos[3] = {
        {-20.5f, -1.5f, 3.8f,  1.57f},
        { 20.5f, -1.5f, 3.8f, -1.57f},
        {  0.0f,-22.5f, 4.2f,  0.00f},
    };
    for (int i = 0; i < 3; ++i) {
        igloos[i].x += rng.range_f32(-1.0f, 1.0f);
        igloos[i].z += rng.range_f32(-1.0f, 1.0f);
        f32 ir = igloos[i].r;
        add_collider_and_rt(out, {igloos[i].x - ir, 0.0f, igloos[i].z - ir},
                                 {igloos[i].x + ir, ir * 0.9f, igloos[i].z + ir}, MAT_GLACIAL_ICE, true);
        add_light(out, {igloos[i].x, ir * 0.65f, igloos[i].z}, 24.0f, {0.42f, 0.92f, 1.0f}, 22.0f);
        taken.push_back({igloos[i].x, igloos[i].z, ir + 2.2f});
    }

    // Giant Candy Cane Welcome Arch right ahead of spawn (z=16.0 -> 6m clear view at spawn!)
    add_collider_and_rt(out, {-5.0f, 0.0f, 15.5f}, {-4.0f, 6.8f, 16.5f}, MAT_CANDY_CANE, true);
    add_collider_and_rt(out, { 4.0f, 0.0f, 15.5f}, { 5.0f, 6.8f, 16.5f}, MAT_CANDY_CANE, true);
    add_light(out, {0.0f, 6.2f, 16.0f}, 24.0f, col_fairy_gold, 24.0f);

    // 6 North Pole Lantern Posts lighting the snowy paths with warm golden Gouraud pools!
    const Vec3 lamps[6] = {
        {-9.2f, 0.0f,  14.0f}, { 9.2f, 0.0f,  14.0f},
        {-11.5f, 0.0f,  0.0f}, {11.5f, 0.0f,   0.0f},
        {-10.0f, 0.0f,-14.0f}, {10.0f, 0.0f, -14.0f},
    };
    for (int i = 0; i < 6; ++i) {
        add_light(out, lamps[i] + Vec3{0.0f, 4.9f, 0.0f}, 22.0f, col_fairy_gold, 24.0f);
        taken.push_back({lamps[i].x, lamps[i].z, 1.6f});
    }

    // 6 Anchor Giant Wrapped Presents (with colliders)
    struct PresentDef { Vec3 pos, sz, paper, ribbon; f32 yaw; };
    const Vec3 wrap_palette[5] = {
        {0.10f, 0.62f, 0.26f},  // Holly Green
        {0.12f, 0.42f, 0.92f},  // Royal Cobalt
        {0.90f, 0.08f, 0.16f},  // Candy Red
        {0.72f, 0.18f, 0.84f},  // Sugarplum Violet
        {0.14f, 0.78f, 0.86f},  // Polar Aqua
    };
    const Vec3 rib_palette[3] = {
        col_ribbon_red,
        col_ribbon_gold,
        {0.98f, 0.98f, 1.0f},
    };
    std::vector<PresentDef> presents;
    const Vec3 anchor_spots[6] = {
        {-11.5f, 0.0f,  10.0f}, { 11.5f, 0.0f,  10.0f},
        {-11.5f, 0.0f, -10.5f}, { 11.5f, 0.0f, -10.5f},
        { -9.8f, 0.0f,  22.5f}, {  9.8f, 0.0f,  22.5f},
    };
    for (int i = 0; i < 6; ++i) {
        Vec3 sz{rng.range_f32(2.0f, 2.7f), rng.range_f32(1.8f, 2.5f), rng.range_f32(2.0f, 2.7f)};
        f32 yaw = rng.range_f32(-0.45f, 0.45f);
        presents.push_back({anchor_spots[i], sz, wrap_palette[i % 5], rib_palette[i % 3], yaw});
        f32 r = max_val(sz.x, sz.z) * 0.52f;
        add_collider_and_rt(out, {anchor_spots[i].x - r, 0.0f, anchor_spots[i].z - r},
                                 {anchor_spots[i].x + r, sz.y, anchor_spots[i].z + r}, MAT_TOY_ENAMEL, i < 4);
        taken.push_back({anchor_spots[i].x, anchor_spots[i].z, r + 1.4f});
    }

    // Seeded Procedural Scatter Plan: Gifts, Candy Canes, Lollipops, Snowmen, Nutcrackers, Toys & Pine Trees EVERYWHERE!
    struct ScatterItem { u8 kind; Vec3 pos, sz, col1, col2; f32 yaw; };
    std::vector<ScatterItem> scattered;

    // 4 Nutcracker Soldiers proudly guarding the Welcome Arch & Pavilion Stairs!
    scattered.push_back({1, {-3.4f, 0.0f, 12.2f}, {1.05f, 0, 0}, {}, {}, 0.25f});
    scattered.push_back({1, { 3.4f, 0.0f, 12.2f}, {1.05f, 0, 0}, {}, {}, -0.25f});
    scattered.push_back({1, {-6.2f, 0.0f, 16.0f}, {1.15f, 0, 0}, {}, {}, 0.30f});
    scattered.push_back({1, { 6.2f, 0.0f, 16.0f}, {1.15f, 0, 0}, {}, {}, -0.30f});
    // 2 Nutcrackers guarding the back stairs!
    scattered.push_back({1, {-3.4f, 0.0f,-12.2f}, {1.05f, 0, 0}, {}, {}, kPi - 0.25f});
    scattered.push_back({1, { 3.4f, 0.0f,-12.2f}, {1.05f, 0, 0}, {}, {}, kPi + 0.25f});

    // Ring of cozy gifts right under the centerpiece pavilion Christmas Tree!
    for (int k = 0; k < 8; ++k) {
        f32 ang = static_cast<f32>(k) * (kTwoPi / 8.0f) + rng.range_f32(-0.15f, 0.15f);
        f32 rad = rng.range_f32(2.6f, 4.1f);
        Vec3 p{std::cos(ang) * rad, 2.25f, std::sin(ang) * rad};
        Vec3 sz{rng.range_f32(0.95f, 1.55f), rng.range_f32(0.85f, 1.45f), rng.range_f32(0.95f, 1.55f)};
        scattered.push_back({0, p, sz, wrap_palette[(k + 1) % 5], rib_palette[k % 3], ang + 0.4f});
    }

    // Deterministically scatter 68 procedural Christmas props across the entire village!
    // kinds: 0=Gift, 2=Snowman, 3=CandyCane, 4=GiantLollipop, 5=ToyCluster(ABC blocks+ornaments), 6=MiniTree
    const u8 scatter_bag[10] = {0, 0, 0, 3, 4, 4, 5, 5, 2, 6};
    for (int attempt = 0; attempt < 260 && scattered.size() < 78; ++attempt) {
        f32 x = rng.range_f32(-28.5f, 28.5f);
        f32 z = rng.range_f32(-28.5f, 28.5f);
        u8 kind = scatter_bag[rng.next_u32() % 10u];
        f32 rad = (kind == 6) ? 2.6f : (kind == 2 ? 1.8f : 1.55f);
        if (!is_spot_clear(x, z, rad, taken)) continue;

        f32 yaw = std::atan2(-x, -z) + rng.range_f32(-0.6f, 0.6f);
        ScatterItem it{};
        it.kind = kind;
        it.pos  = {x, 0.0f, z};
        it.yaw  = yaw;
        if (kind == 0) {
            it.sz   = {rng.range_f32(0.95f, 1.85f), rng.range_f32(0.85f, 1.65f), rng.range_f32(0.95f, 1.85f)};
            it.col1 = wrap_palette[rng.next_u32() % 5u];
            it.col2 = rib_palette[rng.next_u32() % 3u];
        } else if (kind == 2) {
            it.sz = {rng.range_f32(0.85f, 1.20f), 0.0f, 0.0f};
        } else if (kind == 3) {
            it.sz = {rng.range_f32(3.0f, 5.2f), rng.range_f32(0.22f, 0.30f), 0.0f};
        } else if (kind == 4) {
            it.sz   = {rng.range_f32(2.6f, 4.2f), rng.range_f32(0.75f, 1.15f), 0.0f};
            it.col1 = col_bulbs[rng.next_u32() % 4u];
        } else if (kind == 5) {
            it.sz = {rng.range_f32(0.85f, 1.25f), 0.0f, 0.0f};
        } else {
            it.sz = {rng.range_f32(5.2f, 7.6f), rng.range_f32(1.8f, 2.5f), 0.0f};
        }
        scattered.push_back(it);
        taken.push_back({x, z, rad});
    }

    // 4. MULTI-THREADED SCULPTURAL PROP MESH GENERATION across all CPU cores (bit-exact merge order!)
    //    8 independent parallel tasks -> 4x-8x faster on Apple M3 & multi-core Windows PCs!
    (void)seed;
    constexpr u32 kTasks = 8u;
    std::vector<MeshChunk> chunks(kTasks);

    parallel_for(kTasks, [&](u32 t) {
        auto& v = chunks[t].verts;
        auto& i = chunks[t].indices;

        if (t == 0u) {
            // Centerpiece Christmas Tree + 4 Pavilion Corner Giant Candy Canes + Welcome Arch!
            prop_add_christmas_tree(v, i, {0.0f, 2.25f, 0.0f}, 9.5f, 3.2f);
            const f32 cpos[4][3] = {
                {-5.8f,  5.8f,  0.78f}, { 5.8f,  5.8f, -0.78f},
                {-5.8f, -5.8f,  2.35f}, { 5.8f, -5.8f, -2.35f},
            };
            for (int k = 0; k < 4; ++k) {
                prop_add_giant_candy_cane(v, i, {cpos[k][0], 2.25f, cpos[k][1]}, 6.2f, 0.36f, cpos[k][2], true);
            }
            prop_add_giant_candy_cane(v, i, {-4.5f, 0.0f, 16.0f}, 6.8f, 0.40f,  1.57f, true);
            prop_add_giant_candy_cane(v, i, { 4.5f, 0.0f, 16.0f}, 6.8f, 0.40f, -1.57f, true);
            prop_add_christmas_tree(v, i, {-13.0f, 0.0f, -24.5f}, 8.2f, 2.7f);
            prop_add_christmas_tree(v, i, { 13.0f, 0.0f, -24.5f}, 8.2f, 2.7f);
        } else if (t == 1u) {
            // Houses 0 & 1
            for (int h = 0; h < 2; ++h) {
                prop_add_gingerbread_house(v, i, {houses[h].x, 0.0f, houses[h].z}, houses[h].w, houses[h].d, houses[h].h, houses[h].yaw);
            }
        } else if (t == 2u) {
            // Houses 2 & 3
            for (int h = 2; h < 4; ++h) {
                prop_add_gingerbread_house(v, i, {houses[h].x, 0.0f, houses[h].z}, houses[h].w, houses[h].d, houses[h].h, houses[h].yaw);
            }
        } else if (t == 3u) {
            // All 3 Snow Igloos + All 6 North Pole Lantern Posts + 6 Anchor Presents!
            for (int g = 0; g < 3; ++g) {
                prop_add_snow_igloo(v, i, {igloos[g].x, 0.0f, igloos[g].z}, igloos[g].r, igloos[g].yaw);
            }
            for (int l = 0; l < 6; ++l) {
                prop_add_north_pole_lamp(v, i, lamps[l], 5.1f, col_fairy_gold);
            }
            for (const auto& pr : presents) {
                prop_add_wrapped_present(v, i, pr.pos, pr.sz, pr.paper, pr.ribbon, pr.yaw);
            }
        } else {
            // Workers 4..7 split all 78 scattered gifts, snowmen, nutcrackers, candy canes, lollipops, toys & trees!
            u32 shard = t - 4u;
            for (std::size_t idx = shard; idx < scattered.size(); idx += 4u) {
                const auto& it = scattered[idx];
                switch (it.kind) {
                    case 0: prop_add_wrapped_present(v, i, it.pos, it.sz, it.col1, it.col2, it.yaw); break;
                    case 1: prop_add_toy_nutcracker(v, i, it.pos, it.sz.x, it.yaw); break;
                    case 2: prop_add_snowman(v, i, it.pos, it.sz.x, it.yaw); break;
                    case 3: prop_add_giant_candy_cane(v, i, it.pos, it.sz.x, it.sz.y, it.yaw, true); break;
                    case 4: prop_add_giant_lollipop(v, i, it.pos, it.sz.x, it.sz.y, it.yaw, it.col1); break;
                    case 5: prop_add_toy_cluster(v, i, it.pos, it.sz.x, it.yaw); break;
                    default: prop_add_christmas_tree(v, i, it.pos, it.sz.x, it.sz.y); break;
                }
            }
        }
    });
    merge_chunks(out, chunks);

    out.spawn_pos     = {0.0f, 1.3f, 22.0f};
    out.spawn_rot     = Quat::identity();
    out.has_map_piece = false;

    // 10 Sculpted Toy-Story hungry ground cast (Candy Canes, Giggly Elves, Penguins, Polar Bears)!
    const CastKind cast_cycle[4] = {CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::PolarBear};
    for (int i = 0; i < 10; ++i) {
        f32 ang = static_cast<f32>(i) * (kTwoPi / 10.0f) + rng.range_f32(-0.12f, 0.12f);
        f32 rad = rng.range_f32(11.0f, 16.0f);
        CastKind ck = cast_cycle[i % 4];
        TargetSpawn t{};
        t.kind         = ck;
        t.pos          = {std::cos(ang) * rad, (ck == CastKind::PolarBear) ? 1.1f : 0.95f, std::sin(ang) * rad};
        t.patrol_axis  = {-std::sin(ang), 0.0f, std::cos(ang)};
        t.patrol_amp   = rng.range_f32(1.8f, 3.8f);
        t.patrol_speed = rng.range_f32(1.0f, 2.2f);
        t.radius       = (ck == CastKind::PolarBear) ? 1.25f : 0.90f;
        t.max_joy      = (ck == CastKind::PolarBear) ? 140.0f : 60.0f;
        out.targets.push_back(t);
    }

    // 12 Floating Procedural Bonus Pickups (including the Legendary Ultimate Christmas Treat Jar!)
    out.pickups.push_back({PickupKind::UltimateTreatJar,   {  0.0f, 3.25f,  4.8f}});  // Crown of Pavilion Stairs!
    out.pickups.push_back({PickupKind::GoldenStarCookie,   {  0.0f, 3.25f, -4.8f}});  // Hidden behind Centerpiece Tree (1-UP!)
    out.pickups.push_back({PickupKind::SuperHotCocoa,      {  0.0f, 1.10f,-16.5f}});  // In front of North Igloo
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {-14.0f, 1.10f,  0.0f}});  // West Plaza
    out.pickups.push_back({PickupKind::WhippedCreamTank,   { 14.0f, 1.10f,  0.0f}});  // East Plaza
    out.pickups.push_back({PickupKind::PartyConfettiBox,   { -7.2f, 1.10f, 18.0f}});  // Left of Welcome Arch
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {  7.2f, 1.10f, 18.0f}});  // Right of Welcome Arch
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {-13.5f, 1.10f, 14.5f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar, { 13.5f, 1.10f, 14.5f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {-13.5f, 1.10f,-14.5f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        { 13.5f, 1.10f,-14.5f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        {  0.0f, 1.10f, 19.2f}});  // Quick welcome snack!
}

void generate_6dof_canyon(Rng& rng, u64 seed, LevelData& out) {
    // Theme: Pure 6DoF Pterodactyl Flight — Bright Snowy Moonlight + Mirror Ice Arches + Crisp Halos + Floating Toy Islands!
    const Vec3 col_moon_snow  = {0.90f, 0.95f, 1.00f};
    const Vec3 col_mirror_ice = {0.48f, 0.84f, 1.00f};
    const Vec3 col_halo_gold  = {1.00f, 0.86f, 0.34f};
    const Vec3 col_halo_cyan  = {0.28f, 0.96f, 1.00f};
    const Vec3 col_star_map   = {1.00f, 0.36f, 0.92f};

    constexpr f32 kHalfX = 68.0f;
    constexpr f32 kHalfY = 42.0f;
    constexpr f32 kHalfZ = 68.0f;

    out.colliders.push_back({{-kHalfX, -kHalfY - 2.0f, -kHalfZ}, {kHalfX, -kHalfY, kHalfZ}});
    mesh_add_subdivided_snow_floor(out.vertices, out.indices, kHalfX, kHalfZ, -kHalfY, 16, 16, col_moon_snow);
    out.colliders.push_back({{-kHalfX,  kHalfY, -kHalfZ}, {kHalfX,  kHalfY + 2.0f, kHalfZ}});
    out.colliders.push_back({{-kHalfX - 2.0f, -kHalfY, -kHalfZ}, {-kHalfX, kHalfY, kHalfZ}});
    out.colliders.push_back({{ kHalfX, -kHalfY, -kHalfZ}, { kHalfX + 2.0f, kHalfY, kHalfZ}});
    out.colliders.push_back({{-kHalfX, -kHalfY, -kHalfZ - 2.0f}, {kHalfX, kHalfY, -kHalfZ}});
    out.colliders.push_back({{-kHalfX, -kHalfY,  kHalfZ}, {kHalfX, kHalfY,  kHalfZ + 2.0f}});

    // Plan 5 Soaring Glacial Mirror-Ice & Giant Candy-Cane Sky Arches + Refined Jewel Halo Rings!
    struct ArchDef { f32 cx, cy, z, gap; Vec3 hcol; };
    ArchDef arches[5];
    for (int i = 0; i < 5; ++i) {
        f32 z   = 38.0f - static_cast<f32>(i) * 19.0f;
        f32 cx  = std::sin(static_cast<f32>(i) * 0.9f + rng.range_f32(-0.22f, 0.22f)) * 14.0f;
        f32 cy  = std::cos(static_cast<f32>(i) * 0.8f) * 8.5f;
        f32 gap = 11.5f;
        arches[i] = {cx, cy, z, gap, (i % 2 == 0) ? col_halo_gold : col_halo_cyan};

        add_solid_box(out, {cx - gap - 3.2f, cy - gap, z - 2.5f}, {cx - gap, cy + gap, z + 2.5f}, col_mirror_ice, MAT_GLACIAL_ICE, 0.0f, true);
        add_solid_box(out, {cx + gap, cy - gap, z - 2.5f}, {cx + gap + 3.2f, cy + gap, z + 2.5f}, col_mirror_ice, MAT_GLACIAL_ICE, 0.0f, true);
        add_solid_box(out, {cx - gap - 3.2f, cy + gap, z - 2.5f}, {cx + gap + 3.2f, cy + gap + 3.0f, z + 2.5f}, col_moon_snow, MAT_POWDER_SNOW, 0.0f, true);
        add_light(out, {cx, cy, z}, 34.0f, arches[i].hcol, 15.0f);
    }

    // Plan 8 Floating Moonlit Glacial Toy Islands!
    struct IslandDef { f32 px, py, pz, side; };
    IslandDef islands[8];
    for (int i = 0; i < 8; ++i) {
        f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
        f32 px = side * rng.range_f32(26.0f, 46.0f);
        f32 py = rng.range_f32(-14.0f, 14.0f);
        f32 pz = 34.0f - static_cast<f32>(i) * 11.0f;
        islands[i] = {px, py, pz, side};
        f32 sx = 6.8f, sy = 2.4f, sz = 6.8f;
        add_solid_box(out, {px - sx, py - sy, pz - sz}, {px + sx, py, pz + sz}, col_mirror_ice, MAT_GLACIAL_ICE, 0.0f, i < 6);
        mesh_add_box(out.vertices, out.indices, {px - sx - 0.3f, py, pz - sz - 0.3f}, {px + sx + 0.3f, py + 0.5f, pz + sz + 0.3f}, col_moon_snow, MAT_POWDER_SNOW);
        add_light(out, {px, py + 5.2f, pz}, 32.0f, (i % 2 == 0) ? col_halo_gold : col_halo_cyan, 22.0f);
    }

    // Plan 16 giant gleaming floating Christmas ornaments & candy sky-baubles!
    struct SkyOrn { Vec3 pos, col; f32 r; };
    SkyOrn sky_orns[16];
    const Vec3 orn_cols[4] = {{0.96f, 0.10f, 0.18f}, {1.00f, 0.80f, 0.22f}, {0.20f, 0.90f, 1.00f}, {0.16f, 0.88f, 0.38f}};
    for (int i = 0; i < 16; ++i) {
        f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
        sky_orns[i] = {
            {side * rng.range_f32(18.0f, 52.0f), rng.range_f32(-22.0f, 24.0f), rng.range_f32(-48.0f, 42.0f)},
            orn_cols[i % 4],
            rng.range_f32(1.4f, 2.6f)
        };
    }

    // MULTI-THREADED 6DoF PROP GENERATION across CPU cores (deterministic merge)!
    (void)seed;
    constexpr u32 kTasks = 6u;
    std::vector<MeshChunk> chunks(kTasks);
    parallel_for(kTasks, [&](u32 t) {
        auto& v = chunks[t].verts;
        auto& idx = chunks[t].indices;
        if (t == 0u) {
            for (int i = 0; i < 5; ++i) {
                const auto& a = arches[i];
                prop_add_giant_candy_cane(v, idx, {a.cx - a.gap - 1.6f, a.cy + a.gap + 3.0f, a.z}, 7.0f, 0.42f,  1.57f, true);
                prop_add_giant_candy_cane(v, idx, {a.cx + a.gap + 1.6f, a.cy + a.gap + 3.0f, a.z}, 7.0f, 0.42f, -1.57f, true);
                mesh_add_torus_ring(v, idx, {a.cx, a.cy, a.z}, {1, 0, 0}, {0, 1, 0}, a.gap - 1.2f, 0.30f, 22, 7, a.hcol, MAT_ORNAMENT_BRASS, 3.6f);
            }
        } else if (t >= 1u && t <= 4u) {
            int base_i = static_cast<int>(t - 1u) * 2;
            for (int k = 0; k < 2; ++k) {
                int i = base_i + k;
                const auto& isl = islands[i];
                Vec3 top{isl.px, isl.py + 0.5f, isl.pz};
                f32 face_yaw = isl.side > 0.0f ? -1.57f : 1.57f;
                if (i % 3 == 0) {
                    prop_add_gingerbread_house(v, idx, top, 6.2f, 5.4f, 4.6f, face_yaw);
                    prop_add_snowman(v, idx, top + Vec3{-isl.side * 4.2f, 0.0f, 3.8f}, 1.15f, face_yaw);
                    prop_add_wrapped_present(v, idx, top + Vec3{-isl.side * 4.0f, 0.0f, -3.5f}, {2.0f, 1.8f, 2.0f}, {0.10f, 0.62f, 0.26f}, {0.92f, 0.06f, 0.14f}, 0.4f);
                } else if (i % 3 == 1) {
                    prop_add_snow_igloo(v, idx, top, 3.8f, face_yaw);
                    prop_add_christmas_tree(v, idx, top + Vec3{0.0f, 0.0f, 4.4f}, 7.0f, 2.2f);
                    prop_add_toy_nutcracker(v, idx, top + Vec3{-isl.side * 3.8f, 0.0f, -3.8f}, 1.2f, face_yaw);
                } else {
                    prop_add_wrapped_present(v, idx, top, {4.2f, 3.6f, 4.2f}, {0.88f, 0.10f, 0.18f}, {1.0f, 0.80f, 0.20f}, 0.35f);
                    prop_add_toy_cluster(v, idx, top + Vec3{-isl.side * 3.8f, 0.0f, 3.8f}, 1.3f, face_yaw);
                    prop_add_giant_lollipop(v, idx, top + Vec3{isl.side * 3.5f, 0.0f, -3.6f}, 4.5f, 1.2f, face_yaw, {0.20f, 0.90f, 1.00f});
                }
            }
        } else {
            // Giant floating glossy Christmas Ornament Baubles + Map Piece Star Chamber!
            for (int i = 0; i < 16; ++i) {
                const auto& o = sky_orns[i];
                mesh_add_sphere(v, idx, o.pos, {o.r, o.r, o.r}, 10, 7, o.col, MAT_ORNAMENT_BRASS, 0.7f);
                mesh_add_cylinder(v, idx, o.pos + Vec3{0, o.r * 0.92f, 0}, o.pos + Vec3{0, o.r * 1.25f, 0}, o.r * 0.28f, o.r * 0.22f, 8, col_halo_gold, MAT_ORNAMENT_BRASS, 1.2f);
            }
            Vec3 mp{0.0f, 4.0f, -52.0f};
            mesh_add_torus_ring(v, idx, mp, {1, 0, 0}, {0, 1, 0}, 5.0f, 0.28f, 24, 8, col_star_map, MAT_ORNAMENT_BRASS, 4.8f);
            mesh_add_torus_ring(v, idx, mp, {0, 0, 1}, {0, 1, 0}, 3.8f, 0.22f, 20, 8, col_halo_gold, MAT_ORNAMENT_BRASS, 4.8f);
            mesh_add_sphere(v, idx, mp, {1.7f, 1.7f, 1.7f}, 12, 8, col_star_map, MAT_ORNAMENT_BRASS, 6.2f);
        }
    });
    merge_chunks(out, chunks);

    out.has_map_piece = true;
    out.map_piece_pos = {0.0f, 4.0f, -52.0f};
    add_light(out, out.map_piece_pos, 42.0f, col_star_map, 20.0f);

    out.spawn_pos = {0.0f, 2.0f, 54.0f};
    out.spawn_rot = Quat::identity();

    // 12 Sculpted Flapping Nasty Hungry Birds orbiting in full 3D space!
    for (int i = 0; i < 12; ++i) {
        f32 px = rng.range_f32(-32.0f, 32.0f);
        f32 py = rng.range_f32(-16.0f, 18.0f);
        f32 pz = rng.range_f32(-46.0f, 32.0f);
        TargetSpawn t{};
        t.kind         = CastKind::NastyBird;
        t.pos          = {px, py, pz};
        t.patrol_axis  = normalize_or({rng.range_f32(-1.0f, 1.0f), rng.range_f32(-1.0f, 1.0f), rng.range_f32(-1.0f, 1.0f)});
        t.patrol_amp   = rng.range_f32(4.0f, 9.5f);
        t.patrol_speed = rng.range_f32(1.4f, 2.7f);
        t.radius       = 1.25f;
        t.max_joy      = 55.0f;
        out.targets.push_back(t);
    }

    // 10 Floating Aerial Bonus Pickups along the moonlit flight arches!
    out.pickups.push_back({PickupKind::UltimateTreatJar,   {arches[2].cx, arches[2].cy + 2.2f, arches[2].z}});
    out.pickups.push_back({PickupKind::SuperHotCocoa,      {arches[0].cx, arches[0].cy, arches[0].z}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {arches[1].cx, arches[1].cy, arches[1].z}});
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {arches[3].cx, arches[3].cy, arches[3].z}});
    out.pickups.push_back({PickupKind::GoldenStarCookie,   {arches[4].cx, arches[4].cy + 4.5f, arches[4].z}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {-16.0f,  4.0f, 26.0f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar, { 16.0f, -4.0f,  8.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        {-18.0f,  6.0f,-10.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        { 18.0f, -2.0f,-26.0f}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {  0.0f,  8.0f,-36.0f}});
}

}  // namespace

void generate_level(LevelMode mode, u64 seed, LevelData& out) {
    out = LevelData{};
    out.mode = mode;
    out.seed = seed ? seed : 0x20261225ULL;

    Rng rng(out.seed ^ (mode == LevelMode::Flight6DoF ? 0x6D0F6D0F6D0F6D0FULL : 0xF950F950F950F950ULL));
    if (mode == LevelMode::OnFootFPS) {
        generate_fps_outpost(rng, out.seed, out);
    } else {
        generate_6dof_canyon(rng, out.seed, out);
    }

    // Cross-platform deterministic checksum over colliders + targets (exact M2 UDP sync guarantee).
    Hasher32 h{};
    h.feed_u32(static_cast<u32>(out.mode));
    h.feed_u32(static_cast<u32>(out.seed & 0xFFFFFFFFu));
    h.feed_u32(static_cast<u32>(out.seed >> 32));
    for (const auto& box : out.colliders) {
        h.feed_q16(box.min.x); h.feed_q16(box.min.y); h.feed_q16(box.min.z);
        h.feed_q16(box.max.x); h.feed_q16(box.max.y); h.feed_q16(box.max.z);
    }
    for (const auto& t : out.targets) {
        h.feed_u32(static_cast<u32>(t.kind));
        h.feed_q16(t.pos.x); h.feed_q16(t.pos.y); h.feed_q16(t.pos.z);
    }
    out.level_checksum = h.hash;
}

}  // namespace cd
