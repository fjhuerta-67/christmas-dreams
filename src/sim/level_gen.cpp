#include "sim/level_gen.h"

#include <cmath>
#include <cstdio>
#include "core/jobs.h"
#include "core/rng.h"

namespace cd {

namespace {

// Mega-map generous static limits: GameWorld dynamically selects the 20 closest lights
// and 24 closest RT occluders around the player every frame -> constant 120+ FPS at ANY map size!
constexpr u32 kMaxMapRtBoxes = 260;
constexpr u32 kMaxMapLights  = 144;

struct MeshChunk {
    std::vector<PbrVertex> verts;
    std::vector<u32>       indices;
    std::vector<Aabb>      colliders;
};

void merge_chunks(LevelData& out, const std::vector<MeshChunk>& chunks) {
    std::size_t extra_v = 0, extra_i = 0, extra_c = 0;
    for (const auto& c : chunks) {
        extra_v += c.verts.size();
        extra_i += c.indices.size();
        extra_c += c.colliders.size();
    }
    out.vertices.reserve(out.vertices.size() + extra_v);
    out.indices.reserve(out.indices.size() + extra_i);
    out.colliders.reserve(out.colliders.size() + extra_c);
    for (const auto& c : chunks) {
        u32 base = static_cast<u32>(out.vertices.size());
        out.vertices.insert(out.vertices.end(), c.verts.begin(), c.verts.end());
        for (u32 idx : c.indices) out.indices.push_back(base + idx);
        out.colliders.insert(out.colliders.end(), c.colliders.begin(), c.colliders.end());
    }
}

// Solid Prop Builders (ZERO walking through houses, igloos, trees, presents, candy canes, snowmen or lamps!)
void add_house_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                     const Vec3& base, f32 w, f32 d, f32 h, f32 yaw) {
    prop_add_gingerbread_house(v, idx, base, w, d, h, yaw);
    f32 c = std::fabs(std::cos(yaw)), s = std::fabs(std::sin(yaw));
    f32 ex = (w * 0.5f * c + d * 0.5f * s) * 0.94f;
    f32 ez = (w * 0.5f * s + d * 0.5f * c) * 0.94f;
    cols.push_back({{base.x - ex, base.y, base.z - ez}, {base.x + ex, base.y + h + 2.2f, base.z + ez}});
}

void add_igloo_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                     const Vec3& base, f32 r, f32 yaw) {
    prop_add_snow_igloo(v, idx, base, r, yaw);
    f32 hr = r * 0.86f;
    cols.push_back({{base.x - hr, base.y, base.z - hr}, {base.x + hr, base.y + r * 0.96f, base.z + hr}});
}

void add_tree_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                    const Vec3& base, f32 h, f32 r) {
    prop_add_christmas_tree(v, idx, base, h, r);
    f32 hr = r * 0.62f;
    cols.push_back({{base.x - hr, base.y, base.z - hr}, {base.x + hr, base.y + h, base.z + hr}});
}

void add_present_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                       const Vec3& base, const Vec3& sz, const Vec3& paper, const Vec3& rib, f32 yaw) {
    prop_add_wrapped_present(v, idx, base, sz, paper, rib, yaw);
    f32 c = std::fabs(std::cos(yaw)), s = std::fabs(std::sin(yaw));
    f32 ex = (sz.x * 0.5f * c + sz.z * 0.5f * s) * 0.96f;
    f32 ez = (sz.x * 0.5f * s + sz.z * 0.5f * c) * 0.96f;
    cols.push_back({{base.x - ex, base.y, base.z - ez}, {base.x + ex, base.y + sz.y, base.z + ez}});
}

void add_cane_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                    const Vec3& base, f32 h, f32 r, f32 yaw) {
    prop_add_giant_candy_cane(v, idx, base, h, r, yaw, true);
    f32 hr = max_val(r * 1.4f, 0.50f);
    cols.push_back({{base.x - hr, base.y, base.z - hr}, {base.x + hr, base.y + h, base.z + hr}});
}

void add_lollipop_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                        const Vec3& base, f32 h, f32 r, f32 yaw, const Vec3& col) {
    prop_add_giant_lollipop(v, idx, base, h, r, yaw, col);
    cols.push_back({{base.x - 0.55f, base.y, base.z - 0.55f}, {base.x + 0.55f, base.y + h, base.z + 0.55f}});
}

void add_snowman_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                       const Vec3& base, f32 sc, f32 yaw) {
    prop_add_snowman(v, idx, base, sc, yaw);
    f32 hr = 0.78f * sc;
    cols.push_back({{base.x - hr, base.y, base.z - hr}, {base.x + hr, base.y + 3.0f * sc, base.z + hr}});
}

void add_nutcracker_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                          const Vec3& base, f32 sc, f32 yaw) {
    prop_add_toy_nutcracker(v, idx, base, sc, yaw);
    f32 hr = 0.58f * sc;
    cols.push_back({{base.x - hr, base.y, base.z - hr}, {base.x + hr, base.y + 3.4f * sc, base.z + hr}});
}

void add_toys_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                    const Vec3& base, f32 sc, f32 yaw) {
    prop_add_toy_cluster(v, idx, base, sc, yaw);
    f32 hr = 1.45f * sc;
    cols.push_back({{base.x - hr, base.y, base.z - hr}, {base.x + hr, base.y + 2.4f * sc, base.z + hr}});
}

void add_lamp_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                    const Vec3& base, f32 h, const Vec3& col) {
    prop_add_north_pole_lamp(v, idx, base, h, col);
    cols.push_back({{base.x - 0.42f, base.y, base.z - 0.42f}, {base.x + 0.42f, base.y + h, base.z + 0.42f}});
}

// Waist-high (1.20m) solid tactical cover wrappers: standing (1.53m) peeks over, crouching (0.83m) hides safely!
void add_snowball_fort_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                             const Vec3& base, f32 width, f32 yaw) {
    prop_add_snowball_fort(v, idx, base, width, yaw);
    f32 c = std::fabs(std::cos(yaw)), s = std::fabs(std::sin(yaw));
    f32 ex = (width * 0.52f * c + 0.56f * s);
    f32 ez = (width * 0.52f * s + 0.56f * c);
    cols.push_back({{base.x - ex, base.y, base.z - ez}, {base.x + ex, base.y + 1.22f, base.z + ez}});
}

void add_barricade_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                         const Vec3& base, f32 yaw) {
    prop_add_gift_barricade(v, idx, base, yaw);
    f32 c = std::fabs(std::cos(yaw)), s = std::fabs(std::sin(yaw));
    f32 ex = (1.62f * c + 0.56f * s);
    f32 ez = (1.62f * s + 0.56f * c);
    cols.push_back({{base.x - ex, base.y, base.z - ez}, {base.x + ex, base.y + 1.20f, base.z + ez}});
}

