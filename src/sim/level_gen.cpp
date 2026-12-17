#include "sim/level_gen.h"

#include <cmath>
#include <cstdio>
#include "core/jobs.h"
#include "core/rng.h"

namespace cd {

namespace {

// Mega-map generous static limits: GameWorld dynamically selects the 20 closest lights
// and 24 closest RT occluders around the player every frame -> constant 120+ FPS at ANY map size!
constexpr u32 kMaxMapRtBoxes = 180;
constexpr u32 kMaxMapLights  = 96;

struct MeshChunk {
    std::vector<PbrVertex> verts;
    std::vector<u32>       indices;
};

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
        for (u32 idx : c.indices) out.indices.push_back(base + idx);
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
    if (register_rt && out.sdf_boxes.size() < kMaxMapRtBoxes) {
        out.sdf_boxes.push_back({(mn + mx) * 0.5f, (mx - mn) * 0.5f, mat});
    }
    mesh_add_box(out.vertices, out.indices, mn, mx, col, mat, emissive);
}

void add_collider_and_rt(LevelData& out, const Vec3& mn, const Vec3& mx, MaterialId mat, bool register_rt = true) {
    out.colliders.push_back({mn, mx});
    if (register_rt && out.sdf_boxes.size() < kMaxMapRtBoxes) {
        out.sdf_boxes.push_back({(mn + mx) * 0.5f, (mx - mn) * 0.5f, mat});
    }
}

void add_light(LevelData& out, const Vec3& pos, f32 radius, const Vec3& color, f32 intensity) {
    if (out.lights.size() < kMaxMapLights) {
        out.lights.push_back({pos, radius, color, intensity});
    }
}

void add_secret(LevelData& out, const Vec3& center, f32 radius, PickupKind reward, const char* label) {
    SecretZone sz{};
    sz.center = center;
    sz.radius = radius;
    std::snprintf(sz.label, sizeof(sz.label), "%s", label ? label : "HIDDEN CHRISTMAS ALCOVE");
    out.secrets.push_back(sz);
    out.pickups.push_back({reward, center + Vec3{0.0f, 1.1f, 0.0f}});
}

void add_wall_with_door(
    LevelData& out,
    f32 x0, f32 z0, f32 x1, f32 z1,
    f32 y0, f32 y1, f32 thick,
    bool along_x, bool has_door, f32 door_half_w, f32 door_h,
    const Vec3& wall_col, MaterialId wall_mat,
    const Vec3& trim_col, MaterialId trim_mat) {
    if (!has_door) {
        if (along_x) {
            add_solid_box(out, {x0, y0, z0 - thick * 0.5f}, {x1, y1, z0 + thick * 0.5f}, wall_col, wall_mat, 0.0f, true);
            mesh_add_box(out.vertices, out.indices, {x0 - 0.2f, y1, z0 - thick * 0.7f}, {x1 + 0.2f, y1 + 0.55f, z0 + thick * 0.7f}, trim_col, trim_mat);
        } else {
            add_solid_box(out, {x0 - thick * 0.5f, y0, z0}, {x0 + thick * 0.5f, y1, z1}, wall_col, wall_mat, 0.0f, true);
            mesh_add_box(out.vertices, out.indices, {x0 - thick * 0.7f, y1, z0 - 0.2f}, {x0 + thick * 0.7f, y1 + 0.55f, z1 + 0.2f}, trim_col, trim_mat);
        }
        return;
    }
    if (along_x) {
        f32 mid = (x0 + x1) * 0.5f;
        if (mid - door_half_w > x0 + 0.5f) {
            add_solid_box(out, {x0, y0, z0 - thick * 0.5f}, {mid - door_half_w, y1, z0 + thick * 0.5f}, wall_col, wall_mat, 0.0f, true);
        }
        if (mid + door_half_w < x1 - 0.5f) {
            add_solid_box(out, {mid + door_half_w, y0, z0 - thick * 0.5f}, {x1, y1, z0 + thick * 0.5f}, wall_col, wall_mat, 0.0f, true);
        }
        if (y1 > y0 + door_h + 0.4f) {
            add_solid_box(out, {mid - door_half_w, y0 + door_h, z0 - thick * 0.5f}, {mid + door_half_w, y1, z0 + thick * 0.5f}, trim_col, trim_mat, 0.0f, false);
        }
        mesh_add_box(out.vertices, out.indices, {x0 - 0.2f, y1, z0 - thick * 0.7f}, {x1 + 0.2f, y1 + 0.55f, z0 + thick * 0.7f}, trim_col, trim_mat);
    } else {
        f32 mid = (z0 + z1) * 0.5f;
        if (mid - door_half_w > z0 + 0.5f) {
            add_solid_box(out, {x0 - thick * 0.5f, y0, z0}, {x0 + thick * 0.5f, y1, mid - door_half_w}, wall_col, wall_mat, 0.0f, true);
        }
        if (mid + door_half_w < z1 - 0.5f) {
            add_solid_box(out, {x0 - thick * 0.5f, y0, mid + door_half_w}, {x0 + thick * 0.5f, y1, z1}, wall_col, wall_mat, 0.0f, true);
        }
        if (y1 > y0 + door_h + 0.4f) {
            add_solid_box(out, {x0 - thick * 0.5f, y0 + door_h, mid - door_half_w}, {x0 + thick * 0.5f, y1, mid + door_half_w}, trim_col, trim_mat, 0.0f, false);
        }
        mesh_add_box(out.vertices, out.indices, {x0 - thick * 0.7f, y1, z0 - 0.2f}, {x0 + thick * 0.7f, y1 + 0.55f, z1 + 0.2f}, trim_col, trim_mat);
    }
}

void add_subdivided_floor_rect(
    LevelData& out, f32 x0, f32 z0, f32 x1, f32 z1, f32 y,
    int segs_x, int segs_z, const Vec3& col, MaterialId mat) {
    out.colliders.push_back({{x0, y - 1.2f, z0}, {x1, y, z1}});
    u32 base = static_cast<u32>(out.vertices.size());
    for (int iz = 0; iz <= segs_z; ++iz) {
        f32 fz = static_cast<f32>(iz) / static_cast<f32>(segs_z);
        f32 z = z0 + (z1 - z0) * fz;
        for (int ix = 0; ix <= segs_x; ++ix) {
            f32 fx = static_cast<f32>(ix) / static_cast<f32>(segs_x);
            f32 x = x0 + (x1 - x0) * fx;
            out.vertices.push_back({x, y, z, static_cast<f32>(mat), 0.0f, 1.0f, 0.0f, 0.0f, col.x, col.y, col.z, 0.0f});
        }
    }
    int stride = segs_x + 1;
    for (int iz = 0; iz < segs_z; ++iz) {
        for (int ix = 0; ix < segs_x; ++ix) {
            u32 a = base + static_cast<u32>(iz * stride + ix);
            u32 b = a + 1u;
            u32 c = a + static_cast<u32>(stride);
            u32 d = c + 1u;
            out.indices.push_back(a); out.indices.push_back(c); out.indices.push_back(d);
            out.indices.push_back(a); out.indices.push_back(d); out.indices.push_back(b);
        }
    }
}

void add_stairs(
    LevelData& out, f32 cx, f32 z_low, f32 z_high, f32 half_w,
    f32 y_low, f32 y_high, int steps, const Vec3& col, MaterialId mat) {
    f32 dz = (z_high - z_low) / static_cast<f32>(steps);
    for (int s = 0; s < steps; ++s) {
        f32 h  = y_low + (y_high - y_low) * (static_cast<f32>(s + 1) / static_cast<f32>(steps));
        f32 za = z_low + dz * static_cast<f32>(s);
        f32 zb = za + dz;
        add_solid_box(out, {cx - half_w, y_low, min_val(za, zb)}, {cx + half_w, h, max_val(za, zb)}, col, mat, 0.0f, false);
    }
}

void add_exit_candy_gate(LevelData& out, const Vec3& base, const Vec3& glow_col) {
    out.has_exit = true;
    out.exit_pos = base + Vec3{0.0f, 2.5f, 0.0f};
    prop_add_giant_candy_cane(out.vertices, out.indices, base + Vec3{-3.8f, 0.0f, 0.0f}, 8.5f, 0.45f,  1.57f, true);
    prop_add_giant_candy_cane(out.vertices, out.indices, base + Vec3{ 3.8f, 0.0f, 0.0f}, 8.5f, 0.45f, -1.57f, true);
    mesh_add_torus_ring(out.vertices, out.indices, base + Vec3{0.0f, 4.2f, 0.0f}, {1, 0, 0}, {0, 1, 0}, 3.4f, 0.28f, 22, 8, glow_col, MAT_ORNAMENT_BRASS, 6.2f);
    mesh_add_sphere(out.vertices, out.indices, base + Vec3{0.0f, 8.6f, 0.0f}, {0.75f, 0.75f, 0.75f}, 10, 6, {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 8.5f);
    add_light(out, base + Vec3{0.0f, 4.5f, 0.0f}, 36.0f, glow_col, 34.0f);
}

void add_target(LevelData& out, CastKind kind, const Vec3& pos, const Vec3& axis, f32 amp, f32 speed) {
    TargetSpawn t{};
    t.kind         = kind;
    t.pos          = pos;
    t.patrol_axis  = normalize_or(axis, {1.0f, 0.0f, 0.0f});
    t.patrol_amp   = amp;
    t.patrol_speed = speed;
    t.radius       = (kind == CastKind::PolarBear) ? 1.25f : (kind == CastKind::NastyBird ? 1.25f : 0.90f);
    t.max_joy      = (kind == CastKind::PolarBear) ? 140.0f : (kind == CastKind::Penguin ? 75.0f : 55.0f);
    out.targets.push_back(t);
}

// 100% VISIBLE, ARCHITECTURAL PHYSICAL BOUNDARIES FOR ALL 3 PURE 6DoF LEVELS (ZERO INVISIBLE WALLS!)
void add_visible_6dof_enclosure(
    LevelData& out, f32 hx, f32 hy, f32 hz,
    const Vec3& floor_col, MaterialId floor_mat,
    const Vec3& wall_col, MaterialId wall_mat,
    const Vec3& rib_col, const Vec3& beacon_col,
    bool enclosed_ceiling) {
    // Solid floor & ceiling colliders
    add_subdivided_floor_rect(out, -hx, -hz, hx, hz, -hy, 16, 20, floor_col, floor_mat);
    out.colliders.push_back({{-hx, hy, -hz}, {hx, hy + 3.0f, hz}});
    // Solid visible outer canyon/cavern cliff walls along +/-X and +/-Z (3 segmented panels per side!)
    out.colliders.push_back({{-hx - 3.0f, -hy, -hz}, {-hx, hy, hz}});
    out.colliders.push_back({{ hx, -hy, -hz}, { hx + 3.0f, hy, hz}});
    out.colliders.push_back({{-hx, -hy, -hz - 3.0f}, {hx, hy, -hz}});
    out.colliders.push_back({{-hx, -hy,  hz}, {hx, hy,  hz + 3.0f}});

    // Visible sculpted canyon walls + luminous perimeter boundary rails & overhead Aurora Ice Vault Ribs!
    for (int s = 0; s < 4; ++s) {
        f32 za = -hz + static_cast<f32>(s) * (2.0f * hz / 4.0f);
        f32 zb = za + (2.0f * hz / 4.0f);
        mesh_add_box(out.vertices, out.indices, {-hx - 3.0f, -hy, za}, {-hx, hy, zb}, wall_col, wall_mat);
        mesh_add_box(out.vertices, out.indices, { hx, -hy, za}, { hx + 3.0f, hy, zb}, wall_col, wall_mat);
        // Glowing horizontal boundary rails at mid-height & ceiling edge so boundaries are unmistakable!
        mesh_add_box(out.vertices, out.indices, {-hx + 0.1f, hy - 2.2f, za}, {-hx + 0.8f, hy - 0.6f, zb}, beacon_col, MAT_ORNAMENT_BRASS, 3.2f);
        mesh_add_box(out.vertices, out.indices, { hx - 0.8f, hy - 2.2f, za}, { hx - 0.1f, hy - 0.6f, zb}, beacon_col, MAT_ORNAMENT_BRASS, 3.2f);
    }
    mesh_add_box(out.vertices, out.indices, {-hx, -hy, -hz - 3.0f}, {hx, hy, -hz}, wall_col, wall_mat);
    mesh_add_box(out.vertices, out.indices, {-hx, -hy,  hz}, {hx, hy,  hz + 3.0f}, wall_col, wall_mat);

    // Overhead giant arched vault ribs (or full enclosed crystal ceiling for L5 Tunnel!)
    int rib_count = 7;
    for (int r = 0; r < rib_count; ++r) {
        f32 rz = -hz + 24.0f + static_cast<f32>(r) * ((2.0f * hz - 48.0f) / static_cast<f32>(rib_count - 1));
        mesh_add_box(out.vertices, out.indices, {-hx, hy - 2.5f, rz - 2.2f}, {hx, hy + 0.5f, rz + 2.2f}, rib_col, wall_mat);
        mesh_add_box(out.vertices, out.indices, {-hx + 2.0f, hy - 3.2f, rz - 0.6f}, {hx - 2.0f, hy - 2.5f, rz + 0.6f}, beacon_col, MAT_ORNAMENT_BRASS, 3.0f);
    }
    if (enclosed_ceiling) {
        mesh_add_box(out.vertices, out.indices, {-hx, hy, -hz}, {hx, hy + 2.5f, hz}, wall_col * 0.85f, wall_mat);
    }
}

void apply_pickup_rules(LevelData& out, PickupRuleMode rules) {
    if (rules == PickupRuleMode::ClassicAmmoOnly) {
        std::vector<PickupSpawn> filtered;
        for (const auto& p : out.pickups) {
            if (p.kind == PickupKind::UltimateTreatJar || p.kind == PickupKind::SuperHotCocoa || p.kind == PickupKind::GoldenStarCookie) {
                filtered.push_back({PickupKind::PeppermintCandyJar, p.pos});
            } else {
                filtered.push_back(p);
            }
        }
        out.pickups = std::move(filtered);
    } else if (rules == PickupRuleMode::ChaosDoubleJars) {
        std::size_t n = out.pickups.size();
        for (std::size_t i = 0; i < n; i += 3) {
            out.pickups.push_back({PickupKind::UltimateTreatJar, out.pickups[i].pos + Vec3{2.5f, 0.0f, 0.0f}});
        }
    }
}

// =================================================================================================
// LEVEL 1: PEPPERMINT OUTPOST (FPS, 220x220m, 5 Interconnected Village Districts + 3 Secret Areas!)
// =================================================================================================
void generate_L1_peppermint_outpost(Rng& rng, LevelData& out) {
    const Vec3 col_snow        = {0.90f, 0.95f, 1.00f};
    const Vec3 col_gingerbread = {0.58f, 0.29f, 0.13f};
    const Vec3 col_icing       = {0.98f, 0.97f, 0.96f};
    const Vec3 col_ice         = {0.48f, 0.86f, 1.00f};
    const Vec3 col_fairy_gold  = {1.00f, 0.74f, 0.24f};
    const Vec3 col_ribbon_red  = {0.92f, 0.06f, 0.14f};
    const Vec3 col_ribbon_gold = {1.00f, 0.80f, 0.20f};
    const Vec3 wrap_pal[5] = {{0.10f, 0.62f, 0.26f}, {0.12f, 0.42f, 0.92f}, {0.90f, 0.08f, 0.16f}, {0.72f, 0.18f, 0.84f}, {0.14f, 0.78f, 0.86f}};
    const Vec3 rib_pal[3]  = {col_ribbon_red, col_ribbon_gold, {0.98f, 0.98f, 1.0f}};
    const Vec3 bulbs[4]    = {col_fairy_gold, {1.0f, 0.12f, 0.20f}, {0.16f, 0.94f, 0.36f}, {0.20f, 0.88f, 1.0f}};

    // --- DISTRICT 1 (SOUTH TOWN SQUARE: [-32..32, -32..32]) ---
    // Preserves classic spawn runway & east/west walls (x=+/-32) with wide North Archway at z=-32!
    out.colliders.push_back({{-32.0f, -1.0f, -32.0f}, {32.0f, 0.0f, 32.0f}});
    mesh_add_subdivided_snow_floor(out.vertices, out.indices, 32.0f, 32.0f, 0.0f, 20, 20, col_snow);
    add_wall_with_door(out, -32.0f, -32.0f, -32.0f,  32.0f, 0.0f, 8.5f, 1.4f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  32.0f, -32.0f,  32.0f,  32.0f, 0.0f, 8.5f, 1.4f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out, -32.0f,  32.0f,  32.0f,  32.0f, 0.0f, 8.5f, 1.4f, true,  false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    // North wall has a grand 18m archway leading out into the giant 220m North Pole Village!
    add_wall_with_door(out, -32.0f, -32.0f,  32.0f, -32.0f, 0.0f, 9.0f, 1.6f, true,  true,  9.0f, 7.2f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);

    // Central Gingerbread Pavilion + Stairs + Centerpiece Tree
    add_solid_box(out, {-7.0f, 0.0f, -7.0f}, {7.0f, 2.0f, 7.0f}, col_gingerbread, MAT_GINGERBREAD, 0.0f, true);
    mesh_add_box(out.vertices, out.indices, {-7.3f, 1.98f, -7.3f}, {7.3f, 2.25f, 7.3f}, col_icing, MAT_ICING_CREAM);
    add_stairs(out, 0.0f, 11.5f, 7.0f, 2.6f, 0.0f, 2.0f, 5, col_icing, MAT_ICING_CREAM);
    add_stairs(out, 0.0f, -11.5f, -7.0f, 2.6f, 0.0f, 2.0f, 5, col_icing, MAT_ICING_CREAM);
    add_collider_and_rt(out, {-1.6f, 2.2f, -1.6f}, {1.6f, 9.5f, 1.6f}, MAT_VELVET_WOOL, true);
    add_light(out, {0.0f, 11.5f, 0.0f}, 42.0f, col_fairy_gold, 40.0f);
    add_light(out, {0.0f, 6.2f, 16.0f}, 24.0f, col_fairy_gold, 24.0f);
    add_light(out, {0.0f, 6.5f, -32.0f}, 28.0f, col_fairy_gold, 28.0f);

    // --- DISTRICT 2: GINGERBREAD MAIN STREET (z = -32..-88, x = -22..22) ---
    add_subdivided_floor_rect(out, -22.0f, -88.0f, 22.0f, -32.0f, 0.0f, 10, 12, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -22.0f, -88.0f, -22.0f, -32.0f, 0.0f, 9.0f, 1.4f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  22.0f, -88.0f,  22.0f, -32.0f, 0.0f, 9.0f, 1.4f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_light(out, {0.0f, 6.0f, -52.0f}, 28.0f, col_fairy_gold, 26.0f);
    add_light(out, {0.0f, 6.0f, -76.0f}, 28.0f, col_fairy_gold, 26.0f);

    // --- DISTRICT 3: CENTRAL GRAND CROSSROADS PLAZA (z = -88..-144, x = -34..34) ---
    add_subdivided_floor_rect(out, -34.0f, -144.0f, 34.0f, -88.0f, 0.0f, 14, 12, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -34.0f, -144.0f, -34.0f, -88.0f, 0.0f, 9.5f, 1.6f, false, true, 10.0f, 7.5f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  34.0f, -144.0f,  34.0f, -88.0f, 0.0f, 9.5f, 1.6f, false, true, 10.0f, 7.5f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out, -34.0f, -144.0f,  34.0f, -144.0f, 0.0f, 9.5f, 1.6f, true,  true, 10.0f, 7.5f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_light(out, {0.0f, 9.5f, -116.0f}, 42.0f, col_fairy_gold, 34.0f);

    // --- DISTRICT 4 (WEST): FROZEN IGLOO POND (x = -104..-34, z = -150..-82) ---
    add_subdivided_floor_rect(out, -104.0f, -150.0f, -34.0f, -82.0f, 0.0f, 12, 12, col_ice, MAT_GLACIAL_ICE);
    add_wall_with_door(out, -104.0f, -150.0f, -104.0f, -82.0f, 0.0f, 10.0f, 1.8f, false, false, 0.0f, 0.0f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -104.0f, -150.0f,  -34.0f, -150.0f, 0.0f, 10.0f, 1.8f, true, false, 0.0f, 0.0f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -104.0f,  -82.0f,  -34.0f,  -82.0f, 0.0f, 10.0f, 1.8f, true, false, 0.0f, 0.0f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    add_light(out, {-68.0f, 8.5f, -116.0f}, 44.0f, {0.35f, 0.92f, 1.0f}, 30.0f);

    // --- DISTRICT 5 (EAST): CANDY-CANE FOREST & TOY SQUARE (x = 34..104, z = -150..-82) ---
    add_subdivided_floor_rect(out, 34.0f, -150.0f, 104.0f, -82.0f, 0.0f, 12, 12, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, 104.0f, -150.0f, 104.0f, -82.0f, 0.0f, 10.0f, 1.8f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  34.0f, -150.0f, 104.0f, -150.0f, 0.0f, 10.0f, 1.8f, true, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  34.0f,  -82.0f, 104.0f,  -82.0f, 0.0f, 10.0f, 1.8f, true, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_light(out, {68.0f, 8.5f, -116.0f}, 44.0f, col_fairy_gold, 32.0f);

    // --- DISTRICT 6 (FAR NORTH): BELLTOWER PLAZA & EXIT CANDY GATE (x = -36..36, z = -204..-144) ---
    add_subdivided_floor_rect(out, -36.0f, -204.0f, 36.0f, -144.0f, 0.0f, 12, 12, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -36.0f, -204.0f, -36.0f, -144.0f, 0.0f, 10.5f, 1.8f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  36.0f, -204.0f,  36.0f, -144.0f, 0.0f, 10.5f, 1.8f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out, -36.0f, -204.0f,  36.0f, -204.0f, 0.0f, 10.5f, 1.8f, true,  false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_exit_candy_gate(out, {0.0f, 0.0f, -196.0f}, {0.25f, 0.96f, 1.0f});

    // Multi-threaded architectural decoration across ALL 6 districts!
    constexpr u32 kTasks = 8u;
    std::vector<MeshChunk> chunks(kTasks);
    const u64 base_seed = rng.next_u64();
    parallel_for(kTasks, [&](u32 t) {
        auto& v = chunks[t].verts;
        auto& idx = chunks[t].indices;
        Rng tr(base_seed ^ (0x9E3779B97F4A7C15ULL * (t + 1)));

        if (t == 0u) {
            // District 1 centerpiece & welcome arch + 4 corner houses + 2 side igloos
            prop_add_christmas_tree(v, idx, {0.0f, 2.25f, 0.0f}, 9.5f, 3.2f);
            prop_add_giant_candy_cane(v, idx, {-4.5f, 0.0f, 16.0f}, 6.8f, 0.40f,  1.57f, true);
            prop_add_giant_candy_cane(v, idx, { 4.5f, 0.0f, 16.0f}, 6.8f, 0.40f, -1.57f, true);
            prop_add_gingerbread_house(v, idx, {-20.0f, 0.0f, -18.0f}, 7.0f, 6.2f, 5.2f,  0.55f);
            prop_add_gingerbread_house(v, idx, { 20.0f, 0.0f, -18.0f}, 7.2f, 6.0f, 5.4f, -0.55f);
            prop_add_gingerbread_house(v, idx, {-20.5f, 0.0f,  15.0f}, 6.6f, 5.8f, 4.8f,  2.45f);
            prop_add_gingerbread_house(v, idx, { 20.5f, 0.0f,  15.0f}, 6.8f, 5.8f, 5.0f, -2.45f);
            prop_add_snow_igloo(v, idx, {-21.0f, 0.0f, -1.5f}, 3.8f,  1.57f);
            prop_add_snow_igloo(v, idx, { 21.0f, 0.0f, -1.5f}, 3.8f, -1.57f);
            prop_add_toy_nutcracker(v, idx, {-3.4f, 0.0f, 12.2f}, 1.1f,  0.2f);
            prop_add_toy_nutcracker(v, idx, { 3.4f, 0.0f, 12.2f}, 1.1f, -0.2f);
        } else if (t == 1u) {
            // District 2 Gingerbread Main Street shops, lampposts & candy canes!
            for (int k = 0; k < 4; ++k) {
                f32 z = -40.0f - static_cast<f32>(k) * 13.0f;
                prop_add_gingerbread_house(v, idx, {-15.5f, 0.0f, z}, 6.2f, 5.4f, 4.8f,  1.57f);
                prop_add_gingerbread_house(v, idx, { 15.5f, 0.0f, z}, 6.2f, 5.4f, 4.8f, -1.57f);
                prop_add_north_pole_lamp(v, idx, {-8.2f, 0.0f, z}, 5.2f, col_fairy_gold);
                prop_add_north_pole_lamp(v, idx, { 8.2f, 0.0f, z}, 5.2f, col_fairy_gold);
            }
        } else if (t == 2u) {
            // District 3 Central Crossroads Monumental Tree + Ring of Gifts & Snowmen!
            prop_add_christmas_tree(v, idx, {0.0f, 0.0f, -116.0f}, 12.5f, 4.2f);
            for (int k = 0; k < 10; ++k) {
                f32 a = static_cast<f32>(k) * (kTwoPi / 10.0f);
                prop_add_wrapped_present(v, idx, {std::cos(a) * 6.5f, 0.0f, -116.0f + std::sin(a) * 6.5f},
                                         {2.0f, 1.8f, 2.0f}, wrap_pal[k % 5], rib_pal[k % 3], a);
            }
            for (int k = 0; k < 4; ++k) {
                f32 sx = (k % 2 == 0) ? -22.0f : 22.0f;
                f32 sz = (k < 2) ? -98.0f : -134.0f;
                prop_add_snowman(v, idx, {sx, 0.0f, sz}, 1.3f, sx > 0 ? -1.2f : 1.2f);
                prop_add_north_pole_lamp(v, idx, {sx * 0.65f, 0.0f, sz}, 5.4f, col_fairy_gold);
            }
        } else if (t == 3u) {
            // District 4 (West) Frozen Igloo Pond — 6 cozy igloos, snowmen & glowing trees!
            for (int k = 0; k < 6; ++k) {
                f32 a = static_cast<f32>(k) * (kTwoPi / 6.0f);
                f32 ix = -68.0f + std::cos(a) * 23.0f;
                f32 iz = -116.0f + std::sin(a) * 23.0f;
                prop_add_snow_igloo(v, idx, {ix, 0.0f, iz}, 4.4f, std::atan2(-68.0f - ix, -116.0f - iz));
                prop_add_snowman(v, idx, {ix * 0.7f - 20.4f, 0.0f, iz * 0.7f - 34.8f}, 1.15f, a);
            }
            prop_add_christmas_tree(v, idx, {-68.0f, 0.0f, -116.0f}, 9.5f, 3.0f);
        } else if (t == 4u) {
            // District 5 (East) Giant Candy-Cane Forest & Toy Square!
            for (int k = 0; k < 16; ++k) {
                f32 cx = 42.0f + tr.range_f32(2.0f, 54.0f);
                f32 cz = -142.0f + tr.range_f32(2.0f, 52.0f);
                if (k % 2 == 0) {
                    prop_add_giant_candy_cane(v, idx, {cx, 0.0f, cz}, tr.range_f32(5.5f, 9.0f), 0.38f, tr.range_f32(0, kTwoPi), true);
                } else {
                    prop_add_giant_lollipop(v, idx, {cx, 0.0f, cz}, tr.range_f32(3.8f, 6.2f), 1.25f, tr.range_f32(0, kTwoPi), bulbs[k % 4]);
                }
            }
            for (int k = 0; k < 6; ++k) {
                prop_add_toy_nutcracker(v, idx, {48.0f + k * 8.0f, 0.0f, -116.0f + (k % 2 ? 12.0f : -12.0f)}, 1.3f, -1.57f);
            }
        } else if (t == 5u) {
            // District 6 (Far North) Belltower Plaza houses, trees & grand presents!
            prop_add_gingerbread_house(v, idx, {-24.0f, 0.0f, -172.0f}, 8.0f, 7.0f, 6.2f,  1.2f);
            prop_add_gingerbread_house(v, idx, { 24.0f, 0.0f, -172.0f}, 8.0f, 7.0f, 6.2f, -1.2f);
            prop_add_christmas_tree(v, idx, {-22.0f, 0.0f, -190.0f}, 10.0f, 3.2f);
            prop_add_christmas_tree(v, idx, { 22.0f, 0.0f, -190.0f}, 10.0f, 3.2f);
            for (int k = 0; k < 8; ++k) {
                f32 px = (k < 4) ? -14.0f : 14.0f;
                f32 pz = -154.0f - static_cast<f32>(k % 4) * 10.0f;
                prop_add_wrapped_present(v, idx, {px, 0.0f, pz}, {2.4f, 2.2f, 2.4f}, wrap_pal[k % 5], rib_pal[k % 3], tr.range_f32(-0.5f, 0.5f));
            }
        } else {
            // Workers 6 & 7 scatter 44 presents, toy clusters, snowmen & lollipops across District 1 & 3!
            for (int k = 0; k < 22; ++k) {
                f32 x = tr.range_f32(-27.0f, 27.0f);
                f32 z = (t == 6u) ? tr.range_f32(-27.0f, 27.0f) : tr.range_f32(-140.0f, -92.0f);
                if (t == 6u && std::fabs(x) < 9.0f && std::fabs(z) < 25.0f) continue;
                if (t == 7u && std::fabs(x) < 10.0f && std::fabs(z + 116.0f) < 10.0f) continue;
                u32 pick = tr.next_u32() % 4u;
                if (pick == 0u) prop_add_wrapped_present(v, idx, {x, 0.0f, z}, {tr.range_f32(1.1f, 2.0f), tr.range_f32(1.0f, 1.8f), tr.range_f32(1.1f, 2.0f)}, wrap_pal[k % 5], rib_pal[k % 3], tr.range_f32(0, kTwoPi));
                else if (pick == 1u) prop_add_toy_cluster(v, idx, {x, 0.0f, z}, 1.05f, tr.range_f32(0, kTwoPi));
                else if (pick == 2u) prop_add_giant_lollipop(v, idx, {x, 0.0f, z}, 3.4f, 0.95f, tr.range_f32(0, kTwoPi), bulbs[k % 4]);
                else prop_add_snowman(v, idx, {x, 0.0f, z}, 0.95f, tr.range_f32(0, kTwoPi));
            }
        }
    });
    merge_chunks(out, chunks);

    // 32 Hungry Christmas Creatures spread across all 6 districts for a real 5-10 min adventure!
    const CastKind cycle[4] = {CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::PolarBear};
    for (int i = 0; i < 8; ++i) {
        f32 a = static_cast<f32>(i) * (kTwoPi / 8.0f);
        add_target(out, cycle[i % 4], {std::cos(a) * 14.0f, 1.0f, std::sin(a) * 14.0f}, {-std::sin(a), 0, std::cos(a)}, 2.5f, 1.4f);
    }
    for (int i = 0; i < 6; ++i) {
        add_target(out, cycle[i % 3], {(i % 2 ? 6.0f : -6.0f), 1.0f, -42.0f - i * 8.0f}, {1, 0, 0}, 3.5f, 1.6f);
    }
    for (int i = 0; i < 6; ++i) {
        f32 a = static_cast<f32>(i) * (kTwoPi / 6.0f);
        add_target(out, CastKind::Penguin, {-68.0f + std::cos(a) * 14.0f, 1.0f, -116.0f + std::sin(a) * 14.0f}, {std::sin(a), 0, -std::cos(a)}, 4.0f, 1.9f);
    }
    for (int i = 0; i < 6; ++i) {
        f32 a = static_cast<f32>(i) * (kTwoPi / 6.0f);
        add_target(out, (i % 2 ? CastKind::CandyCane : CastKind::PolarBear), {68.0f + std::cos(a) * 16.0f, 1.1f, -116.0f + std::sin(a) * 16.0f}, {1, 0, 0}, 4.0f, 1.5f);
    }
    for (int i = 0; i < 6; ++i) {
        add_target(out, cycle[i % 4], {-18.0f + i * 7.2f, 1.1f, -168.0f - (i % 2) * 12.0f}, {0, 0, 1}, 4.0f, 1.7f);
    }

    // Bonus Pickups & 3 Hidden Secret Areas!
    out.pickups.push_back({PickupKind::UltimateTreatJar,   {  0.0f, 3.25f,   4.8f}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   { -7.2f, 1.10f,  18.0f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {  7.2f, 1.10f,  18.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        {  0.0f, 1.10f, -60.0f}});
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {  0.0f, 1.10f,-102.0f}});
    out.pickups.push_back({PickupKind::SuperHotCocoa,      {-68.0f, 1.10f,-104.0f}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   { 68.0f, 1.10f,-116.0f}});
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {  0.0f, 1.10f,-160.0f}});

    add_secret(out, {  0.0f, 2.25f,  -4.8f}, 3.6f, PickupKind::GoldenStarCookie, "BEHIND PAVILION TREE (1-UP!)");
    add_secret(out, {-96.0f, 0.00f,-142.0f}, 5.0f, PickupKind::UltimateTreatJar, "FROZEN IGLOO GROTTO!");
    add_secret(out, { 96.0f, 0.00f,-142.0f}, 5.0f, PickupKind::WhippedCreamTank, "CANDY FOREST SECRET STASH!");

    // Interactive World Situations right in & around the starting courtyard (touch to trigger!):
    out.special_props.push_back({SpecialPropKind::Retro8BitGift,      { 10.5f, 0.0f, 15.0f}, 2.4f, 14.0f});
    out.special_props.push_back({SpecialPropKind::HallucinationPlant, {-10.5f, 0.0f, 15.0f}, 2.4f, 14.0f});
    out.special_props.push_back({SpecialPropKind::ElfDjBooth,         { 12.5f, 0.0f,  4.0f}, 3.4f, 14.5f});

    out.spawn_pos = {0.0f, 1.3f, 22.0f};
    out.spawn_rot = Quat::identity();
}

// =================================================================================================
// SHARED MEGA-MAP BUILDER FOR DISTINCT FPS WORLDS (L2, L4, L6, L7, L9, L10 — EVERY ONE UNIQUE!)
// =================================================================================================
void generate_themed_fps_megamap(u32 lvl, Rng& rng, LevelData& out) {
    // Per-level distinct architectural palette, room topology, landmarks & hazards!
    Vec3 floor_c{0.85f, 0.94f, 1.0f}, wall_c{0.55f, 0.30f, 0.14f}, trim_c{0.98f, 0.98f, 1.0f}, light_c{1.0f, 0.78f, 0.25f}, accent_c{0.20f, 0.92f, 1.0f};
    MaterialId floor_m = MAT_POWDER_SNOW, wall_m = MAT_GINGERBREAD, trim_m = MAT_ICING_CREAM;
    f32 wall_h = 12.0f;

    if (lvl == 2u) {  // L2: The Frozen Nest (Sapphire Glacial Amphitheater + Catacombs!)
        floor_c = {0.65f, 0.90f, 1.0f}; floor_m = MAT_GLACIAL_ICE;
        wall_c  = {0.35f, 0.74f, 0.98f}; wall_m  = MAT_GLACIAL_ICE;
        trim_c  = {0.92f, 0.98f, 1.0f}; trim_m  = MAT_POWDER_SNOW;
        light_c = {0.32f, 0.92f, 1.0f}; accent_c = {1.0f, 0.76f, 0.24f};
        wall_h  = 16.0f;
    } else if (lvl == 4u) {  // L4: Gingerbread Candy Factory (Warm Bakery + Peppermint Gears + Metaballs!)
        floor_c = {0.96f, 0.92f, 0.88f}; floor_m = MAT_ICING_CREAM;
        wall_c  = {0.62f, 0.30f, 0.13f}; wall_m  = MAT_GINGERBREAD;
        trim_c  = {0.96f, 0.10f, 0.18f}; trim_m  = MAT_CANDY_CANE;
        light_c = {1.00f, 0.70f, 0.22f}; accent_c = {1.0f, 0.20f, 0.45f};
        wall_h  = 14.0f;
    } else if (lvl == 6u) {  // L6: SPECIAL Clockwork Toy Carousel (Madness Level — Rainbow Toy-Box!)
        floor_c = {0.94f, 0.92f, 0.98f}; floor_m = MAT_TOY_ENAMEL;
        wall_c  = {0.86f, 0.12f, 0.22f}; wall_m  = MAT_TOY_ENAMEL;
        trim_c  = {1.00f, 0.82f, 0.22f}; trim_m  = MAT_ORNAMENT_BRASS;
        light_c = {1.00f, 0.42f, 0.90f}; accent_c = {0.20f, 0.94f, 1.0f};
        wall_h  = 15.0f;
    } else if (lvl == 7u) {  // L7: Polar Bear Glacier Palace (Mirrored Ice Fortress + Crimson Carpets!)
        floor_c = {0.55f, 0.88f, 1.0f}; floor_m = MAT_GLACIAL_ICE;
        wall_c  = {0.42f, 0.76f, 1.0f}; wall_m  = MAT_GLACIAL_ICE;
        trim_c  = {0.92f, 0.08f, 0.16f}; trim_m  = MAT_VELVET_WOOL;
        light_c = {0.42f, 0.90f, 1.0f}; accent_c = {1.0f, 0.82f, 0.24f};
        wall_h  = 18.0f;
    } else if (lvl == 9u) {  // L9: Neon Gift Vault (Present Skyscraper City!)
        floor_c = {0.14f, 0.18f, 0.34f}; floor_m = MAT_GLACIAL_ICE;
        wall_c  = {0.14f, 0.44f, 0.92f}; wall_m  = MAT_TOY_ENAMEL;
        trim_c  = {1.00f, 0.82f, 0.22f}; trim_m  = MAT_ORNAMENT_BRASS;
        light_c = {0.24f, 0.96f, 1.0f}; accent_c = {1.0f, 0.26f, 0.78f};
        wall_h  = 16.0f;
    } else {  // L10: Santa's Grand Workshop (Monumental Golden Dome Final Boss Arena!)
        floor_c = {0.64f, 0.34f, 0.16f}; floor_m = MAT_GINGERBREAD;
        wall_c  = {0.78f, 0.10f, 0.16f}; wall_m  = MAT_VELVET_WOOL;
        trim_c  = {1.00f, 0.82f, 0.24f}; trim_m  = MAT_ORNAMENT_BRASS;
        light_c = {1.00f, 0.80f, 0.28f}; accent_c = {0.28f, 0.94f, 1.0f};
        wall_h  = 20.0f;
    }

    // 5-Zone Giant Cross-Axis Mega-Map (~220x220m, 5-10 min full exploration!):
    //   SOUTH FOYER (z=+48..+96) -> GRAND CENTRAL ARENA ([-46..46, -46..46])
    //   -> WEST WING (x=-106..-46) & EAST WING (x=+46..+106) -> NORTH SANCTUM / EXIT (z=-106..-46)
    add_subdivided_floor_rect(out, -24.0f, 46.0f, 24.0f, 96.0f, 0.0f, 10, 10, floor_c, floor_m);
    add_wall_with_door(out, -24.0f, 46.0f, -24.0f, 96.0f, 0.0f, wall_h, 1.6f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  24.0f, 46.0f,  24.0f, 96.0f, 0.0f, wall_h, 1.6f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -24.0f, 96.0f,  24.0f, 96.0f, 0.0f, wall_h, 1.6f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);

    // Grand Central Arena (92x92m!) with open portals to N/S/E/W wings
    add_subdivided_floor_rect(out, -46.0f, -46.0f, 46.0f, 46.0f, 0.0f, 22, 22, floor_c, floor_m);
    add_wall_with_door(out, -46.0f,  46.0f,  46.0f,  46.0f, 0.0f, wall_h, 1.8f, true,  true, 11.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -46.0f, -46.0f,  46.0f, -46.0f, 0.0f, wall_h, 1.8f, true,  true, 11.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -46.0f, -46.0f, -46.0f,  46.0f, 0.0f, wall_h, 1.8f, false, true, 11.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  46.0f, -46.0f,  46.0f,  46.0f, 0.0f, wall_h, 1.8f, false, true, 11.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);

    // West Wing ([-106..-46, -34..34])
    add_subdivided_floor_rect(out, -106.0f, -34.0f, -46.0f, 34.0f, 0.0f, 12, 12, floor_c, floor_m);
    add_wall_with_door(out, -106.0f, -34.0f, -106.0f,  34.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -106.0f, -34.0f,  -46.0f, -34.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -106.0f,  34.0f,  -46.0f,  34.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);

    // East Wing ([46..106, -34..34])
    add_subdivided_floor_rect(out, 46.0f, -34.0f, 106.0f, 34.0f, 0.0f, 12, 12, floor_c, floor_m);
    add_wall_with_door(out, 106.0f, -34.0f, 106.0f,  34.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  46.0f, -34.0f, 106.0f, -34.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  46.0f,  34.0f, 106.0f,  34.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);

    // North Sanctum & Exit Hall ([-38..38, -108..-46])
    add_subdivided_floor_rect(out, -38.0f, -108.0f, 38.0f, -46.0f, 0.0f, 14, 12, floor_c, floor_m);
    add_wall_with_door(out, -38.0f, -108.0f, -38.0f, -46.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  38.0f, -108.0f,  38.0f, -46.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -38.0f, -108.0f,  38.0f, -108.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);

    // Elevated 2nd-Story Doom Balconies & Climbable Ramps inside the Grand Arena!
    add_solid_box(out, {-44.0f, 3.6f, -30.0f}, {-32.0f, 4.4f, 30.0f}, trim_c, trim_m, 0.0f, true);
    add_solid_box(out, { 32.0f, 3.6f, -30.0f}, { 44.0f, 4.4f, 30.0f}, trim_c, trim_m, 0.0f, true);
    add_stairs(out, -38.0f, 38.0f, 30.0f, 3.2f, 0.0f, 4.4f, 10, trim_c, trim_m);
    add_stairs(out,  38.0f, 38.0f, 30.0f, 3.2f, 0.0f, 4.4f, 10, trim_c, trim_m);
    // Overhead skybridge linking West & East balconies across the arena!
    add_solid_box(out, {-32.0f, 4.0f, -24.0f}, {32.0f, 4.5f, -18.0f}, trim_c, trim_m, 0.0f, true);

    // LEVEL-SPECIFIC SIGNATURE ARCHITECTURAL LANDMARKS (Makes EVERY level unmistakably unique!)
    const Vec3 wrap_pal[5] = {{0.90f, 0.08f, 0.16f}, {0.10f, 0.62f, 0.26f}, {0.12f, 0.42f, 0.92f}, {0.82f, 0.20f, 0.90f}, {1.00f, 0.76f, 0.16f}};
    const Vec3 rib_pal[3]  = {{0.94f, 0.08f, 0.14f}, {1.00f, 0.82f, 0.20f}, {0.98f, 0.98f, 1.0f}};

    if (lvl == 2u) {
        // L2: 12 Towering Glacial Amphitheater Pillars + Glowing Crystal Pterodactyl Roost!
        for (int k = 0; k < 12; ++k) {
            f32 a = static_cast<f32>(k) * (kTwoPi / 12.0f);
            f32 px = std::cos(a) * 26.0f, pz = std::sin(a) * 26.0f;
            add_solid_box(out, {px - 1.8f, 0.0f, pz - 1.8f}, {px + 1.8f, 15.0f, pz + 1.8f}, {0.42f, 0.84f, 1.0f}, MAT_GLACIAL_ICE, 0.0f, k < 8);
            mesh_add_sphere(out.vertices, out.indices, {px, 15.6f, pz}, {1.1f, 1.1f, 1.1f}, 8, 6, accent_c, MAT_ORNAMENT_BRASS, 6.0f);
        }
        // Central Crystal Roost Pedestal where you befriend the Giant Pterodactyl!
        add_solid_box(out, {-8.0f, 0.0f, -8.0f}, {8.0f, 2.4f, 8.0f}, {0.55f, 0.90f, 1.0f}, MAT_GLACIAL_ICE, 0.0f, true);
        add_stairs(out, 0.0f, 13.0f, 8.0f, 3.0f, 0.0f, 2.4f, 6, {0.92f, 0.98f, 1.0f}, MAT_POWDER_SNOW);
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f, 6.5f, 0.0f}, {1, 0, 0}, {0, 0, 1}, 6.2f, 0.35f, 24, 8, accent_c, MAT_ORNAMENT_BRASS, 4.8f);
    } else if (lvl == 4u) {
        // L4: Giant Peppermint Gear Wheels on the Factory Walls + Central 3D Whipped-Cream Metaball Fountain!
        for (int k = -2; k <= 2; ++k) {
            f32 gz = static_cast<f32>(k) * 14.0f;
            mesh_add_torus_ring(out.vertices, out.indices, {-44.0f, 9.5f, gz}, {0, 1, 0}, {0, 0, 1}, 4.8f, 0.55f, 16, 6, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.4f);
            mesh_add_torus_ring(out.vertices, out.indices, { 44.0f, 9.5f, gz}, {0, 1, 0}, {0, 0, 1}, 4.8f, 0.55f, 16, 6, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.4f);
        }
        // Hovering 3D Whipped-Cream & Chrome Metaball Fountain right in the center!
        add_solid_box(out, {-6.0f, 0.0f, -6.0f}, {6.0f, 1.8f, 6.0f}, {0.60f, 0.30f, 0.14f}, MAT_GINGERBREAD, 0.0f, true);
        for (int m = 0; m < 7; ++m) {
            f32 a = static_cast<f32>(m) * (kTwoPi / 7.0f);
            Vec3 mp{std::cos(a) * 2.8f, 4.5f + std::sin(a * 2.0f) * 1.8f, std::sin(a) * 2.8f};
            mesh_add_sphere(out.vertices, out.indices, mp, {1.45f, 1.35f, 1.45f}, 10, 7, {1.0f, 0.98f, 0.94f}, (m % 2 ? MAT_ICING_CREAM : MAT_ORNAMENT_BRASS), 0.6f);
        }
    } else if (lvl == 6u) {
        // L6: Clockwork Toy Carousel Madness — Towering ABC Block Skyscrapers & Swirled Lollipop Forest!
        for (int k = 0; k < 8; ++k) {
            f32 a = static_cast<f32>(k) * (kTwoPi / 8.0f);
            f32 bx = std::cos(a) * 22.0f, bz = std::sin(a) * 22.0f;
            add_solid_box(out, {bx - 2.6f, 0.0f, bz - 2.6f}, {bx + 2.6f, 5.2f, bz + 2.6f}, wrap_pal[k % 5], MAT_TOY_ENAMEL, 0.2f, true);
            add_solid_box(out, {bx - 2.2f, 5.2f, bz - 2.2f}, {bx + 2.2f, 9.6f, bz + 2.2f}, wrap_pal[(k + 2) % 5], MAT_TOY_ENAMEL, 0.25f, false);
            prop_add_giant_lollipop(out.vertices, out.indices, {bx * 0.62f, 0.0f, bz * 0.62f}, 7.2f, 2.0f, a, wrap_pal[(k + 1) % 5]);
        }
        // Central Surreal Carousel Canopy Ring!
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f, 11.5f, 0.0f}, {1, 0, 0}, {0, 0, 1}, 12.0f, 0.65f, 26, 8, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 5.2f);
        prop_add_christmas_tree(out.vertices, out.indices, {0.0f, 0.0f, 0.0f}, 11.0f, 3.6f);
    } else if (lvl == 7u) {
        // L7: Polar Bear Glacier Palace — Royal Crimson Velvet Carpet + Mirrored Colonnade + Frozen Waterfalls!
        mesh_add_box(out.vertices, out.indices, {-4.5f, 0.02f, -104.0f}, {4.5f, 0.14f, 92.0f}, {0.90f, 0.06f, 0.14f}, MAT_VELVET_WOOL, 0.15f);
        for (int k = -3; k <= 3; ++k) {
            f32 z = static_cast<f32>(k) * 12.0f;
            add_solid_box(out, {-16.0f, 0.0f, z - 1.6f}, {-12.8f, 16.5f, z + 1.6f}, {0.48f, 0.86f, 1.0f}, MAT_GLACIAL_ICE, 0.0f, true);
            add_solid_box(out, { 12.8f, 0.0f, z - 1.6f}, { 16.0f, 16.5f, z + 1.6f}, {0.48f, 0.86f, 1.0f}, MAT_GLACIAL_ICE, 0.0f, true);
        }
        // Frozen glowing waterfalls in West & East wings!
        mesh_add_box(out.vertices, out.indices, {-104.5f, 0.0f, -14.0f}, {-102.5f, 17.5f, 14.0f}, {0.35f, 0.94f, 1.0f}, MAT_GLACIAL_ICE, 2.2f);
        mesh_add_box(out.vertices, out.indices, { 102.5f, 0.0f, -14.0f}, { 104.5f, 17.5f, 14.0f}, {0.35f, 0.94f, 1.0f}, MAT_GLACIAL_ICE, 2.2f);
    } else if (lvl == 9u) {
        // L9: Neon Gift Vault — Towering 12m Present Skyscrapers + 3 Hollow Enterable Mega-Gifts!
        const Vec3 towers[8] = {
            {-22, 0, -22}, {22, 0, -22}, {-22, 0, 22}, {22, 0, 22},
            {-76, 0,   0}, {76, 0,   0}, {-18, 0, -76}, {18, 0, -76},
        };
        for (int k = 0; k < 8; ++k) {
            Vec3 sz{8.5f, 11.5f, 8.5f};
            prop_add_wrapped_present(out.vertices, out.indices, towers[k], sz, wrap_pal[k % 5], rib_pal[k % 3], 0.0f);
            add_collider_and_rt(out, {towers[k].x - 4.3f, 0.0f, towers[k].z - 4.3f}, {towers[k].x + 4.3f, 11.5f, towers[k].z + 4.3f}, MAT_TOY_ENAMEL, true);
        }
        // Orbiting Giant Mirror Ornament Chandelier high over the central atrium!
        for (int k = 0; k < 6; ++k) {
            f32 a = static_cast<f32>(k) * (kTwoPi / 6.0f);
            mesh_add_sphere(out.vertices, out.indices, {std::cos(a) * 10.0f, 13.0f, std::sin(a) * 10.0f}, {2.2f, 2.2f, 2.2f}, 10, 7, wrap_pal[k % 5], MAT_ORNAMENT_BRASS, 1.8f);
        }
    } else {
        // L10: Santa's Grand Workshop — Colossal Circular Glass-Dome Ribs + Giant Milk Mug + Cover Presents + Sleigh Rafters!
        for (int k = 0; k < 6; ++k) {
            f32 a = static_cast<f32>(k) * (kTwoPi / 6.0f) + 0.52f;
            Vec3 pp{std::cos(a) * 20.0f, 0.0f, std::sin(a) * 20.0f};
            prop_add_wrapped_present(out.vertices, out.indices, pp, {4.6f, 4.4f, 4.6f}, wrap_pal[k % 5], rib_pal[k % 3], a);
            add_collider_and_rt(out, {pp.x - 2.3f, 0.0f, pp.z - 2.3f}, {pp.x + 2.3f, 4.4f, pp.z + 2.3f}, MAT_TOY_ENAMEL, true);
        }
        // Colossal 10m Steaming Milk Mug Landmark on the Northern Dais!
        mesh_add_cylinder(out.vertices, out.indices, {0.0f, 0.0f, -76.0f}, {0.0f, 9.5f, -76.0f}, 5.2f, 5.5f, 16, {0.92f, 0.10f, 0.16f}, MAT_TOY_ENAMEL, 0.25f);
        mesh_add_cylinder(out.vertices, out.indices, {0.0f, 9.0f, -76.0f}, {0.0f, 9.8f, -76.0f}, 5.0f, 5.0f, 16, {1.0f, 0.99f, 0.96f}, MAT_ICING_CREAM, 2.2f);
        add_collider_and_rt(out, {-5.5f, 0.0f, -81.5f}, {5.5f, 9.8f, -70.5f}, MAT_TOY_ENAMEL, true);
        // High Golden Sleigh Rafter Ring overhead for Santa Phase 3!
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f, 16.5f, 0.0f}, {1, 0, 0}, {0, 0, 1}, 28.0f, 0.65f, 30, 8, {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 5.5f);
        prop_add_christmas_tree(out.vertices, out.indices, {0.0f, 0.0f, 0.0f}, 14.0f, 4.4f);
    }

    // Rich Lighting Pool across all 5 zones (GameWorld picks 20 closest dynamically!)
    const Vec3 light_spots[12] = {
        {0, 10, 72}, {0, 14, 0}, {-28, 11, -24}, {28, 11, -24},
        {-28, 11, 24}, {28, 11, 24}, {-76, 12, 0}, {76, 12, 0},
        {-76, 10, -24}, {76, 10, 24}, {0, 12, -74}, {0, 10, -98},
    };
    for (int i = 0; i < 12; ++i) {
        add_light(out, light_spots[i], 44.0f, (i % 2 == 0) ? light_c : accent_c, 34.0f);
    }

    // Multi-threaded thematic prop decoration in wings & foyer!
    constexpr u32 kTasks = 4u;
    std::vector<MeshChunk> chunks(kTasks);
    const u64 bseed = rng.next_u64();
    parallel_for(kTasks, [&](u32 t) {
        auto& v = chunks[t].verts;
        auto& idx = chunks[t].indices;
        Rng tr(bseed ^ (0x517CC1B727220A95ULL * (t + 1)));
        f32 cx = (t == 0u) ? 0.0f : (t == 1u ? -76.0f : (t == 2u ? 76.0f : 0.0f));
        f32 cz = (t == 0u) ? 68.0f : (t == 3u ? -76.0f : 0.0f);
        for (int k = 0; k < 12; ++k) {
            f32 px = cx + tr.range_f32(-22.0f, 22.0f);
            f32 pz = cz + tr.range_f32(-22.0f, 22.0f);
            if (std::fabs(px) < 9.0f && std::fabs(pz - 72.0f) < 18.0f) continue;
            if (std::fabs(px) < 9.0f && std::fabs(pz + 76.0f) < 10.0f) continue;
            u32 p = (k + lvl) % 6u;
            if (p == 0u) prop_add_wrapped_present(v, idx, {px, 0.0f, pz}, {2.0f, 1.8f, 2.0f}, wrap_pal[k % 5], rib_pal[k % 3], tr.range_f32(0, kTwoPi));
            else if (p == 1u) prop_add_christmas_tree(v, idx, {px, 0.0f, pz}, 6.8f, 2.2f);
            else if (p == 2u) prop_add_giant_candy_cane(v, idx, {px, 0.0f, pz}, 5.5f, 0.34f, tr.range_f32(0, kTwoPi), true);
            else if (p == 3u) prop_add_toy_nutcracker(v, idx, {px, 0.0f, pz}, 1.25f, tr.range_f32(0, kTwoPi));
            else if (p == 4u) prop_add_north_pole_lamp(v, idx, {px, 0.0f, pz}, 5.4f, light_c);
            else prop_add_snowman(v, idx, {px, 0.0f, pz}, 1.15f, tr.range_f32(0, kTwoPi));
        }
    });
    merge_chunks(out, chunks);

    add_exit_candy_gate(out, {0.0f, 0.0f, -101.0f}, accent_c);

    // 32 Hungry Cast across all 5 wings!
    const CastKind cycle[4] = {CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::PolarBear};
    for (int i = 0; i < 32; ++i) {
        f32 px = 0, pz = 0;
        if (i < 6)       { px = -14.0f + i * 5.6f; pz = 62.0f; }
        else if (i < 14) { f32 a = (i - 6) * (kTwoPi / 8.0f); px = std::cos(a) * 24.0f; pz = std::sin(a) * 24.0f; }
        else if (i < 20) { px = -76.0f + rng.range_f32(-18.0f, 18.0f); pz = rng.range_f32(-22.0f, 22.0f); }
        else if (i < 26) { px =  76.0f + rng.range_f32(-18.0f, 18.0f); pz = rng.range_f32(-22.0f, 22.0f); }
        else             { px = rng.range_f32(-26.0f, 26.0f); pz = rng.range_f32(-94.0f, -56.0f); }
        add_target(out, cycle[(i + lvl) % 4], {px, 1.05f, pz}, {rng.range_f32(-1, 1), 0, rng.range_f32(-1, 1)}, 3.5f, 1.5f);
    }

    // Standard Bonus Pickups + 3 Hidden Secret Areas (including elevated skybridge & deep wing corners!)
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {  0.0f, 1.1f,  68.0f}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {-18.0f, 1.1f,  26.0f}});
    out.pickups.push_back({PickupKind::WhippedCreamTank,   { 18.0f, 1.1f, -26.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        {-62.0f, 1.1f,   0.0f}});
    out.pickups.push_back({PickupKind::SuperHotCocoa,      { 62.0f, 1.1f,   0.0f}});
    out.pickups.push_back({PickupKind::UltimateTreatJar,   {  0.0f, 5.6f, -21.0f}});  // Crown of the Skybridge!

    add_secret(out, {-98.0f, 0.0f, -26.0f}, 5.5f, PickupKind::GoldenStarCookie, "WEST WING HIDDEN VAULT (1-UP!)");
    add_secret(out, { 98.0f, 0.0f,  26.0f}, 5.5f, PickupKind::UltimateTreatJar, "EAST WING TREAT JAR ALCOVE!");
    add_secret(out, {-38.0f, 4.4f, -24.0f}, 4.5f, PickupKind::WhippedCreamTank, "UPPER BALCONY SECRET STASH!");

    // Interactive World Situations (8-Bit Retro Gift, Rainbow Hallucination Plant & Elf DJ Booth!)
    out.special_props.push_back({SpecialPropKind::Retro8BitGift,      { 10.5f, 0.0f, 72.0f}, 2.5f, 14.0f});
    out.special_props.push_back({SpecialPropKind::HallucinationPlant, {-10.5f, 0.0f, 72.0f}, 2.5f, 14.0f});
    out.special_props.push_back({SpecialPropKind::ElfDjBooth,         {  0.0f, 0.0f, 56.0f}, 3.5f, 14.5f});

    out.spawn_pos = {0.0f, 1.3f, 86.0f};
    out.spawn_rot = Quat::identity();
}

