#include "sim/level_gen.h"

#include <cmath>
#include "core/rng.h"

namespace cd {

namespace {

void add_solid_box(
    LevelData& out,
    const Vec3& mn,
    const Vec3& mx,
    const Vec3& col,
    MaterialId mat,
    f32 emissive = 0.0f,
    bool register_sdf = true) {
    out.colliders.push_back({mn, mx});
    if (register_sdf && out.sdf_boxes.size() < kMaxGpuSdfBoxes) {
        Vec3 c = (mn + mx) * 0.5f;
        Vec3 h = (mx - mn) * 0.5f;
        out.sdf_boxes.push_back({c, h, mat});
    }
    mesh_add_box(out.vertices, out.indices, mn, mx, col, mat, emissive);
}

void add_light(LevelData& out, const Vec3& pos, f32 radius, const Vec3& color, f32 intensity) {
    if (out.lights.size() < kMaxGpuLights - 6) {  // Reserve 6 slots for dynamic golden allies + weapon flash!
        out.lights.push_back({pos, radius, color, intensity});
    }
}

void generate_fps_outpost(Rng& rng, LevelData& out) {
    // Theme: Border of the North Pole — Crisp Polar Blue/Cyan Aurora + Happy Warm Golden Fairy Lights!
    const Vec3 col_snow        = {0.88f, 0.94f, 1.00f};
    const Vec3 col_gingerbread = {0.58f, 0.30f, 0.14f};
    const Vec3 col_icing       = {0.98f, 0.97f, 0.96f};
    const Vec3 col_candy       = {0.96f, 0.94f, 0.94f};
    const Vec3 col_fairy_gold  = {1.00f, 0.74f, 0.28f};
    const Vec3 col_ornament_r  = {0.92f, 0.14f, 0.18f};
    const Vec3 col_ornament_g  = {1.00f, 0.80f, 0.24f};

    constexpr f32 kHalf = 32.0f;

    // Sparkling powder snow floor + gingerbread perimeter walls with piped royal-icing caps!
    add_solid_box(out, {-kHalf, -1.0f, -kHalf}, {kHalf, 0.0f, kHalf}, col_snow, MAT_POWDER_SNOW, 0.0f, false);
    add_solid_box(out, {-kHalf - 1.2f, 0.0f, -kHalf}, {-kHalf, 9.5f, kHalf}, col_gingerbread, MAT_GINGERBREAD);
    add_solid_box(out, { kHalf, 0.0f, -kHalf}, { kHalf + 1.2f, 9.5f, kHalf}, col_gingerbread, MAT_GINGERBREAD);
    add_solid_box(out, {-kHalf, 0.0f, -kHalf - 1.2f}, {kHalf, 9.5f, -kHalf}, col_gingerbread, MAT_GINGERBREAD);
    add_solid_box(out, {-kHalf, 0.0f,  kHalf}, {kHalf, 9.5f,  kHalf + 1.2f}, col_gingerbread, MAT_GINGERBREAD);

    // Royal-icing frosted wall coping along top of perimeter walls.
    mesh_add_box(out.vertices, out.indices, {-kHalf - 1.4f, 9.5f, -kHalf - 1.4f}, {-kHalf + 0.3f, 10.1f, kHalf + 1.4f}, col_icing, MAT_ICING_CREAM);
    mesh_add_box(out.vertices, out.indices, { kHalf - 0.3f, 9.5f, -kHalf - 1.4f}, { kHalf + 1.4f, 10.1f, kHalf + 1.4f}, col_icing, MAT_ICING_CREAM);
    mesh_add_box(out.vertices, out.indices, {-kHalf - 1.4f, 9.5f, -kHalf - 1.4f}, { kHalf + 1.4f, 10.1f, -kHalf + 0.3f}, col_icing, MAT_ICING_CREAM);
    mesh_add_box(out.vertices, out.indices, {-kHalf - 1.4f, 9.5f,  kHalf - 0.3f}, { kHalf + 1.4f, 10.1f,  kHalf + 1.4f}, col_icing, MAT_ICING_CREAM);

    // Happy warm golden fairy-light garlands draped around all 4 courtyard walls + live HDR point lights!
    for (int i = -24; i <= 24; i += 12) {
        f32 p = static_cast<f32>(i);
        f32 sag = 7.8f - std::fabs(std::sin(p * 0.12f)) * 0.9f;
        Vec3 bulbs[4] = {
            {p, sag, -kHalf + 0.55f},
            {p, sag,  kHalf - 0.55f},
            {-kHalf + 0.55f, sag, p},
            { kHalf - 0.55f, sag, p},
        };
        for (int b = 0; b < 4; ++b) {
            mesh_add_sphere(out.vertices, out.indices, bulbs[b], {0.32f, 0.32f, 0.32f}, 8, 6, col_fairy_gold, MAT_ORNAMENT_BRASS, 8.5f);
            if (i % 24 == 0) {
                add_light(out, bulbs[b], 22.0f, col_fairy_gold, 16.0f);
            }
        }
    }

    // Central Gingerbread Pavilion with creamy royal-icing floor, candy-cane corner columns, and step-up stairs!
    add_solid_box(out, {-7.0f, 0.0f, -7.0f}, {7.0f, 2.0f, 7.0f}, col_gingerbread, MAT_GINGERBREAD);
    mesh_add_box(out.vertices, out.indices, {-7.25f, 1.98f, -7.25f}, {7.25f, 2.24f, 7.25f}, col_icing, MAT_ICING_CREAM);
    for (int s = 0; s < 5; ++s) {
        f32 h  = static_cast<f32>(s + 1) * 0.4f;
        f32 z0 = 7.0f + static_cast<f32>(4 - s) * 0.9f;
        add_solid_box(out, {-2.6f, 0.0f, z0}, {2.6f, h, z0 + 0.9f}, col_icing, MAT_ICING_CREAM, 0.0f, false);
        f32 z1 = -7.0f - static_cast<f32>(5 - s) * 0.9f;
        add_solid_box(out, {-2.6f, 0.0f, z1}, {2.6f, h, z1 + 0.9f}, col_icing, MAT_ICING_CREAM, 0.0f, false);
    }

    // 4 Glazed Candy-Cane Pavilion Columns crowned with golden mirror ornaments & warm lantern lights!
    const f32 corner[2] = {-6.2f, 6.2f};
    for (f32 cx : corner) {
        for (f32 cz : corner) {
            mesh_add_cylinder(out.vertices, out.indices, {cx, 2.2f, cz}, {cx, 7.2f, cz}, 0.55f, 0.52f, 14, col_candy, MAT_CANDY_CANE);
            mesh_add_sphere(out.vertices, out.indices, {cx, 7.85f, cz}, {0.68f, 0.68f, 0.68f}, 12, 8, col_ornament_g, MAT_ORNAMENT_BRASS, 2.2f);
            add_light(out, {cx, 8.2f, cz}, 24.0f, col_fairy_gold, 20.0f);
        }
    }
    // Glowing golden centerpiece star hovering above the Gingerbread Pavilion!
    mesh_add_torus_ring(out.vertices, out.indices, {0.0f, 8.8f, 0.0f}, {1, 0, 0}, {0, 1, 0}, 1.4f, 0.16f, 18, 8, col_fairy_gold, MAT_ORNAMENT_BRASS, 9.0f);
    mesh_add_sphere(out.vertices, out.indices, {0.0f, 8.8f, 0.0f}, {0.65f, 0.65f, 0.65f}, 12, 8, col_ornament_r, MAT_ORNAMENT_BRASS, 3.5f);
    add_light(out, {0.0f, 8.8f, 0.0f}, 30.0f, col_fairy_gold, 28.0f);

    // Seed-driven Gingerbread cottages, glazed Candy-Cane pillars, mirror ice obelisks & festive ornaments!
    for (int i = 0; i < 14; ++i) {
        f32 px = rng.range_f32(-25.0f, 25.0f);
        f32 pz = rng.range_f32(-25.0f, 25.0f);
        if (std::fabs(px) < 10.5f && std::fabs(pz) < 12.8f) continue;
        if (px * px + (pz - 22.0f) * (pz - 22.0f) < 28.0f) continue;
        f32 w = rng.range_f32(1.1f, 2.1f);
        f32 h = rng.range_f32(3.8f, 8.2f);
        if (i % 3 == 0) {
            // Glazed cylindrical Candy Cane pillar with spherical glossy ornament cap!
            out.colliders.push_back({{px - w * 0.7f, 0.0f, pz - w * 0.7f}, {px + w * 0.7f, h, pz + w * 0.7f}});
            if (out.sdf_boxes.size() < kMaxGpuSdfBoxes) {
                out.sdf_boxes.push_back({{px, h * 0.5f, pz}, {w * 0.65f, h * 0.5f, w * 0.65f}, MAT_CANDY_CANE});
            }
            mesh_add_cylinder(out.vertices, out.indices, {px, 0.0f, pz}, {px, h, pz}, w * 0.65f, w * 0.60f, 14, col_candy, MAT_CANDY_CANE);
            mesh_add_sphere(out.vertices, out.indices, {px, h + 0.55f, pz}, {0.58f, 0.58f, 0.58f}, 10, 7, (i % 2 == 0) ? col_ornament_r : col_ornament_g, MAT_ORNAMENT_BRASS, 2.8f);
            add_light(out, {px, h + 0.8f, pz}, 16.0f, col_fairy_gold, 12.0f);
        } else if (i % 3 == 1) {
            // Frosted Gingerbread House block with piped icing roof + glowing fairy lamp!
            add_solid_box(out, {px - w, 0.0f, pz - w}, {px + w, h, pz + w}, col_gingerbread, MAT_GINGERBREAD);
            mesh_add_box(out.vertices, out.indices, {px - w - 0.18f, h, pz - w - 0.18f}, {px + w + 0.18f, h + 0.35f, pz + w + 0.18f}, col_icing, MAT_ICING_CREAM);
            mesh_add_sphere(out.vertices, out.indices, {px, h + 0.75f, pz}, {0.35f, 0.35f, 0.35f}, 8, 6, col_fairy_gold, MAT_ORNAMENT_BRASS, 7.5f);
            add_light(out, {px, h + 0.9f, pz}, 18.0f, col_fairy_gold, 14.0f);
        } else {
            // Shimmering Mirror-Ice Sculpture pillar catching full RT reflections!
            add_solid_box(out, {px - w * 0.85f, 0.0f, pz - w * 0.85f}, {px + w * 0.85f, h, pz + w * 0.85f}, {0.55f, 0.86f, 1.0f}, MAT_GLACIAL_ICE);
            mesh_add_sphere(out.vertices, out.indices, {px, h + 0.45f, pz}, {0.42f, 0.42f, 0.42f}, 10, 7, {0.35f, 0.92f, 1.0f}, MAT_GLACIAL_ICE, 5.0f);
            add_light(out, {px, h + 0.6f, pz}, 18.0f, {0.35f, 0.88f, 1.0f}, 14.0f);
        }
    }

    out.spawn_pos     = {0.0f, 1.3f, 23.0f};
    out.spawn_rot     = Quat::identity();
    out.has_map_piece = false;

    // 10 Sculpted Toy-Story hungry ground cast (Candy Canes, Giggly Elves, Penguins, Polar Bears)!
    const CastKind cast_cycle[4] = {CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::PolarBear};
    for (int i = 0; i < 10; ++i) {
        f32 ang = static_cast<f32>(i) * (kTwoPi / 10.0f) + rng.range_f32(-0.15f, 0.15f);
        f32 rad = rng.range_f32(13.0f, 24.0f);
        CastKind ck = cast_cycle[i % 4];
        TargetSpawn t{};
        t.kind         = ck;
        t.pos          = {std::cos(ang) * rad, (ck == CastKind::PolarBear) ? 1.1f : 0.95f, std::sin(ang) * rad};
        t.patrol_axis  = {-std::sin(ang), 0.0f, std::cos(ang)};
        t.patrol_amp   = rng.range_f32(2.0f, 4.8f);
        t.patrol_speed = rng.range_f32(1.0f, 2.2f);
        t.radius       = (ck == CastKind::PolarBear) ? 1.25f : 0.90f;
        t.max_joy      = (ck == CastKind::PolarBear) ? 140.0f : 60.0f;
        out.targets.push_back(t);
    }
}

void generate_6dof_canyon(Rng& rng, LevelData& out) {
    // Theme: Pure 6DoF Pterodactyl Flight — Bright Snowy Moonlight + Mirror Ice Arches + Blazing Optical Halos!
    const Vec3 col_moon_snow  = {0.90f, 0.95f, 1.00f};
    const Vec3 col_mirror_ice = {0.50f, 0.84f, 1.00f};
    const Vec3 col_halo_gold  = {1.00f, 0.86f, 0.36f};
    const Vec3 col_halo_cyan  = {0.32f, 0.96f, 1.00f};
    const Vec3 col_star_map   = {1.00f, 0.38f, 0.92f};

    constexpr f32 kHalfX = 68.0f;
    constexpr f32 kHalfY = 42.0f;
    constexpr f32 kHalfZ = 68.0f;

    // Vast moonlit sparkling snowfield floor + open sky ceiling (invisible collision ceiling keeps flight in bounds).
    add_solid_box(out, {-kHalfX, -kHalfY - 2.0f, -kHalfZ}, {kHalfX, -kHalfY, kHalfZ}, col_moon_snow, MAT_POWDER_SNOW, 0.0f, false);
    // Keep sky wide open so the Full Moon & 22° Lunar Halo blaze unobstructed overhead!
    out.colliders.push_back({{-kHalfX,  kHalfY, -kHalfZ}, {kHalfX,  kHalfY + 2.0f, kHalfZ}});
    out.colliders.push_back({{-kHalfX - 2.0f, -kHalfY, -kHalfZ}, {-kHalfX, kHalfY, kHalfZ}});
    out.colliders.push_back({{ kHalfX, -kHalfY, -kHalfZ}, { kHalfX + 2.0f, kHalfY, kHalfZ}});
    out.colliders.push_back({{-kHalfX, -kHalfY, -kHalfZ - 2.0f}, {kHalfX, kHalfY, -kHalfZ}});
    out.colliders.push_back({{-kHalfX, -kHalfY,  kHalfZ}, {kHalfX, kHalfY,  kHalfZ + 2.0f}});

    // Dramatic moonlit glacial cliff buttresses along the outer canyon rim.
    for (int i = -48; i <= 48; i += 24) {
        f32 z = static_cast<f32>(i);
        add_solid_box(out, {-kHalfX, -kHalfY, z - 6.0f}, {-kHalfX + 10.0f, 14.0f, z + 6.0f}, col_mirror_ice, MAT_GLACIAL_ICE);
        add_solid_box(out, { kHalfX - 10.0f, -kHalfY, z - 6.0f}, { kHalfX, 14.0f, z + 6.0f}, col_mirror_ice, MAT_GLACIAL_ICE);
    }

    // 5 Soaring Glacial Mirror-Ice Arches + Blazing Multi-Segment HDR Halo Rings guiding 360° Pterodactyl flight!
    for (int i = 0; i < 5; ++i) {
        f32 z   = 38.0f - static_cast<f32>(i) * 19.0f;
        f32 cx  = std::sin(static_cast<f32>(i) * 0.9f + rng.range_f32(-0.25f, 0.25f)) * 15.0f;
        f32 cy  = std::cos(static_cast<f32>(i) * 0.8f) * 9.0f;
        f32 gap = 11.5f;

        add_solid_box(out, {cx - gap - 3.2f, cy - gap, z - 2.6f}, {cx - gap, cy + gap, z + 2.6f}, col_mirror_ice, MAT_GLACIAL_ICE);
        add_solid_box(out, {cx + gap, cy - gap, z - 2.6f}, {cx + gap + 3.2f, cy + gap, z + 2.6f}, col_mirror_ice, MAT_GLACIAL_ICE);
        add_solid_box(out, {cx - gap - 3.2f, cy + gap, z - 2.6f}, {cx + gap + 3.2f, cy + gap + 3.0f, z + 2.6f}, col_moon_snow, MAT_POWDER_SNOW);

        // Radiant Blazing Flight Halo Ring right inside the ice arch!
        Vec3 hcol = (i % 2 == 0) ? col_halo_gold : col_halo_cyan;
        mesh_add_torus_ring(out.vertices, out.indices, {cx, cy, z}, {1, 0, 0}, {0, 1, 0}, gap - 1.2f, 0.34f, 24, 8, hcol, MAT_ORNAMENT_BRASS, 11.0f);
        add_light(out, {cx, cy, z}, 36.0f, hcol, 32.0f);
        add_light(out, {cx - gap + 1.0f, cy, z}, 24.0f, hcol, 18.0f);
        add_light(out, {cx + gap - 1.0f, cy, z}, 24.0f, hcol, 18.0f);
    }

    // Floating moonlit glacial spires & crystal islands for exhilarating 3D weaving & barrel rolls.
    for (int i = 0; i < 16; ++i) {
        f32 px = rng.range_f32(-52.0f, 52.0f);
        f32 py = rng.range_f32(-24.0f, 22.0f);
        f32 pz = rng.range_f32(-52.0f, 52.0f);
        if (px * px + py * py + (pz - 54.0f) * (pz - 54.0f) < 160.0f) continue;
        if (std::fabs(px) < 17.0f && std::fabs(py) < 14.5f) continue;
        f32 sx = rng.range_f32(2.4f, 5.5f);
        f32 sy = rng.range_f32(2.8f, 8.0f);
        f32 sz = rng.range_f32(2.4f, 5.5f);
        MaterialId mid = (i % 2 == 0) ? MAT_GLACIAL_ICE : MAT_POWDER_SNOW;
        add_solid_box(out, {px - sx, py - sy, pz - sz}, {px + sx, py + sy, pz + sz}, (mid == MAT_GLACIAL_ICE) ? col_mirror_ice : col_moon_snow, mid);
        if (i % 3 == 0) {
            mesh_add_sphere(out.vertices, out.indices, {px, py + sy + 1.2f, pz}, {0.9f, 0.9f, 0.9f}, 10, 7, col_halo_cyan, MAT_ORNAMENT_BRASS, 9.0f);
            add_light(out, {px, py + sy + 1.4f, pz}, 28.0f, col_halo_cyan, 22.0f);
        }
    }

    // Blazing North Pole Map Piece Star Chamber at far end of the moonlit canyon!
    out.has_map_piece = true;
    out.map_piece_pos = {0.0f, 4.0f, -52.0f};
    mesh_add_torus_ring(out.vertices, out.indices, out.map_piece_pos, {1, 0, 0}, {0, 1, 0}, 4.8f, 0.28f, 24, 8, col_star_map, MAT_ORNAMENT_BRASS, 13.0f);
    mesh_add_torus_ring(out.vertices, out.indices, out.map_piece_pos, {0, 0, 1}, {0, 1, 0}, 3.6f, 0.22f, 20, 8, col_halo_gold, MAT_ORNAMENT_BRASS, 13.0f);
    mesh_add_sphere(out.vertices, out.indices, out.map_piece_pos, {1.6f, 1.6f, 1.6f}, 12, 8, col_star_map, MAT_ORNAMENT_BRASS, 15.0f);
    add_light(out, out.map_piece_pos, 48.0f, col_star_map, 45.0f);

    out.spawn_pos = {0.0f, 2.0f, 54.0f};
    out.spawn_rot = Quat::identity();

    // 12 Sculpted Flapping Nasty Hungry Birds orbiting in full 3D space!
    for (int i = 0; i < 12; ++i) {
        f32 px = rng.range_f32(-36.0f, 36.0f);
        f32 py = rng.range_f32(-18.0f, 20.0f);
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
}

}  // namespace

void generate_level(LevelMode mode, u64 seed, LevelData& out) {
    out = LevelData{};
    out.mode = mode;
    out.seed = seed ? seed : 0x20261225ULL;

    Rng rng(out.seed ^ (mode == LevelMode::Flight6DoF ? 0x6D0F6D0F6D0F6D0FULL : 0xF950F950F950F950ULL));
    if (mode == LevelMode::OnFootFPS) {
        generate_fps_outpost(rng, out);
    } else {
        generate_6dof_canyon(rng, out);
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
