#include "sim/level_gen.h"

#include "core/rng.h"

namespace cd {

void append_box_mesh(
    std::vector<GreyboxVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn,
    const Vec3& mx,
    const Vec3& c,
    f32 emissive) {
    struct Face {
        Vec3 n;
        Vec3 v[4];
    };
    const Face faces[6] = {
        {{ 0, 0, 1}, {{mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}}},
        {{ 0, 0,-1}, {{mx.x, mn.y, mn.z}, {mn.x, mn.y, mn.z}, {mn.x, mx.y, mn.z}, {mx.x, mx.y, mn.z}}},
        {{ 1, 0, 0}, {{mx.x, mn.y, mx.z}, {mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z}, {mx.x, mx.y, mx.z}}},
        {{-1, 0, 0}, {{mn.x, mn.y, mn.z}, {mn.x, mn.y, mx.z}, {mn.x, mx.y, mx.z}, {mn.x, mx.y, mn.z}}},
        {{ 0, 1, 0}, {{mn.x, mx.y, mx.z}, {mx.x, mx.y, mx.z}, {mx.x, mx.y, mn.z}, {mn.x, mx.y, mn.z}}},
        {{ 0,-1, 0}, {{mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mn.y, mx.z}, {mn.x, mn.y, mx.z}}},
    };

    for (const auto& f : faces) {
        u32 base = static_cast<u32>(verts.size());
        for (int i = 0; i < 4; ++i) {
            verts.push_back({
                f.v[i].x, f.v[i].y, f.v[i].z,
                f.n.x, f.n.y, f.n.z,
                c.x, c.y, c.z,
                emissive,
            });
        }
        indices.push_back(base + 0);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
        indices.push_back(base + 0);
        indices.push_back(base + 2);
        indices.push_back(base + 3);
    }
}

namespace {

void add_solid_box(LevelData& out, const Vec3& mn, const Vec3& mx, const Vec3& col, f32 emissive = 0.0f) {
    out.colliders.push_back({mn, mx});
    append_box_mesh(out.vertices, out.indices, mn, mx, col, emissive);
}

void generate_fps_outpost(Rng& rng, LevelData& out) {
    // Theme: Border of the North Pole — Crisp Polar Blue/Cyan Snow + Warm Gingerbread & Fairy Lights.
    const Vec3 col_snow        = {0.72f, 0.86f, 0.98f};
    const Vec3 col_gingerbread = {0.62f, 0.36f, 0.18f};
    const Vec3 col_icing       = {0.95f, 0.96f, 1.00f};
    const Vec3 col_candy_red   = {0.88f, 0.16f, 0.22f};
    const Vec3 col_fairy_gold  = {1.00f, 0.82f, 0.38f};

    constexpr f32 kHalf = 32.0f;
    // Snowy courtyard floor & gingerbread perimeter walls.
    add_solid_box(out, {-kHalf, -1.0f, -kHalf}, {kHalf, 0.0f, kHalf}, col_snow);
    add_solid_box(out, {-kHalf - 1.0f, 0.0f, -kHalf}, {-kHalf, 10.0f, kHalf}, col_gingerbread);
    add_solid_box(out, { kHalf, 0.0f, -kHalf}, { kHalf + 1.0f, 10.0f, kHalf}, col_gingerbread);
    add_solid_box(out, {-kHalf, 0.0f, -kHalf - 1.0f}, {kHalf, 10.0f, -kHalf}, col_gingerbread);
    add_solid_box(out, {-kHalf, 0.0f,  kHalf}, {kHalf, 10.0f,  kHalf + 1.0f}, col_gingerbread);

    // Royal icing trim + warm glowing fairy-light bulbs around perimeter (non-colliding visual lights).
    for (int i = -28; i <= 28; i += 8) {
        f32 p = static_cast<f32>(i);
        append_box_mesh(out.vertices, out.indices, {p - 0.35f, 7.5f, -kHalf + 0.1f}, {p + 0.35f, 8.2f, -kHalf + 0.8f}, col_fairy_gold, 6.0f);
        append_box_mesh(out.vertices, out.indices, {p - 0.35f, 7.5f,  kHalf - 0.8f}, {p + 0.35f, 8.2f,  kHalf - 0.1f}, col_fairy_gold, 6.0f);
        append_box_mesh(out.vertices, out.indices, {-kHalf + 0.1f, 7.5f, p - 0.35f}, {-kHalf + 0.8f, 8.2f, p + 0.35f}, col_fairy_gold, 6.0f);
        append_box_mesh(out.vertices, out.indices, { kHalf - 0.8f, 7.5f, p - 0.35f}, { kHalf - 0.1f, 8.2f, p + 0.35f}, col_fairy_gold, 6.0f);
    }

    // Elevated central Gingerbread Pavilion with step-up stairs (tests Doom speed & stair climbing!).
    add_solid_box(out, {-7.0f, 0.0f, -7.0f}, {7.0f, 2.0f, 7.0f}, col_gingerbread);
    append_box_mesh(out.vertices, out.indices, {-7.2f, 2.0f, -7.2f}, {7.2f, 2.25f, 7.2f}, col_icing, 0.1f);
    for (int s = 0; s < 5; ++s) {
        f32 h = static_cast<f32>(s + 1) * 0.4f;
        f32 z0 = 7.0f + static_cast<f32>(4 - s) * 0.9f;
        add_solid_box(out, {-2.5f, 0.0f, z0}, {2.5f, h, z0 + 0.9f}, col_icing);
        f32 z1 = -7.0f - static_cast<f32>(5 - s) * 0.9f;
        add_solid_box(out, {-2.5f, 0.0f, z1}, {2.5f, h, z1 + 0.9f}, col_icing);
    }

    // Seed-driven candy-cane pillars & gingerbread cover blocks.
    for (int i = 0; i < 14; ++i) {
        f32 px = rng.range_f32(-25.0f, 25.0f);
        f32 pz = rng.range_f32(-25.0f, 25.0f);
        if (std::fabs(px) < 10.5f && std::fabs(pz) < 12.5f) continue;  // Keep central pavilion/stairs clear
        if (px * px + (pz - 22.0f) * (pz - 22.0f) < 25.0f) continue;  // Keep spawn clear
        f32 w = rng.range_f32(1.0f, 2.2f);
        f32 h = rng.range_f32(3.5f, 8.5f);
        bool candy = (i % 2 == 0);
        add_solid_box(out, {px - w, 0.0f, pz - w}, {px + w, h, pz + w}, candy ? col_candy_red : col_gingerbread);
        append_box_mesh(out.vertices, out.indices, {px - 0.3f, h, pz - 0.3f}, {px + 0.3f, h + 0.6f, pz + 0.3f}, col_fairy_gold, 5.0f);
    }

    out.spawn_pos = {0.0f, 1.3f, 23.0f};
    out.spawn_rot = Quat::identity();
    out.has_map_piece = false;

    // 10 hungry ground targets (Candy Canes, Elves, Polar Bears placeholders).
    for (int i = 0; i < 10; ++i) {
        f32 ang = static_cast<f32>(i) * (kTwoPi / 10.0f) + rng.range_f32(-0.15f, 0.15f);
        f32 rad = rng.range_f32(13.0f, 24.0f);
        TargetSpawn t{};
        t.pos          = {std::cos(ang) * rad, 1.2f, std::sin(ang) * rad};
        t.patrol_axis  = {-std::sin(ang), 0.0f, std::cos(ang)};
        t.patrol_amp   = rng.range_f32(2.0f, 5.0f);
        t.patrol_speed = rng.range_f32(1.0f, 2.2f);
        t.radius       = (i % 4 == 0) ? 1.25f : 0.85f;
        t.max_joy      = (i % 4 == 0) ? 140.0f : 60.0f;
        out.targets.push_back(t);
    }
}

void generate_6dof_canyon(Rng& rng, LevelData& out) {
    // Theme: Pure 6DoF Flight — Bright Snowy Moonlight + Glacial Ice Arches + Blazing Halo Beacons!
    const Vec3 col_moon_snow  = {0.80f, 0.90f, 1.00f};
    const Vec3 col_mirror_ice = {0.42f, 0.78f, 0.98f};
    const Vec3 col_halo_gold  = {1.00f, 0.88f, 0.45f};
    const Vec3 col_halo_cyan  = {0.35f, 0.96f, 1.00f};
    const Vec3 col_star_map   = {1.00f, 0.45f, 0.92f};

    constexpr f32 kHalfX = 68.0f;
    constexpr f32 kHalfY = 42.0f;
    constexpr f32 kHalfZ = 68.0f;

    // Outer moonlit glacial canyon bounds (floor snowfield + high ice cliffs).
    add_solid_box(out, {-kHalfX, -kHalfY - 2.0f, -kHalfZ}, {kHalfX, -kHalfY, kHalfZ}, col_moon_snow);
    add_solid_box(out, {-kHalfX,  kHalfY, -kHalfZ}, {kHalfX,  kHalfY + 2.0f, kHalfZ}, col_mirror_ice);
    add_solid_box(out, {-kHalfX - 2.0f, -kHalfY, -kHalfZ}, {-kHalfX, kHalfY, kHalfZ}, col_mirror_ice);
    add_solid_box(out, { kHalfX, -kHalfY, -kHalfZ}, { kHalfX + 2.0f, kHalfY, kHalfZ}, col_mirror_ice);
    add_solid_box(out, {-kHalfX, -kHalfY, -kHalfZ - 2.0f}, {kHalfX, kHalfY, -kHalfZ}, col_mirror_ice);
    add_solid_box(out, {-kHalfX, -kHalfY,  kHalfZ}, {kHalfX, kHalfY,  kHalfZ + 2.0f}, col_mirror_ice);

    // 5 Soaring Ice Arches + Blazing Halo Beacon Rings guiding 360° Pterodactyl flight path!
    for (int i = 0; i < 5; ++i) {
        f32 z = 40.0f - static_cast<f32>(i) * 20.0f;
        f32 cx = std::sin(static_cast<f32>(i) * 0.9f + rng.range_f32(-0.3f, 0.3f)) * 16.0f;
        f32 cy = std::cos(static_cast<f32>(i) * 0.8f) * 10.0f;
        f32 gap = 11.0f;

        // Left & right ice arch pillars + overhead lintel.
        add_solid_box(out, {cx - gap - 3.0f, cy - gap, z - 2.5f}, {cx - gap, cy + gap, z + 2.5f}, col_mirror_ice);
        add_solid_box(out, {cx + gap, cy - gap, z - 2.5f}, {cx + gap + 3.0f, cy + gap, z + 2.5f}, col_mirror_ice);
        add_solid_box(out, {cx - gap - 3.0f, cy + gap, z - 2.5f}, {cx + gap + 3.0f, cy + gap + 3.0f, z + 2.5f}, col_moon_snow);

        // Blazing HDR Halo Beacon nodes framing the flight arch.
        Vec3 hcol = (i % 2 == 0) ? col_halo_gold : col_halo_cyan;
        append_box_mesh(out.vertices, out.indices, {cx - gap + 0.2f, cy - 1.0f, z - 1.0f}, {cx - gap + 1.4f, cy + 1.0f, z + 1.0f}, hcol, 10.0f);
        append_box_mesh(out.vertices, out.indices, {cx + gap - 1.4f, cy - 1.0f, z - 1.0f}, {cx + gap - 0.2f, cy + 1.0f, z + 1.0f}, hcol, 10.0f);
        append_box_mesh(out.vertices, out.indices, {cx - 1.2f, cy + gap - 1.4f, z - 1.0f}, {cx + 1.2f, cy + gap - 0.2f, z + 1.0f}, hcol, 10.0f);
    }

    // Floating moonlit ice islands & vertical tunnel columns for full 3D weaving & rolling.
    for (int i = 0; i < 18; ++i) {
        f32 px = rng.range_f32(-52.0f, 52.0f);
        f32 py = rng.range_f32(-26.0f, 26.0f);
        f32 pz = rng.range_f32(-52.0f, 52.0f);
        if (px * px + py * py + (pz - 54.0f) * (pz - 54.0f) < 144.0f) continue;  // Keep flight spawn wide open
        if (std::fabs(px) < 16.0f && std::fabs(py) < 14.0f) continue;            // Keep central arch corridor flyable
        f32 sx = rng.range_f32(2.5f, 6.0f);
        f32 sy = rng.range_f32(2.5f, 8.0f);
        f32 sz = rng.range_f32(2.5f, 6.0f);
        add_solid_box(out, {px - sx, py - sy, pz - sz}, {px + sx, py + sy, pz + sz}, (i % 2 == 0) ? col_mirror_ice : col_moon_snow);
    }

    // Radiant North Pole Map Piece beacon at far end of the canyon!
    out.has_map_piece = true;
    out.map_piece_pos = {0.0f, 4.0f, -52.0f};
    append_box_mesh(
        out.vertices, out.indices,
        out.map_piece_pos - Vec3{1.8f, 1.8f, 1.8f},
        out.map_piece_pos + Vec3{1.8f, 1.8f, 1.8f},
        col_star_map, 14.0f);

    out.spawn_pos = {0.0f, 2.0f, 54.0f};
    out.spawn_rot = Quat::identity();

    // 12 aerial Nasty Hungry Bird targets orbiting in full 3D space (above, below, flanking).
    for (int i = 0; i < 12; ++i) {
        f32 px = rng.range_f32(-36.0f, 36.0f);
        f32 py = rng.range_f32(-20.0f, 22.0f);
        f32 pz = rng.range_f32(-46.0f, 32.0f);
        TargetSpawn t{};
        t.pos          = {px, py, pz};
        t.patrol_axis  = normalize_or({rng.range_f32(-1.0f, 1.0f), rng.range_f32(-1.0f, 1.0f), rng.range_f32(-1.0f, 1.0f)});
        t.patrol_amp   = rng.range_f32(4.0f, 10.0f);
        t.patrol_speed = rng.range_f32(1.4f, 2.8f);
        t.radius       = 1.15f;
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

    // Cross-platform deterministic checksum over colliders + spawn + targets.
    Hasher32 h{};
    h.feed_u32(static_cast<u32>(out.mode));
    h.feed_u32(static_cast<u32>(out.seed & 0xFFFFFFFFu));
    h.feed_u32(static_cast<u32>(out.seed >> 32));
    for (const auto& box : out.colliders) {
        h.feed_q16(box.min.x); h.feed_q16(box.min.y); h.feed_q16(box.min.z);
        h.feed_q16(box.max.x); h.feed_q16(box.max.y); h.feed_q16(box.max.z);
    }
    for (const auto& t : out.targets) {
        h.feed_q16(t.pos.x); h.feed_q16(t.pos.y); h.feed_q16(t.pos.z);
    }
    out.level_checksum = h.hash;
}

}  // namespace cd