void add_sleigh_solid(std::vector<PbrVertex>& v, std::vector<u32>& idx, std::vector<Aabb>& cols,
                      const Vec3& base, f32 yaw) {
    prop_add_parked_sleigh(v, idx, base, yaw);
    f32 c = std::fabs(std::cos(yaw)), s = std::fabs(std::sin(yaw));
    f32 ex = (1.60f * c + 0.68f * s);
    f32 ez = (1.60f * s + 0.68f * c);
    cols.push_back({{base.x - ex, base.y, base.z - ez}, {base.x + ex, base.y + 1.22f, base.z + ez}});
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
    // Overlap corners cleanly by half-thickness so adjacent walls NEVER leave diagonal corner slits!
    const f32 ht = thick * 0.5f;
    // Tall outer map boundary walls (>= 8m) also get an invisible sky-cap collider so Bubble Jetpack can't fly out of bounds!
    const bool sky_cap = (y1 - y0 >= 8.0f);
    auto add_cap = [&](const Vec3& mn, const Vec3& mx) {
        if (sky_cap) out.colliders.push_back({{mn.x, y1, mn.z}, {mx.x, y1 + 28.0f, mx.z}});
    };

    if (!has_door) {
        if (along_x) {
            Vec3 mn{x0 - ht, y0, z0 - ht}, mx{x1 + ht, y1, z0 + ht};
            add_solid_box(out, mn, mx, wall_col, wall_mat, 0.0f, true);
            add_cap(mn, mx);
            mesh_add_box(out.vertices, out.indices, {x0 - ht - 0.1f, y1, z0 - thick * 0.7f}, {x1 + ht + 0.1f, y1 + 0.55f, z0 + thick * 0.7f}, trim_col, trim_mat);
        } else {
            Vec3 mn{x0 - ht, y0, z0 - ht}, mx{x0 + ht, y1, z1 + ht};
            add_solid_box(out, mn, mx, wall_col, wall_mat, 0.0f, true);
            add_cap(mn, mx);
            mesh_add_box(out.vertices, out.indices, {x0 - thick * 0.7f, y1, z0 - ht - 0.1f}, {x0 + thick * 0.7f, y1 + 0.55f, z1 + ht + 0.1f}, trim_col, trim_mat);
        }
        return;
    }
    if (along_x) {
        f32 mid = (x0 + x1) * 0.5f;
        if (mid - door_half_w > x0 + 0.5f) {
            Vec3 mn{x0 - ht, y0, z0 - ht}, mx{mid - door_half_w, y1, z0 + ht};
            add_solid_box(out, mn, mx, wall_col, wall_mat, 0.0f, true);
            add_cap(mn, mx);
        }
        if (mid + door_half_w < x1 - 0.5f) {
            Vec3 mn{mid + door_half_w, y0, z0 - ht}, mx{x1 + ht, y1, z0 + ht};
            add_solid_box(out, mn, mx, wall_col, wall_mat, 0.0f, true);
            add_cap(mn, mx);
        }
        if (y1 > y0 + door_h + 0.4f) {
            Vec3 mn{mid - door_half_w, y0 + door_h, z0 - ht}, mx{mid + door_half_w, y1, z0 + ht};
            add_solid_box(out, mn, mx, trim_col, trim_mat, 0.0f, false);
            add_cap(mn, mx);
        }
        mesh_add_box(out.vertices, out.indices, {x0 - ht - 0.1f, y1, z0 - thick * 0.7f}, {x1 + ht + 0.1f, y1 + 0.55f, z0 + thick * 0.7f}, trim_col, trim_mat);
    } else {
        f32 mid = (z0 + z1) * 0.5f;
        if (mid - door_half_w > z0 + 0.5f) {
            Vec3 mn{x0 - ht, y0, z0 - ht}, mx{x0 + ht, y1, mid - door_half_w};
            add_solid_box(out, mn, mx, wall_col, wall_mat, 0.0f, true);
            add_cap(mn, mx);
        }
        if (mid + door_half_w < z1 - 0.5f) {
            Vec3 mn{x0 - ht, y0, mid + door_half_w}, mx{x0 + ht, y1, z1 + ht};
            add_solid_box(out, mn, mx, wall_col, wall_mat, 0.0f, true);
            add_cap(mn, mx);
        }
        if (y1 > y0 + door_h + 0.4f) {
            Vec3 mn{x0 - ht, y0 + door_h, mid - door_half_w}, mx{x0 + ht, y1, mid + door_half_w};
            add_solid_box(out, mn, mx, trim_col, trim_mat, 0.0f, false);
            add_cap(mn, mx);
        }
        mesh_add_box(out.vertices, out.indices, {x0 - thick * 0.7f, y1, z0 - ht - 0.1f}, {x0 + thick * 0.7f, y1 + 0.55f, z1 + ht + 0.1f}, trim_col, trim_mat);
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

void add_stairs_x(
    LevelData& out, f32 cz, f32 x_low, f32 x_high, f32 half_w,
    f32 y_low, f32 y_high, int steps, const Vec3& col, MaterialId mat) {
    f32 dx = (x_high - x_low) / static_cast<f32>(steps);
    for (int s = 0; s < steps; ++s) {
        f32 h  = y_low + (y_high - y_low) * (static_cast<f32>(s + 1) / static_cast<f32>(steps));
        f32 xa = x_low + dx * static_cast<f32>(s);
        f32 xb = xa + dx;
        add_solid_box(out, {min_val(xa, xb), y_low, cz - half_w}, {max_val(xa, xb), h, cz + half_w}, col, mat, 0.0f, false);
    }
}

// South Park 64 Style Rolling Stepped Snow-Hill / Glacial Ridge (smoothly walkable up/down at Doom speed!)
void add_snow_hill(
    LevelData& out, f32 cx, f32 cz, f32 rx, f32 rz, f32 base_y, f32 peak_h, int tiers,
    const Vec3& col, MaterialId mat) {
    for (int t = 0; t < tiers; ++t) {
        f32 f0 = static_cast<f32>(t) / static_cast<f32>(tiers);
        f32 f1 = static_cast<f32>(t + 1) / static_cast<f32>(tiers);
        f32 shrink = 1.0f - f0 * 0.62f;
        f32 y0 = base_y + f0 * peak_h;
        f32 y1 = base_y + f1 * peak_h;
        add_solid_box(out, {cx - rx * shrink, y0, cz - rz * shrink},
                      {cx + rx * shrink, y1, cz + rz * shrink}, col, mat, 0.0f, t == 0);
    }
}

// =================================================================================================
// ENTERABLE SNIPER HOUSES, HOLLOW IGLOOS, DOUBLE-DECKER CONNECTING TUNNELS & VILLAGE HOUSE MAZE!
// Every house/igloo has real open doorways, lit interiors with indoor crouch cover, walkable +4.6m
// sniper rooftops with 1.20m crouch parapets & chimneys, climbable exterior stairs & house tunnels!
// =================================================================================================
constexpr u8 kDoorSouth = 1u << 0;  // +Z
constexpr u8 kDoorNorth = 1u << 1;  // -Z
constexpr u8 kDoorWest  = 1u << 2;  // -X
constexpr u8 kDoorEast  = 1u << 3;  // +X

void add_enterable_sniper_house(
    LevelData& out,
    f32 cx, f32 cz, f32 base_y,
    f32 hw, f32 hd, f32 wall_h,
    u8 door_mask,
    int stair_side,  // 0=none, 1=East(+X), 2=West(-X), 3=South(+Z), 4=North(-Z)
    const Vec3& wall_c, MaterialId wall_m,
    const Vec3& trim_c, MaterialId trim_m,
    u8 bridge_mask = 0) {
    const f32 th     = 0.68f;
    const f32 dh_w   = min_val(1.65f, min_val(hw, hd) * 0.44f);
    const f32 door_h = min_val(3.20f, wall_h - 0.85f);

    // 4 Real Hollow Walls with roomy arched doorways (exact solid colliders — walk straight inside!)
    add_wall_with_door(out, cx - hw, cz + hd, cx + hw, cz + hd, base_y, base_y + wall_h, th, true,  (door_mask & kDoorSouth) != 0, dh_w, door_h, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, cx - hw, cz - hd, cx + hw, cz - hd, base_y, base_y + wall_h, th, true,  (door_mask & kDoorNorth) != 0, dh_w, door_h, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, cx - hw, cz - hd, cx - hw, cz + hd, base_y, base_y + wall_h, th, false, (door_mask & kDoorWest)  != 0, dh_w, door_h, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, cx + hw, cz - hd, cx + hw, cz + hd, base_y, base_y + wall_h, th, false, (door_mask & kDoorEast)  != 0, dh_w, door_h, wall_c, wall_m, trim_c, trim_m);

    // Piped Royal-Icing Corner Columns + Twinkling Eave Fairy Bulbs!
    const Vec3 bulbs[4] = {{1.0f, 0.80f, 0.22f}, {1.0f, 0.14f, 0.22f}, {0.16f, 0.94f, 0.38f}, {0.20f, 0.90f, 1.0f}};
    int bi = 0;
    for (f32 sx : {-1.0f, 1.0f}) {
        for (f32 sz : {-1.0f, 1.0f}) {
            Vec3 cp{cx + sx * hw, base_y, cz + sz * hd};
            mesh_add_cylinder(out.vertices, out.indices, cp, cp + Vec3{0.0f, wall_h + 0.55f, 0.0f}, 0.28f, 0.28f, 7, trim_c, trim_m);
            mesh_add_sphere(out.vertices, out.indices, cp + Vec3{0.0f, wall_h + 0.45f, 0.0f}, {0.24f, 0.24f, 0.24f}, 6, 4, bulbs[(bi++) % 4], MAT_ORNAMENT_BRASS, 7.2f);
        }
    }
    // Glowing warm festive window panels on solid non-door walls + crimson holly wreaths over doorways!
    auto decor_face = [&](bool is_door, const Vec3& p, const Vec3& r, const Vec3& b) {
        if (is_door) {
            mesh_add_torus_ring(out.vertices, out.indices, p + Vec3{0.0f, door_h + 0.45f, 0.0f} + b * 0.42f, r, {0, 1, 0}, 0.45f, 0.11f, 10, 4, {0.08f, 0.58f, 0.24f}, MAT_VELVET_WOOL, 0.2f);
            mesh_add_sphere(out.vertices, out.indices, p + Vec3{0.0f, door_h + 0.88f, 0.0f} + b * 0.48f, {0.18f, 0.12f, 0.10f}, 6, 4, {0.94f, 0.08f, 0.16f}, MAT_VELVET_WOOL, 0.5f);
        } else {
            Vec3 wc = p + Vec3{0.0f, wall_h * 0.54f, 0.0f} + b * 0.38f;
            mesh_add_oriented_box(out.vertices, out.indices, wc, r, {0, 1, 0}, b, {0.72f, 0.65f, 0.08f}, trim_c, trim_m);
            mesh_add_oriented_box(out.vertices, out.indices, wc + b * 0.04f, r, {0, 1, 0}, b, {0.56f, 0.50f, 0.06f}, {1.0f, 0.78f, 0.28f}, MAT_TOY_ENAMEL, 4.8f);
        }
    };
    decor_face((door_mask & kDoorSouth) != 0, {cx, base_y, cz + hd}, { 1, 0,  0}, { 0, 0,  1});
    decor_face((door_mask & kDoorNorth) != 0, {cx, base_y, cz - hd}, {-1, 0,  0}, { 0, 0, -1});
    decor_face((door_mask & kDoorEast)  != 0, {cx + hw, base_y, cz}, { 0, 0, -1}, { 1, 0,  0});
    decor_face((door_mask & kDoorWest)  != 0, {cx - hw, base_y, cz}, { 0, 0,  1}, {-1, 0,  0});

    // Cozy Illuminated Interior: warm floor rug, hanging golden lantern & waist-high indoor crouch cover crate!
    mesh_add_box(out.vertices, out.indices, {cx - hw + 0.5f, base_y + 0.02f, cz - hd + 0.5f},
                 {cx + hw - 0.5f, base_y + 0.09f, cz + hd - 0.5f}, {0.72f, 0.12f, 0.18f}, MAT_VELVET_WOOL);
    mesh_add_sphere(out.vertices, out.indices, {cx, base_y + wall_h - 0.35f, cz}, {0.32f, 0.32f, 0.32f}, 7, 5, {1.0f, 0.84f, 0.28f}, MAT_ORNAMENT_BRASS, 7.5f);
    add_light(out, {cx, base_y + wall_h - 0.6f, cz}, 24.0f, {1.0f, 0.78f, 0.28f}, 22.0f);
    // Indoor waist-high (1.15m) hiding counter tucked slightly off-center so you can crouch behind it inside!
    add_solid_box(out, {cx + hw * 0.22f, base_y, cz + hd * 0.22f}, {cx + hw * 0.68f, base_y + 1.15f, cz + hd * 0.58f},
                  {0.62f, 0.31f, 0.14f}, MAT_GINGERBREAD, 0.0f, false);

    // Solid Walkable Flat Sniper Rooftop Terrace (y = base_y + wall_h + 0.45m)!
    f32 roof_y0 = base_y + wall_h;
    f32 roof_y1 = roof_y0 + 0.45f;
    add_solid_box(out, {cx - hw - 0.35f, roof_y0, cz - hd - 0.35f}, {cx + hw + 0.35f, roof_y1, cz + hd + 0.35f}, trim_c, trim_m, 0.0f, true);

    // Waist-High (1.16m) Frosted Rooftop Sniper Parapets + Tall Gingerbread Chimney for Crouching & Sniping!
    const f32 ph = 1.16f;  // Standing eye (1.53m) snipes cleanly over; crouched eye (0.83m) hides safely!
    const f32 pt = 0.48f;
    if (stair_side != 3 && !(bridge_mask & kDoorSouth)) add_solid_box(out, {cx - hw * 0.78f, roof_y1, cz + hd - pt}, {cx + hw * 0.78f, roof_y1 + ph, cz + hd + 0.15f}, {0.93f, 0.97f, 1.0f}, MAT_POWDER_SNOW, 0.0f, false);
    if (stair_side != 4 && !(bridge_mask & kDoorNorth)) add_solid_box(out, {cx - hw * 0.78f, roof_y1, cz - hd - 0.15f}, {cx + hw * 0.78f, roof_y1 + ph, cz - hd + pt}, {0.93f, 0.97f, 1.0f}, MAT_POWDER_SNOW, 0.0f, false);
    if (stair_side != 2 && !(bridge_mask & kDoorWest))  add_solid_box(out, {cx - hw - 0.15f, roof_y1, cz - hd * 0.72f}, {cx - hw + pt, roof_y1 + ph, cz + hd * 0.72f}, {0.93f, 0.97f, 1.0f}, MAT_POWDER_SNOW, 0.0f, false);
    if (stair_side != 1 && !(bridge_mask & kDoorEast))  add_solid_box(out, {cx + hw - pt, roof_y1, cz - hd * 0.72f}, {cx + hw + 0.15f, roof_y1 + ph, cz + hd * 0.72f}, {0.93f, 0.97f, 1.0f}, MAT_POWDER_SNOW, 0.0f, false);
    // Solid Gingerbread Sniper Chimney on roof corner (great full-body sniper cover!)
    add_solid_box(out, {cx - hw + 0.55f, roof_y1, cz - hd + 0.55f}, {cx - hw + 1.85f, roof_y1 + 2.25f, cz - hd + 1.85f}, wall_c, wall_m, 0.0f, false);
    mesh_add_box(out.vertices, out.indices, {cx - hw + 0.45f, roof_y1 + 2.25f, cz - hd + 0.45f}, {cx - hw + 1.95f, roof_y1 + 2.52f, cz - hd + 1.95f}, trim_c, trim_m);

    // Climbable Exterior Frosted Staircase leading right onto the Sniper Rooftop!
    if (stair_side == 1) {
        add_stairs(out, cx + hw + 1.15f, cz - hd + 0.2f, cz + hd - 0.2f, 0.95f, base_y, roof_y1, 11, trim_c, trim_m);
        add_solid_box(out, {cx + hw + 0.1f, roof_y0, cz + hd - 1.6f}, {cx + hw + 2.1f, roof_y1, cz + hd + 0.4f}, trim_c, trim_m, 0.0f, false);
    } else if (stair_side == 2) {
        add_stairs(out, cx - hw - 1.15f, cz + hd - 0.2f, cz - hd + 0.2f, 0.95f, base_y, roof_y1, 11, trim_c, trim_m);
        add_solid_box(out, {cx - hw - 2.1f, roof_y0, cz - hd - 0.4f}, {cx - hw - 0.1f, roof_y1, cz - hd + 1.6f}, trim_c, trim_m, 0.0f, false);
    } else if (stair_side == 3) {
        add_stairs_x(out, cz + hd + 1.15f, cx - hw + 0.2f, cx + hw - 0.2f, 0.95f, base_y, roof_y1, 11, trim_c, trim_m);
        add_solid_box(out, {cx + hw - 1.6f, roof_y0, cz + hd + 0.1f}, {cx + hw + 0.4f, roof_y1, cz + hd + 2.1f}, trim_c, trim_m, 0.0f, false);
    } else if (stair_side == 4) {
        add_stairs_x(out, cz - hd - 1.15f, cx + hw - 0.2f, cx - hw + 0.2f, 0.95f, base_y, roof_y1, 11, trim_c, trim_m);
        add_solid_box(out, {cx - hw - 0.4f, roof_y0, cz - hd - 2.1f}, {cx - hw + 1.6f, roof_y1, cz - hd - 0.1f}, trim_c, trim_m, 0.0f, false);
    }
}

void add_enterable_igloo_den(
    LevelData& out,
    f32 cx, f32 cz, f32 base_y,
    f32 half_sz,
    u8 door_mask,
    int stair_side,
    u8 bridge_mask = 0) {
    const Vec3 ice_c{0.58f, 0.88f, 1.00f};
    const Vec3 snow_c{0.94f, 0.98f, 1.00f};
    const f32 wall_h = 4.35f;
    const f32 th     = 0.72f;
    const f32 dh_w   = min_val(1.65f, half_sz * 0.44f);
    const f32 door_h = 3.10f;

    // Hollow Carved Glacial-Ice Igloo Chamber with Walkable Arched Entrances!
    add_wall_with_door(out, cx - half_sz, cz + half_sz, cx + half_sz, cz + half_sz, base_y, base_y + wall_h, th, true,  (door_mask & kDoorSouth) != 0, dh_w, door_h, ice_c, MAT_GLACIAL_ICE, snow_c, MAT_POWDER_SNOW);
    add_wall_with_door(out, cx - half_sz, cz - half_sz, cx + half_sz, cz - half_sz, base_y, base_y + wall_h, th, true,  (door_mask & kDoorNorth) != 0, dh_w, door_h, ice_c, MAT_GLACIAL_ICE, snow_c, MAT_POWDER_SNOW);
    add_wall_with_door(out, cx - half_sz, cz - half_sz, cx - half_sz, cz + half_sz, base_y, base_y + wall_h, th, false, (door_mask & kDoorWest)  != 0, dh_w, door_h, ice_c, MAT_GLACIAL_ICE, snow_c, MAT_POWDER_SNOW);
    add_wall_with_door(out, cx + half_sz, cz - half_sz, cx + half_sz, cz + half_sz, base_y, base_y + wall_h, th, false, (door_mask & kDoorEast)  != 0, dh_w, door_h, ice_c, MAT_GLACIAL_ICE, snow_c, MAT_POWDER_SNOW);

    // Sculpted Igloo Snow-Cap Roof Deck (+4.35m) + Festive Red Garland Ring + Glowing Cyan Interior Lantern!
    f32 ry0 = base_y + wall_h;
    f32 ry1 = ry0 + 0.45f;
    add_solid_box(out, {cx - half_sz - 0.3f, ry0, cz - half_sz - 0.3f}, {cx + half_sz + 0.3f, ry1, cz + half_sz + 0.3f}, snow_c, MAT_POWDER_SNOW, 0.0f, true);
    mesh_add_torus_ring(out.vertices, out.indices, {cx, ry0 + 0.25f, cz}, {1, 0, 0}, {0, 0, 1}, half_sz * 1.15f, 0.16f, 16, 5, {0.92f, 0.08f, 0.16f}, MAT_VELVET_WOOL, 0.2f);
    mesh_add_sphere(out.vertices, out.indices, {cx, base_y + wall_h - 0.35f, cz}, {0.34f, 0.34f, 0.34f}, 7, 5, {0.28f, 0.94f, 1.0f}, MAT_ORNAMENT_BRASS, 7.2f);
    add_light(out, {cx, base_y + wall_h - 0.6f, cz}, 24.0f, {0.32f, 0.92f, 1.0f}, 24.0f);

    // Waist-high Snow-Block Cover Bench inside + Igloo Watchtower Sniper Parapets on top!
    add_solid_box(out, {cx - half_sz * 0.55f, base_y, cz - half_sz * 0.55f}, {cx - half_sz * 0.15f, base_y + 1.12f, cz - half_sz * 0.20f}, snow_c, MAT_POWDER_SNOW, 0.0f, false);
    if (stair_side == 0 && bridge_mask == 0) {
        // Decorative icy dome cap on non-rooftop igloos so village skyline has iconic curved domes too!
        mesh_add_sphere(out.vertices, out.indices, {cx, ry1 + 0.1f, cz}, {half_sz * 0.92f, half_sz * 0.52f, half_sz * 0.92f}, 12, 6, snow_c, MAT_POWDER_SNOW);
    } else {
        // Fortified Igloo Watchtower Sniper Rim (leaves rooftop bridge sides cleanly open!)
        if (stair_side != 3 && !(bridge_mask & kDoorSouth)) add_solid_box(out, {cx - half_sz * 0.72f, ry1, cz + half_sz - 0.45f}, {cx + half_sz * 0.72f, ry1 + 1.15f, cz + half_sz + 0.1f}, ice_c, MAT_GLACIAL_ICE, 0.0f, false);
        if (stair_side != 4 && !(bridge_mask & kDoorNorth)) add_solid_box(out, {cx - half_sz * 0.72f, ry1, cz - half_sz - 0.1f},  {cx + half_sz * 0.72f, ry1 + 1.15f, cz - half_sz + 0.45f}, ice_c, MAT_GLACIAL_ICE, 0.0f, false);
        if (stair_side != 2 && !(bridge_mask & kDoorWest))  add_solid_box(out, {cx - half_sz - 0.1f, ry1, cz - half_sz * 0.72f},  {cx - half_sz + 0.45f, ry1 + 1.15f, cz + half_sz * 0.72f}, ice_c, MAT_GLACIAL_ICE, 0.0f, false);
        if (stair_side != 1 && !(bridge_mask & kDoorEast))  add_solid_box(out, {cx + half_sz - 0.45f, ry1, cz - half_sz * 0.72f}, {cx + half_sz + 0.1f, ry1 + 1.15f, cz + half_sz * 0.72f}, ice_c, MAT_GLACIAL_ICE, 0.0f, false);
        if (stair_side == 1) add_stairs(out, cx + half_sz + 1.1f, cz - half_sz + 0.2f, cz + half_sz - 0.2f, 0.95f, base_y, ry1, 11, snow_c, MAT_POWDER_SNOW);
        if (stair_side == 2) add_stairs(out, cx - half_sz - 1.1f, cz + half_sz - 0.2f, cz - half_sz + 0.2f, 0.95f, base_y, ry1, 11, snow_c, MAT_POWDER_SNOW);
    }
}

// Double-Decker Connecting Candy Tunnel linking two houses directly!
// Ground floor: cozy enclosed fairy-lit passage straight between doors.
// Top deck (+roof_h): elevated Rooftop Sniper Footbridge linking both house rooftops!
void add_double_decker_tunnel(
    LevelData& out,
    f32 x0, f32 z0, f32 x1, f32 z1,
    f32 base_y, f32 roof_h, f32 half_w,
    const Vec3& wall_c, MaterialId wall_m,
    const Vec3& trim_c, MaterialId trim_m) {
    bool along_x = std::fabs(x1 - x0) >= std::fabs(z1 - z0);
    f32 th = 0.48f;
    f32 ry0 = base_y + roof_h;
    f32 ry1 = ry0 + 0.45f;
    if (along_x) {
        f32 xa = min_val(x0, x1), xb = max_val(x0, x1), cz = (z0 + z1) * 0.5f;
        if (xb - xa < 0.6f) return;
        add_solid_box(out, {xa, base_y, cz - half_w - th}, {xb, ry0, cz - half_w}, wall_c, wall_m, 0.0f, false);
        add_solid_box(out, {xa, base_y, cz + half_w},      {xb, ry0, cz + half_w + th}, wall_c, wall_m, 0.0f, false);
        add_solid_box(out, {xa, ry0, cz - half_w - th},    {xb, ry1, cz + half_w + th}, trim_c, trim_m, 0.0f, true);
        // Low knee-curb rails along top sniper bridge + glowing cyan/gold fairy bulbs inside tunnel!
        mesh_add_box(out.vertices, out.indices, {xa, ry1, cz - half_w - th}, {xb, ry1 + 0.55f, cz - half_w}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);
        mesh_add_box(out.vertices, out.indices, {xa, ry1, cz + half_w},      {xb, ry1 + 0.55f, cz + half_w + th}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);
        mesh_add_sphere(out.vertices, out.indices, {(xa + xb) * 0.5f, ry0 - 0.35f, cz}, {0.28f, 0.28f, 0.28f}, 6, 4, {0.24f, 0.94f, 1.0f}, MAT_ORNAMENT_BRASS, 7.0f);
    } else {
        f32 za = min_val(z0, z1), zb = max_val(z0, z1), cx = (x0 + x1) * 0.5f;
        if (zb - za < 0.6f) return;
        add_solid_box(out, {cx - half_w - th, base_y, za}, {cx - half_w, ry0, zb}, wall_c, wall_m, 0.0f, false);
        add_solid_box(out, {cx + half_w, base_y, za},      {cx + half_w + th, ry0, zb}, wall_c, wall_m, 0.0f, false);
        add_solid_box(out, {cx - half_w - th, ry0, za},    {cx + half_w + th, ry1, zb}, trim_c, trim_m, 0.0f, true);
        mesh_add_box(out.vertices, out.indices, {cx - half_w - th, ry1, za}, {cx - half_w, ry1 + 0.55f, zb}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);
        mesh_add_box(out.vertices, out.indices, {cx + half_w, ry1, za},      {cx + half_w + th, ry1 + 0.55f, zb}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);
        mesh_add_sphere(out.vertices, out.indices, {cx, ry0 - 0.35f, (za + zb) * 0.5f}, {0.28f, 0.28f, 0.28f}, 6, 4, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 7.0f);
    }
}

// TRUE HOUSE-AND-IGLOO VILLAGE MAZE!
// Every maze block is an Enterable Gingerbread Sniper House or Hollow Igloo Den!
// Blocked alleys hold snowy garden fences OR Double-Decker Connecting Tunnels (ground passage + rooftop bridge!)
void add_village_house_maze(
    LevelData& out,
    f32 x0, f32 z0, f32 x1, f32 z1, f32 y0,
    int cols_n, int rows_n, Rng& rng,
    const Vec3& wall_c, MaterialId wall_m,
    const Vec3& trim_c, MaterialId trim_m,
    bool keep_last_cell_open_east = false) {
    constexpr int kMaxG = 5;
    cols_n = clamp_val(cols_n, 2, kMaxG);
    rows_n = clamp_val(rows_n, 2, kMaxG);
    bool vis[kMaxG * kMaxG] = {};
    bool wall_r[kMaxG * kMaxG];
    bool wall_d[kMaxG * kMaxG];
    for (int i = 0; i < cols_n * rows_n; ++i) { wall_r[i] = true; wall_d[i] = true; }

    // Recursive Backtracker guarantees every cell & house in the village maze is 100% reachable!
    int stack[kMaxG * kMaxG];
    int sp = 0;
    stack[sp++] = 0;
    vis[0] = true;
    while (sp > 0) {
        int cur = stack[sp - 1];
        int cx = cur % cols_n, cz = cur / cols_n;
        int nbr[4], ndir[4], ncnt = 0;
        if (cx + 1 < cols_n && !vis[cur + 1])      { nbr[ncnt] = cur + 1;      ndir[ncnt++] = 0; }
        if (cx - 1 >= 0     && !vis[cur - 1])      { nbr[ncnt] = cur - 1;      ndir[ncnt++] = 1; }
        if (cz + 1 < rows_n && !vis[cur + cols_n]) { nbr[ncnt] = cur + cols_n; ndir[ncnt++] = 2; }
        if (cz - 1 >= 0     && !vis[cur - cols_n]) { nbr[ncnt] = cur - cols_n; ndir[ncnt++] = 3; }
        if (ncnt == 0) { --sp; continue; }
        int pick = static_cast<int>(rng.next_u32() % static_cast<u32>(ncnt));
        int nxt = nbr[pick], dir = ndir[pick];
        if (dir == 0) wall_r[cur] = false;
        else if (dir == 1) wall_r[nxt] = false;
        else if (dir == 2) wall_d[cur] = false;
        else wall_d[nxt] = false;
        vis[nxt] = true;
        stack[sp++] = nxt;
    }

    f32 cw = (x1 - x0) / static_cast<f32>(cols_n);
    f32 ch = (z1 - z0) / static_cast<f32>(rows_n);
    f32 hw = min_val(4.1f, cw * 0.25f);
    f32 hd = min_val(4.1f, ch * 0.25f);
    const f32 roof_h = 4.35f;

    // Decide which blocked edges become Double-Decker House-to-House Connecting Tunnels vs Snow-Wall Alleys!
    bool tun_r[kMaxG * kMaxG] = {};
    bool tun_d[kMaxG * kMaxG] = {};
    for (int cz = 0; cz < rows_n; ++cz) {
        for (int cx = 0; cx < cols_n; ++cx) {
            int id = cz * cols_n + cx;
            if (cx + 1 < cols_n && wall_r[id] && ((cx + cz) % 2 == 0)) tun_r[id] = true;
            if (cz + 1 < rows_n && wall_d[id] && ((cx + cz) % 2 == 1)) tun_d[id] = true;
        }
    }

    for (int cz = 0; cz < rows_n; ++cz) {
        for (int cx = 0; cx < cols_n; ++cx) {
            int id = cz * cols_n + cx;
            f32 mx = x0 + (static_cast<f32>(cx) + 0.5f) * cw;
            f32 mz = z0 + (static_cast<f32>(cz) + 0.5f) * ch;

            // Every house/igloo opens doorways onto its accessible streets AND any connected tunnels!
            u8 dmask = 0;
            if (cx == 0 || !wall_r[id - 1] || tun_r[id - 1]) dmask |= kDoorWest;
            if ((cx + 1 < cols_n && (!wall_r[id] || tun_r[id])) || (keep_last_cell_open_east && cx == cols_n - 1)) dmask |= kDoorEast;
            if (cz == 0 || !wall_d[id - cols_n] || tun_d[id - cols_n]) dmask |= kDoorNorth;
            if (cz + 1 == rows_n || !wall_d[id] || tun_d[id]) dmask |= kDoorSouth;
            if (dmask == 0) dmask = kDoorSouth | kDoorNorth;

            u8 bmask = 0;
            if (cx > 0 && tun_r[id - 1]) bmask |= kDoorWest;
            if (cx + 1 < cols_n && tun_r[id]) bmask |= kDoorEast;
            if (cz > 0 && tun_d[id - cols_n]) bmask |= kDoorNorth;
            if (cz + 1 < rows_n && tun_d[id]) bmask |= kDoorSouth;

            // Choose an unobstructed side for exterior rooftop sniper stairs on alternating buildings!
            int stair = 0;
            if ((cx + cz) % 2 == 0) {
                if (!(dmask & kDoorEast)  && !(bmask & kDoorEast))  stair = 1;
                else if (!(dmask & kDoorWest)  && !(bmask & kDoorWest))  stair = 2;
                else if (!(dmask & kDoorSouth) && !(bmask & kDoorSouth)) stair = 3;
                else if (!(dmask & kDoorNorth) && !(bmask & kDoorNorth)) stair = 4;
                else stair = 1;
            }

            bool is_igloo = ((cx * 3 + cz) % 3 == 1);
            if (is_igloo) {
                add_enterable_igloo_den(out, mx, mz, y0, min_val(hw, hd), dmask, (stair == 1 || stair == 2) ? stair : 0, bmask);
            } else {
                add_enterable_sniper_house(out, mx, mz, y0, hw, hd, roof_h, dmask, stair, wall_c, wall_m, trim_c, trim_m, bmask);
            }

            // Build Double-Decker Connecting Tunnels OR Snowy Maze Street Fences along maze edges!
            if (cx + 1 < cols_n && wall_r[id]) {
                f32 ex = x0 + static_cast<f32>(cx + 1) * cw;
                if (tun_r[id]) {
                    add_double_decker_tunnel(out, mx + hw, mz, mx + cw - hw, mz, y0, roof_h, 1.55f, wall_c, wall_m, trim_c, trim_m);
                    // Seal alley north & south of the tunnel so the tunnel/rooftop IS the thrilling maze route!
                    add_solid_box(out, {ex - 0.55f, y0, z0 + cz * ch + 0.3f}, {ex + 0.55f, y0 + 3.8f, mz - 2.1f}, wall_c, wall_m, 0.0f, false);
                    add_solid_box(out, {ex - 0.55f, y0, mz + 2.1f}, {ex + 0.55f, y0 + 3.8f, z0 + (cz + 1) * ch - 0.3f}, wall_c, wall_m, 0.0f, false);
                } else {
                    add_solid_box(out, {ex - 0.55f, y0, z0 + cz * ch + 0.3f}, {ex + 0.55f, y0 + 4.0f, z0 + (cz + 1) * ch - 0.3f}, wall_c, wall_m, 0.0f, false);
                    mesh_add_box(out.vertices, out.indices, {ex - 0.72f, y0 + 4.0f, z0 + cz * ch + 0.3f}, {ex + 0.72f, y0 + 4.4f, z0 + (cz + 1) * ch - 0.3f}, trim_c, trim_m);
                }
            }
            if (cz + 1 < rows_n && wall_d[id]) {
                f32 ez = z0 + static_cast<f32>(cz + 1) * ch;
                if (tun_d[id]) {
                    add_double_decker_tunnel(out, mx, mz + hd, mx, mz + ch - hd, y0, roof_h, 1.55f, wall_c, wall_m, trim_c, trim_m);
                    add_solid_box(out, {x0 + cx * cw + 0.3f, y0, ez - 0.55f}, {mx - 2.1f, y0 + 3.8f, ez + 0.55f}, wall_c, wall_m, 0.0f, false);
                    add_solid_box(out, {mx + 2.1f, y0, ez - 0.55f}, {x0 + (cx + 1) * cw - 0.3f, y0 + 3.8f, ez + 0.55f}, wall_c, wall_m, 0.0f, false);
                } else {
                    add_solid_box(out, {x0 + cx * cw + 0.3f, y0, ez - 0.55f}, {x0 + (cx + 1) * cw - 0.3f, y0 + 4.0f, ez + 0.55f}, wall_c, wall_m, 0.0f, false);
                    mesh_add_box(out.vertices, out.indices, {x0 + cx * cw + 0.3f, y0 + 4.0f, ez - 0.72f}, {x0 + (cx + 1) * cw - 0.3f, y0 + 4.4f, ez + 0.72f}, trim_c, trim_m);
                }
            }
        }
    }
}

void add_locked_door(LevelData& out, KeyColor color, const Vec3& mn, const Vec3& mx, f32 open_h = 8.5f) {
    out.locked_doors.push_back({color, {mn, mx}, open_h});
    add_light(out, (mn + mx) * 0.5f + Vec3{0.0f, 1.0f, 0.0f}, 24.0f, key_color_rgb(color), 24.0f);
}

void add_key_spawn(LevelData& out, KeyColor color, const Vec3& pos) {
    out.keys.push_back({color, pos});
    add_light(out, pos + Vec3{0.0f, 1.5f, 0.0f}, 24.0f, key_color_rgb(color), 26.0f);
}

void add_exit_candy_gate(LevelData& out, const Vec3& base, const Vec3& glow_col) {
    out.has_exit = true;
    out.exit_pos = base + Vec3{0.0f, 2.5f, 0.0f};
    add_cane_solid(out.vertices, out.indices, out.colliders, base + Vec3{-3.8f, 0.0f, 0.0f}, 8.5f, 0.45f,  1.57f);
    add_cane_solid(out.vertices, out.indices, out.colliders, base + Vec3{ 3.8f, 0.0f, 0.0f}, 8.5f, 0.45f, -1.57f);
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
    switch (kind) {
        case CastKind::CandyCane:   t.radius = 0.85f; t.max_joy =  55.0f; break;
        case CastKind::GigglyElf:   t.radius = 0.85f; t.max_joy =  60.0f; break;
        case CastKind::Penguin:     t.radius = 0.90f; t.max_joy =  75.0f; break;
        case CastKind::Reindeer:    t.radius = 1.15f; t.max_joy =  95.0f; break;
        case CastKind::PolarBear:   t.radius = 1.30f; t.max_joy = 150.0f; break;
        case CastKind::NastyBird:   t.radius = 1.25f; t.max_joy =  70.0f; break;
        case CastKind::Pterodactyl: t.radius = 2.60f; t.max_joy = 420.0f; break;
        case CastKind::SantaBoss:   t.radius = 1.85f; t.max_joy = 750.0f; break;
    }
    out.targets.push_back(t);
}

// Tall 2.55m Frosted Evergreen Christmas Hedge (blocks enemy LOS so open courtyards feel safe & tactical!)
void add_evergreen_hedge(LevelData& out, f32 cx, f32 cz, f32 base_y, f32 hx, f32 hz) {
    add_solid_box(out, {cx - hx, base_y, cz - hz}, {cx + hx, base_y + 2.35f, cz + hz},
                  {0.07f, 0.44f, 0.19f}, MAT_VELVET_WOOL, 0.0f, true);
    mesh_add_box(out.vertices, out.indices, {cx - hx - 0.12f, base_y + 2.35f, cz - hz - 0.12f},
                 {cx + hx + 0.12f, base_y + 2.62f, cz + hz + 0.12f}, {0.94f, 0.98f, 1.00f}, MAT_POWDER_SNOW);
    const Vec3 b[3] = {{1.0f, 0.80f, 0.20f}, {1.0f, 0.14f, 0.22f}, {0.22f, 0.94f, 1.0f}};
    for (int k = -1; k <= 1; ++k) {
        f32 t = static_cast<f32>(k) * 0.65f;
        Vec3 bp = (hx >= hz) ? Vec3{cx + t * hx, base_y + 2.05f, cz + hz + 0.12f}
                             : Vec3{cx + hx + 0.12f, base_y + 2.05f, cz + t * hz};
        mesh_add_sphere(out.vertices, out.indices, bp, {0.17f, 0.17f, 0.17f}, 6, 4, b[(k + 2) % 3], MAT_ORNAMENT_BRASS, 6.2f);
    }
}

// Cozy Open-Sided 4-Pillar Snow-Roofed Courtyard Gazebo (duck inside from any side to break LOS & regroup!)
void add_courtyard_gazebo(
    LevelData& out, f32 cx, f32 cz, f32 base_y, f32 hs,
    const Vec3& col, MaterialId mat) {
    const Vec3 snow{0.94f, 0.98f, 1.00f};
    const f32 h = 3.9f;
    for (f32 sx : {-1.0f, 1.0f}) {
        for (f32 sz : {-1.0f, 1.0f}) {
            f32 px = cx + sx * (hs - 0.45f);
            f32 pz = cz + sz * (hs - 0.45f);
            add_solid_box(out, {px - 0.42f, base_y, pz - 0.42f}, {px + 0.42f, base_y + h, pz + 0.42f}, col, mat, 0.0f, false);
        }
    }
    // Two opposing waist-high (1.18m) frosted snow benches inside so you can crouch safely from crossfire!
    add_solid_box(out, {cx - hs + 0.85f, base_y, cz + hs - 0.85f}, {cx + hs - 0.85f, base_y + 1.18f, cz + hs - 0.20f}, snow, MAT_POWDER_SNOW, 0.0f, false);
    add_solid_box(out, {cx - hs + 0.85f, base_y, cz - hs + 0.20f}, {cx + hs - 0.85f, base_y + 1.18f, cz - hs + 0.85f}, snow, MAT_POWDER_SNOW, 0.0f, false);
    // Frosted overhanging canopy roof + warm glowing overhead holiday lantern!
    add_solid_box(out, {cx - hs - 0.35f, base_y + h, cz - hs - 0.35f}, {cx + hs + 0.35f, base_y + h + 0.55f, cz + hs + 0.35f}, snow, MAT_POWDER_SNOW, 0.0f, true);
    mesh_add_sphere(out.vertices, out.indices, {cx, base_y + h - 0.30f, cz}, {0.30f, 0.30f, 0.30f}, 7, 5, {1.0f, 0.82f, 0.24f}, MAT_ORNAMENT_BRASS, 7.5f);
}

// 100% VISIBLE, ARCHITECTURAL PHYSICAL BOUNDARIES FOR ALL 3 PURE 6DoF LEVELS (ZERO INVISIBLE WALLS!)
// Enriched with Glacial Cliff Buttresses, Cathedral Star Windows, Speed Rails & Full Christmas Valley Floor!
void add_visible_6dof_enclosure(
    LevelData& out, f32 hx, f32 hy, f32 hz,
    const Vec3& floor_col, MaterialId floor_mat,
    const Vec3& wall_col, MaterialId wall_mat,
    const Vec3& rib_col, const Vec3& beacon_col,
    bool enclosed_ceiling) {
    // Solid floor & ceiling colliders (overlapped 4m past every 3D corner so flying can NEVER clip out!)
    add_subdivided_floor_rect(out, -hx, -hz, hx, hz, -hy, 16, 20, floor_col, floor_mat);
    out.colliders.push_back({{-hx - 4.0f, -hy - 4.0f, -hz - 4.0f}, {hx + 4.0f, -hy, hz + 4.0f}});
    out.colliders.push_back({{-hx - 4.0f,  hy,        -hz - 4.0f}, {hx + 4.0f,  hy + 4.0f, hz + 4.0f}});
    out.colliders.push_back({{-hx - 4.0f, -hy - 4.0f, -hz - 4.0f}, {-hx,        hy + 4.0f, hz + 4.0f}});
    out.colliders.push_back({{ hx,        -hy - 4.0f, -hz - 4.0f}, { hx + 4.0f, hy + 4.0f, hz + 4.0f}});
    out.colliders.push_back({{-hx - 4.0f, -hy - 4.0f, -hz - 4.0f}, { hx + 4.0f, hy + 4.0f, -hz}});
    out.colliders.push_back({{-hx - 4.0f, -hy - 4.0f,  hz},        { hx + 4.0f, hy + 4.0f,  hz + 4.0f}});

    // Visible outer canyon cliff walls + multi-tier glowing parallax speed rails (floor, abyss, sky & crown!)
    for (int s = 0; s < 6; ++s) {
        f32 za = -hz + static_cast<f32>(s) * (2.0f * hz / 6.0f);
        f32 zb = za + (2.0f * hz / 6.0f);
        mesh_add_box(out.vertices, out.indices, {-hx - 3.0f, -hy, za}, {-hx, hy, zb}, wall_col, wall_mat);
        mesh_add_box(out.vertices, out.indices, { hx, -hy, za}, { hx + 3.0f, hy, zb}, wall_col, wall_mat);
        const f32 rail_ys[4] = {-hy + 22.0f, -2.0f, 30.0f, hy - 2.0f};
        for (int ri = 0; ri < 4; ++ri) {
            f32 ry = rail_ys[ri];
            Vec3 rc = (ri % 2 == 0) ? beacon_col : Vec3{1.0f, 0.96f, 0.96f};
            MaterialId rm = (ri % 2 == 0) ? MAT_ORNAMENT_BRASS : MAT_CANDY_CANE;
            f32 em = (ri % 2 == 0) ? 3.2f : 1.1f;
            mesh_add_box(out.vertices, out.indices, {-hx + 0.1f, ry, za}, {-hx + 1.1f, ry + 1.6f, zb}, rc, rm, em);
            mesh_add_box(out.vertices, out.indices, { hx - 1.1f, ry, za}, { hx - 0.1f, ry + 1.6f, zb}, rc, rm, em);
        }
    }
    mesh_add_box(out.vertices, out.indices, {-hx, -hy, -hz - 3.0f}, {hx, hy, -hz}, wall_col, wall_mat);
    mesh_add_box(out.vertices, out.indices, {-hx, -hy,  hz}, {hx, hy,  hz + 3.0f}, wall_col, wall_mat);

    // Towering Sculpted Glacial Cliff Buttresses, Glowing Crystal Veins & Cathedral Rose-Window Medallions!
    const Vec3 snow_ledge{0.94f, 0.98f, 1.00f};
    const Vec3 gold_star{1.00f, 0.84f, 0.24f};
    const Vec3 aurora_cyan{0.24f, 0.94f, 1.00f};
    constexpr int kButtresses = 15;
    for (int b = 0; b < kButtresses; ++b) {
        f32 bz = -hz + 20.0f + static_cast<f32>(b) * ((2.0f * hz - 40.0f) / static_cast<f32>(kButtresses - 1));
        for (f32 side : {-1.0f, 1.0f}) {
            f32 wx = side * hx;
            f32 in_dir = -side;
            f32 x_a = min_val(wx, wx + in_dir * 8.5f);
            f32 x_b = max_val(wx, wx + in_dir * 8.5f);
            // Full-height stepped cliff pilaster jutting 8.5m into the mega-canyon!
            mesh_add_box(out.vertices, out.indices, {x_a, -hy, bz - 4.4f}, {x_b, hy, bz + 4.4f}, wall_col * 0.88f, wall_mat);
            // Glowing vertical aurora crystal energy vein inlaid down the pilaster face!
            f32 vx0 = min_val(wx + in_dir * 8.5f, wx + in_dir * 9.4f);
            f32 vx1 = max_val(wx + in_dir * 8.5f, wx + in_dir * 9.4f);
            mesh_add_box(out.vertices, out.indices, {vx0, -hy + 4.0f, bz - 0.8f}, {vx1, hy - 4.0f, bz + 0.8f},
                         (b % 2 == 0) ? beacon_col : aurora_cyan, MAT_ORNAMENT_BRASS, 3.4f);
            // Frosted snowy cliff balconies jutting out at mid-height & upper cliff!
            f32 lx0 = min_val(wx, wx + in_dir * 14.0f);
            f32 lx1 = max_val(wx, wx + in_dir * 14.0f);
            mesh_add_box(out.vertices, out.indices, {lx0, -34.0f, bz - 6.5f}, {lx1, -30.5f, bz + 6.5f}, snow_ledge, MAT_POWDER_SNOW);
            mesh_add_box(out.vertices, out.indices, {lx0,  22.0f, bz - 6.5f}, {lx1,  25.5f, bz + 6.5f}, snow_ledge, MAT_POWDER_SNOW);
        }
        // Giant Illuminated Cathedral Christmas Star Medallions mounted on the canyon walls between pilasters!
        if (b + 1 < kButtresses) {
            f32 mz = bz + ((2.0f * hz - 40.0f) / static_cast<f32>(kButtresses - 1)) * 0.5f;
            for (f32 side : {-1.0f, 1.0f}) {
                f32 wx = side * (hx - 1.2f);
                Vec3 wcol = (b % 2 == 0) ? gold_star : beacon_col;
                mesh_add_torus_ring(out.vertices, out.indices, {wx,  34.0f, mz}, {0, 0, 1}, {0, 1, 0}, 9.5f, 0.90f, 16, 5, wcol, MAT_ORNAMENT_BRASS, 3.8f);
                mesh_add_sphere(out.vertices, out.indices,     {wx,  34.0f, mz}, {1.6f, 3.4f, 3.4f}, 8, 6, aurora_cyan, MAT_GLACIAL_ICE, 4.6f);
                mesh_add_torus_ring(out.vertices, out.indices, {wx, -34.0f, mz}, {0, 0, 1}, {0, 1, 0}, 8.8f, 0.85f, 16, 5, aurora_cyan, MAT_ORNAMENT_BRASS, 3.4f);
            }
        }
    }
    // Monumental North & South End-Wall Arctic Gate Buttresses + Giant Glowing North Star Crests!
    for (f32 end_s : {-1.0f, 1.0f}) {
        f32 ez = end_s * (hz - 1.5f);
        for (f32 sx : {-110.0f, -45.0f, 45.0f, 110.0f}) {
            mesh_add_box(out.vertices, out.indices, {sx - 6.0f, -hy, ez - 4.0f}, {sx + 6.0f, hy, ez + 4.0f}, wall_col * 0.86f, wall_mat);
        }
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f,  30.0f, ez - end_s * 1.5f}, {1, 0, 0}, {0, 1, 0}, 18.0f, 1.15f, 20, 6, gold_star, MAT_ORNAMENT_BRASS, 4.6f);
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f, -30.0f, ez - end_s * 1.5f}, {1, 0, 0}, {0, 1, 0}, 16.0f, 1.05f, 20, 6, beacon_col, MAT_ORNAMENT_BRASS, 4.2f);
    }

    // LUSH CHRISTMAS VALLEY FLOOR (-hy): Winding Glowing Polar River, Snow Foothills, Pine Forest & Cozy Village Hamlet!
    // 1. Meandering Glowing Frozen Polar Aurora River snaking down the full 560m mega-canyon valley!
    constexpr int kRiverSegs = 30;
    for (int i = 0; i < kRiverSegs; ++i) {
        f32 z0 = -hz + static_cast<f32>(i) * (2.0f * hz / static_cast<f32>(kRiverSegs));
        f32 z1 = z0 + (2.0f * hz / static_cast<f32>(kRiverSegs)) + 1.0f;
        f32 rx = std::sin(z0 * 0.019f) * 44.0f;
        mesh_add_box(out.vertices, out.indices, {rx - 15.0f, -hy + 0.05f, z0}, {rx + 15.0f, -hy + 0.65f, z1}, {0.22f, 0.86f, 1.00f}, MAT_GLACIAL_ICE, 1.55f);
        mesh_add_box(out.vertices, out.indices, {rx - 19.0f, -hy, z0}, {rx - 15.0f, -hy + 1.5f, z1}, snow_ledge, MAT_POWDER_SNOW);
        mesh_add_box(out.vertices, out.indices, {rx + 15.0f, -hy, z0}, {rx + 19.0f, -hy + 1.5f, z1}, snow_ledge, MAT_POWDER_SNOW);
    }
    // 2. Stepped Snowy Mountain Foothills & Glacial Ridges along both valley edges (real 3D valley topography!)
    for (int f = 0; f < 18; ++f) {
        f32 side = (f % 2 == 0) ? -1.0f : 1.0f;
        f32 fz = -hz + 24.0f + static_cast<f32>(f) * ((2.0f * hz - 48.0f) / 17.0f);
        f32 fx = side * (hx - 28.0f - static_cast<f32>(f % 3) * 10.0f);
        f32 fh = 9.5f + static_cast<f32>(f % 3) * 5.0f;
        add_snow_hill(out, fx, fz, 26.0f, 18.0f, -hy, fh, 4, snow_ledge, MAT_POWDER_SNOW);
    }
    // 3. Miniature North Pole Pine Forest, Cozy Lit Gingerbread Cabins & Giant Candy-Cane Mile Markers on the Valley Floor!
    for (int k = 0; k < 44; ++k) {
        f32 side = (k % 2 == 0) ? -1.0f : 1.0f;
        f32 tz = -hz + 20.0f + static_cast<f32>(k) * ((2.0f * hz - 40.0f) / 43.0f);
        f32 river_x = std::sin(tz * 0.019f) * 44.0f;
        f32 tx = clamp_val(river_x + side * (30.0f + static_cast<f32>((k * 7) % 5) * 16.0f), -hx + 18.0f, hx - 18.0f);
        if (k % 4 == 0) {
            prop_add_gingerbread_house(out.vertices, out.indices, {tx, -hy, tz}, 10.0f, 8.6f, 6.5f, side > 0 ? -1.4f : 1.4f);
        } else if (k % 4 == 1) {
            prop_add_giant_candy_cane(out.vertices, out.indices, {tx, -hy, tz}, 15.0f, 0.90f, side * 1.2f, true);
        } else {
            prop_add_christmas_tree(out.vertices, out.indices, {tx, -hy, tz}, 14.5f + static_cast<f32>(k % 3) * 3.5f, 4.6f);
        }
    }

    // Overhead giant arched vault ribs + twin longitudinal glowing Aurora Spine Beams!
    int rib_count = 11;
    for (int r = 0; r < rib_count; ++r) {
        f32 rz = -hz + 26.0f + static_cast<f32>(r) * ((2.0f * hz - 52.0f) / static_cast<f32>(rib_count - 1));
        mesh_add_box(out.vertices, out.indices, {-hx, hy - 2.5f, rz - 2.4f}, {hx, hy + 0.5f, rz + 2.4f}, rib_col, wall_mat);
        mesh_add_box(out.vertices, out.indices, {-hx + 2.0f, hy - 3.3f, rz - 0.7f}, {hx - 2.0f, hy - 2.5f, rz + 0.7f}, beacon_col, MAT_ORNAMENT_BRASS, 3.0f);
    }
    for (f32 sx : {-62.0f, 62.0f}) {
        mesh_add_box(out.vertices, out.indices, {sx - 2.4f, hy - 2.8f, -hz}, {sx + 2.4f, hy + 0.4f, hz}, rib_col, wall_mat);
        mesh_add_box(out.vertices, out.indices, {sx - 0.8f, hy - 3.5f, -hz}, {sx + 0.8f, hy - 2.8f, hz}, aurora_cyan, MAT_ORNAMENT_BRASS, 2.8f);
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
    // North wall spans [-34..+34] to seamlessly seal wider District 2 (-34..34) with grand 18m archway!
    add_wall_with_door(out, -34.0f, -32.0f,  34.0f, -32.0f, 0.0f, 9.0f, 1.6f, true,  true,  9.0f, 7.2f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);

    // Central Gingerbread Pavilion + Stairs + Centerpiece Tree
    add_solid_box(out, {-7.0f, 0.0f, -7.0f}, {7.0f, 2.0f, 7.0f}, col_gingerbread, MAT_GINGERBREAD, 0.0f, true);
    mesh_add_box(out.vertices, out.indices, {-7.3f, 1.98f, -7.3f}, {7.3f, 2.25f, 7.3f}, col_icing, MAT_ICING_CREAM);
    add_stairs(out, 0.0f, 11.5f, 7.0f, 2.6f, 0.0f, 2.0f, 5, col_icing, MAT_ICING_CREAM);
    add_stairs(out, 0.0f, -11.5f, -7.0f, 2.6f, 0.0f, 2.0f, 5, col_icing, MAT_ICING_CREAM);
    add_collider_and_rt(out, {-1.6f, 2.2f, -1.6f}, {1.6f, 9.5f, 1.6f}, MAT_VELVET_WOOL, true);
    add_light(out, {0.0f, 11.5f, 0.0f}, 42.0f, col_fairy_gold, 40.0f);
    add_light(out, {0.0f, 6.2f, 16.0f}, 24.0f, col_fairy_gold, 24.0f);
    add_light(out, {0.0f, 6.5f, -32.0f}, 28.0f, col_fairy_gold, 28.0f);

    // District 1 Flank Enterable Sniper Houses, Hollow Igloos & Double-Decker Connecting Tunnels!
    // West flank: SW Sniper House <-> West Igloo Den <-> NW Sniper House (holds optional Bubble-Blower Jetpack!)
    add_enterable_sniper_house(out, -21.5f,  15.0f, 0.0f, 4.0f, 4.0f, 4.35f, kDoorNorth | kDoorSouth, 2, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, kDoorNorth);
    add_enterable_igloo_den   (out, -21.5f,  -1.5f, 0.0f, 3.8f, kDoorNorth | kDoorSouth | kDoorEast, 2, kDoorNorth | kDoorSouth);
    add_enterable_sniper_house(out, -21.5f, -18.0f, 0.0f, 4.0f, 4.0f, 4.35f, kDoorSouth | kDoorEast,  4, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, kDoorSouth);
    add_double_decker_tunnel  (out, -21.5f,   2.3f, -21.5f,  11.0f, 0.0f, 4.35f, 1.55f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_double_decker_tunnel  (out, -21.5f, -14.0f, -21.5f,  -5.3f, 0.0f, 4.35f, 1.55f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    // East flank: SE Sniper House <-> East Igloo Den <-> NE Sniper House + Rooftop Sniper Promenade!
    add_enterable_sniper_house(out,  21.5f,  15.0f, 0.0f, 4.0f, 4.0f, 4.35f, kDoorNorth | kDoorWest,  1, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, kDoorNorth);
    add_enterable_igloo_den   (out,  21.5f,  -1.5f, 0.0f, 3.8f, kDoorNorth | kDoorSouth | kDoorWest, 1, kDoorNorth | kDoorSouth);
    add_enterable_sniper_house(out,  21.5f, -18.0f, 0.0f, 4.0f, 4.0f, 4.35f, kDoorSouth | kDoorWest,  4, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, kDoorSouth);
    add_double_decker_tunnel  (out,  21.5f,   2.3f,  21.5f,  11.0f, 0.0f, 4.35f, 1.55f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_double_decker_tunnel  (out,  21.5f, -14.0f,  21.5f,  -5.3f, 0.0f, 4.35f, 1.55f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    // Cozy Sightline-Breaking Pine Hedges & Courtyard Gazebos (zero unprotected wide-open middle!)
    add_evergreen_hedge(out, -11.5f,   3.5f, 0.0f, 3.1f, 0.85f);
    add_evergreen_hedge(out,  11.5f,  -3.5f, 0.0f, 3.1f, 0.85f);
    add_evergreen_hedge(out,  -9.5f, -15.5f, 0.0f, 2.9f, 0.85f);
    add_evergreen_hedge(out,   9.5f, -15.5f, 0.0f, 2.9f, 0.85f);
    add_courtyard_gazebo(out, -11.5f, -24.5f, 0.0f, 3.0f, col_gingerbread, MAT_GINGERBREAD);
    add_courtyard_gazebo(out,  11.5f, -24.5f, 0.0f, 3.0f, col_gingerbread, MAT_GINGERBREAD);

    // --- DISTRICT 2: EXPANDED 3x3 ENTERABLE GINGERBREAD HOUSE & IGLOO VILLAGE MAZE (z = -32..-112, x = -34..34) ---
    add_subdivided_floor_rect(out, -34.0f, -112.0f, 34.0f, -32.0f, 0.0f, 14, 16, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -34.0f, -112.0f, -34.0f, -32.0f, 0.0f, 9.5f, 1.6f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  34.0f, -112.0f,  34.0f, -32.0f, 0.0f, 9.5f, 1.6f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_village_house_maze(out, -31.0f, -108.0f, 31.0f, -36.0f, 0.0f, 3, 3, rng, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_light(out, {0.0f, 7.5f, -54.0f}, 34.0f, col_fairy_gold, 28.0f);
    add_light(out, {0.0f, 7.5f, -92.0f}, 34.0f, col_fairy_gold, 28.0f);

    // --- DISTRICT 3: GRAND CENTRAL CROSSROADS + TWIN SNIPER SKYBRIDGES (z = -112..-192, x = -44..44) ---
    // ALL 4 boundary walls overlap District 2 (-34..34), Districts 4/5 (-198..-106) & District 6 (-48..48) -> ZERO OPEN CORNERS!
    add_subdivided_floor_rect(out, -44.0f, -192.0f, 44.0f, -112.0f, 0.0f, 16, 16, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -44.0f, -112.0f,  44.0f, -112.0f, 0.0f, 10.0f, 1.8f, true,  true, 12.0f, 7.6f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out, -44.0f, -198.0f, -44.0f, -106.0f, 0.0f, 10.5f, 1.8f, false, true, 12.0f, 7.6f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  44.0f, -198.0f,  44.0f, -106.0f, 0.0f, 10.5f, 1.8f, false, true, 12.0f, 7.6f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out, -48.0f, -192.0f,  48.0f, -192.0f, 0.0f, 10.5f, 1.8f, true,  true, 12.0f, 7.6f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    // Twin Elevated 2nd-Story Rooftop Skybridges + Enterable Crossroads Sniper Houses + Gazebos & Hedges!
    add_solid_box(out, {-34.0f, 3.8f, -132.0f}, {34.0f, 4.4f, -126.0f}, col_icing, MAT_ICING_CREAM, 0.0f, true);
    add_stairs(out, -30.0f, -118.0f, -126.0f, 2.8f, 0.0f, 4.4f, 10, col_icing, MAT_ICING_CREAM);
    add_stairs(out,  30.0f, -118.0f, -126.0f, 2.8f, 0.0f, 4.4f, 10, col_icing, MAT_ICING_CREAM);
    add_solid_box(out, {-34.0f, 3.8f, -176.0f}, {34.0f, 4.4f, -170.0f}, col_icing, MAT_ICING_CREAM, 0.0f, true);
    add_stairs(out, -30.0f, -184.0f, -176.0f, 2.8f, 0.0f, 4.4f, 10, col_icing, MAT_ICING_CREAM);
    add_stairs(out,  30.0f, -184.0f, -176.0f, 2.8f, 0.0f, 4.4f, 10, col_icing, MAT_ICING_CREAM);
    add_enterable_sniper_house(out, -29.0f, -152.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorEast | kDoorNorth | kDoorSouth, 2, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_enterable_sniper_house(out,  29.0f, -152.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorWest | kDoorNorth | kDoorSouth, 1, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_evergreen_hedge(out, -14.5f, -142.0f, 0.0f, 3.2f, 0.85f);
    add_evergreen_hedge(out,  14.5f, -142.0f, 0.0f, 3.2f, 0.85f);
    add_evergreen_hedge(out, -14.5f, -162.0f, 0.0f, 3.2f, 0.85f);
    add_evergreen_hedge(out,  14.5f, -162.0f, 0.0f, 3.2f, 0.85f);
    add_courtyard_gazebo(out, -18.0f, -138.0f, 0.0f, 3.0f, col_gingerbread, MAT_GINGERBREAD);
    add_courtyard_gazebo(out,  18.0f, -138.0f, 0.0f, 3.0f, col_gingerbread, MAT_GINGERBREAD);
    add_courtyard_gazebo(out, -18.0f, -182.0f, 0.0f, 3.0f, col_gingerbread, MAT_GINGERBREAD);
    add_courtyard_gazebo(out,  18.0f, -182.0f, 0.0f, 3.0f, col_gingerbread, MAT_GINGERBREAD);
    add_light(out, {0.0f, 10.5f, -152.0f}, 48.0f, col_fairy_gold, 36.0f);

    // --- DISTRICT 4 (MEGA WEST): FROZEN IGLOO HIGHLANDS & GLACIAL RIDGES (x = -156..-44, z = -198..-106) ---
    add_subdivided_floor_rect(out, -156.0f, -198.0f, -44.0f, -106.0f, 0.0f, 18, 16, col_ice, MAT_GLACIAL_ICE);
    add_wall_with_door(out, -156.0f, -198.0f, -156.0f, -106.0f, 0.0f, 10.5f, 1.8f, false, false, 0.0f, 0.0f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -156.0f, -198.0f,  -44.0f, -198.0f, 0.0f, 10.5f, 1.8f, true,  false, 0.0f, 0.0f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -156.0f, -106.0f,  -44.0f, -106.0f, 0.0f, 10.5f, 1.8f, true,  false, 0.0f, 0.0f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    // 4 South Park Rolling Stepped Snow Hills + 6 Enterable Hollow Igloo Dens linked by 3 Double-Decker Ice Tunnels!
    add_snow_hill(out,  -66.0f, -124.0f, 11.5f,  9.0f, 0.0f, 2.5f, 5, col_snow, MAT_POWDER_SNOW);
    add_snow_hill(out,  -66.0f, -178.0f, 11.5f,  9.0f, 0.0f, 2.5f, 5, col_snow, MAT_POWDER_SNOW);
    add_snow_hill(out, -132.0f, -124.0f, 12.0f,  9.5f, 0.0f, 3.0f, 6, col_snow, MAT_POWDER_SNOW);
    add_snow_hill(out, -132.0f, -178.0f, 12.0f,  9.5f, 0.0f, 3.0f, 6, col_snow, MAT_POWDER_SNOW);
    add_enterable_igloo_den (out,  -88.0f, -128.0f, 0.0f, 4.0f, kDoorNorth | kDoorEast | kDoorWest, 1, kDoorNorth);
    add_enterable_igloo_den (out,  -88.0f, -148.0f, 0.0f, 4.0f, kDoorSouth | kDoorEast | kDoorWest, 1, kDoorSouth);
    add_double_decker_tunnel(out,  -88.0f, -144.0f,  -88.0f, -132.0f, 0.0f, 4.35f, 1.55f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    add_enterable_igloo_den (out, -112.0f, -152.0f, 0.0f, 4.0f, kDoorNorth | kDoorEast | kDoorWest, 2, kDoorNorth);
    add_enterable_igloo_den (out, -112.0f, -172.0f, 0.0f, 4.0f, kDoorSouth | kDoorEast | kDoorWest, 2, kDoorSouth);
    add_double_decker_tunnel(out, -112.0f, -168.0f, -112.0f, -156.0f, 0.0f, 4.35f, 1.55f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    add_enterable_igloo_den (out, -140.0f, -142.0f, 0.0f, 4.0f, kDoorNorth | kDoorEast, 2, kDoorNorth);
    add_enterable_igloo_den (out, -140.0f, -162.0f, 0.0f, 4.0f, kDoorSouth | kDoorEast, 2, kDoorSouth);
    add_double_decker_tunnel(out, -140.0f, -158.0f, -140.0f, -146.0f, 0.0f, 4.35f, 1.55f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    add_courtyard_gazebo(out, -100.0f, -152.0f, 0.0f, 3.2f, col_ice, MAT_GLACIAL_ICE);
    add_evergreen_hedge(out,  -72.0f, -152.0f, 0.0f, 3.2f, 0.90f);
    add_evergreen_hedge(out, -124.0f, -152.0f, 0.0f, 3.2f, 0.90f);
    add_light(out, { -74.0f, 9.0f, -152.0f}, 48.0f, {0.35f, 0.92f, 1.0f}, 32.0f);
    add_light(out, {-128.0f, 9.0f, -152.0f}, 48.0f, {0.35f, 0.92f, 1.0f}, 32.0f);

    // --- DISTRICT 5 (MEGA EAST): 4x4 GRAND ENTERABLE HOUSE & IGLOO VILLAGE MAZE (x = 44..156, z = -198..-106) ---
    add_subdivided_floor_rect(out, 44.0f, -198.0f, 156.0f, -106.0f, 0.0f, 18, 16, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, 156.0f, -198.0f, 156.0f, -106.0f, 0.0f, 10.5f, 1.8f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  44.0f, -198.0f, 156.0f, -198.0f, 0.0f, 10.5f, 1.8f, true,  false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  44.0f, -106.0f, 156.0f, -106.0f, 0.0f, 10.5f, 1.8f, true,  false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_village_house_maze(out, 50.0f, -192.0f, 150.0f, -112.0f, 0.0f, 4, 4, rng, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_light(out, { 78.0f, 9.0f, -152.0f}, 48.0f, col_fairy_gold, 34.0f);
    add_light(out, {128.0f, 9.0f, -152.0f}, 48.0f, col_fairy_gold, 34.0f);

    // --- DISTRICT 6 (NORTH EVERGREEN PROMENADE & TWIN SNIPER BARRACKS: x = -48..48, z = -272..-192) ---
    add_subdivided_floor_rect(out, -48.0f, -272.0f, 48.0f, -192.0f, 0.0f, 16, 14, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -48.0f, -272.0f, -48.0f, -192.0f, 0.0f, 10.5f, 1.8f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  48.0f, -272.0f,  48.0f, -192.0f, 0.0f, 10.5f, 1.8f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out, -52.0f, -272.0f,  52.0f, -272.0f, 0.0f, 10.5f, 1.8f, true,  true, 12.0f, 7.6f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    // West & East Paired Sniper Barracks linked by Double-Decker Tunnels + Central Hill + Gazebos & Hedges!
    add_enterable_sniper_house(out, -34.0f, -218.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorEast | kDoorNorth, 2, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, kDoorNorth);
    add_enterable_sniper_house(out, -34.0f, -246.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorEast | kDoorSouth, 2, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, kDoorSouth);
    add_double_decker_tunnel  (out, -34.0f, -241.9f, -34.0f, -222.1f, 0.0f, 4.35f, 1.55f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_enterable_sniper_house(out,  34.0f, -218.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorWest | kDoorNorth, 1, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, kDoorNorth);
    add_enterable_sniper_house(out,  34.0f, -246.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorWest | kDoorSouth, 1, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, kDoorSouth);
    add_double_decker_tunnel  (out,  34.0f, -241.9f,  34.0f, -222.1f, 0.0f, 4.35f, 1.55f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_snow_hill(out, 0.0f, -232.0f, 13.0f, 11.0f, 0.0f, 2.2f, 5, col_snow, MAT_POWDER_SNOW);
    add_evergreen_hedge(out, -17.0f, -214.0f, 0.0f, 3.2f, 0.85f);
    add_evergreen_hedge(out,  17.0f, -214.0f, 0.0f, 3.2f, 0.85f);
    add_evergreen_hedge(out, -17.0f, -250.0f, 0.0f, 3.2f, 0.85f);
    add_evergreen_hedge(out,  17.0f, -250.0f, 0.0f, 3.2f, 0.85f);
    add_courtyard_gazebo(out, -18.0f, -232.0f, 0.0f, 3.0f, col_gingerbread, MAT_GINGERBREAD);
    add_courtyard_gazebo(out,  18.0f, -232.0f, 0.0f, 3.0f, col_gingerbread, MAT_GINGERBREAD);
    add_light(out, {0.0f, 10.0f, -232.0f}, 48.0f, col_fairy_gold, 34.0f);

    // --- DISTRICT 7 (FAR NORTH BELLTOWER CITADEL & EXIT CANDY GATE: x = -52..52, z = -346..-272) ---
    add_subdivided_floor_rect(out, -52.0f, -346.0f, 52.0f, -272.0f, 0.0f, 16, 14, col_snow, MAT_POWDER_SNOW);
    add_wall_with_door(out, -52.0f, -346.0f, -52.0f, -272.0f, 0.0f, 11.0f, 1.8f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  52.0f, -346.0f,  52.0f, -272.0f, 0.0f, 11.0f, 1.8f, false, false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out, -52.0f, -346.0f,  52.0f, -346.0f, 0.0f, 11.0f, 1.8f, true,  false, 0.0f, 0.0f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_enterable_sniper_house(out, -34.0f, -304.0f, 0.0f, 4.2f, 4.2f, 4.35f, kDoorEast | kDoorSouth, 2, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_enterable_sniper_house(out,  34.0f, -304.0f, 0.0f, 4.2f, 4.2f, 4.35f, kDoorWest | kDoorSouth, 1, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_evergreen_hedge(out, -16.0f, -290.0f, 0.0f, 3.2f, 0.85f);
    add_evergreen_hedge(out,  16.0f, -290.0f, 0.0f, 3.2f, 0.85f);
    add_courtyard_gazebo(out, -17.0f, -310.0f, 0.0f, 3.1f, col_gingerbread, MAT_GINGERBREAD);
    add_courtyard_gazebo(out,  17.0f, -310.0f, 0.0f, 3.1f, col_gingerbread, MAT_GINGERBREAD);
    add_snow_hill(out, 0.0f, -330.0f, 20.0f, 11.0f, 0.0f, 2.2f, 5, col_snow, MAT_POWDER_SNOW);
    add_exit_candy_gate(out, {0.0f, 2.2f, -333.0f}, {0.25f, 0.96f, 1.0f});
    add_light(out, {0.0f, 10.0f, -308.0f}, 48.0f, col_fairy_gold, 34.0f);

    // Multi-threaded architectural decoration with 100% SOLID COLLIDERS across ALL 6 districts!
    constexpr u32 kTasks = 8u;
    std::vector<MeshChunk> chunks(kTasks);
    const u64 base_seed = rng.next_u64();
    parallel_for(kTasks, [&](u32 t) {
        auto& v    = chunks[t].verts;
        auto& idx  = chunks[t].indices;
        auto& cols = chunks[t].colliders;
        Rng tr(base_seed ^ (0x9E3779B97F4A7C15ULL * (t + 1)));

        if (t == 0u) {
            // District 1 centerpiece, welcome candy arch, Nutcrackers & Waist-High Tactical Crouch Cover!
            // (The 4 corner houses & 2 side igloos are now REAL Enterable Sniper Houses + Double-Decker Tunnels above!)
            prop_add_christmas_tree(v, idx, {0.0f, 2.25f, 0.0f}, 9.5f, 3.2f);
            add_cane_solid(v, idx, cols, {-4.5f, 0.0f, 16.0f}, 6.8f, 0.40f,  1.57f);
            add_cane_solid(v, idx, cols, { 4.5f, 0.0f, 16.0f}, 6.8f, 0.40f, -1.57f);
            add_nutcracker_solid(v, idx, cols, {-3.4f, 0.0f, 12.2f}, 1.1f,  0.2f);
            add_nutcracker_solid(v, idx, cols, { 3.4f, 0.0f, 12.2f}, 1.1f, -0.2f);
            // Waist-high (1.20m) Tactical Crouch Cover: Snowball Forts, Sleighs & Gift Barricades!
            add_snowball_fort_solid(v, idx, cols, {-11.0f, 0.0f,  10.0f}, 3.6f,  0.45f);
            add_snowball_fort_solid(v, idx, cols, {-11.5f, 0.0f, -12.0f}, 3.6f,  2.55f);
            add_snowball_fort_solid(v, idx, cols, { 11.5f, 0.0f, -12.0f}, 3.6f, -2.55f);
            add_sleigh_solid(v, idx, cols,        { -8.2f, 0.0f,  21.5f}, 0.25f);
            add_barricade_solid(v, idx, cols,     {  8.5f, 0.0f,  21.5f}, -0.30f);
        } else if (t == 1u) {
            // District 2 Expanded 3x3 Village Maze perimeter lampposts & street crouch forts!
            for (int k = 0; k < 5; ++k) {
                f32 z = -42.0f - static_cast<f32>(k) * 16.0f;
                add_lamp_solid(v, idx, cols, {-32.0f, 0.0f, z}, 5.2f, col_fairy_gold);
                add_lamp_solid(v, idx, cols, { 32.0f, 0.0f, z}, 5.2f, col_fairy_gold);
            }
            add_snowball_fort_solid(v, idx, cols, {-15.0f, 0.0f, -72.0f}, 3.4f,  0.15f);
            add_barricade_solid(v, idx, cols,     { 15.0f, 0.0f, -72.0f}, -0.15f);
        } else if (t == 2u) {
            // District 3 Grand Crossroads Solid Monumental Tree + Ring of Gifts, Snowmen & Crouch Cover!
            add_tree_solid(v, idx, cols, {0.0f, 0.0f, -152.0f}, 14.0f, 4.4f);
            for (int k = 0; k < 8; ++k) {
                f32 a = static_cast<f32>(k) * (kTwoPi / 8.0f);
                add_present_solid(v, idx, cols, {std::cos(a) * 7.4f, 0.0f, -152.0f + std::sin(a) * 7.4f},
                                  {2.0f, 1.8f, 2.0f}, wrap_pal[k % 5], rib_pal[k % 3], a);
            }
            for (int k = 0; k < 4; ++k) {
                f32 sx = (k % 2 == 0) ? -32.0f : 32.0f;
                f32 sz = (k < 2) ? -136.0f : -168.0f;
                add_snowman_solid(v, idx, cols, {sx, 0.0f, sz}, 1.3f, sx > 0 ? -1.2f : 1.2f);
                add_lamp_solid(v, idx, cols, {sx * 0.65f, 0.0f, sz}, 5.4f, col_fairy_gold);
                if (k % 2 == 0) add_snowball_fort_solid(v, idx, cols, {sx * 0.55f, 0.0f, sz + 6.0f}, 3.6f, sx > 0 ? -0.5f : 0.5f);
                else            add_sleigh_solid(v, idx, cols,        {sx * 0.55f, 0.0f, sz - 5.0f}, sx > 0 ? 0.4f : -0.4f);
            }
        } else if (t == 3u) {
            // District 4 (Mega West) Frozen Igloo Highlands — glowing pines, snowmen & crouch forts!
            add_tree_solid(v, idx, cols, {-100.0f, 0.0f, -124.0f}, 10.5f, 3.2f);
            add_tree_solid(v, idx, cols, {-100.0f, 0.0f, -180.0f}, 10.5f, 3.2f);
            add_snowman_solid(v, idx, cols, {-68.0f, 0.0f, -152.0f}, 1.3f, 0.0f);
            add_snowman_solid(v, idx, cols, {-126.0f, 0.0f, -152.0f}, 1.3f, 3.14f);
            add_snowball_fort_solid(v, idx, cols, {-62.0f, 0.0f, -142.0f}, 3.6f, 1.57f);
            add_snowball_fort_solid(v, idx, cols, {-98.0f, 0.0f, -138.0f}, 3.6f, -0.6f);
            add_barricade_solid(v, idx, cols,     {-128.0f, 0.0f, -162.0f}, 0.2f);
        } else if (t == 4u) {
            // District 5 (Mega East) 4x4 Village Maze Perimeter Landmarks!
            for (int k = 0; k < 8; ++k) {
                f32 cx = 54.0f + static_cast<f32>(k) * 13.0f;
                add_lollipop_solid(v, idx, cols, {cx, 0.0f, -195.0f}, 5.0f, 1.25f, 0.0f, bulbs[k % 4]);
                add_cane_solid(v, idx, cols, {cx, 0.0f, -109.0f}, 6.8f, 0.36f, 3.14f);
            }
        } else if (t == 5u) {
            // District 6 Promenade + District 7 Far North Belltower Citadel trees, presents & crouch cover!
            add_tree_solid(v, idx, cols, {-36.0f, 0.0f, -334.0f}, 11.5f, 3.4f);
            add_tree_solid(v, idx, cols, { 36.0f, 0.0f, -334.0f}, 11.5f, 3.4f);
            add_tree_solid(v, idx, cols, {-28.0f, 0.0f, -260.0f}, 9.5f, 3.0f);
            add_tree_solid(v, idx, cols, { 28.0f, 0.0f, -260.0f}, 9.5f, 3.0f);
            for (int k = 0; k < 6; ++k) {
                f32 px = (k < 3) ? -18.0f : 18.0f;
                f32 pz = -284.0f - static_cast<f32>(k % 3) * 12.0f;
                add_present_solid(v, idx, cols, {px, 0.0f, pz}, {2.2f, 2.0f, 2.2f}, wrap_pal[k % 5], rib_pal[k % 3], tr.range_f32(-0.5f, 0.5f));
            }
            add_snowball_fort_solid(v, idx, cols, {-10.0f, 0.0f, -206.0f}, 3.6f,  0.35f);
            add_snowball_fort_solid(v, idx, cols, { 10.0f, 0.0f, -206.0f}, 3.6f, -0.35f);
            add_snowball_fort_solid(v, idx, cols, {-10.0f, 0.0f, -298.0f}, 3.6f,  0.35f);
            add_snowball_fort_solid(v, idx, cols, { 10.0f, 0.0f, -298.0f}, 3.6f, -0.35f);
            add_sleigh_solid(v, idx, cols,        {  0.0f, 0.0f, -314.0f}, 0.0f);
        } else {
            // Workers 6 & 7 scatter solid presents, toy clusters, snowmen & lollipops across District 1 & 3!
            for (int k = 0; k < 18; ++k) {
                f32 x = tr.range_f32(-27.0f, 27.0f);
                f32 z = (t == 6u) ? tr.range_f32(-27.0f, 27.0f) : tr.range_f32(-186.0f, -138.0f);
                // Keep spawn runway, enterable flank houses (|x|>14.5), special props, pavilion & archways clear!
                if (t == 6u && (std::fabs(x) < 10.0f || std::fabs(x) > 14.5f || std::fabs(z) < 12.0f || std::fabs(z - 15.0f) < 4.5f)) continue;
                if (t == 7u && (std::fabs(x) < 12.0f || std::fabs(x) > 22.0f) && std::fabs(z + 152.0f) < 12.0f) continue;
                u32 pick = tr.next_u32() % 4u;
                if (pick == 0u) add_present_solid(v, idx, cols, {x, 0.0f, z}, {tr.range_f32(1.1f, 1.9f), tr.range_f32(1.0f, 1.7f), tr.range_f32(1.1f, 1.9f)}, wrap_pal[k % 5], rib_pal[k % 3], tr.range_f32(0, kTwoPi));
                else if (pick == 1u) add_toys_solid(v, idx, cols, {x, 0.0f, z}, 1.0f, tr.range_f32(0, kTwoPi));
                else if (pick == 2u) add_lollipop_solid(v, idx, cols, {x, 0.0f, z}, 3.4f, 0.95f, tr.range_f32(0, kTwoPi), bulbs[k % 4]);
                else add_snowman_solid(v, idx, cols, {x, 0.0f, z}, 0.95f, tr.range_f32(0, kTwoPi));
            }
        }
    });
    merge_chunks(out, chunks);

    // Solid collider for the L1 Elf DJ Booth desk (so you never walk through the turntables!)
    out.colliders.push_back({{12.5f - 1.9f, 0.0f, 4.0f - 0.8f}, {12.5f + 1.9f, 1.75f, 4.0f + 0.8f}});

    // 48 Hungry Christmas Creatures spaced in fair 2-3 creature tactical pockets across ALL 7 MEGA-DISTRICTS!
    const CastKind cycle[5] = {CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::Reindeer, CastKind::PolarBear};
    const Vec3 d1_spots[8] = {
        {-13.5f, 1.0f, -2.0f}, { 13.5f, 1.0f, -2.0f}, {-13.5f, 1.0f, -20.0f}, { 13.5f, 1.0f, -20.0f},
        {  0.0f, 1.0f,-16.5f}, {-21.5f, 1.0f, -1.5f}, { 21.5f, 1.0f,  -1.5f}, {  0.0f, 1.0f, -27.5f},
    };
    for (int i = 0; i < 8; ++i) {
        add_target(out, cycle[i % 5], d1_spots[i], {(i % 2 ? 1.0f : 0.0f), 0.0f, (i % 2 ? 0.0f : 1.0f)}, 2.4f, 1.35f);
    }
    // District 2 (Lower 3x3 Village Maze)
    for (int i = 0; i < 8; ++i) {
        add_target(out, cycle[i % 4], {(i % 2 ? 9.0f : -9.0f), 1.0f, -44.0f - i * 8.5f}, {1, 0, 0}, 3.5f, 1.55f);
    }
    // District 3 (Grand Central Crossroads)
    for (int i = 0; i < 6; ++i) {
        f32 a = static_cast<f32>(i) * (kTwoPi / 6.0f);
        add_target(out, cycle[(i + 1) % 5], {std::cos(a) * 18.0f, 1.05f, -152.0f + std::sin(a) * 18.0f}, {1, 0, 0}, 3.5f, 1.5f);
    }
    // District 4 (Mega West Frozen Igloo Highlands)
    for (int i = 0; i < 8; ++i) {
        f32 a = static_cast<f32>(i) * (kTwoPi / 8.0f);
        add_target(out, (i % 3 == 0 ? CastKind::Reindeer : CastKind::Penguin), {-100.0f + std::cos(a) * 28.0f, 1.05f, -152.0f + std::sin(a) * 24.0f}, {std::sin(a), 0, -std::cos(a)}, 4.0f, 1.8f);
    }
    // District 5 (Mega East 4x4 Village Maze)
    for (int i = 0; i < 8; ++i) {
        f32 a = static_cast<f32>(i) * (kTwoPi / 8.0f);
        add_target(out, (i % 2 ? CastKind::Reindeer : CastKind::PolarBear), {100.0f + std::cos(a) * 28.0f, 1.1f, -152.0f + std::sin(a) * 24.0f}, {1, 0, 0}, 4.0f, 1.5f);
    }
    // District 6 (North Evergreen Promenade) & District 7 (Far North Belltower Citadel)
    for (int i = 0; i < 5; ++i) {
        add_target(out, cycle[i % 5], {-20.0f + i * 10.0f, 1.1f, -220.0f - (i % 2) * 26.0f}, {0, 0, 1}, 4.0f, 1.65f);
    }
    for (int i = 0; i < 5; ++i) {
        add_target(out, cycle[(i + 2) % 5], {-22.0f + i * 11.0f, 1.1f, -292.0f - (i % 2) * 18.0f}, {1, 0, 0}, 4.0f, 1.7f);
    }

    // Bonus Pickups, 3 Optional Indoor Bubble-Blower Jetpacks & 5 Hidden Secret Areas!
    out.pickups.push_back({PickupKind::UltimateTreatJar,   {   0.0f, 3.25f,    4.8f}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {  -7.2f, 1.10f,   18.0f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {   7.2f, 1.10f,   18.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        {   0.0f, 1.10f,  -72.0f}});
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {  21.5f, 5.75f,   15.0f}});  // SE Sniper Rooftop reward!
    out.pickups.push_back({PickupKind::SuperHotCocoa,      {-100.0f, 1.10f, -152.0f}});  // Inside West Gazebo!
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {  87.5f, 1.10f, -142.0f}});  // Inside East 4x4 Maze!
    out.pickups.push_back({PickupKind::WarmMilkMug,        {   0.0f, 3.30f, -232.0f}});  // Crown of North Promenade Hill!
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {   0.0f, 1.10f, -296.0f}});  // Far North Citadel Plaza!
    // OPTIONAL FINDABLE EQUIPMENT: Colorful Bubble-Blower Jetpacks tucked inside Enterable Sniper Houses!
    out.pickups.push_back({PickupKind::BubbleJetpack,      { -21.5f, 1.15f,  -18.0f}});  // District 1 NW Sniper House
    out.pickups.push_back({PickupKind::BubbleJetpack,      { 137.5f, 1.15f, -182.0f}});  // District 5 Far-East Maze House
    out.pickups.push_back({PickupKind::BubbleJetpack,      { -34.0f, 1.15f, -246.0f}});  // District 6 West Barracks House

    add_secret(out, {   0.0f, 2.25f,   -4.8f}, 3.6f, PickupKind::GoldenStarCookie, "BEHIND PAVILION TREE (1-UP!)");
    add_secret(out, {-146.0f, 0.00f, -188.0f}, 6.0f, PickupKind::UltimateTreatJar, "FAR-WEST IGLOO GROTTO!");
    add_secret(out, {-146.0f, 0.00f, -116.0f}, 6.0f, PickupKind::SuperHotCocoa,    "SOUTHWEST GLACIER ALCOVE!");
    add_secret(out, { 146.0f, 0.00f, -188.0f}, 6.0f, PickupKind::WhippedCreamTank, "CANDY FOREST SECRET STASH!");
    add_secret(out, { -34.0f, 4.80f, -246.0f}, 4.5f, PickupKind::UltimateTreatJar, "BARRACKS SNIPER ROOFTOP LOFT!");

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

    // 6-Zone Giant Cross-Axis MEGA-MAP (~332m x 326m, true 5-10 min Doom/Duke exploration!):
    //   SOUTH FOYER BOULEVARD ([-32..32, 46..128]) -> GRAND CENTRAL ARENA ([-46..46, -46..46])
    //   -> MEGA WEST WING ([-166..-46, -46..46]) & MEGA EAST 4x4 VILLAGE MAZE ([46..166, -46..46])
    //   -> TWIN-CHAMBER NORTH SANCTUM & EXIT CITADEL ([-52..52, -198..-46])
    add_subdivided_floor_rect(out, -32.0f, 46.0f, 32.0f, 128.0f, 0.0f, 12, 16, floor_c, floor_m);
    add_wall_with_door(out, -32.0f,  46.0f, -32.0f, 128.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  32.0f,  46.0f,  32.0f, 128.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -32.0f, 128.0f,  32.0f, 128.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    // 4 Enterable South Foyer Sniper Houses paired with Double-Decker Tunnels + Shelter Gazebos!
    add_enterable_sniper_house(out, -21.0f,  66.0f, 0.0f, 3.9f, 3.9f, 4.35f, kDoorEast | kDoorSouth, 4, wall_c, wall_m, trim_c, trim_m, kDoorSouth);
    add_enterable_sniper_house(out, -21.0f,  92.0f, 0.0f, 3.9f, 3.9f, 4.35f, kDoorEast | kDoorNorth, 3, wall_c, wall_m, trim_c, trim_m, kDoorNorth);
    add_double_decker_tunnel  (out, -21.0f,  69.9f, -21.0f, 88.1f, 0.0f, 4.35f, 1.55f, wall_c, wall_m, trim_c, trim_m);
    add_enterable_sniper_house(out,  21.0f,  66.0f, 0.0f, 3.9f, 3.9f, 4.35f, kDoorWest | kDoorSouth, 4, wall_c, wall_m, trim_c, trim_m, kDoorSouth);
    add_enterable_sniper_house(out,  21.0f,  92.0f, 0.0f, 3.9f, 3.9f, 4.35f, kDoorWest | kDoorNorth, 3, wall_c, wall_m, trim_c, trim_m, kDoorNorth);
    add_double_decker_tunnel  (out,  21.0f,  69.9f,  21.0f, 88.1f, 0.0f, 4.35f, 1.55f, wall_c, wall_m, trim_c, trim_m);
    add_courtyard_gazebo(out, -11.0f,  84.0f, 0.0f, 2.9f, wall_c, wall_m);
    add_courtyard_gazebo(out,  11.0f,  84.0f, 0.0f, 2.9f, wall_c, wall_m);

    // Grand Central Arena (92x92m!) with open portals to N/S/E/W mega-wings (North wall spans -52..52 to seal North Sanctum!)
    add_subdivided_floor_rect(out, -46.0f, -46.0f, 46.0f, 46.0f, 0.0f, 22, 22, floor_c, floor_m);
    add_wall_with_door(out, -46.0f,  46.0f,  46.0f,  46.0f, 0.0f, wall_h, 1.8f, true,  true, 11.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -52.0f, -46.0f,  52.0f, -46.0f, 0.0f, wall_h, 1.8f, true,  true, 11.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -46.0f, -46.0f, -46.0f,  46.0f, 0.0f, wall_h, 1.8f, false, true, 11.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  46.0f, -46.0f,  46.0f,  46.0f, 0.0f, wall_h, 1.8f, false, true, 11.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);

    // MEGA West Wing ([-166..-46, -46..46]) — 3-TIER SUNKEN ICE CELLAR (-3.6m) + FAR-WEST SNOW HIGHLANDS + RED KEY!
    // Four non-overlapping ground slabs surrounding the sunken [-88..-62, -18..18] cellar basin (100% continuous floor!):
    add_subdivided_floor_rect(out,  -62.0f, -46.0f, -46.0f,  46.0f,  0.0f,  4, 16, floor_c, floor_m);
    add_subdivided_floor_rect(out, -166.0f, -46.0f, -88.0f,  46.0f,  0.0f, 14, 16, floor_c, floor_m);
    add_subdivided_floor_rect(out,  -88.0f, -46.0f, -62.0f, -18.0f,  0.0f,  6,  6, floor_c, floor_m);
    add_subdivided_floor_rect(out,  -88.0f,  18.0f, -62.0f,  46.0f,  0.0f,  6,  6, floor_c, floor_m);
    // Sunken Cellar Floor (-3.6m) + Subterranean Pit Walls + Descending East & North Staircases!
    add_subdivided_floor_rect(out, -88.0f, -18.0f, -62.0f,  18.0f, -3.6f, 6, 8, {0.42f, 0.84f, 1.0f}, MAT_GLACIAL_ICE);
    add_solid_box(out, {-89.2f, -3.6f, -19.0f}, {-88.0f, 0.0f,  19.0f}, wall_c, wall_m, 0.0f, false);
    add_solid_box(out, {-62.0f, -3.6f, -19.0f}, {-60.8f, 0.0f,  -4.0f}, wall_c, wall_m, 0.0f, false);
    add_solid_box(out, {-62.0f, -3.6f,   4.0f}, {-60.8f, 0.0f,  19.0f}, wall_c, wall_m, 0.0f, false);
    add_solid_box(out, {-88.0f, -3.6f,  18.0f}, {-62.0f, 0.0f,  19.2f}, wall_c, wall_m, 0.0f, false);
    add_solid_box(out, {-88.0f, -3.6f, -19.2f}, {-79.0f, 0.0f, -18.0f}, wall_c, wall_m, 0.0f, false);
    add_solid_box(out, {-71.0f, -3.6f, -19.2f}, {-62.0f, 0.0f, -18.0f}, wall_c, wall_m, 0.0f, false);
    add_stairs_x(out, 0.0f, -70.0f, -62.0f, 3.8f, -3.6f, 0.0f, 9, trim_c, trim_m);
    add_stairs(out, -75.0f, -10.0f, -18.0f, 3.8f, -3.6f, 0.0f, 9, trim_c, trim_m);
    // Overhead 2nd-story glass-ice catwalk spanning right over the Sunken Cellar!
    add_solid_box(out, {-88.0f, 4.0f, -3.0f}, {-62.0f, 4.5f, 3.0f}, trim_c, trim_m, 0.0f, false);
    add_stairs_x(out, 0.0f, -97.0f, -88.0f, 2.8f, 0.0f, 4.5f, 10, trim_c, trim_m);
    // Enterable Subterranean Hollow Igloo Den + Far-West Snow Highlands Igloo Citadel hiding Peppermint Red Key!
    add_enterable_igloo_den(out, -76.0f, 10.0f, -3.6f, 3.9f, kDoorNorth | kDoorEast, 0);
    add_enterable_sniper_house(out, -104.0f,  26.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorEast | kDoorSouth, 3, wall_c, wall_m, trim_c, trim_m);
    add_enterable_sniper_house(out, -104.0f, -26.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorEast | kDoorNorth, 4, wall_c, wall_m, trim_c, trim_m);
    add_enterable_igloo_den   (out, -138.0f,  22.0f, 0.0f, 4.0f, kDoorSouth | kDoorEast, 2, kDoorSouth);
    add_enterable_igloo_den   (out, -138.0f,   0.0f, 0.0f, 4.1f, kDoorNorth | kDoorSouth | kDoorEast, 2, kDoorNorth | kDoorSouth);
    add_enterable_igloo_den   (out, -138.0f, -22.0f, 0.0f, 4.0f, kDoorNorth | kDoorEast, 2, kDoorNorth);
    add_double_decker_tunnel  (out, -138.0f,   4.1f, -138.0f,  18.0f, 0.0f, 4.35f, 1.55f, wall_c, wall_m, trim_c, trim_m);
    add_double_decker_tunnel  (out, -138.0f, -18.0f, -138.0f,  -4.1f, 0.0f, 4.35f, 1.55f, wall_c, wall_m, trim_c, trim_m);
    add_snow_hill(out, -118.0f,  -26.0f, 10.0f, 8.5f, 0.0f, 2.4f, 5, floor_c, floor_m);
    add_snow_hill(out, -118.0f,   26.0f, 10.0f, 8.5f, 0.0f, 2.4f, 5, floor_c, floor_m);
    add_courtyard_gazebo(out, -118.0f, 0.0f, 0.0f, 3.2f, wall_c, wall_m);
    add_evergreen_hedge(out,  -104.0f, -10.0f, 0.0f, 2.6f, 0.85f);
    add_evergreen_hedge(out,  -104.0f,  10.0f, 0.0f, 2.6f, 0.85f);
    add_key_spawn(out, KeyColor::PeppermintRed, {-138.0f, 1.35f, 0.0f});  // Inside Far-West Center Igloo Citadel!

    add_wall_with_door(out, -166.0f, -46.0f, -166.0f,  46.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -166.0f, -46.0f,  -46.0f, -46.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -166.0f,  46.0f,  -46.0f,  46.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);

    // MEGA East Wing ([46..166, -46..46]) — LOCKED BY PEPPERMINT RED DOOR! 4x4 16-House Village Maze + Indoor Blue Key!
    add_subdivided_floor_rect(out, 46.0f, -46.0f, 166.0f, 46.0f, 0.0f, 18, 16, floor_c, floor_m);
    add_wall_with_door(out, 166.0f, -46.0f, 166.0f,  46.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  46.0f, -46.0f, 166.0f, -46.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  46.0f,  46.0f, 166.0f,  46.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_locked_door(out, KeyColor::PeppermintRed, {45.2f, 0.0f, -11.0f}, {46.8f, 8.5f, 11.0f}, 8.6f);
    // 4x4 Enterable House & Igloo Village Maze (16 enterable buildings + Double-Decker Tunnels!)
    add_village_house_maze(out, 52.0f, -42.0f, 160.0f, 42.0f, 0.0f, 4, 4, rng, wall_c, wall_m, trim_c, trim_m, false);
    add_key_spawn(out, KeyColor::GlacierBlue, {146.5f, 1.35f, -10.5f});  // Centered inside Far-East Master House!

    // MEGA North Sanctum & Twin-Chamber Exit Citadel ([-52..52, -198..-46]) — LOCKED BY BLUE OR GOLD DOOR!
    add_subdivided_floor_rect(out, -52.0f, -198.0f, 52.0f, -46.0f, 0.0f, 18, 22, floor_c, floor_m);
    add_wall_with_door(out, -52.0f, -198.0f, -52.0f,  -46.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out,  52.0f, -198.0f,  52.0f,  -46.0f, 0.0f, wall_h, 1.8f, false, false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    add_wall_with_door(out, -52.0f, -198.0f,  52.0f, -198.0f, 0.0f, wall_h, 1.8f, true,  false, 0, 0, wall_c, wall_m, trim_c, trim_m);
    // Grand Mid-Citadel Archway separating Lower Cloister & Upper Exit Citadel!
    add_wall_with_door(out, -52.0f, -120.0f,  52.0f, -120.0f, 0.0f, wall_h, 1.8f, true,  true, 12.0f, 8.5f, wall_c, wall_m, trim_c, trim_m);
    // Lower North Cloister Sniper Houses + Upper Exit Citadel Guard Houses & Gazebos!
    add_enterable_sniper_house(out, -34.0f,  -84.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorEast | kDoorSouth | kDoorNorth, 2, wall_c, wall_m, trim_c, trim_m);
    add_enterable_sniper_house(out,  34.0f,  -84.0f, 0.0f, 4.1f, 4.1f, 4.35f, kDoorWest | kDoorSouth | kDoorNorth, 1, wall_c, wall_m, trim_c, trim_m);
    add_enterable_sniper_house(out, -34.0f, -156.0f, 0.0f, 4.2f, 4.2f, 4.35f, kDoorEast | kDoorSouth, 2, wall_c, wall_m, trim_c, trim_m);
    add_enterable_sniper_house(out,  34.0f, -156.0f, 0.0f, 4.2f, 4.2f, 4.35f, kDoorWest | kDoorSouth, 1, wall_c, wall_m, trim_c, trim_m);
    add_courtyard_gazebo(out, -17.0f, -156.0f, 0.0f, 3.1f, wall_c, wall_m);
    add_courtyard_gazebo(out,  17.0f, -156.0f, 0.0f, 3.1f, wall_c, wall_m);
    add_snow_hill(out, -22.0f, -138.0f, 9.5f, 8.0f, 0.0f, 2.0f, 4, floor_c, floor_m);
    add_snow_hill(out,  22.0f, -138.0f, 9.5f, 8.0f, 0.0f, 2.0f, 4, floor_c, floor_m);
    bool three_keys = (lvl >= 6u);
    add_locked_door(out, three_keys ? KeyColor::GoldenStar : KeyColor::GlacierBlue,
                    {-11.0f, 0.0f, -46.8f}, {11.0f, 8.5f, -45.2f}, 8.6f);

    // South Park Rolling Stepped Hills + Cozy Shelter Gazebos & Tall Pine Cover Hedges inside the Grand Central Arena!
    add_snow_hill(out, -18.0f,  18.0f, 8.5f, 7.5f, 0.0f, 1.8f, 4, floor_c, floor_m);
    add_snow_hill(out,  18.0f,  18.0f, 8.5f, 7.5f, 0.0f, 1.8f, 4, floor_c, floor_m);
    add_courtyard_gazebo(out, -14.0f,  32.0f, 0.0f, 3.0f, wall_c, wall_m);
    add_courtyard_gazebo(out,  14.0f,  32.0f, 0.0f, 3.0f, wall_c, wall_m);
    add_courtyard_gazebo(out, -14.0f, -32.0f, 0.0f, 3.0f, wall_c, wall_m);
    add_courtyard_gazebo(out,  14.0f, -32.0f, 0.0f, 3.0f, wall_c, wall_m);
    add_evergreen_hedge(out,  -9.5f,  10.0f, 0.0f, 2.1f, 0.80f);
    add_evergreen_hedge(out,   9.5f,  10.0f, 0.0f, 2.1f, 0.80f);
    add_evergreen_hedge(out,  -9.5f, -10.5f, 0.0f, 2.1f, 0.80f);
    add_evergreen_hedge(out,   9.5f, -10.5f, 0.0f, 2.1f, 0.80f);
    add_evergreen_hedge(out, -11.0f, -58.0f, 0.0f, 2.9f, 0.85f);
    add_evergreen_hedge(out,  11.0f, -58.0f, 0.0f, 2.9f, 0.85f);

    // Elevated 2nd-Story Doom Balconies & Climbable Ramps inside the Grand Arena!
    add_solid_box(out, {-44.0f, 3.6f, -30.0f}, {-32.0f, 4.4f, 30.0f}, trim_c, trim_m, 0.0f, true);
    add_solid_box(out, { 32.0f, 3.6f, -30.0f}, { 44.0f, 4.4f, 30.0f}, trim_c, trim_m, 0.0f, true);
    add_stairs(out,  38.0f, 38.0f, 30.0f, 3.2f, 0.0f, 4.4f, 10, trim_c, trim_m);
    // Overhead skybridge linking East Balcony to West Balcony!
    add_solid_box(out, {-32.0f, 4.0f, -24.0f}, {32.0f, 4.5f, -18.0f}, trim_c, trim_m, 0.0f, true);
    if (three_keys) {
        // 3-Key Progression (L6, L7, L9, L10): East Balcony -> Unlock BLUE Skybridge Door -> Grab GOLDEN STAR KEY!
        add_solid_box(out, {-12.0f, 4.5f, -25.0f}, { 12.0f, 10.5f, -24.0f}, wall_c, wall_m, 0.0f, false);
        add_solid_box(out, {-12.0f, 4.5f, -18.0f}, { 12.0f, 10.5f, -17.0f}, wall_c, wall_m, 0.0f, false);
        add_locked_door(out, KeyColor::GlacierBlue, {-1.0f, 4.5f, -24.0f}, {1.0f, 10.2f, -18.0f}, 6.0f);
        add_key_spawn(out, KeyColor::GoldenStar, {-38.0f, 5.8f, -21.0f});
    } else {
        add_stairs(out, -38.0f, 38.0f, 30.0f, 3.2f, 0.0f, 4.4f, 10, trim_c, trim_m);
    }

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
            add_lollipop_solid(out.vertices, out.indices, out.colliders, {bx * 0.62f, 0.0f, bz * 0.62f}, 7.2f, 2.0f, a, wrap_pal[(k + 1) % 5]);
        }
        // Central Surreal Carousel Canopy Ring + Solid Centerpiece Tree!
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f, 11.5f, 0.0f}, {1, 0, 0}, {0, 0, 1}, 12.0f, 0.65f, 26, 8, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 5.2f);
        add_tree_solid(out.vertices, out.indices, out.colliders, {0.0f, 0.0f, 0.0f}, 11.0f, 3.6f);
    } else if (lvl == 7u) {
        // L7: Polar Bear Glacier Palace — Royal Crimson Velvet Carpet + Mirrored Colonnade + Frozen Waterfalls!
        mesh_add_box(out.vertices, out.indices, {-4.5f, 0.02f, -192.0f}, {4.5f, 0.14f, 124.0f}, {0.90f, 0.06f, 0.14f}, MAT_VELVET_WOOL, 0.15f);
        for (int k = -3; k <= 3; ++k) {
            f32 z = static_cast<f32>(k) * 12.0f;
            add_solid_box(out, {-16.0f, 0.0f, z - 1.6f}, {-12.8f, 16.5f, z + 1.6f}, {0.48f, 0.86f, 1.0f}, MAT_GLACIAL_ICE, 0.0f, true);
            add_solid_box(out, { 12.8f, 0.0f, z - 1.6f}, { 16.0f, 16.5f, z + 1.6f}, {0.48f, 0.86f, 1.0f}, MAT_GLACIAL_ICE, 0.0f, true);
        }
        // Frozen glowing waterfalls framing the Far-West & Far-East Palace walls!
        mesh_add_box(out.vertices, out.indices, {-164.5f, 0.0f, -16.0f}, {-162.5f, 17.5f, 16.0f}, {0.35f, 0.94f, 1.0f}, MAT_GLACIAL_ICE, 2.2f);
        mesh_add_box(out.vertices, out.indices, { 162.5f, 0.0f, -16.0f}, { 164.5f, 17.5f, 16.0f}, {0.35f, 0.94f, 1.0f}, MAT_GLACIAL_ICE, 2.2f);
    } else if (lvl == 9u) {
        // L9: Neon Gift Vault — Towering 12m Solid Present Skyscrapers across the Mega-Vault!
        const Vec3 towers[8] = {
            {-22, 0, -22}, {22, 0, -22}, {-22, 0, 22}, {22, 0, 22},
            {-154, 0, -34}, {-154, 0, 34}, {-34, 0, -182}, {34, 0, -182},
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
        add_tree_solid(out.vertices, out.indices, out.colliders, {0.0f, 0.0f, 0.0f}, 14.0f, 4.4f);
    }

    // Rich Lighting Pool across all 6 mega-zones (GameWorld picks 20 closest dynamically!)
    const Vec3 light_spots[16] = {
        {0, 10, 104}, {0, 10, 68}, {0, 14, 0}, {-28, 11, -24}, {28, 11, -24},
        {-28, 11, 24}, {28, 11, 24}, {-76, 12, 0}, {-132, 12, 0}, {80, 12, 0},
        {138, 12, 0}, {-132, 10, -28}, {138, 10, 28}, {0, 12, -84}, {0, 12, -152}, {0, 10, -188},
    };
    for (int i = 0; i < 16; ++i) {
        add_light(out, light_spots[i], 48.0f, (i % 2 == 0) ? light_c : accent_c, 34.0f);
    }

    // Multi-threaded thematic SOLID prop decoration across Foyer Boulevard, West Highlands & Twin North Citadel!
    constexpr u32 kTasks = 4u;
    std::vector<MeshChunk> chunks(kTasks);
    const u64 bseed = rng.next_u64();
    parallel_for(kTasks, [&](u32 t) {
        auto& v    = chunks[t].verts;
        auto& idx  = chunks[t].indices;
        auto& cols = chunks[t].colliders;
        Rng tr(bseed ^ (0x517CC1B727220A95ULL * (t + 1)));
        for (int k = 0; k < 12; ++k) {
            f32 px = 0.0f, pz = 0.0f;
            if (t == 0u) {
                px = tr.range_f32(-27.0f, 27.0f);
                pz = tr.range_f32(52.0f, 120.0f);
                if (std::fabs(px) < 13.0f || pz > 106.0f || std::fabs(pz - 66.0f) < 6.8f || std::fabs(pz - 92.0f) < 6.8f) continue;
            } else if (t == 1u) {
                px = tr.range_f32(-160.0f, -148.0f);
                pz = tr.range_f32(-40.0f, 40.0f);
                if (std::fabs(pz) < 10.0f) continue;
            } else if (t == 2u) {
                px = tr.range_f32(-44.0f, 44.0f);
                pz = tr.range_f32(-112.0f, -54.0f);
                if (std::fabs(px) < 12.0f || (std::fabs(px) > 22.0f && std::fabs(pz + 84.0f) < 9.0f)) continue;
            } else {
                px = tr.range_f32(-44.0f, 44.0f);
                pz = tr.range_f32(-186.0f, -128.0f);
                if (std::fabs(px) < 12.0f || (std::fabs(px) > 22.0f && std::fabs(pz + 156.0f) < 9.0f)) continue;
            }
            u32 p = (k + lvl) % 6u;
            if (p == 0u) add_present_solid(v, idx, cols, {px, 0.0f, pz}, {1.9f, 1.7f, 1.9f}, wrap_pal[k % 5], rib_pal[k % 3], tr.range_f32(0, kTwoPi));
            else if (p == 1u) add_tree_solid(v, idx, cols, {px, 0.0f, pz}, 6.8f, 2.2f);
            else if (p == 2u) add_cane_solid(v, idx, cols, {px, 0.0f, pz}, 5.5f, 0.34f, tr.range_f32(0, kTwoPi));
            else if (p == 3u) add_nutcracker_solid(v, idx, cols, {px, 0.0f, pz}, 1.25f, tr.range_f32(0, kTwoPi));
            else if (p == 4u) add_lamp_solid(v, idx, cols, {px, 0.0f, pz}, 5.4f, light_c);
            else add_snowman_solid(v, idx, cols, {px, 0.0f, pz}, 1.15f, tr.range_f32(0, kTwoPi));
        }
    });
    merge_chunks(out, chunks);

    // Solid collider for the Elf DJ Booth desk!
    out.colliders.push_back({{-1.9f, 0.0f, 68.0f - 0.8f}, {1.9f, 1.75f, 68.0f + 0.8f}});

    // Waist-High (1.20m) Tactical Crouch Cover Ring across Foyer Boulevard, Central Arena, West Highlands & Twin North Citadel!
    add_snowball_fort_solid(out.vertices, out.indices, out.colliders, {-11.0f, 0.0f,  100.0f}, 3.6f,  0.30f);
    add_snowball_fort_solid(out.vertices, out.indices, out.colliders, { 11.0f, 0.0f,  100.0f}, 3.6f, -0.30f);
    for (int k = 0; k < 8; ++k) {
        f32 a = static_cast<f32>(k) * (kTwoPi / 8.0f) + 0.39f;
        f32 r_cov = (k % 2 == 0) ? 14.5f : 27.5f;
        Vec3 cp{std::cos(a) * r_cov, 0.0f, std::sin(a) * r_cov};
        f32 yaw = std::atan2(-cp.x, -cp.z);
        if (k % 3 == 0)      add_snowball_fort_solid(out.vertices, out.indices, out.colliders, cp, 3.6f, yaw);
        else if (k % 3 == 1) add_barricade_solid(out.vertices, out.indices, out.colliders, cp, yaw);
        else                 add_sleigh_solid(out.vertices, out.indices, out.colliders, cp, yaw);
    }
    add_snowball_fort_solid(out.vertices, out.indices, out.colliders, {-54.0f, 0.0f, -12.0f}, 3.4f, 1.57f);
    add_barricade_solid(out.vertices, out.indices, out.colliders,     {-54.0f, 0.0f,  12.0f}, 1.57f);
    add_snowball_fort_solid(out.vertices, out.indices, out.colliders, {-12.0f, 0.0f, -66.0f}, 3.6f,  0.35f);
    add_sleigh_solid(out.vertices, out.indices, out.colliders,        { 12.0f, 0.0f, -66.0f}, -0.35f);
    add_barricade_solid(out.vertices, out.indices, out.colliders,     {  0.0f, 0.0f, -96.0f}, 0.0f);
    add_snowball_fort_solid(out.vertices, out.indices, out.colliders, {-12.0f, 0.0f, -142.0f}, 3.6f,  0.35f);
    add_snowball_fort_solid(out.vertices, out.indices, out.colliders, { 12.0f, 0.0f, -142.0f}, 3.6f, -0.35f);
    add_sleigh_solid(out.vertices, out.indices, out.colliders,        {  0.0f, 0.0f, -170.0f}, 0.0f);

    add_exit_candy_gate(out, {0.0f, 0.0f, -189.0f}, accent_c);

    // 48 Hungry Cast (Candy Canes, Elves, Penguins, Reindeer & Polar Bears!) across ALL 6 MEGA-ZONES + Boss Encounters!
    const CastKind cycle[5] = {CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::Reindeer, CastKind::PolarBear};
    for (int i = 0; i < 48; ++i) {
        f32 px = 0, py = 1.05f, pz = 0;
        if (i < 8)       { px = -14.0f + (i % 4) * 9.3f; pz = (i < 4) ? 90.0f : 62.0f; }
        else if (i < 16) { f32 a = (i - 8) * (kTwoPi / 8.0f); px = std::cos(a) * 24.0f; pz = std::sin(a) * 24.0f; }
        else if (i < 22) { px = -76.0f + rng.range_f32(-9.0f, 9.0f); pz = rng.range_f32(-12.0f, 12.0f); py = -2.55f; }
        else if (i < 30) { px = -124.0f + rng.range_f32(-22.0f, 22.0f); pz = rng.range_f32(-32.0f, 32.0f); }
        else if (i < 40) { px = 104.0f + rng.range_f32(-42.0f, 42.0f); pz = rng.range_f32(-32.0f, 32.0f); }
        else             { px = rng.range_f32(-32.0f, 32.0f); pz = (i < 44) ? rng.range_f32(-112.0f, -58.0f) : rng.range_f32(-180.0f, -130.0f); }
        add_target(out, cycle[(i + lvl) % 5], {px, py, pz}, {rng.range_f32(-1, 1), 0, rng.range_f32(-1, 1)}, 3.5f, 1.5f);
    }
    if (lvl == 2u) {
        // L2 ICONIC BOSS: Giant Pterodactyl soaring over the Central Crystal Roost!
        add_target(out, CastKind::Pterodactyl, {0.0f, 11.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 12.0f, 0.9f);
    } else if (lvl == 10u) {
        // L10 FINAL BOSS: 3-Phase Santa Claus in Santa's Grand Workshop!
        add_target(out, CastKind::SantaBoss, {0.0f, 1.35f, -12.0f}, {1.0f, 0.0f, 0.0f}, 8.0f, 1.0f);
    }

    // Standard Bonus Pickups, 3 Indoor Optional Bubble-Blower Jetpacks & 5 Hidden Secret Areas!
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {   0.0f, 1.1f,   94.0f}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   { -18.0f, 1.1f,   26.0f}});
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {  18.0f, 1.1f,  -26.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        { -62.0f, 1.1f,    0.0f}});
    out.pickups.push_back({PickupKind::SuperHotCocoa,      {-118.0f, 1.1f,    0.0f}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {  92.5f, 1.1f,   10.5f}});  // Inside East 4x4 Maze!
    out.pickups.push_back({PickupKind::WarmMilkMug,        {   0.0f, 1.1f,  -88.0f}});  // North Cloister!
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {   0.0f, 1.1f, -148.0f}});  // Upper North Citadel!
    out.pickups.push_back({PickupKind::UltimateTreatJar,   {   0.0f, 5.6f,  -21.0f}});  // Crown of Central Skybridge!
    // OPTIONAL FINDABLE EQUIPMENT: Bubble-Blower Jetpacks tucked inside Enterable Houses!
    out.pickups.push_back({PickupKind::BubbleJetpack,      { -21.0f, 1.15f,  66.0f}});
    out.pickups.push_back({PickupKind::BubbleJetpack,      {-104.0f, 1.15f,  26.0f}});
    out.pickups.push_back({PickupKind::BubbleJetpack,      {  34.0f, 1.15f, -84.0f}});

    add_secret(out, {-156.0f, 0.0f,  -36.0f}, 6.0f, PickupKind::GoldenStarCookie, "FAR-WEST GLACIER VAULT (1-UP!)");
    add_secret(out, {-156.0f, 0.0f,   36.0f}, 6.0f, PickupKind::SuperHotCocoa,    "SOUTHWEST HIGHLANDS GROTTO!");
    add_secret(out, { 156.0f, 0.0f,   36.0f}, 6.0f, PickupKind::UltimateTreatJar, "FAR-EAST MAZE TREAT ALCOVE!");
    add_secret(out, { -38.0f, 4.4f,  -24.0f}, 4.5f, PickupKind::WhippedCreamTank, "UPPER BALCONY SECRET STASH!");
    add_secret(out, { -34.0f, 4.8f, -156.0f}, 4.5f, PickupKind::UltimateTreatJar, "CITADEL GUARDHOUSE ROOFTOP!");

    // Interactive World Situations (8-Bit Retro Gift, Rainbow Hallucination Plant & Elf DJ Booth!)
    out.special_props.push_back({SpecialPropKind::Retro8BitGift,      { 10.5f, 0.0f,  98.0f}, 2.5f, 14.0f});
    out.special_props.push_back({SpecialPropKind::HallucinationPlant, {-10.5f, 0.0f,  98.0f}, 2.5f, 14.0f});
    out.special_props.push_back({SpecialPropKind::ElfDjBooth,         {  0.0f, 0.0f,  68.0f}, 3.5f, 14.5f});

    out.spawn_pos = {0.0f, 1.3f, 114.0f};
    out.spawn_rot = Quat::identity();
}

// =================================================================================================
// ALL 3 ENCLOSED PURE 6DoF SKY MEGA-MAPS (360m x 140m x 560m! L3 Canyon, L5 Tunnel, L8 Comet Trench!)
// 100% VISIBLE ARCHITECTURAL BOUNDARIES + 5 HIDDEN CRYSTAL SECRET GROTTOES EACH!
// =================================================================================================
void generate_6dof_megamap(u32 lvl, Rng& rng, LevelData& out) {
    const Vec3 col_snow  = {0.90f, 0.95f, 1.00f};
    const Vec3 col_ice   = {0.48f, 0.84f, 1.00f};
    const Vec3 col_gold  = {1.00f, 0.86f, 0.34f};
    const Vec3 col_cyan  = {0.28f, 0.96f, 1.00f};
    const Vec3 col_pink  = {1.00f, 0.34f, 0.90f};

    f32 hx = 180.0f, hy = 70.0f, hz = 280.0f;
    Vec3 wall_col   = (lvl == 5u) ? Vec3{0.34f, 0.24f, 0.88f} : (lvl == 8u ? Vec3{0.22f, 0.38f, 0.72f} : col_ice);
    Vec3 rib_col    = (lvl == 5u) ? col_pink : (lvl == 8u ? col_gold : col_snow);
    Vec3 beacon_col = (lvl == 5u) ? col_cyan : (lvl == 8u ? col_pink : col_gold);
    bool full_ceil  = (lvl == 5u);  // L5 is a 100% enclosed Descent crystal tunnel cavern!

    // 100% VISIBLE PHYSICAL BOUNDARIES (Zero invisible walls!)
    add_visible_6dof_enclosure(out, hx, hy, hz, col_snow, MAT_POWDER_SNOW, wall_col, MAT_GLACIAL_ICE, rib_col, beacon_col, full_ceil);

    // TRUE DESCENT 2-TIER 3D MEGA-CAVERN SPLIT (Upper Sky Gallery y > 0 & Deep Glacial Abyss y < -4)
    // Pierced by 5 glowing Vertical Flight Elevator Shafts at z = +180, +90, 0, -90, -180!
    const f32 deck_y0 = -4.0f, deck_y1 = -1.2f;
    add_solid_box(out, {-hx, deck_y0, -hz}, {-26.0f, deck_y1,  hz}, wall_col * 0.85f, MAT_GLACIAL_ICE, 0.0f, false);
    add_solid_box(out, { 26.0f, deck_y0, -hz}, { hx, deck_y1,  hz}, wall_col * 0.85f, MAT_GLACIAL_ICE, 0.0f, false);
    add_solid_box(out, {-26.0f, deck_y0,  204.0f}, {26.0f, deck_y1,    hz}, wall_col * 0.85f, MAT_GLACIAL_ICE, 0.0f, false);
    add_solid_box(out, {-26.0f, deck_y0,  114.0f}, {26.0f, deck_y1, 156.0f}, wall_col * 0.85f, MAT_GLACIAL_ICE, 0.0f, false);
    add_solid_box(out, {-26.0f, deck_y0,   24.0f}, {26.0f, deck_y1,  66.0f}, wall_col * 0.85f, MAT_GLACIAL_ICE, 0.0f, false);
    add_solid_box(out, {-26.0f, deck_y0,  -66.0f}, {26.0f, deck_y1, -24.0f}, wall_col * 0.85f, MAT_GLACIAL_ICE, 0.0f, false);
    add_solid_box(out, {-26.0f, deck_y0, -156.0f}, {26.0f, deck_y1,-114.0f}, wall_col * 0.85f, MAT_GLACIAL_ICE, 0.0f, false);
    add_solid_box(out, {-26.0f, deck_y0,     -hz}, {26.0f, deck_y1,-204.0f}, wall_col * 0.85f, MAT_GLACIAL_ICE, 0.0f, false);
    // Glowing descent rings marking each of the 5 Vertical Flight Shafts!
    const f32 shaft_z[5] = {180.0f, 90.0f, 0.0f, -90.0f, -180.0f};
    for (int s = 0; s < 5; ++s) {
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f, deck_y1 + 0.3f, shaft_z[s]}, {1, 0, 0}, {0, 0, 1}, 23.0f, 0.48f, 24, 6, beacon_col, MAT_ORNAMENT_BRASS, 4.2f);
        add_light(out, {0.0f, -28.0f, shaft_z[s]}, 68.0f, (s % 2 == 1) ? col_pink : col_cyan, 28.0f);
    }
    // Lower Abyss 3D Descent Maze Baffle Pillars (forcing thrilling 3D banking & weaving!)
    add_solid_box(out, {-130.0f, -hy,  -54.0f}, {-28.0f, deck_y0, -48.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
    add_solid_box(out, {  28.0f, -hy,  -54.0f}, {130.0f, deck_y0, -48.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
    add_solid_box(out, { -62.0f, -hy,   46.0f}, { 62.0f, deck_y0,  52.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
    add_solid_box(out, { -70.0f, -hy, -142.0f}, { 70.0f, deck_y0,-136.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);

    // North Map Piece Star Chamber Wall (z = -218, Upper Cavern) with glowing portal sealed by Final Sky-Key!
    add_solid_box(out, {-hx, deck_y1, -221.0f}, {-24.0f, hy, -215.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
    add_solid_box(out, { 24.0f, deck_y1, -221.0f}, { hx, hy, -215.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
    add_solid_box(out, {-24.0f, 44.0f, -221.0f}, {24.0f, hy, -215.0f}, rib_col, MAT_POWDER_SNOW, 0.0f, false);

    // 2 Locked Sky-Barrier Gates on L3 (Red + Blue) and 3 on L5 & L8 (Red + Blue + Gold)!
    bool three_sky_keys = (lvl >= 5u);
    add_key_spawn(out, KeyColor::PeppermintRed, {118.0f, 30.0f, 76.0f});
    add_locked_door(out, KeyColor::PeppermintRed, {-28.0f, -hy, -53.5f}, {28.0f, deck_y0, -48.5f}, 62.0f);
    add_key_spawn(out, KeyColor::GlacierBlue, {-104.0f, -32.0f, -118.0f});
    if (three_sky_keys) {
        add_solid_box(out, {-hx, deck_y1,  -36.0f}, {-86.0f, hy,  -32.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, false);
        add_solid_box(out, {-hx, deck_y1, -112.0f}, {-86.0f, hy, -108.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, false);
        add_locked_door(out, KeyColor::GlacierBlue, {-88.0f, deck_y1, -108.0f}, {-84.0f, hy, -36.0f}, 66.0f);
        add_key_spawn(out, KeyColor::GoldenStar, {-134.0f, 32.0f, -72.0f});
        add_locked_door(out, KeyColor::GoldenStar, {-24.0f, deck_y1, -220.0f}, {24.0f, 44.0f, -216.0f}, 44.0f);
    } else {
        add_locked_door(out, KeyColor::GlacierBlue, {-24.0f, deck_y1, -220.0f}, {24.0f, 44.0f, -216.0f}, 44.0f);
    }

    // 12 Soaring Illuminated Upper Flight Gate Arches stretching 450m down the Mega-Canyon!
    struct Arch { f32 cx, cy, z, gap; Vec3 col; };
    Arch arches[12];
    for (int i = 0; i < 12; ++i) {
        f32 z   = 216.0f - static_cast<f32>(i) * 38.0f;
        f32 cx  = std::sin(static_cast<f32>(i) * 0.78f + static_cast<f32>(lvl)) * 38.0f;
        f32 cy  = 22.0f + std::cos(static_cast<f32>(i) * 0.70f) * 11.0f;
        f32 gap = 15.5f;
        arches[i] = {cx, cy, z, gap, (i % 2 == 0) ? col_gold : (lvl == 5u ? col_pink : col_cyan)};

        add_solid_box(out, {cx - gap - 3.8f, cy - gap, z - 3.0f}, {cx - gap, cy + gap, z + 3.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
        add_solid_box(out, {cx + gap, cy - gap, z - 3.0f}, {cx + gap + 3.8f, cy + gap, z + 3.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, true);
        add_solid_box(out, {cx - gap - 3.8f, cy + gap, z - 3.0f}, {cx + gap + 3.8f, cy + gap + 3.4f, z + 3.0f}, rib_col, MAT_POWDER_SNOW, 0.0f, true);
        add_light(out, {cx, cy, z}, 54.0f, arches[i].col, 20.0f);
    }

    // L8 signature: Hanging Inverted Ceiling Stalactites & Lower Abyss Ice Spires for thrilling 360° weaving!
    if (lvl == 8u) {
        for (int s = 0; s < 22; ++s) {
            f32 sx = rng.range_f32(-132.0f, 132.0f);
            f32 sz = rng.range_f32(-195.0f, 200.0f);
            if (std::fabs(sx) < 30.0f) sx += (sx >= 0 ? 36.0f : -36.0f);
            f32 sh = rng.range_f32(16.0f, 28.0f);
            if (s % 2 == 0) {
                add_solid_box(out, {sx - 4.2f, hy - sh, sz - 4.2f}, {sx + 4.2f, hy, sz + 4.2f}, col_ice, MAT_GLACIAL_ICE, 0.0f, s < 10);
            } else {
                add_solid_box(out, {sx - 5.2f, -hy, sz - 5.2f}, {sx + 5.2f, -hy + sh, sz + 5.2f}, col_snow, MAT_POWDER_SNOW, 0.0f, s < 10);
            }
        }
    }

    // 16 Floating Glacial Toy Islands along Upper & Lower East/West canyons (100% SOLID prop colliders!)
    struct Island { f32 px, py, pz, side; };
    Island islands[16];
    for (int i = 0; i < 16; ++i) {
        f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
        f32 px = side * rng.range_f32(78.0f, 146.0f);
        f32 py = (i % 2 == 0) ? rng.range_f32(10.0f, 34.0f) : rng.range_f32(-46.0f, -20.0f);
        f32 pz = 218.0f - static_cast<f32>(i) * 28.5f;
        islands[i] = {px, py, pz, side};
        add_solid_box(out, {px - 8.0f, py - 2.6f, pz - 8.0f}, {px + 8.0f, py, pz + 8.0f}, wall_col, MAT_GLACIAL_ICE, 0.0f, i < 10);
        mesh_add_box(out.vertices, out.indices, {px - 8.3f, py, pz - 8.3f}, {px + 8.3f, py + 0.6f, pz + 8.3f}, col_snow, MAT_POWDER_SNOW);
        add_light(out, {px, py + 6.0f, pz}, 48.0f, (i % 2 == 0) ? col_gold : col_cyan, 24.0f);
    }

    // 3 Soaring North Pole Toy Train Viaducts spanning high across the Mega-Canyon!
    const f32 viaduct_z[3] = {112.0f, -10.0f, -135.0f};
    const f32 viaduct_y[3] = {36.0f, 32.0f, 34.0f};
    for (int vi = 0; vi < 3; ++vi) {
        prop_add_sky_train_viaduct(out.vertices, out.indices, viaduct_y[vi], viaduct_z[vi], hx - 4.0f, wall_col, rib_col);
        add_collider_and_rt(out, {-hx + 4.0f, viaduct_y[vi] - 1.6f, viaduct_z[vi] - 3.6f},
                                 { hx - 4.0f, viaduct_y[vi] + 0.4f, viaduct_z[vi] + 3.6f}, MAT_GINGERBREAD, false);
        add_light(out, {18.0f, viaduct_y[vi] + 6.0f, viaduct_z[vi]}, 62.0f, col_gold, 28.0f);
    }

    // Multi-threaded 6DoF architectural rings, SOLID islands, Hot-Air Balloons, Giant Wreaths, Cloud Banks, Garlands & Aerial Cover!
    constexpr u32 kTasks = 8u;
    std::vector<MeshChunk> chunks(kTasks);
    const u64 bseed = rng.next_u64();
    parallel_for(kTasks, [&](u32 t) {
        auto& v    = chunks[t].verts;
        auto& idx  = chunks[t].indices;
        auto& cols = chunks[t].colliders;
        Rng tr(bseed ^ (0x9E3779B97F4A7C15ULL * (t + 1)));
        if (t == 0u) {
            for (int i = 0; i < 12; ++i) {
                const auto& a = arches[i];
                add_cane_solid(v, idx, cols, {a.cx - a.gap - 1.8f, a.cy + a.gap + 3.4f, a.z}, 7.8f, 0.45f,  1.57f);
                add_cane_solid(v, idx, cols, {a.cx + a.gap + 1.8f, a.cy + a.gap + 3.4f, a.z}, 7.8f, 0.45f, -1.57f);
                mesh_add_torus_ring(v, idx, {a.cx, a.cy, a.z}, {1, 0, 0}, {0, 1, 0}, a.gap - 1.4f, 0.36f, 24, 7, a.col, MAT_ORNAMENT_BRASS, 3.8f);
                if (i % 2 == 0) {
                    f32 bank = (i % 4 == 0) ? 0.28f : -0.28f;
                    Vec3 wr{std::cos(bank), std::sin(bank), 0.0f};
                    Vec3 wu{-std::sin(bank), std::cos(bank), 0.0f};
                    prop_add_giant_wreath_ring(v, idx, {a.cx * 0.6f, a.cy + 1.5f, a.z - 19.0f}, wr, wu, 12.0f);
                }
            }
            for (int k = 0; k < 6; ++k) {
                f32 wz = 188.0f - static_cast<f32>(k) * 72.0f;
                f32 wx = (k % 2 == 0) ? -44.0f : 44.0f;
                prop_add_giant_wreath_ring(v, idx, {wx, -32.0f, wz}, {1, 0, 0}, {0, 1, 0}, 12.5f);
                if (lvl == 5u) {
                    mesh_add_torus_ring(v, idx, {0.0f, -30.0f, wz - 24.0f}, {1, 0, 0}, {0, 1, 0}, 16.0f, 0.55f, 22, 6, col_pink, MAT_ORNAMENT_BRASS, 6.2f);
                }
            }
        } else if (t >= 1u && t <= 4u) {
            for (int i = static_cast<int>(t - 1u); i < 16; i += 4) {
                const auto& isl = islands[i];
                Vec3 top{isl.px, isl.py + 0.6f, isl.pz};
                f32 yaw = isl.side > 0.0f ? -1.57f : 1.57f;
                if (i % 4 == 0) {
                    add_house_solid(v, idx, cols, top, 6.4f, 5.6f, 4.8f, yaw);
                    add_snowman_solid(v, idx, cols, top + Vec3{-isl.side * 4.5f, 0.0f, 3.8f}, 1.2f, yaw);
                } else if (i % 4 == 1) {
                    add_igloo_solid(v, idx, cols, top, 4.2f, yaw);
                    add_tree_solid(v, idx, cols, top + Vec3{0.0f, 0.0f, 4.4f}, 7.2f, 2.3f);
                } else if (i % 4 == 2) {
                    prop_add_candy_windmill(v, idx, top, 9.5f, yaw);
                    cols.push_back({top - Vec3{2.4f, 0.0f, 2.4f}, top + Vec3{2.4f, 11.5f, 2.4f}});
                    add_present_solid(v, idx, cols, top + Vec3{-isl.side * 4.0f, 0.0f, 3.6f}, {3.0f, 2.6f, 3.0f}, {0.14f, 0.52f, 0.96f}, col_gold, 0.3f);
                } else {
                    add_present_solid(v, idx, cols, top, {4.4f, 3.8f, 4.4f}, {0.88f, 0.10f, 0.18f}, {1.0f, 0.80f, 0.20f}, 0.35f);
                    add_nutcracker_solid(v, idx, cols, top + Vec3{-isl.side * 4.0f, 0.0f, -3.8f}, 1.3f, yaw);
                }
            }
        } else if (t == 5u) {
            // 20 Striped Festive Hot-Air Balloons drifting across Upper Sky & Lower Abyss!
            const Vec3 b_a[5] = {{0.94f, 0.10f, 0.18f}, {0.14f, 0.56f, 0.96f}, {0.12f, 0.72f, 0.30f}, {0.86f, 0.20f, 0.92f}, {1.00f, 0.76f, 0.18f}};
            const Vec3 b_b[5] = {{0.98f, 0.97f, 0.96f}, {1.00f, 0.84f, 0.20f}, {0.96f, 0.12f, 0.22f}, {0.20f, 0.94f, 1.00f}, {0.94f, 0.08f, 0.16f}};
            for (int i = 0; i < 20; ++i) {
                f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
                f32 bx = side * tr.range_f32(36.0f, 148.0f);
                f32 by = (i < 13) ? tr.range_f32(14.0f, 50.0f) : tr.range_f32(-46.0f, -16.0f);
                f32 bz = 225.0f - static_cast<f32>(i) * 22.5f;
                f32 br = tr.range_f32(5.4f, 8.0f);
                prop_add_hot_air_balloon(v, idx, {bx, by, bz}, br, b_a[i % 5], b_b[i % 5]);
                cols.push_back({{bx - br * 0.9f, by - br * 1.1f, bz - br * 0.9f}, {bx + br * 0.9f, by + br * 1.1f, bz + br * 0.9f}});
            }
        } else if (t == 6u) {
            // 26 Fluffy Multi-Puff 3D Moonlit Cloud Banks + 14 Draped Cathedral Fairy-Light Garland Cables!
            Vec3 cloud_tint = (lvl == 5u) ? Vec3{0.78f, 0.86f, 1.00f} : (lvl == 8u ? Vec3{0.74f, 0.80f, 0.98f} : Vec3{0.94f, 0.97f, 1.00f});
            for (int i = 0; i < 26; ++i) {
                f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
                f32 cx = side * tr.range_f32(34.0f, 152.0f);
                f32 cy = (i % 3 == 0) ? tr.range_f32(-52.0f, -18.0f) : tr.range_f32(6.0f, 54.0f);
                f32 cz = 240.0f - static_cast<f32>(i) * 18.5f;
                prop_add_cloud_bank(v, idx, {cx, cy, cz}, tr.range_f32(2.8f, 4.8f), cloud_tint);
            }
            for (int g = 0; g < 14; ++g) {
                f32 gz = 230.0f - static_cast<f32>(g) * 34.0f;
                f32 gy = (g % 2 == 0) ? 50.0f : -10.0f;
                prop_add_garland_cable(v, idx, {-hx + 3.0f, gy, gz}, {hx - 3.0f, gy, gz - 14.0f}, 11.0f, 14);
            }
        } else {
            // 14 Giant Hanging Icicle Crystal Chandeliers + 22 Aerial Gift-Block Cover Props + Map Piece Star Chamber!
            const Vec3 oc[4] = {{0.96f, 0.10f, 0.18f}, col_gold, col_cyan, col_pink};
            for (int i = 0; i < 14; ++i) {
                f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
                f32 ix = side * tr.range_f32(42.0f, 138.0f);
                f32 iz = 220.0f - static_cast<f32>(i) * 32.0f;
                prop_add_icicle_chandelier(v, idx, {ix, hy - 1.0f, iz}, tr.range_f32(14.0f, 22.0f), tr.range_f32(3.8f, 5.8f), oc[i % 4]);
                cols.push_back({{ix - 3.4f, hy - 18.0f, iz - 3.4f}, {ix + 3.4f, hy, iz + 3.4f}});
            }
            for (int i = 0; i < 22; ++i) {
                f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
                Vec3 p{side * tr.range_f32(22.0f, 92.0f), (i % 2 ? tr.range_f32(10.0f, 42.0f) : tr.range_f32(-46.0f, -14.0f)), 215.0f - static_cast<f32>(i) * 19.5f};
                if (i % 2 == 0) {
                    f32 s = tr.range_f32(4.4f, 6.2f);
                    prop_add_wrapped_present(v, idx, p - Vec3{0.0f, s * 0.5f, 0.0f}, {s, s, s}, oc[i % 4], col_gold, tr.range_f32(0.0f, kTwoPi));
                    cols.push_back({p - Vec3{s * 0.5f, s * 0.5f, s * 0.5f}, p + Vec3{s * 0.5f, s * 0.5f, s * 0.5f}});
                } else {
                    f32 r = tr.range_f32(2.6f, 4.0f);
                    mesh_add_sphere(v, idx, p, {r, r, r}, 10, 7, oc[i % 4], MAT_ORNAMENT_BRASS, lvl == 8u ? 2.6f : 1.1f);
                    cols.push_back({p - Vec3{r, r, r}, p + Vec3{r, r, r}});
                }
            }
            Vec3 mp{0.0f, 20.0f, -252.0f};
            mesh_add_torus_ring(v, idx, mp, {1, 0, 0}, {0, 1, 0}, 7.2f, 0.36f, 24, 8, col_pink, MAT_ORNAMENT_BRASS, 5.2f);
            mesh_add_torus_ring(v, idx, mp, {0, 0, 1}, {0, 1, 0}, 5.4f, 0.30f, 20, 8, col_gold, MAT_ORNAMENT_BRASS, 5.2f);
            mesh_add_sphere(v, idx, mp, {2.3f, 2.3f, 2.3f}, 12, 8, col_pink, MAT_ORNAMENT_BRASS, 6.8f);
        }
    });
    merge_chunks(out, chunks);

    out.has_map_piece = true;
    out.map_piece_pos = {0.0f, 20.0f, -252.0f};
    add_light(out, out.map_piece_pos, 58.0f, col_pink, 26.0f);

    // 36 Flapping Nasty Hungry Birds patrolling BOTH Upper Gallery & Deep Glacial Abyss!
    for (int i = 0; i < 36; ++i) {
        f32 by = (i % 2 == 0) ? rng.range_f32(10.0f, 44.0f) : rng.range_f32(-48.0f, -16.0f);
        Vec3 bp{rng.range_f32(-132.0f, 132.0f), by, rng.range_f32(-204.0f, 196.0f)};
        add_target(out, CastKind::NastyBird, bp, {rng.range_f32(-1, 1), rng.range_f32(-1, 1), rng.range_f32(-1, 1)}, rng.range_f32(5.5f, 12.0f), rng.range_f32(1.4f, 2.6f));
    }

    // Aerial Bonus Pickups + 5 Hidden Crystal Secret Grottoes!
    out.pickups.push_back({PickupKind::SuperHotCocoa,      {arches[0].cx, arches[0].cy, arches[0].z}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar, {arches[2].cx, arches[2].cy, arches[2].z}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,   {arches[4].cx, arches[4].cy, arches[4].z}});
    out.pickups.push_back({PickupKind::UltimateTreatJar,   {arches[6].cx, arches[6].cy + 2.0f, arches[6].z}});
    out.pickups.push_back({PickupKind::WhippedCreamTank,   {arches[8].cx, arches[8].cy, arches[8].z}});
    out.pickups.push_back({PickupKind::SuperHotCocoa,      {arches[10].cx, arches[10].cy, arches[10].z}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        {0.0f, -30.0f,   0.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,        {0.0f, -30.0f, -180.0f}});

    add_secret(out, {-158.0f,  44.0f,   90.0f}, 10.0f, PickupKind::GoldenStarCookie, "HIGH CANYON ICE GROTTO (1-UP!)");
    add_secret(out, { 158.0f, -42.0f,  -40.0f}, 10.0f, PickupKind::UltimateTreatJar, "DEEP ABYSS TREAT CHAMBER!");
    add_secret(out, {   0.0f,  54.0f, -165.0f}, 10.0f, PickupKind::WhippedCreamTank, "CEILING VAULT SECRET CACHE!");
    add_secret(out, { 158.0f,  46.0f, -170.0f}, 10.0f, PickupKind::SuperHotCocoa,    "NORTHEAST SKY TOWER BALCONY!");
    add_secret(out, {-158.0f, -46.0f,  160.0f}, 10.0f, PickupKind::UltimateTreatJar, "SOUTHWEST SUB-GLACIAL CAVERN!");

    // Aerial Interactive Situations suspended right along the soaring 6DoF Flight Arches!
    out.special_props.push_back({SpecialPropKind::Retro8BitGift,      {arches[0].cx + 6.5f, arches[0].cy, arches[0].z}, 5.5f, arches[0].cy + 14.0f});
    out.special_props.push_back({SpecialPropKind::HallucinationPlant, {arches[1].cx - 6.5f, arches[1].cy, arches[1].z}, 5.5f, arches[1].cy + 14.0f});
    out.special_props.push_back({SpecialPropKind::ElfDjBooth,         {arches[2].cx, arches[2].cy - 4.0f, arches[2].z}, 6.5f, arches[2].cy + 14.0f});

    out.spawn_pos = {0.0f, 20.0f, 254.0f};
    out.spawn_rot = Quat::identity();
}

// Demoscene Turbo #4: .kkrieger-Style Multi-Threaded Baked Vertex Contact AO (0.00 ms GPU runtime!).
// Casts rich cool-arctic Pixar contact shadows where houses, walls, presents & trees meet snow & maze corners!
void bake_vertex_contact_ao(LevelData& out) {
    const std::size_t vcount = out.vertices.size();
    const std::size_t bcount = out.colliders.size();
    if (vcount == 0 || bcount == 0) return;

    const bool is_fps = (out.mode == LevelMode::OnFootFPS);
    constexpr f32 kAoRadius = 1.95f;
    constexpr f32 kAoRadSq  = kAoRadius * kAoRadius;
    constexpr u32 kTasks    = 8u;

    // Pre-filter invisible sky-cap colliders (min.y > 7.5m on FPS maps) so Mega-Map Contact AO stays <60ms!
    std::vector<Aabb> ao_boxes;
    ao_boxes.reserve(bcount);
    for (const auto& b : out.colliders) {
        if (is_fps && b.min.y > 7.5f) continue;
        ao_boxes.push_back(b);
    }
    const std::size_t acount = ao_boxes.size();

    parallel_for(kTasks, [&](u32 t) {
        std::size_t i0 = (vcount * t) / kTasks;
        std::size_t i1 = (vcount * (t + 1u)) / kTasks;
        for (std::size_t i = i0; i < i1; ++i) {
            PbrVertex& v = out.vertices[i];
            if (v.emissive > 0.25f) continue;  // Never dim glowing lights, windows or neon!

            Vec3 P{v.px, v.py, v.pz};
            Vec3 N{v.nx, v.ny, v.nz};
            Vec3 Q = P + N * 0.24f;
            f32 occ = 0.0f;

            // Ground-contact skirt AO on vertical static walls/houses/presents meeting the snow floor!
            if (is_fps && std::fabs(N.y) < 0.55f && P.y >= -0.05f && P.y < 1.10f) {
                f32 ht = clamp_val(P.y / 1.10f, 0.0f, 1.0f);
                occ += (1.0f - ht) * (1.0f - ht) * 0.28f;
            }

            // Analytic AABB proximity contact AO (floor shadows + interior maze/doorway crease occlusion!)
            for (std::size_t bi = 0; bi < acount; ++bi) {
                const Aabb& b = ao_boxes[bi];
                if (Q.x < b.min.x - kAoRadius || Q.x > b.max.x + kAoRadius ||
                    Q.y < b.min.y - kAoRadius || Q.y > b.max.y + kAoRadius ||
                    Q.z < b.min.z - kAoRadius || Q.z > b.max.z + kAoRadius) {
                    continue;
                }
                if (Q.x >= b.min.x && Q.x <= b.max.x &&
                    Q.y >= b.min.y && Q.y <= b.max.y &&
                    Q.z >= b.min.z && Q.z <= b.max.z) {
                    continue;
                }
                Vec3 C{
                    clamp_val(Q.x, b.min.x, b.max.x),
                    clamp_val(Q.y, b.min.y, b.max.y),
                    clamp_val(Q.z, b.min.z, b.max.z),
                };
                Vec3 dv = C - P;
                f32 d2 = length_sq(dv);
                if (d2 < kAoRadSq && d2 > 0.0025f) {
                    f32 d = std::sqrt(d2);
                    f32 cos_a = dot(dv, N) / d;
                    if (cos_a > 0.08f) {
                        f32 falloff = 1.0f - (d / kAoRadius);
                        occ += falloff * falloff * cos_a * 0.52f;
                        if (occ >= 0.50f) { occ = 0.50f; break; }
                    }
                }
            }

            if (occ > 0.001f) {
                f32 ao = clamp_val(1.0f - min_val(occ, 0.48f), 0.52f, 1.0f);
                // Cool arctic Pixar shadow tint (stays crisp & joyful, never muddy gray!)
                v.r *= (ao * 0.94f + 0.02f);
                v.g *= (ao * 0.98f + 0.02f);
                v.b *= min_val(ao * 1.05f + 0.03f, 1.0f);
            }
        }
    });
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
    bake_vertex_contact_ao(out);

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