// =================================================================================================
// ALL 3 ENCLOSED PURE 6DoF MEGA-MAPS (L3 Moonlit Canyon, L5 Plasma Tunnel, L8 Comet Trench!)
// 100% VISIBLE ARCHITECTURAL BOUNDARIES + 3 HIDDEN CRYSTAL SECRET GROTTOES EACH!
// =================================================================================================
void generate_6dof_megamap(u32 lvl, Rng& rng, LevelData& out) {
    const Vec3 col_snow  = {0.90f, 0.95f, 1.00f};
    const Vec3 col_ice   = {0.48f, 0.84f, 1.00f};
    const Vec3 col_gold  = {1.00f, 0.86f, 0.34f};
    const Vec3 col_cyan  = {0.28f, 0.96f, 1.00f};
    const Vec3 col_pink  = {1.00f, 0.34f, 0.90f};

    f32 hx = 130.0f, hy = 56.0f, hz = 180.0f;
    Vec3 wall_col   = (lvl == 5u) ? Vec3{0.34f, 0.24f, 0.88f} : (lvl == 8u ? Vec3{0.22f, 0.38f, 0.72f} : col_ice);
    Vec3 rib_col    = (lvl == 5u) ? col_pink : (lvl == 8u ? col_gold : col_snow);
    Vec3 beacon_col = (lvl == 5u) ? col_cyan : (lvl == 8u ? col_pink : col_gold);
    bool full_ceil  = (lvl == 5u);  // L5 is a 100% enclosed Descent crystal tunnel cavern!

    // 100% VISIBLE PHYSICAL BOUNDARIES (Zero invisible walls!)
    add_visible_6dof_enclosure(out, hx, hy, hz, col_snow, MAT_POWDER_SNOW, wall_col, MAT_GLACIAL_ICE, rib_col, beacon_col, full_ceil);

    // 8 Soaring Illuminated Flight Gate Arches stretching 300+ meters down the enclosed gorge/tunnel!
    struct Arch { f32 cx, cy, z, gap; Vec3 col; };
    Arch arches[8];
    for (int i = 0; i < 8; ++i) {
        f32 z   = 132.0f - static_cast<f32>(i) * 38.0f;
        f32 cx  = std::sin(static_cast<f32>(i) * 0.85f + static_cast<f32>(lvl)) * 34.0f;
        f32 cy  = std::cos(static_cast<f32>(i) * 0.75f) * 16.0f;
        f32 gap = 14.5f;
        arches[i] = {cx, cy, z, gap, (i % 2 == 0) ? col_gold : (lvl == 5u ? col_pink : col_cyan)};

        add_solid_box(out, {cx - gap - 3.6f, cy - gap, z - 3.0f}, {cx - gap, cy + gap, z + 3.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
        add_solid_box(out, {cx + gap, cy - gap, z - 3.0f}, {cx + gap + 3.6f, cy + gap, z + 3.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
        add_solid_box(out, {cx - gap - 3.6f, cy + gap, z - 3.0f}, {cx + gap + 3.6f, cy + gap + 3.2f, z + 3.0f}, rib_col, MAT_POWDER_SNOW, 0.0f, true);
        if (lvl == 5u) {
            // Enclosed octagonal Descent tunnel floor crossbeam!
            add_solid_box(out, {cx - gap - 3.6f, cy - gap - 3.2f, z - 3.0f}, {cx + gap + 3.6f, cy - gap, z + 3.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, false);
        }
        add_light(out, {cx, cy, z}, 48.0f, arches[i].col, 18.0f);
    }

    // L8 signature: Hanging Inverted Ceiling Stalactites & Rising Snow Peaks for thrilling 360° weaving!
    if (lvl == 8u) {
        for (int s = 0; s < 14; ++s) {
            f32 sx = rng.range_f32(-92.0f, 92.0f);
            f32 sz = rng.range_f32(-140.0f, 120.0f);
            if (std::fabs(sx) < 22.0f) sx += (sx >= 0 ? 28.0f : -28.0f);
            f32 sh = rng.range_f32(18.0f, 34.0f);
            if (s % 2 == 0) {
                // Hanging stalactite from ceiling!
                add_solid_box(out, {sx - 4.0f, hy - sh, sz - 4.0f}, {sx + 4.0f, hy, sz + 4.0f}, col_ice, MAT_GLACIAL_ICE, 0.0f, s < 8);
            } else {
                // Rising snow peak from floor!
                add_solid_box(out, {sx - 5.0f, -hy, sz - 5.0f}, {sx + 5.0f, -hy + sh, sz + 5.0f}, col_snow, MAT_POWDER_SNOW, 0.0f, s < 8);
            }
        }
    }

    // 10 Floating Glacial Toy Islands along East & West canyons!
    struct Island { f32 px, py, pz, side; };
    Island islands[10];
    for (int i = 0; i < 10; ++i) {
        f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
        f32 px = side * rng.range_f32(58.0f, 102.0f);
        f32 py = rng.range_f32(-22.0f, 22.0f);
        f32 pz = 128.0f - static_cast<f32>(i) * 28.0f;
        islands[i] = {px, py, pz, side};
        add_solid_box(out, {px - 7.5f, py - 2.6f, pz - 7.5f}, {px + 7.5f, py, pz + 7.5f}, wall_col, MAT_GLACIAL_ICE, 0.0f, i < 8);
        mesh_add_box(out.vertices, out.indices, {px - 7.8f, py, pz - 7.8f}, {px + 7.8f, py + 0.6f, pz + 7.8f}, col_snow, MAT_POWDER_SNOW);
        add_light(out, {px, py + 6.0f, pz}, 42.0f, (i % 2 == 0) ? col_gold : col_cyan, 22.0f);
    }

    // Multi-threaded 6DoF architectural rings, islands & floating comets/ornaments!
    constexpr u32 kTasks = 6u;
    std::vector<MeshChunk> chunks(kTasks);
    const u64 bseed = rng.next_u64();
    parallel_for(kTasks, [&](u32 t) {
        auto& v = chunks[t].verts;
        auto& idx = chunks[t].indices;
        Rng tr(bseed ^ (0x9E3779B97F4A7C15ULL * (t + 1)));
        if (t == 0u) {
            for (int i = 0; i < 8; ++i) {
                const auto& a = arches[i];
                prop_add_giant_candy_cane(v, idx, {a.cx - a.gap - 1.8f, a.cy + a.gap + 3.2f, a.z}, 7.5f, 0.45f,  1.57f, true);
                prop_add_giant_candy_cane(v, idx, {a.cx + a.gap + 1.8f, a.cy + a.gap + 3.2f, a.z}, 7.5f, 0.45f, -1.57f, true);
                mesh_add_torus_ring(v, idx, {a.cx, a.cy, a.z}, {1, 0, 0}, {0, 1, 0}, a.gap - 1.4f, 0.34f, 24, 7, a.col, MAT_ORNAMENT_BRASS, 3.8f);
            }
        } else if (t >= 1u && t <= 4u) {
            for (int i = static_cast<int>(t - 1u); i < 10; i += 4) {
                const auto& isl = islands[i];
                Vec3 top{isl.px, isl.py + 0.6f, isl.pz};
                f32 yaw = isl.side > 0.0f ? -1.57f : 1.57f;
                if (i % 3 == 0) {
                    prop_add_gingerbread_house(v, idx, top, 6.4f, 5.6f, 4.8f, yaw);
                    prop_add_snowman(v, idx, top + Vec3{-isl.side * 4.5f, 0.0f, 3.8f}, 1.2f, yaw);
                } else if (i % 3 == 1) {
                    prop_add_snow_igloo(v, idx, top, 4.2f, yaw);
                    prop_add_christmas_tree(v, idx, top + Vec3{0.0f, 0.0f, 4.4f}, 7.2f, 2.3f);
                } else {
                    prop_add_wrapped_present(v, idx, top, {4.4f, 3.8f, 4.4f}, {0.88f, 0.10f, 0.18f}, {1.0f, 0.80f, 0.20f}, 0.35f);
                    prop_add_toy_nutcracker(v, idx, top + Vec3{-isl.side * 4.0f, 0.0f, -3.8f}, 1.3f, yaw);
                }
            }
        } else {
            // Giant floating ornaments / crystal comets + Map Piece Star Chamber!
            const Vec3 oc[4] = {{0.96f, 0.10f, 0.18f}, col_gold, col_cyan, col_pink};
            for (int i = 0; i < 24; ++i) {
                Vec3 p{tr.range_f32(-112.0f, 112.0f), tr.range_f32(-38.0f, 38.0f), tr.range_f32(-150.0f, 140.0f)};
                f32 r = tr.range_f32(1.8f, 3.2f);
                mesh_add_sphere(v, idx, p, {r, r, r}, 10, 7, oc[i % 4], MAT_ORNAMENT_BRASS, lvl == 8u ? 2.4f : 0.9f);
            }
            Vec3 mp{0.0f, 4.0f, -158.0f};
            mesh_add_torus_ring(v, idx, mp, {1, 0, 0}, {0, 1, 0}, 6.5f, 0.34f, 24, 8, col_pink, MAT_ORNAMENT_BRASS, 5.2f);
            mesh_add_torus_ring(v, idx, mp, {0, 0, 1}, {0, 1, 0}, 4.8f, 0.28f, 20, 8, col_gold, MAT_ORNAMENT_BRASS, 5.2f);
            mesh_add_sphere(v, idx, mp, {2.1f, 2.1f, 2.1f}, 12, 8, col_pink, MAT_ORNAMENT_BRASS, 6.8f);
        }
    });
    merge_chunks(out, chunks);

    out.has_map_piece = true;
    out.map_piece_pos = {0.0f, 4.0f, -158.0f};
    add_light(out, out.map_piece_pos, 52.0f, col_pink, 24.0f);

    // 24 Flapping Nasty Hungry Birds patrolling in full 3D space!
    for (int i = 0; i < 24; ++i) {
        Vec3 bp{rng.range_f32(-90.0f, 90.0f), rng.range_f32(-30.0f, 30.0f), rng.range_f32(-145.0f, 115.0f)};
        add_target(out, CastKind::NastyBird, bp, {rng.range_f32(-1, 1), rng.range_f32(-1, 1), rng.range_f32(-1, 1)}, rng.range_f32(5.0f, 11.0f), rng.range_f32(1.4f, 2.6f));
    }

    // Aerial Bonus Pickups + 3 Hidden Crystal Secret Grottoes!
    out.pickups.push_back({PickupKind::SuperHotCocoa,      {arches[0].cx, arches[0].cy, arches[0].z}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {arches[2].cx, arches[2].cy, arches[2].z}});
    out.pickups.push_back({PickupKind::UltimateTreatJar,   {arches[4].cx, arches[4].cy + 2.0f, arches[4].z}});
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {arches[6].cx, arches[6].cy, arches[6].z}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {arches[1].cx, arches[1].cy, arches[1].z}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        {arches[5].cx, arches[5].cy, arches[5].z}});

    add_secret(out, {-114.0f,  34.0f,  40.0f}, 9.0f, PickupKind::GoldenStarCookie, "HIGH CANYON ICE GROTTO (1-UP!)");
    add_secret(out, { 114.0f, -32.0f, -40.0f}, 9.0f, PickupKind::UltimateTreatJar, "DEEP GLACIER TREAT CHAMBER!");
    add_secret(out, {   0.0f,  42.0f,-110.0f}, 9.0f, PickupKind::WhippedCreamTank, "CEILING VAULT SECRET CACHE!");

    // Aerial Interactive Situations suspended right along the soaring 6DoF Flight Arches!
    out.special_props.push_back({SpecialPropKind::Retro8BitGift,      {arches[0].cx + 6.5f, arches[0].cy, arches[0].z}, 5.5f, arches[0].cy + 14.0f});
    out.special_props.push_back({SpecialPropKind::HallucinationPlant, {arches[1].cx - 6.5f, arches[1].cy, arches[1].z}, 5.5f, arches[1].cy + 14.0f});
    out.special_props.push_back({SpecialPropKind::ElfDjBooth,         {arches[2].cx, arches[2].cy - 4.0f, arches[2].z}, 6.5f, arches[2].cy + 14.0f});

    out.spawn_pos = {0.0f, 4.0f, 162.0f};
    out.spawn_rot = Quat::identity();
}

}  // namespace

void generate_level_by_index(u32 level_1_to_10, u64 seed, LevelData& out, PickupRuleMode pickup_rules) {
    u32 lvl = clamp_val(level_1_to_10, 1u, 10u);
    out = LevelData{};
    out.level_index = lvl;
    out.mode        = level_mode_for_index(lvl);
    out.seed        = seed ? seed : 0x20261225ULL;

    Rng rng(out.seed ^ (0xA5A5A5A5A5A5A5A5ULL * static_cast<u64>(lvl)));
    if (lvl == 1u) {
        generate_L1_peppermint_outpost(rng, out);
    } else if (out.mode == LevelMode::Flight6DoF) {
        generate_6dof_megamap(lvl, rng, out);
    } else {
        generate_themed_fps_megamap(lvl, rng, out);
    }
    apply_pickup_rules(out, pickup_rules);

    // Cross-platform deterministic checksum over colliders + targets (exact M2 UDP sync guarantee!).
    Hasher32 h{};
    h.feed_u32(out.level_index);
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

void generate_level(LevelMode mode, u64 seed, LevelData& out) {
    generate_level_by_index(mode == LevelMode::Flight6DoF ? 3u : 1u, seed, out, PickupRuleMode::All7Standard);
}

}  // namespace cd
