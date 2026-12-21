#include "sim/level_gen.h"

#include <cmath>
#include <cstdio>
#include <cstring>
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

// Solid Prop Builders (ZERO walking through trees, presents, candy canes, snowmen or lamps!)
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
    (void)reward;
    SecretZone sz{};
    sz.center = center;
    sz.radius = radius;
    std::snprintf(sz.label, sizeof(sz.label), "%s", label ? label : "HIDDEN CHRISTMAS ALCOVE");
    out.secrets.push_back(sz);
    // Classic Wolfenstein/Doom Secret Visual Tell: subtle pulsing emerald-gold star beacon marking every secret alcove!
    mesh_add_sphere(out.vertices, out.indices, center + Vec3{0.0f, 2.85f, 0.0f}, {0.22f, 0.22f, 0.22f}, 6, 4, {0.26f, 1.0f, 0.72f}, MAT_ORNAMENT_BRASS, 5.2f);
}

// =================================================================================================
// OPTION B: QUAKE-3 / TOY-STORY PROCEDURAL CURVED ARCHITECTURE (Smooth Radial Gouraud/PBR Normals!)
// Ultra-compact ribbon builders: round walls, sweeping doorway arches & barrel-vault tunnel ribs!
// =================================================================================================
#if defined(_MSC_VER)
__declspec(noinline)
#endif
void push_pbr_quad(
    std::vector<PbrVertex>& v, std::vector<u32>& idx,
    const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
    const Vec3& na, const Vec3& nb, const Vec3& nc, const Vec3& nd,
    MaterialId mat, const Vec3& col, f32 em = 0.0f) {
    f32 fm = static_cast<f32>(mat);
    u32 bi = static_cast<u32>(v.size());
    v.push_back({a.x, a.y, a.z, fm, na.x, na.y, na.z, em, col.x, col.y, col.z, 0.0f});
    v.push_back({b.x, b.y, b.z, fm, nb.x, nb.y, nb.z, em, col.x, col.y, col.z, 0.0f});
    v.push_back({c.x, c.y, c.z, fm, nc.x, nc.y, nc.z, em, col.x, col.y, col.z, 0.0f});
    v.push_back({d.x, d.y, d.z, fm, nd.x, nd.y, nd.z, em, col.x, col.y, col.z, 0.0f});
    idx.push_back(bi); idx.push_back(bi + 1u); idx.push_back(bi + 2u);
    idx.push_back(bi); idx.push_back(bi + 2u); idx.push_back(bi + 3u);
}

// Smooth radial-normal solid curved cylindrical wall arc (0=East/+X, pi/2=South/+Z, pi=West/-X, 3pi/2=North/-Z).
void add_curved_wall_arc(
    LevelData& out,
    f32 cx, f32 cz, f32 r_in, f32 r_out, f32 y0, f32 y1,
    f32 a0, f32 a1, int segs,
    const Vec3& col, MaterialId mat,
    const Vec3& trim_col, MaterialId trim_mat,
    bool add_col = true, bool add_trim_cap = true, f32 emissive = 0.0f) {
    if (segs < 2 || a1 <= a0 + 0.01f || r_out <= r_in + 0.02f) return;
    const f32 r_mid = (r_in + r_out) * 0.5f;
    const f32 h_th  = (r_out - r_in) * 0.5f;
    for (int s = 0; s < segs; ++s) {
        f32 t0 = a0 + (a1 - a0) * (static_cast<f32>(s)     / static_cast<f32>(segs));
        f32 t1 = a0 + (a1 - a0) * (static_cast<f32>(s + 1) / static_cast<f32>(segs));
        Vec3 d0{std::cos(t0), 0.0f, std::sin(t0)};
        Vec3 d1{std::cos(t1), 0.0f, std::sin(t1)};
        Vec3 o0b{cx + d0.x * r_out, y0, cz + d0.z * r_out}, o0t{o0b.x, y1, o0b.z};
        Vec3 o1b{cx + d1.x * r_out, y0, cz + d1.z * r_out}, o1t{o1b.x, y1, o1b.z};
        Vec3 i0b{cx + d0.x * r_in,  y0, cz + d0.z * r_in},  i0t{i0b.x, y1, i0b.z};
        Vec3 i1b{cx + d1.x * r_in,  y0, cz + d1.z * r_in},  i1t{i1b.x, y1, i1b.z};
        Vec3 u{0.0f, 1.0f, 0.0f};
        push_pbr_quad(out.vertices, out.indices, o0b, o0t, o1t, o1b,  d0,  d0,  d1,  d1, mat, col, emissive);
        push_pbr_quad(out.vertices, out.indices, i0b, i1b, i1t, i0t, -d0, -d1, -d1, -d0, mat, col, emissive);
        push_pbr_quad(out.vertices, out.indices, o0t, i0t, i1t, o1t, u, u, u, u, mat, col, emissive);
        if (add_trim_cap) {
            f32 rto = r_out + 0.14f, rti = max_val(0.2f, r_in - 0.14f), yt = y1 + 0.34f;
            Vec3 c0b{cx + d0.x * rto, y1, cz + d0.z * rto}, c0t{c0b.x, yt, c0b.z};
            Vec3 c1b{cx + d1.x * rto, y1, cz + d1.z * rto}, c1t{c1b.x, yt, c1b.z};
            Vec3 j0b{cx + d0.x * rti, y1, cz + d0.z * rti}, j0t{j0b.x, yt, j0b.z};
            Vec3 j1b{cx + d1.x * rti, y1, cz + d1.z * rti}, j1t{j1b.x, yt, j1b.z};
            push_pbr_quad(out.vertices, out.indices, c0b, c0t, c1t, c1b,  d0,  d0,  d1,  d1, trim_mat, trim_col);
            push_pbr_quad(out.vertices, out.indices, j0b, j1b, j1t, j0t, -d0, -d1, -d1, -d0, trim_mat, trim_col);
            push_pbr_quad(out.vertices, out.indices, c0t, j0t, j1t, c1t, u, u, u, u, trim_mat, trim_col);
        }
        if (s == 0) {
            Vec3 n0{d0.z, 0.0f, -d0.x};
            push_pbr_quad(out.vertices, out.indices, o0b, i0b, i0t, o0t, n0, n0, n0, n0, mat, col, emissive);
        }
        if (s == segs - 1) {
            Vec3 n1{-d1.z, 0.0f, d1.x};
            push_pbr_quad(out.vertices, out.indices, i1b, o1b, o1t, i1t, n1, n1, n1, n1, mat, col, emissive);
        }
        if (add_col) {
            f32 tm = 0.5f * (t0 + t1);
            f32 mx = cx + std::cos(tm) * r_mid, mz = cz + std::sin(tm) * r_mid;
            f32 pad = max_val(h_th, r_mid * std::fabs(t1 - t0) * 0.40f);
            out.colliders.push_back({{mx - pad, y0, mz - pad}, {mx + pad, y1, mz + pad}});
        }
    }
}

// Sculpted semi-elliptical barrel-vault doorway arch & fluted cylindrical jamb columns!
void add_curved_door_arch(
    LevelData& out,
    f32 cx, f32 cz, f32 y0, f32 door_h, f32 door_hw, f32 thick,
    bool along_x, const Vec3& trim_col, MaterialId trim_mat) {
    if (door_hw < 0.95f || door_hw > 4.2f || door_h < 2.6f) return;
    Vec3 axis_u = along_x ? Vec3{1, 0, 0} : Vec3{0, 0, 1};
    Vec3 axis_n = along_x ? Vec3{0, 0, 1} : Vec3{1, 0, 0};
    f32  pr     = clamp_val(thick * 0.36f, 0.16f, 0.30f);
    f32  rise   = min_val(door_hw * 0.32f, 0.56f);
    f32  spring = y0 + door_h - rise;
    Vec3 base_c{cx, y0, cz};
    for (f32 side : {-1.0f, 1.0f}) {
        Vec3 jp = base_c + axis_u * (side * door_hw);
        mesh_add_cylinder(out.vertices, out.indices, jp, jp + Vec3{0.0f, spring - y0 + 0.05f, 0.0f}, pr, pr * 0.92f, 7, trim_col, trim_mat);
    }
    const int segs = 6;
    f32 hd = thick * 0.54f;
    for (int i = 0; i < segs; ++i) {
        f32 a0 = (static_cast<f32>(i)     / static_cast<f32>(segs)) * kPi;
        f32 a1 = (static_cast<f32>(i + 1) / static_cast<f32>(segs)) * kPi;
        f32 am = 0.5f * (a0 + a1);
        f32 u0 = -std::cos(a0) * door_hw, v0 = std::sin(a0) * rise;
        f32 u1 = -std::cos(a1) * door_hw, v1 = std::sin(a1) * rise;
        f32 um = -std::cos(am) * (door_hw * 0.99f), vm = std::sin(am) * rise;
        Vec3 p0{cx + axis_u.x * u0, spring + v0, cz + axis_u.z * u0};
        Vec3 p1{cx + axis_u.x * u1, spring + v1, cz + axis_u.z * u1};
        Vec3 t_dir = normalize_or(p1 - p0, axis_u);
        Vec3 up_n  = normalize_or(cross(axis_n, t_dir), {0, 1, 0});
        f32  seg_l = length(p1 - p0) * 0.58f;
        Vec3 mid{cx + axis_u.x * um, spring + vm, cz + axis_u.z * um};
        mesh_add_oriented_box(out.vertices, out.indices, mid, t_dir, up_n, axis_n, {seg_l, 0.13f, hd}, trim_col, trim_mat);
    }
    mesh_add_sphere(out.vertices, out.indices, {cx, y0 + door_h + 0.05f, cz}, {0.15f, 0.15f, 0.15f}, 6, 4,
                    {1.0f, 0.84f, 0.24f}, MAT_ORNAMENT_BRASS, 3.6f);
}

// Sweeping curved semicircular overhead vault rib (tunnels, L7 glacier cathedral, and 6DoF crystal caves!).
void add_vault_arch_rib(
    LevelData& out,
    const Vec3& base_center, const Vec3& span_dir, const Vec3& depth_dir,
    f32 radius_x, f32 radius_y, f32 half_depth, f32 half_thick, int segs,
    const Vec3& col, MaterialId mat, f32 emissive = 0.0f) {
    for (int i = 0; i < segs; ++i) {
        f32 a0 = (static_cast<f32>(i)     / static_cast<f32>(segs)) * kPi;
        f32 a1 = (static_cast<f32>(i + 1) / static_cast<f32>(segs)) * kPi;
        Vec3 p0 = base_center + span_dir * (-std::cos(a0) * radius_x) + Vec3{0.0f, std::sin(a0) * radius_y, 0.0f};
        Vec3 p1 = base_center + span_dir * (-std::cos(a1) * radius_x) + Vec3{0.0f, std::sin(a1) * radius_y, 0.0f};
        Vec3 td = normalize_or(p1 - p0, span_dir);
        Vec3 rn = normalize_or(cross(depth_dir, td), {0, 1, 0});
        mesh_add_oriented_box(out.vertices, out.indices, (p0 + p1) * 0.5f, td, rn, depth_dir,
                              {length(p1 - p0) * 0.56f, half_thick, half_depth}, col, mat, emissive);
    }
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
        if (!sky_cap) add_curved_door_arch(out, mid, z0, y0, door_h, door_half_w, thick, true, trim_col, trim_mat);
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
        if (!sky_cap) add_curved_door_arch(out, x0, mid, y0, door_h, door_half_w, thick, false, trim_col, trim_mat);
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

// Silky 16-step Exterior Staircase with Solid Candy-Cane Side Handrail + Top-Landing Safety Backstop Guardrail!
// Guarantees ZERO jumping needed to climb AND catches sprinting players safely at the top landing onto the rooftop!
void add_guarded_exterior_stairs(
    LevelData& out,
    f32 cx, f32 cz, f32 hw, f32 hd,
    f32 base_y, f32 roof_y0, f32 roof_y1,
    int stair_side,  // 1=East(+X), 2=West(-X), 3=South(+Z), 4=North(-Z)
    const Vec3& step_c, MaterialId step_m) {
    const Vec3 rail_c{0.96f, 0.96f, 0.98f};
    const f32 sw   = 1.05f;   // Stair half-width (2.10m roomy!)
    const f32 rt   = 0.24f;   // Candy-cane guardrail thickness
    const f32 rh   = 1.25f;   // Top backstop guardrail height (catches even sprinting/jumping players!)
    const int kSteps = 16;

    if (stair_side == 1) {
        // East (+X) side: climbs from South-East (cz - hd) -> North/South? Climbs cz - hd -> cz + hd!
        f32 sx = cx + hw + sw + 0.12f;
        f32 z_lo = cz - hd + 0.15f, z_hi = cz + hd - 1.35f;
        add_stairs(out, sx, z_lo, z_hi, sw, base_y, roof_y1, kSteps, step_c, step_m);
        // Generous flush top landing pad at +Z corner connecting right onto rooftop!
        add_solid_box(out, {cx + hw + 0.05f, roof_y0, z_hi - 0.1f}, {sx + sw, roof_y1, cz + hd + 0.75f}, step_c, step_m, 0.0f, false);
        // Stepped solid outer (+X) Candy-Cane handrail along stair slope!
        for (int s = 0; s < 4; ++s) {
            f32 f0 = static_cast<f32>(s) * 0.25f, f1 = f0 + 0.25f;
            f32 za = lerp_val(z_lo, z_hi, f0), zb = lerp_val(z_lo, z_hi, f1);
            f32 hy = lerp_val(base_y, roof_y1, f1);
            add_solid_box(out, {sx + sw - rt, base_y, za}, {sx + sw + 0.04f, hy + 1.05f, zb}, rail_c, MAT_CANDY_CANE, 0.0f, false);
        }
        // Solid Top-End Backstop Guardrail (+Z far end) + Outer Top Landing Rail (+X) -> funnels smoothly onto roof!
        add_solid_box(out, {cx + hw - 0.15f, roof_y1, cz + hd + 0.75f - rt}, {sx + sw + 0.04f, roof_y1 + rh, cz + hd + 0.75f + 0.04f}, rail_c, MAT_CANDY_CANE, 0.0f, false);
        add_solid_box(out, {sx + sw - rt, roof_y1, z_hi - 0.1f}, {sx + sw + 0.04f, roof_y1 + rh, cz + hd + 0.75f}, rail_c, MAT_CANDY_CANE, 0.0f, false);
    } else if (stair_side == 2) {
        // West (-X) side: climbs from cz + hd -> cz - hd!
        f32 sx = cx - hw - sw - 0.12f;
        f32 z_lo = cz + hd - 0.15f, z_hi = cz - hd + 1.35f;
        add_stairs(out, sx, z_lo, z_hi, sw, base_y, roof_y1, kSteps, step_c, step_m);
        add_solid_box(out, {sx - sw, roof_y0, cz - hd - 0.75f}, {cx - hw - 0.05f, roof_y1, z_hi + 0.1f}, step_c, step_m, 0.0f, false);
        for (int s = 0; s < 4; ++s) {
            f32 f0 = static_cast<f32>(s) * 0.25f, f1 = f0 + 0.25f;
            f32 za = lerp_val(z_lo, z_hi, f0), zb = lerp_val(z_lo, z_hi, f1);
            f32 hy = lerp_val(base_y, roof_y1, f1);
            add_solid_box(out, {sx - sw - 0.04f, base_y, min_val(za, zb)}, {sx - sw + rt, hy + 1.05f, max_val(za, zb)}, rail_c, MAT_CANDY_CANE, 0.0f, false);
        }
        add_solid_box(out, {sx - sw - 0.04f, roof_y1, cz - hd - 0.75f - 0.04f}, {cx - hw + 0.15f, roof_y1 + rh, cz - hd - 0.75f + rt}, rail_c, MAT_CANDY_CANE, 0.0f, false);
        add_solid_box(out, {sx - sw - 0.04f, roof_y1, cz - hd - 0.75f}, {sx - sw + rt, roof_y1 + rh, z_hi + 0.1f}, rail_c, MAT_CANDY_CANE, 0.0f, false);
    } else if (stair_side == 3) {
        // South (+Z) side: climbs from cx - hw -> cx + hw!
        f32 sz = cz + hd + sw + 0.12f;
        f32 x_lo = cx - hw + 0.15f, x_hi = cx + hw - 1.35f;
        add_stairs_x(out, sz, x_lo, x_hi, sw, base_y, roof_y1, kSteps, step_c, step_m);
        add_solid_box(out, {x_hi - 0.1f, roof_y0, cz + hd + 0.05f}, {cx + hw + 0.75f, roof_y1, sz + sw}, step_c, step_m, 0.0f, false);
        for (int s = 0; s < 4; ++s) {
            f32 f0 = static_cast<f32>(s) * 0.25f, f1 = f0 + 0.25f;
            f32 xa = lerp_val(x_lo, x_hi, f0), xb = lerp_val(x_lo, x_hi, f1);
            f32 hy = lerp_val(base_y, roof_y1, f1);
            add_solid_box(out, {xa, base_y, sz + sw - rt}, {xb, hy + 1.05f, sz + sw + 0.04f}, rail_c, MAT_CANDY_CANE, 0.0f, false);
        }
        add_solid_box(out, {cx + hw + 0.75f - rt, roof_y1, cz + hd - 0.15f}, {cx + hw + 0.75f + 0.04f, roof_y1 + rh, sz + sw + 0.04f}, rail_c, MAT_CANDY_CANE, 0.0f, false);
        add_solid_box(out, {x_hi - 0.1f, roof_y1, sz + sw - rt}, {cx + hw + 0.75f, roof_y1 + rh, sz + sw + 0.04f}, rail_c, MAT_CANDY_CANE, 0.0f, false);
    } else if (stair_side == 4) {
        // North (-Z) side: climbs from cx + hw -> cx - hw!
        f32 sz = cz - hd - sw - 0.12f;
        f32 x_lo = cx + hw - 0.15f, x_hi = cx - hw + 1.35f;
        add_stairs_x(out, sz, x_lo, x_hi, sw, base_y, roof_y1, kSteps, step_c, step_m);
        add_solid_box(out, {cx - hw - 0.75f, roof_y0, sz - sw}, {x_hi + 0.1f, roof_y1, cz - hd - 0.05f}, step_c, step_m, 0.0f, false);
        for (int s = 0; s < 4; ++s) {
            f32 f0 = static_cast<f32>(s) * 0.25f, f1 = f0 + 0.25f;
            f32 xa = lerp_val(x_lo, x_hi, f0), xb = lerp_val(x_lo, x_hi, f1);
            f32 hy = lerp_val(base_y, roof_y1, f1);
            add_solid_box(out, {min_val(xa, xb), base_y, sz - sw - 0.04f}, {max_val(xa, xb), hy + 1.05f, sz - sw + rt}, rail_c, MAT_CANDY_CANE, 0.0f, false);
        }
        add_solid_box(out, {cx - hw - 0.75f - 0.04f, roof_y1, sz - sw - 0.04f}, {cx - hw - 0.75f + rt, roof_y1 + rh, cz - hd + 0.15f}, rail_c, MAT_CANDY_CANE, 0.0f, false);
        add_solid_box(out, {cx - hw - 0.75f, roof_y1, sz - sw - 0.04f}, {x_hi + 0.1f, roof_y1 + rh, sz - sw + rt}, rail_c, MAT_CANDY_CANE, 0.0f, false);
    }
}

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

    // Chunky Rounded Royal-Icing Corner Turret Pilasters + Molded Collars + Twinkling Eave Fairy Bulbs!
    const Vec3 bulbs[4] = {{1.0f, 0.80f, 0.22f}, {1.0f, 0.14f, 0.22f}, {0.16f, 0.94f, 0.38f}, {0.20f, 0.90f, 1.0f}};
    int bi = 0;
    for (f32 sx : {-1.0f, 1.0f}) {
        for (f32 sz : {-1.0f, 1.0f}) {
            Vec3 cp{cx + sx * hw, base_y, cz + sz * hd};
            mesh_add_cylinder(out.vertices, out.indices, cp, cp + Vec3{0.0f, wall_h + 0.55f, 0.0f}, 0.52f, 0.46f, 10, trim_c, trim_m);
            mesh_add_cylinder(out.vertices, out.indices, cp, cp + Vec3{0.0f, 0.42f, 0.0f}, 0.66f, 0.58f, 10, trim_c, trim_m);
            mesh_add_sphere(out.vertices, out.indices, cp + Vec3{0.0f, wall_h + 0.50f, 0.0f}, {0.26f, 0.26f, 0.26f}, 6, 4, bulbs[(bi++) % 4], MAT_ORNAMENT_BRASS, 7.2f);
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
    // Solid Gingerbread Sniper Chimney on roof corner (great full-body sniper cover + M9 rising woodsmoke emitter!)
    add_solid_box(out, {cx - hw + 0.55f, roof_y1, cz - hd + 0.55f}, {cx - hw + 1.85f, roof_y1 + 2.25f, cz - hd + 1.85f}, wall_c, wall_m, 0.0f, false);
    mesh_add_box(out.vertices, out.indices, {cx - hw + 0.45f, roof_y1 + 2.25f, cz - hd + 0.45f}, {cx - hw + 1.95f, roof_y1 + 2.52f, cz - hd + 1.95f}, trim_c, trim_m);
    if (out.chimney_tops.size() < 24u) {
        out.chimney_tops.push_back({cx - hw + 1.20f, roof_y1 + 2.58f, cz - hd + 1.20f});
    }

    // Climbable Silky 16-Step Exterior Frosted Staircase + Candy-Cane Handrails & Top Backstop Guardrail!
    if (stair_side >= 1 && stair_side <= 4) {
        add_guarded_exterior_stairs(out, cx, cz, hw, hd, base_y, roof_y0, roof_y1, stair_side, trim_c, trim_m);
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
    const f32 r_in   = max_val(2.2f, half_sz - 0.34f);
    const f32 r_out  = half_sz + 0.36f;
    const f32 door_h = 3.10f;
    const f32 d_ang  = 0.49f;  // Generous ~3.2m arched doorway gap on open cardinal sides!

    // TRUE ROUND ENTERABLE GLACIAL-ICE IGLOO SHELL (4 smooth curved arcs + arched ice hoods over doorways!)
    const bool open_card[4] = {
        (door_mask & kDoorEast)  != 0,
        (door_mask & kDoorSouth) != 0,
        (door_mask & kDoorWest)  != 0,
        (door_mask & kDoorNorth) != 0,
    };
    for (int q = 0; q < 4; ++q) {
        f32 ca = static_cast<f32>(q) * (kPi * 0.5f);
        f32 a0 = ca + (open_card[q] ? d_ang : 0.0f);
        f32 a1 = ca + (kPi * 0.5f) - (open_card[(q + 1) & 3] ? d_ang : 0.0f);
        add_curved_wall_arc(out, cx, cz, r_in, r_out, base_y, base_y + wall_h, a0, a1, 5, ice_c, MAT_GLACIAL_ICE, snow_c, MAT_POWDER_SNOW, true, false);
        if (open_card[q]) {
            // Overhead curved lintel & sculpted icy arch hood framing each open igloo portal!
            add_curved_wall_arc(out, cx, cz, r_in, r_out, base_y + door_h, base_y + wall_h, ca - d_ang, ca + d_ang, 3, snow_c, MAT_POWDER_SNOW, snow_c, MAT_POWDER_SNOW, false, false);
            bool along_x = (q == 1 || q == 3);
            f32 dx = (q == 0) ? half_sz : (q == 2 ? -half_sz : 0.0f);
            f32 dz = (q == 1) ? half_sz : (q == 3 ? -half_sz : 0.0f);
            add_curved_door_arch(out, cx + dx, cz + dz, base_y, door_h, min_val(1.65f, half_sz * 0.44f), 0.72f, along_x, snow_c, MAT_POWDER_SNOW);
        }
    }

    // Sculpted Round Igloo Snow-Cap Roof Deck (+4.35m) + Festive Red Garland Ring + Glowing Cyan Interior Lantern!
    f32 ry0 = base_y + wall_h;
    f32 ry1 = ry0 + 0.45f;
    // Cylindrical snow deck visual + flush walkable rooftop collider (matches stairs & double-decker bridges!)
    out.colliders.push_back({{cx - half_sz - 0.3f, ry0, cz - half_sz - 0.3f}, {cx + half_sz + 0.3f, ry1, cz + half_sz + 0.3f}});
    mesh_add_cylinder(out.vertices, out.indices, {cx, ry0, cz}, {cx, ry1, cz}, r_out + 0.25f, r_out + 0.15f, 16, snow_c, MAT_POWDER_SNOW);
    mesh_add_torus_ring(out.vertices, out.indices, {cx, ry0 + 0.22f, cz}, {1, 0, 0}, {0, 0, 1}, r_out + 0.20f, 0.18f, 18, 5, {0.92f, 0.08f, 0.16f}, MAT_VELVET_WOOL, 0.2f);
    mesh_add_sphere(out.vertices, out.indices, {cx, base_y + wall_h - 0.35f, cz}, {0.34f, 0.34f, 0.34f}, 7, 5, {0.28f, 0.94f, 1.0f}, MAT_ORNAMENT_BRASS, 7.2f);
    add_light(out, {cx, base_y + wall_h - 0.6f, cz}, 24.0f, {0.32f, 0.92f, 1.0f}, 24.0f);

    // Waist-high Snow-Block Cover Bench inside + Smooth Dome Cap OR Curved Rooftop Watchtower Sniper Rim!
    add_solid_box(out, {cx - half_sz * 0.48f, base_y, cz - half_sz * 0.48f}, {cx - half_sz * 0.12f, base_y + 1.12f, cz - half_sz * 0.16f}, snow_c, MAT_POWDER_SNOW, 0.0f, false);
    if (stair_side == 0 && bridge_mask == 0) {
        mesh_add_sphere(out.vertices, out.indices, {cx, ry1 + 0.05f, cz}, {r_out * 0.94f, half_sz * 0.62f, r_out * 0.94f}, 16, 8, snow_c, MAT_POWDER_SNOW);
    } else {
        // Curved Glacial Sniper Parapet Arcs around the round watchtower deck (keeps stair & bridge landings open!)
        const bool keep_open[4] = {
            (stair_side == 1 || (bridge_mask & kDoorEast)  != 0),
            (stair_side == 3 || (bridge_mask & kDoorSouth) != 0),
            (stair_side == 2 || (bridge_mask & kDoorWest)  != 0),
            (stair_side == 4 || (bridge_mask & kDoorNorth) != 0),
        };
        for (int q = 0; q < 4; ++q) {
            f32 ca = static_cast<f32>(q) * (kPi * 0.5f);
            f32 a0 = ca + (keep_open[q] ? 0.52f : 0.05f);
            f32 a1 = ca + (kPi * 0.5f) - (keep_open[(q + 1) & 3] ? 0.52f : 0.05f);
            add_curved_wall_arc(out, cx, cz, r_in + 0.05f, r_out + 0.08f, ry1, ry1 + 1.15f, a0, a1, 4, ice_c, MAT_GLACIAL_ICE, snow_c, MAT_POWDER_SNOW, true, false);
        }
        if (stair_side >= 1 && stair_side <= 4) {
            add_guarded_exterior_stairs(out, cx, cz, half_sz, half_sz, base_y, ry0, ry1, stair_side, snow_c, MAT_POWDER_SNOW);
        }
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
        // Solid Candy-Cane safety guardrails along top sniper bridge (prevents slipping off!) + glowing cyan fairy bulb!
        add_solid_box(out, {xa, ry1, cz - half_w - th}, {xb, ry1 + 0.95f, cz - half_w}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.0f, false);
        add_solid_box(out, {xa, ry1, cz + half_w},      {xb, ry1 + 0.95f, cz + half_w + th}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.0f, false);
        // Vaulted cozy barrel-arch ribs inside ground tunnel!
        for (f32 t : {0.32f, 0.68f}) {
            add_vault_arch_rib(out, {lerp_val(xa, xb, t), ry0 - 0.85f, cz}, {0, 0, 1}, {1, 0, 0}, half_w - 0.04f, 0.82f, 0.18f, 0.13f, 6, trim_c, trim_m);
        }
        mesh_add_sphere(out.vertices, out.indices, {(xa + xb) * 0.5f, ry0 - 0.35f, cz}, {0.28f, 0.28f, 0.28f}, 6, 4, {0.24f, 0.94f, 1.0f}, MAT_ORNAMENT_BRASS, 7.0f);
    } else {
        f32 za = min_val(z0, z1), zb = max_val(z0, z1), cx = (x0 + x1) * 0.5f;
        if (zb - za < 0.6f) return;
        add_solid_box(out, {cx - half_w - th, base_y, za}, {cx - half_w, ry0, zb}, wall_c, wall_m, 0.0f, false);
        add_solid_box(out, {cx + half_w, base_y, za},      {cx + half_w + th, ry0, zb}, wall_c, wall_m, 0.0f, false);
        add_solid_box(out, {cx - half_w - th, ry0, za},    {cx + half_w + th, ry1, zb}, trim_c, trim_m, 0.0f, true);
        add_solid_box(out, {cx - half_w - th, ry1, za}, {cx - half_w, ry1 + 0.95f, zb}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.0f, false);
        add_solid_box(out, {cx + half_w, ry1, za},      {cx + half_w + th, ry1 + 0.95f, zb}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.0f, false);
        for (f32 t : {0.32f, 0.68f}) {
            add_vault_arch_rib(out, {cx, ry0 - 0.85f, lerp_val(za, zb, t)}, {1, 0, 0}, {0, 0, 1}, half_w - 0.04f, 0.82f, 0.18f, 0.13f, 6, trim_c, trim_m);
        }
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
    Vec3 kc = key_color_rgb(color);
    add_light(out, pos + Vec3{0.0f, 1.5f, 0.0f}, 24.0f, kc, 28.0f);
    if (out.mode == LevelMode::OnFootFPS) {
        // Rooftop-height color-coded Beacon Glow so the key building's eaves & roof visibly shine Red / Blue / Gold!
        add_light(out, pos + Vec3{0.0f, 6.8f, 0.0f}, 36.0f, kc, 36.0f);
    }
}

void add_exit_candy_gate(LevelData& out, const Vec3& base, const Vec3& glow_col) {
    out.has_exit = true;
    out.exit_pos = base + Vec3{0.0f, 2.5f, 0.0f};
    add_cane_solid(out.vertices, out.indices, out.colliders, base + Vec3{-3.8f, 0.0f, 0.0f}, 8.5f, 0.45f,  1.57f);
    add_cane_solid(out.vertices, out.indices, out.colliders, base + Vec3{ 3.8f, 0.0f, 0.0f}, 8.5f, 0.45f, -1.57f);
    mesh_add_torus_ring(out.vertices, out.indices, base + Vec3{0.0f, 4.2f, 0.0f}, {1, 0, 0}, {0, 1, 0}, 3.4f, 0.28f, 22, 8, glow_col, MAT_ORNAMENT_BRASS, 6.2f);
    // M9 Swirling Demoscene Iridescent Plasma Portal Membrane right inside the Exit Candy Arch!
    sculpt_plasma_portal(out.vertices, out.indices, base + Vec3{0.0f, 4.2f, 0.0f}, {1, 0, 0}, {0, 1, 0}, 3.16f, glow_col);
    mesh_add_sphere(out.vertices, out.indices, base + Vec3{0.0f, 8.6f, 0.0f}, {0.75f, 0.75f, 0.75f}, 10, 6, {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 8.5f);
    add_light(out, base + Vec3{0.0f, 4.5f, 0.0f}, 36.0f, glow_col, 34.0f);
}

// Sealed Roofed Exit Sanctum Chamber: NO exit gate ever sits in the open!
// Solid walls on all 4 sides + solid ceiling (prevents jetpack cheese!) + front doorway locked by key_color!
void add_sealed_exit_sanctum(
    LevelData& out,
    const Vec3& base,
    const Vec3& glow_col,
    const Vec3& wall_c, MaterialId wall_m,
    const Vec3& trim_c, MaterialId trim_m,
    KeyColor lock_color) {
    add_exit_candy_gate(out, base, glow_col);
    const f32 y0 = base.y;
    const f32 y1 = base.y + 8.8f;
    const f32 hw = 9.5f;
    const f32 z_back  = base.z - 5.2f;
    const f32 z_front = base.z + 8.2f;
    // West, East & Back solid fortress walls + Front wall with centered 6.4m doorway!
    add_solid_box(out, {base.x - hw - 0.8f, y0, z_back},  {base.x - hw + 0.8f, y1, z_front}, wall_c, wall_m, 0.0f, true);
    add_solid_box(out, {base.x + hw - 0.8f, y0, z_back},  {base.x + hw + 0.8f, y1, z_front}, wall_c, wall_m, 0.0f, true);
    add_solid_box(out, {base.x - hw - 0.8f, y0, z_back - 0.8f}, {base.x + hw + 0.8f, y1, z_back + 0.8f}, wall_c, wall_m, 0.0f, true);
    add_wall_with_door(out, base.x - hw, z_front, base.x + hw, z_front, y0, y1, 1.4f, true, true, 3.2f, 5.4f, wall_c, wall_m, trim_c, trim_m);
    // Solid ceiling roof so Bubble-Jetpack or Spring Boots CANNOT vault into the Exit Sanctum!
    add_solid_box(out, {base.x - hw - 1.0f, y1, z_back - 1.0f}, {base.x + hw + 1.0f, y1 + 0.8f, z_front + 1.0f}, trim_c, trim_m, 0.0f, false);
    // Locked Sanctum Door sealing the entrance!
    add_locked_door(out, lock_color, {base.x - 3.3f, y0, z_front - 0.6f}, {base.x + 3.3f, y0 + 5.5f, z_front + 0.6f}, 5.6f);
    // Twin Festive Roof Lanterns flanking the Sanctum Archway!
    mesh_add_sphere(out.vertices, out.indices, {base.x - 4.2f, y0 + 6.4f, z_front + 0.9f}, {0.42f, 0.42f, 0.42f}, 7, 5, key_color_rgb(lock_color), MAT_ORNAMENT_BRASS, 8.0f);
    mesh_add_sphere(out.vertices, out.indices, {base.x + 4.2f, y0 + 6.4f, z_front + 0.9f}, {0.42f, 0.42f, 0.42f}, 7, 5, key_color_rgb(lock_color), MAT_ORNAMENT_BRASS, 8.0f);
}

u8 armor_tier_for_level(u32 lvl, int idx) {
    if (lvl <= 2u) return 0u;
    if (lvl <= 5u) return ((idx % 2) == 0) ? 1u : 0u;  // L3-L5: Tin/Candy Plate elites!
    if (lvl <= 8u) return ((idx % 4) == 0) ? 1u : (((idx % 2) == 1) ? 2u : 0u);  // L6-L8: Glacial Ice Mail!
    return ((idx % 2) == 0) ? 3u : (((idx % 3) == 1) ? 2u : 1u);  // L9-L10: Royal Golden Santa-Guard Plate!
}

void add_target(LevelData& out, CastKind kind, const Vec3& pos, const Vec3& axis, f32 amp, f32 speed, u8 armor_tier = 0u) {
    TargetSpawn t{};
    t.kind         = kind;
    t.pos          = pos;
    t.patrol_axis  = normalize_or(axis, {1.0f, 0.0f, 0.0f});
    t.patrol_amp   = amp;
    t.patrol_speed = speed;
    t.armor_tier   = (kind == CastKind::Pterodactyl || kind == CastKind::SantaBoss ||
                      kind == CastKind::NutcrackerMech || kind == CastKind::FrostOwlQueen) ? 0u : min_val(armor_tier, static_cast<u8>(3u));
    switch (kind) {
        case CastKind::CandyCane:      t.radius = 0.85f; t.max_joy =  55.0f; break;
        case CastKind::GigglyElf:      t.radius = 0.85f; t.max_joy =  60.0f; break;
        case CastKind::Penguin:        t.radius = 0.90f; t.max_joy =  75.0f; break;
        case CastKind::Reindeer:       t.radius = 1.15f; t.max_joy =  95.0f; break;
        case CastKind::PolarBear:      t.radius = 1.30f; t.max_joy = 150.0f; break;
        case CastKind::NastyBird:      t.radius = 1.25f; t.max_joy =  70.0f; break;
        case CastKind::Pterodactyl:    t.radius = 2.60f; t.max_joy = 420.0f; break;
        case CastKind::NutcrackerMech: t.radius = 2.15f; t.max_joy = 480.0f; break;
        case CastKind::FrostOwlQueen:  t.radius = 2.35f; t.max_joy = 580.0f; break;
        case CastKind::SantaBoss:      t.radius = 1.85f; t.max_joy = 750.0f; break;
    }
    static constexpr f32 kArmorJoyMul[4] = {1.00f, 1.35f, 1.75f, 2.20f};
    t.max_joy *= kArmorJoyMul[t.armor_tier];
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

// Classic Doom / Romero "Tease Before You Give" Grated Window:
// Solid physical collider (you can't walk through yet!), but open bars let you SPOT the Key or BFG vault inside!
void add_tease_grate_window(
    LevelData& out, f32 cx, f32 y0, f32 cz, f32 width, f32 height, bool along_x,
    const Vec3& bar_col, const Vec3& frame_col) {
    f32 hw = width * 0.5f;
    if (along_x) {
        add_collider_and_rt(out, {cx - hw, y0, cz - 0.36f}, {cx + hw, y0 + height, cz + 0.36f}, MAT_GLACIAL_ICE, false);
        mesh_add_box(out.vertices, out.indices, {cx - hw, y0, cz - 0.32f}, {cx + hw, y0 + 0.95f, cz + 0.32f}, frame_col, MAT_ICING_CREAM);
        mesh_add_box(out.vertices, out.indices, {cx - hw, y0 + height - 0.45f, cz - 0.32f}, {cx + hw, y0 + height, cz + 0.32f}, frame_col, MAT_ICING_CREAM);
        for (int b = -2; b <= 2; ++b) {
            f32 bx = cx + static_cast<f32>(b) * (width * 0.18f);
            mesh_add_cylinder(out.vertices, out.indices, {bx, y0 + 0.95f, cz}, {bx, y0 + height - 0.45f, cz}, 0.09f, 0.09f, 6, bar_col, MAT_ORNAMENT_BRASS, 1.8f);
        }
    } else {
        add_collider_and_rt(out, {cx - 0.36f, y0, cz - hw}, {cx + 0.36f, y0 + height, cz + hw}, MAT_GLACIAL_ICE, false);
        mesh_add_box(out.vertices, out.indices, {cx - 0.32f, y0, cz - hw}, {cx + 0.32f, y0 + 0.95f, cz + hw}, frame_col, MAT_ICING_CREAM);
        mesh_add_box(out.vertices, out.indices, {cx - 0.32f, y0 + height - 0.45f, cz - hw}, {cx + 0.32f, y0 + height, cz + hw}, frame_col, MAT_ICING_CREAM);
        for (int b = -2; b <= 2; ++b) {
            f32 bz = cz + static_cast<f32>(b) * (width * 0.18f);
            mesh_add_cylinder(out.vertices, out.indices, {cx, y0 + 0.95f, bz}, {cx, y0 + height - 0.45f, bz}, 0.09f, 0.09f, 6, bar_col, MAT_ORNAMENT_BRASS, 1.8f);
        }
    }
}

struct SpecialRec { u8 kind; f32 x, y, z, trig, anchor_y; };
void add_specials_fps(LevelData& out, const SpecialRec* s, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        SpecialPropKind k = static_cast<SpecialPropKind>(s[i].kind);
        out.special_props.push_back({k, {s[i].x, s[i].y, s[i].z}, s[i].trig, s[i].anchor_y});
        if (k == SpecialPropKind::ElfDjBooth) {
            out.colliders.push_back({{s[i].x - 1.9f, s[i].y, s[i].z - 0.8f}, {s[i].x + 1.9f, s[i].y + 1.75f, s[i].z + 0.8f}});
        }
    }
}

// M4 Architectural Primitive #1: Watertight Wall with Offset Doorway (creates authentic Wolfenstein/Doom blind bends!)
void add_wall_with_offset_door(
    LevelData& out,
    f32 x0, f32 z0, f32 x1, f32 z1,
    f32 y0, f32 y1, f32 thick,
    bool along_x, bool has_door, f32 door_shift, f32 door_half_w, f32 door_h,
    const Vec3& wall_col, MaterialId wall_mat,
    const Vec3& trim_col, MaterialId trim_mat) {
    if (!has_door) {
        add_wall_with_door(out, x0, z0, x1, z1, y0, y1, thick, along_x, false, 0.0f, 0.0f, wall_col, wall_mat, trim_col, trim_mat);
        return;
    }
    const f32 ht = thick * 0.5f;
    if (along_x) {
        f32 mid = clamp_val((x0 + x1) * 0.5f + door_shift, x0 + door_half_w + 0.8f, x1 - door_half_w - 0.8f);
        if (mid - door_half_w > x0 + 0.4f) {
            add_solid_box(out, {x0 - ht, y0, z0 - ht}, {mid - door_half_w, y1, z0 + ht}, wall_col, wall_mat, 0.0f, true);
        }
        if (mid + door_half_w < x1 - 0.4f) {
            add_solid_box(out, {mid + door_half_w, y0, z0 - ht}, {x1 + ht, y1, z0 + ht}, wall_col, wall_mat, 0.0f, true);
        }
        if (y1 > y0 + door_h + 0.35f) {
            add_solid_box(out, {mid - door_half_w, y0 + door_h, z0 - ht}, {mid + door_half_w, y1, z0 + ht}, trim_col, trim_mat, 0.0f, false);
        }
        add_curved_door_arch(out, mid, z0, y0, door_h, door_half_w, thick, true, trim_col, trim_mat);
    } else {
        f32 mid = clamp_val((z0 + z1) * 0.5f + door_shift, z0 + door_half_w + 0.8f, z1 - door_half_w - 0.8f);
        if (mid - door_half_w > z0 + 0.4f) {
            add_solid_box(out, {x0 - ht, y0, z0 - ht}, {x0 + ht, y1, mid - door_half_w}, wall_col, wall_mat, 0.0f, true);
        }
        if (mid + door_half_w < z1 - 0.4f) {
            add_solid_box(out, {x0 - ht, y0, mid + door_half_w}, {x0 + ht, y1, z1 + ht}, wall_col, wall_mat, 0.0f, true);
        }
        if (y1 > y0 + door_h + 0.35f) {
            add_solid_box(out, {x0 - ht, y0 + door_h, mid - door_half_w}, {x0 + ht, y1, mid + door_half_w}, trim_col, trim_mat, 0.0f, false);
        }
        add_curved_door_arch(out, x0, mid, y0, door_h, door_half_w, thick, false, trim_col, trim_mat);
    }
}

// M4 Architectural Primitive #2: Claustrophobic Wolfenstein/Doom/Duke3D Multi-Story Room-Corridor Wing!
// Builds interconnected walled rooms with OFFSET blind-bend doorways, interior lanterns, waist-high crates,
// optional solid walkable 2nd-story ceiling floor + upper walled sniper rooms & climbable staircases!
void add_wolfenstein_room_grid(
    LevelData& out,
    f32 x0, f32 z0, f32 x1, f32 z1, f32 y0,
    int cols_n, int rows_n, f32 story_h,
    bool roof_with_second_story, bool enclose_outer,
    Rng& rng,
    const Vec3& wall_c, MaterialId wall_m,
    const Vec3& trim_c, MaterialId trim_m) {
    constexpr int kMaxG = 5;
    cols_n = clamp_val(cols_n, 2, kMaxG);
    rows_n = clamp_val(rows_n, 2, kMaxG);
    bool vis[kMaxG * kMaxG] = {};
    bool wall_r[kMaxG * kMaxG];
    bool wall_d[kMaxG * kMaxG];
    for (int i = 0; i < cols_n * rows_n; ++i) { wall_r[i] = true; wall_d[i] = true; }

    // Recursive Backtracker guarantees 100% of rooms are connected, then opens 2 tactical Doom flanking loops!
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
    // Punch 2 extra flanking loops so combat flows like classic Doom E1M2/E1M5!
    for (int lp = 0; lp < 2; ++lp) {
        int rx = static_cast<int>(rng.next_u32() % static_cast<u32>(cols_n - 1));
        int rz = static_cast<int>(rng.next_u32() % static_cast<u32>(rows_n - 1));
        if (lp % 2 == 0) wall_r[rz * cols_n + rx] = false;
        else             wall_d[rz * cols_n + rx] = false;
    }

    const f32 cw  = (x1 - x0) / static_cast<f32>(cols_n);
    const f32 ch  = (z1 - z0) / static_cast<f32>(rows_n);
    const f32 th  = 0.72f;
    const f32 dhw = min_val(2.25f, min_val(cw, ch) * 0.24f);
    const f32 dh  = min_val(3.35f, story_h - 0.75f);

    if (enclose_outer) {
        // Perimeter shell with roomy arched entry portals + 4 sculpted rounded corner turret towers!
        add_wall_with_offset_door(out, x0, z0, x1, z0, y0, y0 + story_h, th, true,  true, 0.0f, dhw + 0.4f, dh, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, x0, z1, x1, z1, y0, y0 + story_h, th, true,  true, 0.0f, dhw + 0.4f, dh, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, x0, z0, x0, z1, y0, y0 + story_h, th, false, true, 0.0f, dhw + 0.4f, dh, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, x1, z0, x1, z1, y0, y0 + story_h, th, false, true, 0.0f, dhw + 0.4f, dh, wall_c, wall_m, trim_c, trim_m);
        for (f32 tx : {x0, x1}) {
            for (f32 tz : {z0, z1}) {
                mesh_add_cylinder(out.vertices, out.indices, {tx, y0, tz}, {tx, y0 + story_h + 0.75f, tz}, 0.92f, 0.84f, 10, trim_c, trim_m);
            }
        }
    }

    // Internal Wolfenstein room walls with alternating OFFSET blind-bend arched doorways & beveled corner columns!
    for (int cz = 0; cz < rows_n; ++cz) {
        for (int cx = 0; cx < cols_n; ++cx) {
            int id = cz * cols_n + cx;
            f32 rx0 = x0 + static_cast<f32>(cx) * cw;
            f32 rz0 = z0 + static_cast<f32>(cz) * ch;
            f32 rx1 = rx0 + cw;
            f32 rz1 = rz0 + ch;
            f32 shift = (((cx + cz) & 1) == 0 ? 1.0f : -1.0f) * min_val(cw, ch) * 0.19f;

            if (cx + 1 < cols_n) {
                add_wall_with_offset_door(out, rx1, rz0, rx1, rz1, y0, y0 + story_h, th, false, !wall_r[id], shift, dhw, dh, wall_c, wall_m, trim_c, trim_m);
            }
            if (cz + 1 < rows_n) {
                add_wall_with_offset_door(out, rx0, rz1, rx1, rz1, y0, y0 + story_h, th, true,  !wall_d[id], -shift, dhw, dh, wall_c, wall_m, trim_c, trim_m);
            }
            if (cx + 1 < cols_n && cz + 1 < rows_n) {
                mesh_add_cylinder(out.vertices, out.indices, {rx1, y0, rz1}, {rx1, y0 + story_h, rz1}, 0.56f, 0.56f, 8, trim_c, trim_m);
            }

            // Glowing cozy overhead room lantern + tucked corner waist-high crouch cover crate!
            f32 mx = (rx0 + rx1) * 0.5f;
            f32 mz = (rz0 + rz1) * 0.5f;
            mesh_add_sphere(out.vertices, out.indices, {mx, y0 + story_h - 0.35f, mz}, {0.30f, 0.30f, 0.30f}, 6, 4,
                            ((cx + cz) & 1) ? Vec3{1.0f, 0.80f, 0.24f} : Vec3{0.26f, 0.94f, 1.0f}, MAT_ORNAMENT_BRASS, 7.2f);
            if (((cx + cz) & 1) == 0) {
                add_light(out, {mx, y0 + story_h - 0.55f, mz}, 26.0f, {1.0f, 0.80f, 0.30f}, 24.0f);
                add_solid_box(out, {mx - 0.85f, y0, mz - 0.70f}, {mx + 0.85f, y0 + 1.15f, mz + 0.70f}, wall_c, wall_m, 0.0f, false);
            }
        }
    }

    // Optional Solid Walkable 2nd-Story Ceiling Deck + Upper Floor Room Partitions & Exterior Climbable Stairs!
    if (roof_with_second_story) {
        f32 ry0 = y0 + story_h;
        f32 ry1 = ry0 + 0.45f;
        add_solid_box(out, {x0 - 0.3f, ry0, z0 - 0.3f}, {x1 + 0.3f, ry1, z1 + 0.3f}, trim_c, trim_m, 0.0f, true);
        // Upper floor 2x2 blind-bend tactical rooms on the 2nd story (y = ry1..ry1 + 4.1m) — ALL 4 quadrants 100% interconnected!
        f32 mid_x = (x0 + x1) * 0.5f;
        f32 mid_z = (z0 + z1) * 0.5f;
        add_wall_with_offset_door(out, mid_x, z0 + 1.0f, mid_x, mid_z,       ry1, ry1 + 3.9f, 0.65f, false, true,  0.0f, 2.6f, 3.2f, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, mid_x, mid_z,     mid_x, z1 - 1.0f,   ry1, ry1 + 3.9f, 0.65f, false, true,  0.0f, 2.6f, 3.2f, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, x0 + 1.0f, mid_z, mid_x, mid_z,       ry1, ry1 + 3.9f, 0.65f, true,  true,  0.0f, 2.6f, 3.2f, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, mid_x,     mid_z, x1 - 1.0f, mid_z,   ry1, ry1 + 3.9f, 0.65f, true,  true,  0.0f, 2.6f, 3.2f, wall_c, wall_m, trim_c, trim_m);
        // Waist-high (1.16m) sniper window parapets framing the 2nd-story deck!
        add_solid_box(out, {x0, ry1, z0}, {x1, ry1 + 1.16f, z0 + 0.55f}, trim_c, trim_m, 0.0f, false);
        add_solid_box(out, {x0, ry1, z1 - 0.55f}, {x1, ry1 + 1.16f, z1}, trim_c, trim_m, 0.0f, false);
        // Silky 16-step exterior stairs on the North-East flank (starts cleanly NORTH of center East doorway -> NEVER blocks East door!)
        const Vec3 rc{0.96f, 0.96f, 0.98f};
        f32 sx = x1 + 1.65f;
        f32 z_lo = mid_z - 3.8f, z_hi = z0 + 3.6f;
        add_stairs(out, sx, z_lo, z_hi, 1.55f, y0, ry1, 16, trim_c, trim_m);
        add_solid_box(out, {x1 + 0.05f, ry0, z0}, {sx + 1.55f, ry1, z_hi + 0.1f}, trim_c, trim_m, 0.0f, false);
        for (int s = 0; s < 4; ++s) {
            f32 f0 = static_cast<f32>(s) * 0.25f, f1 = f0 + 0.25f;
            f32 za = lerp_val(z_lo, z_hi, f0), zb = lerp_val(z_lo, z_hi, f1);
            f32 hy = lerp_val(y0, ry1, f1);
            add_solid_box(out, {sx + 1.30f, y0, min_val(za, zb)}, {sx + 1.58f, hy + 1.05f, max_val(za, zb)}, rc, MAT_CANDY_CANE, 0.0f, false);
        }
        add_solid_box(out, {x1 - 0.15f, ry1, z0 - 0.04f}, {sx + 1.58f, ry1 + 1.25f, z0 + 0.24f}, rc, MAT_CANDY_CANE, 0.0f, false);
        add_solid_box(out, {sx + 1.30f, ry1, z0}, {sx + 1.58f, ry1 + 1.25f, z_hi + 0.1f}, rc, MAT_CANDY_CANE, 0.0f, false);
    }
}

// M4 Architectural Primitive #3: Sheltered Entry Vestibule (blocks ALL spawn LOS -> ZERO instant spawn rushes!)
void add_sheltered_spawn_foyer(
    LevelData& out, f32 cx, f32 cz, f32 y0,
    const Vec3& wall_c, MaterialId wall_m,
    const Vec3& trim_c, MaterialId trim_m) {
    // Cozy 18m x 22m enclosed Entry Room around spawn (cz = 114 -> z in [98..126]) with blind-turn screen wall!
    const f32 hw = 9.0f;
    const f32 z_front = cz - 14.0f;
    const f32 z_back  = cz + 11.5f;
    const f32 h       = 4.65f;
    add_solid_box(out, {cx - hw - 0.7f, y0, z_front}, {cx - hw, y0 + h, z_back}, wall_c, wall_m, 0.0f, true);
    add_solid_box(out, {cx + hw,        y0, z_front}, {cx + hw + 0.7f, y0 + h, z_back}, wall_c, wall_m, 0.0f, true);
    // Blind-turn screen wall straight ahead of spawn (leaves twin 3.6m flanking exits on Left & Right!)
    add_solid_box(out, {cx - 5.2f, y0, z_front - 0.4f}, {cx + 5.2f, y0 + h, z_front + 0.45f}, wall_c, wall_m, 0.0f, true);
    // Warm enclosed foyer roof slab + cozy golden welcome lantern!
    add_solid_box(out, {cx - hw - 0.7f, y0 + h, z_front - 0.4f}, {cx + hw + 0.7f, y0 + h + 0.45f, z_back}, trim_c, trim_m, 0.0f, false);
    mesh_add_sphere(out.vertices, out.indices, {cx, y0 + h - 0.35f, cz - 3.5f}, {0.36f, 0.36f, 0.36f}, 7, 5, {1.0f, 0.84f, 0.28f}, MAT_ORNAMENT_BRASS, 7.5f);
    add_light(out, {cx, y0 + h - 0.6f, cz - 3.5f}, 24.0f, {1.0f, 0.80f, 0.30f}, 26.0f);
    // Festive green holly wreath right on the blind-bend baffle wall!
    mesh_add_torus_ring(out.vertices, out.indices, {cx, y0 + 2.6f, z_front + 0.56f}, {1, 0, 0}, {0, 1, 0}, 0.82f, 0.16f, 14, 5, {0.08f, 0.60f, 0.24f}, MAT_VELVET_WOOL, 0.25f);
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

struct WallRec { f32 x0, z0, x1, z1, h, th; u8 ax; f32 dhw, dh; };
struct HouseRec { f32 cx, cz, hw, hd; u8 dm; u8 st; u8 bm; };
struct HedgeRec { f32 cx, cz, hx, hz; };
struct GazeboRec { f32 cx, cz, hs; };

void add_walls_batch(LevelData& out, const WallRec* w, std::size_t n,
                     const Vec3& wc, MaterialId wm, const Vec3& tc, MaterialId tm) {
    for (std::size_t i = 0; i < n; ++i) {
        add_wall_with_door(out, w[i].x0, w[i].z0, w[i].x1, w[i].z1, 0.0f, w[i].h, w[i].th,
                           w[i].ax != 0, w[i].dhw > 0.0f, w[i].dhw, w[i].dh, wc, wm, tc, tm);
    }
}
void add_houses_batch(LevelData& out, const HouseRec* h, std::size_t n,
                      const Vec3& wc, MaterialId wm, const Vec3& tc, MaterialId tm) {
    for (std::size_t i = 0; i < n; ++i) {
        add_enterable_sniper_house(out, h[i].cx, h[i].cz, 0.0f, h[i].hw, h[i].hd, 4.35f,
                                   h[i].dm, h[i].st, wc, wm, tc, tm, h[i].bm);
    }
}
void add_hedges_batch(LevelData& out, const HedgeRec* h, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) add_evergreen_hedge(out, h[i].cx, h[i].cz, 0.0f, h[i].hx, h[i].hz);
}
void add_gazebos_batch(LevelData& out, const GazeboRec* g, std::size_t n, const Vec3& c, MaterialId m) {
    for (std::size_t i = 0; i < n; ++i) add_courtyard_gazebo(out, g[i].cx, g[i].cz, 0.0f, g[i].hs, c, m);
}

// =================================================================================================
// LEVEL 1: PEPPERMINT OUTPOST (FPS, 312x378m, 7 Interconnected Village Districts + 5 Secret Areas!)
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

    // --- ALL 7 MEGA-DISTRICT FLOORS & SEALED WATERPROOF PERIMETER WALLS (compact data tables!) ---
    out.colliders.push_back({{-32.0f, -1.0f, -32.0f}, {32.0f, 0.0f, 32.0f}});
    mesh_add_subdivided_snow_floor(out.vertices, out.indices, 32.0f, 32.0f, 0.0f, 20, 20, col_snow);
    add_subdivided_floor_rect(out,  -34.0f, -112.0f,  34.0f,  -32.0f, 0.0f, 14, 16, col_snow, MAT_POWDER_SNOW);
    add_subdivided_floor_rect(out,  -44.0f, -192.0f,  44.0f, -112.0f, 0.0f, 16, 16, col_snow, MAT_POWDER_SNOW);
    add_subdivided_floor_rect(out, -156.0f, -198.0f, -44.0f, -106.0f, 0.0f, 18, 16, col_ice,  MAT_GLACIAL_ICE);
    add_subdivided_floor_rect(out,   44.0f, -198.0f, 156.0f, -106.0f, 0.0f, 18, 16, col_snow, MAT_POWDER_SNOW);
    add_subdivided_floor_rect(out,  -48.0f, -272.0f,  48.0f, -192.0f, 0.0f, 16, 14, col_snow, MAT_POWDER_SNOW);
    add_subdivided_floor_rect(out,  -52.0f, -346.0f,  52.0f, -272.0f, 0.0f, 16, 14, col_snow, MAT_POWDER_SNOW);

    static constexpr WallRec kL1GingerWalls[] = {
        {-32, -32, -32,   32,  8.5f, 1.4f, 0,  0.0f, 0.0f}, { 32, -32,  32,   32,  8.5f, 1.4f, 0,  0.0f, 0.0f},
        {-32,  32,  32,   32,  8.5f, 1.4f, 1,  0.0f, 0.0f}, {-34, -32,  34,  -32,  9.0f, 1.6f, 1,  9.0f, 7.2f},
        {-34,-112, -34,  -32,  9.5f, 1.6f, 0,  0.0f, 0.0f}, { 34,-112,  34,  -32,  9.5f, 1.6f, 0,  0.0f, 0.0f},
        {-44,-112,  44, -112, 10.0f, 1.8f, 1, 12.0f, 7.6f}, {-44,-198, -44, -106, 10.5f, 1.8f, 0, 12.0f, 7.6f},
        { 44,-198,  44, -106, 10.5f, 1.8f, 0, 12.0f, 7.6f}, {-48,-192,  48, -192, 10.5f, 1.8f, 1, 12.0f, 7.6f},
        {156,-198, 156, -106, 10.5f, 1.8f, 0,  0.0f, 0.0f}, { 44,-198, 156, -198, 10.5f, 1.8f, 1,  0.0f, 0.0f},
        { 44,-106, 156, -106, 10.5f, 1.8f, 1,  0.0f, 0.0f}, {-48,-272, -48, -192, 10.5f, 1.8f, 0,  0.0f, 0.0f},
        { 48,-272,  48, -192, 10.5f, 1.8f, 0,  0.0f, 0.0f}, {-52,-272,  52, -272, 10.5f, 1.8f, 1, 12.0f, 7.6f},
        {-52,-346, -52, -272, 11.0f, 1.8f, 0,  0.0f, 0.0f}, { 52,-346,  52, -272, 11.0f, 1.8f, 0,  0.0f, 0.0f},
        {-52,-346,  52, -346, 11.0f, 1.8f, 1,  0.0f, 0.0f},
    };
    add_walls_batch(out, kL1GingerWalls, sizeof(kL1GingerWalls) / sizeof(kL1GingerWalls[0]), col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    static constexpr WallRec kL1IceWalls[] = {
        {-156,-198,-156,-106, 10.5f, 1.8f, 0, 0, 0}, {-156,-198,-44,-198, 10.5f, 1.8f, 1, 0, 0}, {-156,-106,-44,-106, 10.5f, 1.8f, 1, 0, 0},
    };
    add_walls_batch(out, kL1IceWalls, 3, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);

    // Central Gingerbread Pavilion with Rounded Corner Bastion Turrets + Sweeping Curved Courtyard Screen Arcs!
    add_solid_box(out, {-7.0f, 0.0f, -7.0f}, {7.0f, 2.0f, 7.0f}, col_gingerbread, MAT_GINGERBREAD, 0.0f, true);
    mesh_add_box(out.vertices, out.indices, {-7.3f, 1.98f, -7.3f}, {7.3f, 2.25f, 7.3f}, col_icing, MAT_ICING_CREAM);
    for (f32 sx : {-7.0f, 7.0f}) {
        for (f32 sz : {-7.0f, 7.0f}) {
            mesh_add_cylinder(out.vertices, out.indices, {sx, 0.0f, sz}, {sx, 3.35f, sz}, 0.85f, 0.72f, 10, col_icing, MAT_ICING_CREAM);
            mesh_add_sphere(out.vertices, out.indices, {sx, 3.65f, sz}, {0.42f, 0.42f, 0.42f}, 8, 5, col_fairy_gold, MAT_ORNAMENT_BRASS, 6.2f);
        }
    }
    add_curved_wall_arc(out, 0.0f, 0.0f, 10.2f, 11.0f, 0.0f, 3.1f, kPi * 1.12f, kPi * 1.38f, 6, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, true, true);
    add_curved_wall_arc(out, 0.0f, 0.0f, 10.2f, 11.0f, 0.0f, 3.1f, kPi * 1.62f, kPi * 1.88f, 6, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, true, true);
    add_stairs(out, 0.0f, 11.5f, 7.0f, 2.6f, 0.0f, 2.0f, 5, col_icing, MAT_ICING_CREAM);
    add_stairs(out, 0.0f, -11.5f, -7.0f, 2.6f, 0.0f, 2.0f, 5, col_icing, MAT_ICING_CREAM);
    add_collider_and_rt(out, {-1.6f, 2.2f, -1.6f}, {1.6f, 9.5f, 1.6f}, MAT_VELVET_WOOL, true);

    // Sheltered Entry Foyer enclosing spawn (0, 1.3, 22) -> left/right arched doors & north blind-bend screen wall!
    add_wall_with_door(out, -7.6f, 11.8f, -7.6f, 31.2f, 0.0f, 4.55f, 0.72f, false, true, 1.95f, 3.2f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  7.6f, 11.8f,  7.6f, 31.2f, 0.0f, 4.55f, 0.72f, false, true, 1.95f, 3.2f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_solid_box(out, {-7.6f, 4.55f, 11.8f}, {7.6f, 4.98f, 31.2f}, col_icing, MAT_ICING_CREAM, 0.0f, false);
    // North Pavilion Blind-Bend Screen Wall + Flank Village Alley Partitions (kills open-yard sniping on ground floor!)
    add_solid_box(out, {-7.2f, 2.0f, -7.3f}, {7.2f, 5.4f, -6.5f}, col_gingerbread, MAT_GINGERBREAD, 0.0f, true);
    add_wall_with_door(out, -13.2f, -11.5f, -13.2f, 11.5f, 0.0f, 4.35f, 0.68f, false, true, 2.1f, 3.2f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_door(out,  13.2f, -11.5f,  13.2f, 11.5f, 0.0f, 4.35f, 0.68f, false, true, 2.1f, 3.2f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);

    // District 3 & District 6 Claustrophobic Multi-Story Wolfenstein Village Keeps (NO wide-open yards!)
    add_wolfenstein_room_grid(out, -24.0f, -184.0f, 24.0f, -120.0f, 0.0f, 2, 3, 4.35f, true,  true, rng, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wolfenstein_room_grid(out, -28.0f, -264.0f, 28.0f, -200.0f, 0.0f, 3, 2, 4.35f, true,  true, rng, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    // District 7 Twin Guardhouse Corridor Walls framing the North Belltower Exit!
    add_wall_with_offset_door(out, -24.0f, -318.0f, 24.0f, -318.0f, 0.0f, 4.6f, 0.8f, true, true, -6.0f, 2.8f, 3.4f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_wall_with_offset_door(out, -24.0f, -290.0f, 24.0f, -290.0f, 0.0f, 4.6f, 0.8f, true, true,  6.0f, 2.8f, 3.4f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);

    // All Enterable Gingerbread Sniper Houses across Districts 1, 3, 6 & 7!
    static constexpr HouseRec kL1Houses[] = {
        {-21.5f,   15.0f, 4.0f, 4.0f, kDoorNorth | kDoorSouth, 2, kDoorNorth},
        {-21.5f,  -18.0f, 4.0f, 4.0f, kDoorSouth | kDoorEast,  4, kDoorSouth},
        { 21.5f,   15.0f, 4.0f, 4.0f, kDoorNorth | kDoorWest,  1, kDoorNorth},
        { 21.5f,  -18.0f, 4.0f, 4.0f, kDoorSouth | kDoorWest,  4, kDoorSouth},
        {-29.0f, -152.0f, 4.1f, 4.1f, kDoorEast | kDoorNorth | kDoorSouth, 2, 0},
        { 29.0f, -152.0f, 4.1f, 4.1f, kDoorWest | kDoorNorth | kDoorSouth, 1, 0},
        {-37.0f, -218.0f, 4.1f, 4.1f, kDoorEast | kDoorNorth | kDoorSouth, 2, kDoorNorth},
        {-37.0f, -246.0f, 4.1f, 4.1f, kDoorEast | kDoorNorth | kDoorSouth, 2, kDoorSouth},
        { 37.0f, -218.0f, 4.1f, 4.1f, kDoorWest | kDoorNorth | kDoorSouth, 1, kDoorNorth},
        { 37.0f, -246.0f, 4.1f, 4.1f, kDoorWest | kDoorNorth | kDoorSouth, 1, kDoorSouth},
        {-34.0f, -304.0f, 4.2f, 4.2f, kDoorEast | kDoorSouth, 2, 0},
        { 34.0f, -304.0f, 4.2f, 4.2f, kDoorWest | kDoorSouth, 1, 0},
    };
    add_houses_batch(out, kL1Houses, sizeof(kL1Houses) / sizeof(kL1Houses[0]), col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);

    // Hollow Igloos & Double-Decker Connecting Tunnels across Districts 1, 4 & 6!
    add_enterable_igloo_den (out, -21.5f,   -1.5f, 0.0f, 3.8f, kDoorNorth | kDoorSouth | kDoorEast, 2, kDoorNorth | kDoorSouth);
    add_enterable_igloo_den (out,  21.5f,   -1.5f, 0.0f, 3.8f, kDoorNorth | kDoorSouth | kDoorWest, 1, kDoorNorth | kDoorSouth);
    static constexpr f32 kL1Tunnels[][3] = {
        {-21.5f,    2.3f,   11.0f}, {-21.5f,  -14.0f,   -5.3f}, { 21.5f,    2.3f,   11.0f},
        { 21.5f,  -14.0f,   -5.3f}, {-37.0f, -241.9f, -222.1f}, { 37.0f, -241.9f, -222.1f},
    };
    for (const auto& tn : kL1Tunnels) add_double_decker_tunnel(out, tn[0], tn[1], tn[0], tn[2], 0.0f, 4.35f, 1.55f, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);

    // District 4 Frozen Igloo Highlands: 6 Connected Hollow Igloos + 3 Ice Tunnels + 4 Rolling Snow Hills!
    static constexpr f32 kL1IglooPairs[][4] = {{-88,-128,-148,1}, {-112,-152,-172,2}, {-140,-142,-162,2}};
    for (const auto& ip : kL1IglooPairs) {
        u8 side_d = (ip[0] < -130.0f) ? kDoorEast : (kDoorEast | kDoorWest);
        add_enterable_igloo_den (out, ip[0], ip[1], 0.0f, 4.0f, kDoorNorth | side_d, static_cast<int>(ip[3]), kDoorNorth);
        add_enterable_igloo_den (out, ip[0], ip[2], 0.0f, 4.0f, kDoorSouth | side_d, static_cast<int>(ip[3]), kDoorSouth);
        add_double_decker_tunnel(out, ip[0], ip[2] + 4.0f, ip[0], ip[1] - 4.0f, 0.0f, 4.35f, 1.55f, col_ice, MAT_GLACIAL_ICE, col_snow, MAT_POWDER_SNOW);
    }
    static constexpr f32 kL1Hills[][5] = {
        {-66,-124,11.5f,9.0f,2.5f}, {-66,-178,11.5f,9.0f,2.5f}, {-132,-124,12.0f,9.5f,3.0f},
        {-132,-178,12.0f,9.5f,3.0f}, {0,-232,13.0f,11.0f,2.2f}, {0,-330,20.0f,11.0f,2.2f},
    };
    for (const auto& hl : kL1Hills) add_snow_hill(out, hl[0], hl[1], hl[2], hl[3], 0.0f, hl[4], 5, col_snow, MAT_POWDER_SNOW);

    // Sightline-Breaking Frosted Evergreen Hedges & 4-Pillar Shelter Gazebos across ALL Districts!
    static constexpr HedgeRec kL1Hedges[] = {
        {-11.5f,   3.5f, 3.1f, 0.85f}, { 11.5f,  -3.5f, 3.1f, 0.85f}, { -9.5f, -15.5f, 2.9f, 0.85f}, {  9.5f, -15.5f, 2.9f, 0.85f},
        {-14.5f,-142.0f, 3.2f, 0.85f}, { 14.5f,-142.0f, 3.2f, 0.85f}, {-14.5f,-162.0f, 3.2f, 0.85f}, { 14.5f,-162.0f, 3.2f, 0.85f},
        {-72.0f,-152.0f, 3.2f, 0.90f}, {-124.0f,-152.0f,3.2f, 0.90f}, {-17.0f,-214.0f, 3.2f, 0.85f}, { 17.0f,-214.0f, 3.2f, 0.85f},
        {-17.0f,-250.0f, 3.2f, 0.85f}, { 17.0f,-250.0f, 3.2f, 0.85f}, {-16.0f,-290.0f, 3.2f, 0.85f}, { 16.0f,-290.0f, 3.2f, 0.85f},
    };
    add_hedges_batch(out, kL1Hedges, sizeof(kL1Hedges) / sizeof(kL1Hedges[0]));
    static constexpr GazeboRec kL1Gazebos[] = {
        {-11.5f, -24.5f, 3.0f}, { 11.5f, -24.5f, 3.0f}, {-18.0f,-138.0f, 3.0f}, { 18.0f,-138.0f, 3.0f},
        {-18.0f,-182.0f, 3.0f}, { 18.0f,-182.0f, 3.0f}, {-18.0f,-232.0f, 3.0f}, { 18.0f,-232.0f, 3.0f},
        {-17.0f,-310.0f, 3.1f}, { 17.0f,-310.0f, 3.1f},
    };
    add_gazebos_batch(out, kL1Gazebos, sizeof(kL1Gazebos) / sizeof(kL1Gazebos[0]), col_gingerbread, MAT_GINGERBREAD);
    add_courtyard_gazebo(out, -100.0f, -152.0f, 0.0f, 3.2f, col_ice, MAT_GLACIAL_ICE);

    // District 2 (3x3) & District 5 (4x4 16-House!) Enterable Village House Mazes + 3-Key Progression Chain + Sealed Exit Sanctum!
    add_village_house_maze(out, -31.0f, -108.0f,  31.0f,  -36.0f, 0.0f, 3, 3, rng, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);
    add_village_house_maze(out,  50.0f, -192.0f, 150.0f, -112.0f, 0.0f, 4, 4, rng, col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM);

    // L1 Classic Doom 3-Key Succession Chain (NO open-air speedrun to exit!):
    //   1) West Frozen Igloo Highlands (D4) -> RED KEY -> unlocks East Arch into 16-House Maze (D5)
    //   2) Deep NE Maze House (D5)          -> BLUE KEY -> unlocks North Arch into North Keep (D6)
    //   3) North Keep 2nd-Story Crown (D6)  -> GOLD KEY -> climb Keep stairs/elevator -> unlocks Belltower Arch (D7) & Exit Sanctum!
    add_tease_grate_window(out,  44.0f, 0.0f, -132.0f, 5.8f, 4.2f, false, key_color_rgb(KeyColor::PeppermintRed), col_icing);
    add_tease_grate_window(out, -20.0f, 0.0f, -192.0f, 5.8f, 4.2f, true,  key_color_rgb(KeyColor::GlacierBlue),   col_icing);
    add_key_spawn(out, KeyColor::PeppermintRed, {-140.0f, 1.35f, -142.0f});
    add_locked_door(out, KeyColor::PeppermintRed, {43.1f, 0.0f, -164.0f}, {44.9f, 7.8f, -140.0f}, 8.0f);
    add_key_spawn(out, KeyColor::GlacierBlue,   { 137.5f, 1.35f, -182.0f});
    add_locked_door(out, KeyColor::GlacierBlue,   {-12.0f, 0.0f, -192.9f}, {12.0f, 7.8f, -191.1f}, 8.0f);
    add_key_spawn(out, KeyColor::GoldenStar,    {  14.0f, 6.15f, -248.0f});
    add_locked_door(out, KeyColor::GoldenStar,    {-12.0f, 0.0f, -272.9f}, {12.0f, 7.8f, -271.1f}, 8.0f);

    // Sealed Roofed Belltower Exit Sanctum (Gold-Locked + Guarded by Captain Elf Warden & CandyCane Escorts!)
    add_sealed_exit_sanctum(out, {0.0f, 2.2f, -333.0f}, {0.25f, 0.96f, 1.0f},
                            col_gingerbread, MAT_GINGERBREAD, col_icing, MAT_ICING_CREAM, KeyColor::GoldenStar);
    static constexpr f32 kL1Lights[][5] = {
        {0,11.5f,0,42,40}, {0,6.2f,16,24,24}, {0,6.5f,-32,28,28}, {0,7.5f,-54,34,28}, {0,7.5f,-92,34,28},
        {0,10.5f,-152,48,36}, {78,9,-152,48,34}, {128,9,-152,48,34}, {0,10,-232,48,34}, {0,10,-308,48,34},
    };
    for (const auto& l : kL1Lights) add_light(out, {l[0], l[1], l[2]}, l[3], col_fairy_gold, l[4]);
    add_light(out, { -74.0f, 9.0f, -152.0f}, 48.0f, {0.35f, 0.92f, 1.0f}, 32.0f);
    add_light(out, {-128.0f, 9.0f, -152.0f}, 48.0f, {0.35f, 0.92f, 1.0f}, 32.0f);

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
            // District 3 Perimeter Snowmen & Lampposts framing the 2-Story Crossroads Village Keep!
            for (int k = 0; k < 4; ++k) {
                f32 sx = (k % 2 == 0) ? -35.0f : 35.0f;
                f32 sz = (k < 2) ? -136.0f : -168.0f;
                add_snowman_solid(v, idx, cols, {sx, 0.0f, sz}, 1.3f, sx > 0 ? -1.2f : 1.2f);
                add_lamp_solid(v, idx, cols, {sx * 0.82f, 0.0f, sz}, 5.4f, col_fairy_gold);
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
            add_tree_solid(v, idx, cols, {-44.0f, 0.0f, -266.0f}, 9.5f, 3.0f);
            add_tree_solid(v, idx, cols, { 44.0f, 0.0f, -266.0f}, 9.5f, 3.0f);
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

    // Remove duplicate L1 single DJ collider (now emitted automatically by add_specials_fps for all 4 booths!)

    // M4 L1 ROOM-GUARD AMBUSH ROSTER (44 Creatures tucked INSIDE houses, rooms, rooftops & blind bends — ZERO spawn LOS!)
    // Strictly L1-appropriate enemies: Candy Canes (quiet Flute [1]!) & Giggly Elves (CandyThrower [2] unlocked in House #2!)
    // ZERO Penguins/Reindeer/Polar Bears on L1 so every enemy is 100% beatable with L1's Flute + CandyThrower!
    const Vec3 d1_rooms[8] = {
        { 16.0f, 1.0f,  15.0f},  // [0] CandyCane right outside House #2 (quiet Flute tutorial!)
        { 21.5f, 1.0f,  15.0f},  // [1] GigglyElf guarding House #2 interior (CandyThrower room!)
        {-21.5f, 1.0f,  15.0f},  // [2] CandyCane inside SW House
        {-21.5f, 1.0f,  -1.5f},  // [3] GigglyElf inside West Hollow Igloo
        { 21.5f, 1.0f,  -1.5f},  // [4] CandyCane inside East Hollow Igloo
        {-21.5f, 1.0f, -18.0f},  // [5] GigglyElf guarding NW Jetpack Sniper House
        { 21.5f, 1.0f, -18.0f},  // [6] CandyCane inside NE Sniper House
        {  0.0f, 1.0f, -24.0f},  // [7] GigglyElf behind North blind-bend pavilion wall!
    };
    for (int i = 0; i < 8; ++i) {
        CastKind ck = (i % 2 == 0) ? CastKind::CandyCane : CastKind::GigglyElf;
        add_target(out, ck, d1_rooms[i], {(i % 2 ? 1.0f : 0.0f), 0.0f, (i % 2 ? 0.0f : 1.0f)}, 1.4f, 1.25f);
    }
    // District 2 (Lower 3x3 Enterable Village Maze — tucked INSIDE maze houses & rooftops!)
    for (int i = 0; i < 8; ++i) {
        f32 mx = -20.5f + static_cast<f32>(i % 3) * 20.5f;
        f32 mz = -48.0f - static_cast<f32>(i / 3) * 24.0f;
        f32 my = (i == 2 || i == 6) ? 5.85f : 1.05f;  // Rooftop sniper guards!
        add_target(out, (i % 2 == 0) ? CastKind::CandyCane : CastKind::GigglyElf, {mx, my, mz}, {1, 0, 0}, 1.5f, 1.35f);
    }
    // District 3 (2-Story Crossroads Wolfenstein Keep — Ground rooms + 2nd-floor rooms at y=+5.85m!)
    for (int i = 0; i < 6; ++i) {
        f32 rx = (i % 2 == 0) ? -12.0f : 12.0f;
        f32 rz = -130.0f - static_cast<f32>(i / 2) * 21.0f;
        f32 ry = (i >= 4) ? 5.85f : 1.05f;
        add_target(out, (i % 2 == 0) ? CastKind::CandyCane : CastKind::GigglyElf, {rx, ry, rz}, {0, 0, 1}, 1.4f, 1.35f);
    }
    // District 4 (West Frozen Igloo Highlands — inside hollow igloos & behind hills)
    for (int i = 0; i < 6; ++i) {
        static constexpr f32 kIgPos[6][2] = {{-88,-128}, {-88,-148}, {-112,-152}, {-112,-172}, {-140,-142}, {-140,-162}};
        add_target(out, (i % 2 == 0) ? CastKind::CandyCane : CastKind::GigglyElf, {kIgPos[i][0], 1.05f, kIgPos[i][1]}, {1, 0, 0}, 1.4f, 1.4f);
    }
    // District 5 (East 4x4 Village House Maze — inside houses & upstairs!)
    for (int i = 0; i < 8; ++i) {
        f32 hx = 62.5f + static_cast<f32>(i % 4) * 25.0f;
        f32 hz = -122.0f - static_cast<f32>(i / 4) * 40.0f;
        f32 hy = (i == 3 || i == 7) ? 5.85f : 1.05f;
        add_target(out, (i % 2 == 0) ? CastKind::CandyCane : CastKind::GigglyElf, {hx, hy, hz}, {1, 0, 0}, 1.4f, 1.4f);
    }
    // District 6 (2-Story North Keep) & District 7 (Belltower Guardhouses)
    for (int i = 0; i < 8; ++i) {
        f32 nx = (i < 4) ? (-18.0f + static_cast<f32>(i % 3) * 18.0f) : ((i % 2 == 0) ? -14.0f : 14.0f);
        f32 nz = (i < 4) ? (-216.0f - static_cast<f32>(i / 3) * 32.0f) : (-282.0f - static_cast<f32>(i - 4) * 11.0f);
        f32 ny = (i == 3) ? 5.85f : 1.05f;
        add_target(out, (i % 2 == 0) ? CastKind::CandyCane : CastKind::GigglyElf, {nx, ny, nz}, {1, 0, 0}, 1.4f, 1.4f);
    }
    // M4.1 Dedicated Upper-Level & Sniper Rooftop Watch Guards across ALL District 1 Houses & Igloo Watchtowers!
    static constexpr f32 kL1RoofSnipers[6][3] = {
        {-21.5f, 5.85f,  15.0f}, { 21.5f, 5.85f,  15.0f},
        {-21.5f, 5.85f,  -1.5f}, { 21.5f, 5.85f,  -1.5f},
        {-21.5f, 5.85f, -18.0f}, { 21.5f, 5.85f, -18.0f},
    };
    for (int i = 0; i < 6; ++i) {
        CastKind ck = (i % 2 == 0) ? CastKind::GigglyElf : CastKind::CandyCane;
        add_target(out, ck, {kL1RoofSnipers[i][0], kL1RoofSnipers[i][1], kL1RoofSnipers[i][2]}, {0, 0, 1}, 1.2f, 1.3f);
    }
    // L1 Main-Route Corridor Patrols (prevents unobstructed speedruns down the main street!)
    static constexpr f32 kL1Patrols[4][3] = {
        {-6.0f, 1.05f,  -28.0f}, { 6.0f, 1.05f,  -62.0f},
        { 0.0f, 1.05f, -118.0f}, { 0.0f, 1.05f, -284.0f},
    };
    for (int i = 0; i < 4; ++i) {
        add_target(out, (i % 2 == 0) ? CastKind::CandyCane : CastKind::GigglyElf,
                   {kL1Patrols[i][0], kL1Patrols[i][1], kL1Patrols[i][2]}, {1, 0, 0}, 3.6f, 1.45f);
    }
    // L1 Sealed Exit Sanctum Mini-Boss Warden + Twin CandyCane Escorts (MUST befriend to unlock Exit Gate!)
    add_target(out, CastKind::GigglyElf, { 0.0f, 3.25f, -330.0f}, {1, 0, 0}, 2.4f, 1.55f);
    out.targets.back().max_joy = 185.0f;  // Tough L1 Captain Elf Warden (beatable with Flute + CandyThrower!)
    out.targets.back().radius  = 1.20f;
    add_target(out, CastKind::CandyCane, {-4.5f, 3.25f, -328.5f}, {0, 0, 1}, 1.8f, 1.50f);
    add_target(out, CastKind::CandyCane, { 4.5f, 3.25f, -328.5f}, {0, 0, 1}, 1.8f, 1.50f);

    // Strict Level-Gated L1 Pickups + Rich Upper-Level Sniper Rooftop Bonus Power-Ups!
    // ZERO weapons 3-5 spawn on L1!
    out.pickups.push_back({PickupKind::UltimateTreatJar,    {   0.0f, 3.25f,    4.8f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar,  {  21.5f, 1.10f,   15.0f}});  // House #2: Unlocks CandyThrower [2]!
    out.pickups.push_back({PickupKind::PeppermintCandyJar,  { -21.5f, 1.10f,   15.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,         {   0.0f, 1.10f,  -72.0f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar,  {  12.0f, 1.10f, -152.0f}});
    out.pickups.push_back({PickupKind::SuperHotCocoa,       {-100.0f, 1.10f, -152.0f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar,  {  87.5f, 1.10f, -142.0f}});
    out.pickups.push_back({PickupKind::WarmMilkMug,         {   0.0f, 5.85f, -232.0f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar,  {   0.0f, 1.10f, -304.0f}});
    out.pickups.push_back({PickupKind::BubbleJetpack,       { -21.5f, 1.15f,  -18.0f}});
    out.pickups.push_back({PickupKind::BubbleJetpack,       { 137.5f, 1.15f, -182.0f}});
    out.pickups.push_back({PickupKind::BubbleJetpack,       { -37.0f, 1.15f, -246.0f}});
    // Rewarding Upper-Level & Rooftop Bonus Power-Ups (well worth climbing every guarded staircase!)
    out.pickups.push_back({PickupKind::FrostShieldBell,     { -21.5f, 5.85f,   15.0f}});  // SW Sniper Roof: +60 Frost Shield!
    out.pickups.push_back({PickupKind::RapidFireCandyClock, {  21.5f, 5.85f,   15.0f}});  // SE Sniper Roof: 12s Rapid-Fire!
    out.pickups.push_back({PickupKind::SpringBootsBox,      { -21.5f, 5.85f,  -18.0f}});  // NW Sniper Roof: 15s Super-Jump!
    out.pickups.push_back({PickupKind::MagnetStarCharm,     {  21.5f, 5.85f,  -18.0f}});  // NE Sniper Roof: 15s Magnet + 2x Score!
    out.pickups.push_back({PickupKind::FrostShieldBell,     { -12.0f, 5.85f, -152.0f}});  // 2nd-Story Keep Balcony!
    out.pickups.push_back({PickupKind::RapidFireCandyClock, { 112.5f, 5.85f, -142.0f}});  // East Village Maze Rooftop!

    add_secret(out, {   0.0f, 2.25f,   -4.8f}, 3.6f, PickupKind::GoldenStarCookie, "BEHIND PAVILION TREE (1-UP!)");
    add_secret(out, {-146.0f, 0.00f, -188.0f}, 6.0f, PickupKind::UltimateTreatJar, "FAR-WEST IGLOO GROTTO!");
    add_secret(out, {-146.0f, 0.00f, -116.0f}, 6.0f, PickupKind::SuperHotCocoa,    "SOUTHWEST GLACIER ALCOVE!");
    add_secret(out, { 146.0f, 0.00f, -188.0f}, 6.0f, PickupKind::PeppermintCandyJar, "CANDY FOREST SECRET STASH!");
    add_secret(out, { -37.0f, 4.80f, -246.0f}, 4.5f, PickupKind::UltimateTreatJar, "BARRACKS SNIPER ROOFTOP LOFT!");

    // M4 Balanced Special FX + M10 Posada Pinata Star Switch (Shoot or Touch -> Arena Collapse + "Dale, Dale, Dale!" Pinata Party!)
    static constexpr SpecialRec kL1Specials[] = {
        {static_cast<u8>(SpecialPropKind::Retro8BitGift),    -21.5f, 0.0f,   15.0f, 2.4f, 14.0f},
        {static_cast<u8>(SpecialPropKind::BlizzardCrystal), -112.0f, 0.0f, -172.0f, 2.6f, 14.0f},
        {static_cast<u8>(SpecialPropKind::Comic2dBook),       34.0f, 0.0f, -304.0f, 2.5f, 14.0f},
        {static_cast<u8>(SpecialPropKind::ElfDjBooth),       137.5f, 0.0f, -122.0f, 3.4f, 14.5f},  // 1 Hidden DJ Club Room!
        {static_cast<u8>(SpecialPropKind::PinataStarSwitch),   0.0f, 0.0f,  -22.0f, 2.8f, 14.5f},  // North Plaza Pinata Party!
        {static_cast<u8>(SpecialPropKind::PinataStarSwitch),   0.0f, 0.0f, -212.0f, 2.8f, 14.5f},  // Mid-Map Pinata Party!
    };
    add_specials_fps(out, kL1Specials, sizeof(kL1Specials) / sizeof(kL1Specials[0]));

    // M5 Duke-3D Interactive World Toys on L1: Gumdrop Jump-Pads, Moving Candy Elevators, Frozen Skating Rink & Blastable Secret Vaults!
    out.jump_pads.push_back({{-15.2f, 0.0f,    8.5f}, 2.0f, 16.8f, {-2.2f, 0.0f, 0.0f}});
    out.jump_pads.push_back({{ 15.2f, 0.0f,  -18.0f}, 2.0f, 16.8f, { 2.2f, 0.0f, 0.0f}});
    out.jump_pads.push_back({{  0.0f, 0.0f, -118.0f}, 2.2f, 17.5f, { 0.0f, 0.0f,-2.0f}});
    out.jump_pads.push_back({{-98.0f, 0.0f, -162.0f}, 2.2f, 17.8f, { 0.0f, 0.0f, 0.0f}});
    // Leave the east stair approach clear, and carry a neutral launch past the roof edge at x=28.
    out.jump_pads.push_back({{ 35.0f, 0.0f, -205.0f}, 2.0f, 19.2f, {-7.5f, 0.0f, 0.0f}});

    out.elevators.push_back({{-26.8f, 0.0f, -164.0f}, {2.2f, 0.35f, 2.2f}, 4.8f, 0.85f, 0.0f});  // Cleanly outside D3 Keep West edge!
    out.elevators.push_back({{-30.8f, 0.0f, -206.0f}, {2.2f, 0.35f, 2.2f}, 4.8f, 0.90f, 1.5f});  // Cleanly outside D6 Keep West edge (clear of side house!)

    out.ice_patches.push_back({{-100.0f, 0.0f, -152.0f}, 54.0f, 44.0f, 0.0f});  // Entire D4 Frozen Igloo Highlands rink!

    {
        CrackWallSpawn cw1{};
        cw1.box           = {{25.0f, 0.0f, 25.5f}, {28.2f, 3.6f, 28.7f}};
        cw1.reward_pickup = PickupKind::GoldenStarCookie;
        cw1.reward_pos    = {26.6f, 1.15f, 27.1f};
        std::snprintf(cw1.label, sizeof(cw1.label), "CRACKED BAKERY 1-UP VAULT!");
        out.crack_walls.push_back(cw1);

        CrackWallSpawn cw2{};
        cw2.box           = {{-43.5f, 0.0f, -206.5f}, {-40.3f, 3.6f, -203.3f}};
        cw2.reward_pickup = PickupKind::UltimateTreatJar;
        cw2.reward_pos    = {-41.9f, 1.15f, -204.9f};
        std::snprintf(cw2.label, sizeof(cw2.label), "CRACKED TREAT JAR VAULT!");
        out.crack_walls.push_back(cw2);
    }

    // M10.3 Doom Chain-Reaction Holiday Barrels, Armored Seismic TNT Kegs (Easter Egg!) & Swirling Star Teleporters!
    out.barrels.push_back({{-11.5f, 0.0f,    1.2f}, false});  // Town Square West chain pair
    out.barrels.push_back({{-11.5f, 0.0f,   -3.5f}, false});
    out.barrels.push_back({{ 11.5f, 0.0f,   -6.0f}, false});  // Town Square East chain pair
    out.barrels.push_back({{ 11.5f, 0.0f,  -13.5f}, false});
    out.barrels.push_back({{ -3.8f, 0.0f,  -64.0f}, false});  // North Avenue ambush choke pair
    out.barrels.push_back({{  3.8f, 0.0f,  -68.0f}, false});
    out.barrels.push_back({{-84.0f, 0.0f, -152.0f}, false});  // Frozen Igloo Highlands pair
    out.barrels.push_back({{-77.5f, 0.0f, -156.0f}, false});
    out.barrels.push_back({{126.0f, 0.0f, -166.0f}, true});   // Hidden Armored Seismic TNT Keg #1 (East Candy Maze!)
    out.barrels.push_back({{-36.5f, 0.0f, -222.0f}, true});   // Hidden Armored Seismic TNT Keg #2 (Barracks Flank!)

    {
        TeleporterSpawn tp1{};
        tp1.src_pos = {-12.0f, 0.0f, 18.0f};
        tp1.dst_pos = {-21.5f, 4.80f, 12.8f};  // Straight up onto SW Sniper Rooftop!
        tp1.dst_yaw = 0.0f;
        tp1.two_way = true;
        std::snprintf(tp1.label, sizeof(tp1.label), "WEST ROOFTOP SNIPER PERCH");
        out.teleporters.push_back(tp1);

        TeleporterSpawn tp2{};
        tp2.src_pos = {-36.5f, 0.0f, -126.0f};
        tp2.dst_pos = {-12.0f, 4.80f, -148.5f};  // D3 Courtyard -> 2nd-Story Keep Balcony!
        tp2.dst_yaw = 0.0f;
        tp2.two_way = false;
        std::snprintf(tp2.label, sizeof(tp2.label), "KEEP BALCONY OVERLOOK");
        out.teleporters.push_back(tp2);
    }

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
    static constexpr f32 kTmFloors[][6] = {
        { -32,   46,  32, 128, 12, 16}, { -46,  -46,  46,  46, 22, 22}, { -62,  -46, -46,  46,  4, 16},
        {-166,  -46, -88,  46, 14, 16}, { -88,  -46, -62, -18,  6,  6}, { -88,   18, -62,  46,  6,  6},
        {  46,  -46, 166,  46, 18, 16}, { -52, -198,  52, -46, 18, 22},
    };
    for (const auto& fl : kTmFloors) add_subdivided_floor_rect(out, fl[0], fl[1], fl[2], fl[3], 0.0f, static_cast<int>(fl[4]), static_cast<int>(fl[5]), floor_c, floor_m);

    static constexpr WallRec kTmWalls[] = {
        { -32,  46, -32, 128, 0, 1.8f, 0,  0.0f, 0.0f}, {  32,  46,  32, 128, 0, 1.8f, 0,  0.0f, 0.0f},
        { -32, 128,  32, 128, 0, 1.8f, 1,  0.0f, 0.0f}, { -46,  46,  46,  46, 0, 1.8f, 1, 11.0f, 8.5f},
        { -52, -46,  52, -46, 0, 1.8f, 1, 11.0f, 8.5f}, { -46, -46, -46,  46, 0, 1.8f, 0, 11.0f, 8.5f},
        {  46, -46,  46,  46, 0, 1.8f, 0, 11.0f, 8.5f}, {-166, -46,-166,  46, 0, 1.8f, 0,  0.0f, 0.0f},
        {-166, -46, -46, -46, 0, 1.8f, 1,  0.0f, 0.0f}, {-166,  46, -46,  46, 0, 1.8f, 1,  0.0f, 0.0f},
        { 166, -46, 166,  46, 0, 1.8f, 0,  0.0f, 0.0f}, {  46, -46, 166, -46, 0, 1.8f, 1,  0.0f, 0.0f},
        {  46,  46, 166,  46, 0, 1.8f, 1,  0.0f, 0.0f}, { -52,-198, -52, -46, 0, 1.8f, 0,  0.0f, 0.0f},
        {  52,-198,  52, -46, 0, 1.8f, 0,  0.0f, 0.0f}, { -52,-198,  52,-198, 0, 1.8f, 1,  0.0f, 0.0f},
        { -52,-120,  52,-120, 0, 1.8f, 1, 12.0f, 8.5f},
    };
    for (const auto& w : kTmWalls) add_wall_with_door(out, w.x0, w.z0, w.x1, w.z1, 0.0f, wall_h, w.th, w.ax != 0, w.dhw > 0.0f, w.dhw, w.dh, wall_c, wall_m, trim_c, trim_m);

    // Sunken Ice Cellar (-3.6m) + Pit Walls + Descending Stairs + Overhead Catwalk!
    add_subdivided_floor_rect(out, -88.0f, -18.0f, -62.0f,  18.0f, -3.6f, 6, 8, {0.42f, 0.84f, 1.0f}, MAT_GLACIAL_ICE);
    static constexpr f32 kPitWalls[][4] = {
        {-89.2f,-19,-88,19}, {-62,-19,-60.8f,-4}, {-62,4,-60.8f,19}, {-88,18,-62,19.2f}, {-88,-19.2f,-79,-18}, {-71,-19.2f,-62,-18},
    };
    for (const auto& pw : kPitWalls) add_solid_box(out, {pw[0], -3.6f, pw[1]}, {pw[2], 0.0f, pw[3]}, wall_c, wall_m, 0.0f, false);
    add_stairs_x(out, 0.0f, -70.0f, -62.0f, 3.8f, -3.6f, 0.0f, 14, trim_c, trim_m);
    add_stairs  (out, -75.0f, -10.0f, -18.0f, 3.8f, -3.6f, 0.0f, 14, trim_c, trim_m);
    add_solid_box(out, {-88.0f, 4.0f, -3.0f}, {-62.0f, 4.5f, 3.0f}, trim_c, trim_m, 0.0f, false);
    add_stairs_x(out, 0.0f, -97.0f, -88.0f, 2.8f, 0.0f, 4.5f, 16, trim_c, trim_m);

    // All Enterable Sniper Houses, Hollow Igloos & Double-Decker Tunnels across ALL 6 Mega-Zones!
    static constexpr HouseRec kTmHouses[] = {
        { -21,   66, 3.9f, 3.9f, kDoorEast | kDoorSouth, 4, kDoorSouth},
        { -21,   92, 3.9f, 3.9f, kDoorEast | kDoorNorth, 3, kDoorNorth},
        {  21,   66, 3.9f, 3.9f, kDoorWest | kDoorSouth, 4, kDoorSouth},
        {  21,   92, 3.9f, 3.9f, kDoorWest | kDoorNorth, 3, kDoorNorth},
        {-104,   26, 4.1f, 4.1f, kDoorEast | kDoorSouth, 3, 0},
        {-104,  -26, 4.1f, 4.1f, kDoorEast | kDoorNorth, 4, 0},
        { -35.5f,  -84, 4.1f, 4.1f, kDoorEast | kDoorSouth | kDoorNorth, 2, 0},
        {  35.5f,  -84, 4.1f, 4.1f, kDoorWest | kDoorSouth | kDoorNorth, 1, 0},
        { -34, -156, 4.2f, 4.2f, kDoorEast | kDoorSouth, 2, 0},
        {  34, -156, 4.2f, 4.2f, kDoorWest | kDoorSouth, 1, 0},
    };
    add_houses_batch(out, kTmHouses, sizeof(kTmHouses) / sizeof(kTmHouses[0]), wall_c, wall_m, trim_c, trim_m);
    add_enterable_igloo_den(out,  -76.0f,  10.0f, -3.6f, 3.9f, kDoorNorth | kDoorEast, 0);
    add_enterable_igloo_den(out, -138.0f,  22.0f,  0.0f, 4.0f, kDoorSouth | kDoorEast, 2, kDoorSouth);
    add_enterable_igloo_den(out, -138.0f,   0.0f,  0.0f, 4.1f, kDoorNorth | kDoorSouth | kDoorEast, 2, kDoorNorth | kDoorSouth);
    add_enterable_igloo_den(out, -138.0f, -22.0f,  0.0f, 4.0f, kDoorNorth | kDoorEast, 2, kDoorNorth);
    static constexpr f32 kTmTunnels[][3] = {{-21, 69.9f, 88.1f}, {21, 69.9f, 88.1f}, {-138, 4.1f, 18.0f}, {-138, -18.0f, -4.1f}};
    for (const auto& tn : kTmTunnels) add_double_decker_tunnel(out, tn[0], tn[1], tn[0], tn[2], 0.0f, 4.35f, 1.55f, wall_c, wall_m, trim_c, trim_m);

    // Sheltered Entry Vestibule around Spawn (0, 1.3, 114) -> ZERO spawn LOS & ZERO instant spawn rushes!
    add_sheltered_spawn_foyer(out, 0.0f, 114.0f, 0.0f, wall_c, wall_m, trim_c, trim_m);

    const bool three_keys = (lvl >= 6u);

    // Romero "Tease Before You Give" Grated Peep-Windows: spot the Red-Key Armory & Gold-Key Vault before unlocking!
    add_tease_grate_window(out,  46.0f, 0.0f,  18.0f, 6.0f, 4.4f, false, key_color_rgb(KeyColor::PeppermintRed), trim_c);
    add_tease_grate_window(out, -18.0f, 0.0f, -46.0f, 6.0f, 4.4f, true,  key_color_rgb(three_keys ? KeyColor::GoldenStar : KeyColor::GlacierBlue), trim_c);

    // Keys, Locked Holiday Doors & East 4x4 16-House Village Maze!
    add_key_spawn(out, KeyColor::PeppermintRed, {-138.0f, 1.35f, 0.0f});
    add_locked_door(out, KeyColor::PeppermintRed, {45.2f, 0.0f, -11.0f}, {46.8f, 8.5f, 11.0f}, 8.6f);
    add_village_house_maze(out, 52.0f, -42.0f, 160.0f, 42.0f, 0.0f, 4, 4, rng, wall_c, wall_m, trim_c, trim_m, false);
    add_key_spawn(out, KeyColor::GlacierBlue, {146.5f, 1.35f, -10.5f});
    add_locked_door(out, three_keys ? KeyColor::GoldenStar : KeyColor::GlacierBlue, {-11.0f, 0.0f, -46.8f}, {11.0f, 8.5f, -45.2f}, 8.6f);

    // Rolling Snow Hills & Tactical Cover (customized per level — NOT every level the same!)
    if (lvl == 7u || lvl == 2u) {
        static constexpr f32 kTmHills[][5] = {
            {-118,-26,10,8.5f,2.4f}, {-118,26,10,8.5f,2.4f}, {-22,-138,9.5f,8,2.0f}, {22,-138,9.5f,8,2.0f},
        };
        for (const auto& hl : kTmHills) add_snow_hill(out, hl[0], hl[1], hl[2], hl[3], 0.0f, hl[4], 4, floor_c, floor_m);
    }
    if (lvl == 7u) {
        static constexpr GazeboRec kL7Gazebos[] = {
            {-118,0,3.2f}, {-17,-156,3.1f}, {17,-156,3.1f}, {-14,32,3.0f}, {14,32,3.0f}, {-14,-32,3.0f}, {14,-32,3.0f},
        };
        add_gazebos_batch(out, kL7Gazebos, sizeof(kL7Gazebos) / sizeof(kL7Gazebos[0]), wall_c, wall_m);
        static constexpr HedgeRec kL7Hedges[] = {
            {-104,-10,2.6f,0.85f}, {-104,10,2.6f,0.85f}, {-9.5f,10,2.1f,0.80f}, {9.5f,10,2.1f,0.80f},
            {-9.5f,-10.5f,2.1f,0.80f}, {9.5f,-10.5f,2.1f,0.80f},
        };
        add_hedges_batch(out, kL7Hedges, sizeof(kL7Hedges) / sizeof(kL7Hedges[0]));
    } else {
        // Claustrophobic South Guard Corridor & North Vault Baffle Rooms on indoor strongholds (L2, L4, L6, L9, L10)!
        add_wall_with_offset_door(out, -16.0f,  78.0f, 16.0f,  78.0f, 0.0f, 4.5f, 0.72f, true, true, (lvl % 2 ? -4.5f : 4.5f), 2.5f, 3.3f, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, -16.0f,  58.0f, 16.0f,  58.0f, 0.0f, 4.5f, 0.72f, true, true, (lvl % 2 ?  4.5f : -4.5f), 2.5f, 3.3f, wall_c, wall_m, trim_c, trim_m);
        add_wolfenstein_room_grid(out, -26.0f, -112.0f, 26.0f, -54.0f, 0.0f, 2, 2, 4.35f, (lvl == 4u || lvl == 6u || lvl == 9u), true, rng, wall_c, wall_m, trim_c, trim_m);
        add_wolfenstein_room_grid(out, -26.0f, -180.0f, 26.0f, -128.0f, 0.0f, 2, 2, 4.35f, false, true, rng, wall_c, wall_m, trim_c, trim_m);
    }

    // Elevated 2nd-Story Doom Balconies & Silky 12m Climbable Ramps inside the Central Hall!
    add_solid_box(out, {-44.0f, 3.6f, -30.0f}, {-32.0f, 4.4f, 30.0f}, trim_c, trim_m, 0.0f, true);
    add_solid_box(out, { 32.0f, 3.6f, -30.0f}, { 44.0f, 4.4f, 30.0f}, trim_c, trim_m, 0.0f, true);
    add_stairs(out,  38.0f, 42.0f, 30.0f, 3.2f, 0.0f, 4.4f, 16, trim_c, trim_m);
    // Overhead skybridge linking East Balcony to West Balcony (100% flush at y=4.40m -> zero trip lip!)
    add_solid_box(out, {-32.0f, 3.85f, -24.0f}, {32.0f, 4.40f, -18.0f}, trim_c, trim_m, 0.0f, true);
    if (three_keys) {
        // 3-Key Progression (L6, L7, L9, L10): East Balcony -> Unlock BLUE Skybridge Door -> Grab GOLDEN STAR KEY!
        add_solid_box(out, {-12.0f, 4.40f, -25.0f}, { 12.0f, 10.5f, -24.0f}, wall_c, wall_m, 0.0f, false);
        add_solid_box(out, {-12.0f, 4.40f, -18.0f}, { 12.0f, 10.5f, -17.0f}, wall_c, wall_m, 0.0f, false);
        add_locked_door(out, KeyColor::GlacierBlue, {-1.0f, 4.40f, -24.0f}, {1.0f, 10.2f, -18.0f}, 6.0f);
        add_key_spawn(out, KeyColor::GoldenStar, {-38.0f, 5.8f, -21.0f});
    } else {
        add_stairs(out, -38.0f, 42.0f, 30.0f, 3.2f, 0.0f, 4.4f, 16, trim_c, trim_m);
    }

    // DISTINCT PER-LEVEL MULTI-STORY ARCHITECTURAL LAYOUTS (L2, L4, L6, L7, L9, L10 — NOT EVERY LEVEL THE SAME!)
    const Vec3 wrap_pal[5] = {{0.90f, 0.08f, 0.16f}, {0.10f, 0.62f, 0.26f}, {0.12f, 0.42f, 0.92f}, {0.82f, 0.20f, 0.90f}, {1.00f, 0.76f, 0.16f}};
    const Vec3 rib_pal[3]  = {{0.94f, 0.08f, 0.14f}, {1.00f, 0.82f, 0.20f}, {0.98f, 0.98f, 1.0f}};

    if (lvl == 2u) {
        // L2: 3-STORY CIRCULAR SAPPHIRE COLISEUM & CRYSTAL ROOST (sweeping curved ice curtain arcs + fluted columns!)
        for (int k = 0; k < 12; ++k) {
            f32 a = static_cast<f32>(k) * (kTwoPi / 12.0f);
            f32 px = std::cos(a) * 24.0f, pz = std::sin(a) * 24.0f;
            if (pz < -16.5f && pz > -25.8f) continue;  // Keep overhead Skybridge (z=-24..-18) 100% column-free!
            out.colliders.push_back({{px - 1.7f, 0.0f, pz - 1.7f}, {px + 1.7f, 15.0f, pz + 1.7f}});
            mesh_add_cylinder(out.vertices, out.indices, {px, 0.0f, pz}, {px, 15.0f, pz}, 1.75f, 1.55f, 10, {0.42f, 0.84f, 1.0f}, MAT_GLACIAL_ICE);
            mesh_add_sphere(out.vertices, out.indices, {px, 15.6f, pz}, {1.1f, 1.1f, 1.1f}, 8, 6, accent_c, MAT_ORNAMENT_BRASS, 6.0f);
        }
        // 4 Sweeping Circular Ice Coliseum Curtain Wall Arcs between cardinal N/S/E/W entry arches (tucked cleanly beneath +4.0m skybridge!)
        for (int q = 0; q < 4; ++q) {
            f32 a0 = static_cast<f32>(q) * (kPi * 0.5f) + 0.28f;
            f32 a1 = static_cast<f32>(q + 1) * (kPi * 0.5f) - 0.28f;
            add_curved_wall_arc(out, 0.0f, 0.0f, 23.2f, 24.6f, 0.0f, 3.85f, a0, a1, 7, wall_c, wall_m, trim_c, trim_m, true, false);
        }
        // Cloister Ring Partition Walls breaking up ground sightlines into ambush arcs!
        add_wall_with_offset_door(out, -24.0f,  20.0f, 24.0f,  20.0f, 0.0f, 4.6f, 0.75f, true,  true,  4.0f, 2.8f, 3.4f, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, -24.0f, -12.0f, 24.0f, -12.0f, 0.0f, 4.6f, 0.75f, true,  true, -4.0f, 2.8f, 3.4f, wall_c, wall_m, trim_c, trim_m);
        // 3rd-Story (+9.2m) Crystal Roost Sniper Overlook climbed from East 2nd-Story Balcony!
        add_solid_box(out, {22.0f, 8.8f, -16.0f}, {44.0f, 9.3f, 16.0f}, {0.55f, 0.90f, 1.0f}, MAT_GLACIAL_ICE, 0.0f, true);
        add_stairs(out, 38.0f, 26.0f, 16.0f, 2.8f, 4.4f, 9.3f, 16, trim_c, trim_m);
        // Central Crystal Roost Pedestal where Giant Pterodactyl circles!
        add_solid_box(out, {-7.0f, 0.0f, -7.0f}, {7.0f, 2.4f, 7.0f}, {0.55f, 0.90f, 1.0f}, MAT_GLACIAL_ICE, 0.0f, true);
        add_stairs(out, 0.0f, 12.0f, 7.0f, 2.8f, 0.0f, 2.4f, 6, {0.92f, 0.98f, 1.0f}, MAT_POWDER_SNOW);
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f, 6.5f, 0.0f}, {1, 0, 0}, {0, 0, 1}, 6.2f, 0.35f, 24, 8, accent_c, MAT_ORNAMENT_BRASS, 4.8f);
    } else if (lvl == 4u) {
        // L4: GINGERBREAD CANDY FACTORY — 100% ROOFED 2-STORY 3x3 INDUSTRIAL ROOM GRID + FROSTED HEATING DUCTS!
        add_wolfenstein_room_grid(out, -28.0f, -16.0f, 28.0f, 36.0f, 0.0f, 3, 3, 4.35f, true, true, rng, wall_c, wall_m, trim_c, trim_m);
        // Signature Enclosed Frosted Heating Ducts linking West/East Factory Wings at ground & upper levels!
        add_double_decker_tunnel(out, -44.0f,  10.0f, -28.0f,  10.0f, 0.0f, 4.35f, 1.65f, trim_c, trim_m, {0.96f, 0.92f, 0.88f}, MAT_ICING_CREAM);
        add_double_decker_tunnel(out,  28.0f,  10.0f,  44.0f,  10.0f, 0.0f, 4.35f, 1.65f, trim_c, trim_m, {0.96f, 0.92f, 0.88f}, MAT_ICING_CREAM);
        for (int k = -2; k <= 2; ++k) {
            f32 gz = static_cast<f32>(k) * 14.0f;
            mesh_add_torus_ring(out.vertices, out.indices, {-44.0f, 10.5f, gz}, {0, 1, 0}, {0, 0, 1}, 4.5f, 0.50f, 14, 5, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.4f);
            mesh_add_torus_ring(out.vertices, out.indices, { 44.0f, 10.5f, gz}, {0, 1, 0}, {0, 0, 1}, 4.5f, 0.50f, 14, 5, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.4f);
        }
    } else if (lvl == 6u) {
        // L6: CLOCKWORK TOY-BOX LABYRINTH — TIGHTEST 2-STORY 4x4 WOLFENSTEIN MADNESS MAZE (Zero long straightaways!)
        add_wolfenstein_room_grid(out, -29.0f, -15.0f, 29.0f, 37.0f, 0.0f, 4, 3, 4.35f, true, true, rng, wall_c, wall_m, trim_c, trim_m);
        // West Wing extra 2x2 Toy-Block Room Maze so every wing feels claustrophobic!
        add_wolfenstein_room_grid(out, -128.0f, -34.0f, -94.0f, 34.0f, 0.0f, 2, 3, 4.35f, false, true, rng, wall_c, wall_m, trim_c, trim_m);
        // Overhead Surreal Rainbow Carousel Canopy Ring hovering above the 2nd-story labyrinth!
        mesh_add_torus_ring(out.vertices, out.indices, {0.0f, 12.5f, 10.0f}, {1, 0, 0}, {0, 0, 1}, 14.0f, 0.65f, 24, 7, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 5.2f);
    } else if (lvl == 7u) {
        // L7: POLAR BEAR GLACIER CATHEDRAL PALACE — Fluted Round Ice Columns + Soaring Semicircular Aurora Vault Ribs!
        mesh_add_box(out.vertices, out.indices, {-4.5f, 0.02f, -192.0f}, {4.5f, 0.14f, 124.0f}, {0.90f, 0.06f, 0.14f}, MAT_VELVET_WOOL, 0.15f);
        for (int k = -3; k <= 3; ++k) {
            f32 z = (k == -2) ? -28.0f : static_cast<f32>(k) * 12.0f;  // Clear of z=-24..-18 Skybridge!
            out.colliders.push_back({{-15.8f, 0.0f, z - 1.5f}, {-13.0f, 16.5f, z + 1.5f}});
            out.colliders.push_back({{ 13.0f, 0.0f, z - 1.5f}, { 15.8f, 16.5f, z + 1.5f}});
            mesh_add_cylinder(out.vertices, out.indices, {-14.4f, 0.0f, z}, {-14.4f, 16.5f, z}, 1.55f, 1.38f, 10, {0.48f, 0.86f, 1.0f}, MAT_GLACIAL_ICE);
            mesh_add_cylinder(out.vertices, out.indices, { 14.4f, 0.0f, z}, { 14.4f, 16.5f, z}, 1.55f, 1.38f, 10, {0.48f, 0.86f, 1.0f}, MAT_GLACIAL_ICE);
            if ((k & 1) == 0 || k == -3 || k == 3) {
                add_vault_arch_rib(out, {0.0f, 11.5f, z}, {1, 0, 0}, {0, 0, 1}, 14.4f, 7.6f, 0.65f, 0.45f, 10, {0.58f, 0.92f, 1.0f}, MAT_GLACIAL_ICE, 1.2f);
            }
        }
        // Underground Cellar Interior Labyrinth Walls inside the -3.6m West Ice Catacomb!
        add_wall_with_offset_door(out, -75.0f, -18.0f, -75.0f, 18.0f, -3.6f, 0.0f, 0.72f, false, true, 3.0f, 2.2f, 3.1f, wall_c, wall_m, trim_c, trim_m);
        mesh_add_box(out.vertices, out.indices, {-164.5f, 0.0f, -16.0f}, {-162.5f, 17.5f, 16.0f}, {0.35f, 0.94f, 1.0f}, MAT_GLACIAL_ICE, 2.2f);
        mesh_add_box(out.vertices, out.indices, { 162.5f, 0.0f, -16.0f}, { 164.5f, 17.5f, 16.0f}, {0.35f, 0.94f, 1.0f}, MAT_GLACIAL_ICE, 2.2f);
    } else if (lvl == 9u) {
        // L9: NEON GIFT SKYSCRAPER VAULT — TRUE 3-STORY VERTICAL PRESENT HIGH-RISE (y=0m -> +4.8m -> +9.6m Penthouse!)
        add_wolfenstein_room_grid(out, -27.0f, -14.0f, 27.0f, 36.0f, 0.0f, 3, 3, 4.35f, true, true, rng, wall_c, wall_m, trim_c, trim_m);
        // Floor 3 (+9.4m) Vertical Present Penthouse Deck climbed via stairs from Floor 2 (+4.8m)!
        add_solid_box(out, {-22.0f, 8.9f, -10.0f}, {22.0f, 9.4f, 32.0f}, {0.14f, 0.44f, 0.92f}, MAT_TOY_ENAMEL, 0.15f, true);
        add_stairs_x(out, 28.0f, -26.0f, -16.0f, 2.4f, 4.8f, 9.4f, 16, trim_c, trim_m);
        // Penthouse 2x2 Neon Glass Office Rooms at y = +9.4m!
        add_wall_with_offset_door(out, 0.0f, -9.0f, 0.0f, 31.0f, 9.4f, 13.4f, 0.65f, false, true,  4.0f, 2.4f, 3.2f, wall_c, wall_m, trim_c, trim_m);
        add_wall_with_offset_door(out, -21.0f, 11.0f, 21.0f, 11.0f, 9.4f, 13.4f, 0.65f, true,  true, -4.0f, 2.4f, 3.2f, wall_c, wall_m, trim_c, trim_m);
        for (int k = 0; k < 4; ++k) {
            f32 tx = (k % 2 == 0) ? -154.0f : 34.0f;
            f32 tz = (k < 2) ? -34.0f : -182.0f;
            prop_add_wrapped_present(out.vertices, out.indices, {tx, 0.0f, tz}, {8.5f, 11.5f, 8.5f}, wrap_pal[k % 5], rib_pal[k % 3], 0.0f);
            add_collider_and_rt(out, {tx - 4.3f, 0.0f, tz - 4.3f}, {tx + 4.3f, 11.5f, tz + 4.3f}, MAT_TOY_ENAMEL, true);
        }
    } else {
        // L10: SANTA'S GRAND WORKSHOP — 8 TACTICAL PERIMETER SIDE SUPPLY ROOMS + MONUMENTAL BOSS HALL!
        static constexpr HouseRec kL10Rooms[] = {
            {-22,  26, 4.4f, 4.2f, kDoorEast  | kDoorNorth, 0, 0},
            { 22,  26, 4.4f, 4.2f, kDoorWest  | kDoorNorth, 0, 0},
            {-22,   6, 4.4f, 4.2f, kDoorEast  | kDoorSouth, 0, 0},
            { 22,   6, 4.4f, 4.2f, kDoorWest  | kDoorSouth, 0, 0},
            {-22, -32, 4.4f, 4.2f, kDoorEast  | kDoorSouth, 0, 0},
            { 22, -32, 4.4f, 4.2f, kDoorWest  | kDoorSouth, 0, 0},
        };
        add_houses_batch(out, kL10Rooms, 6, wall_c, wall_m, trim_c, trim_m);
        // Monumental Curved Peppermint & Gold Rotunda Amphitheater framing Santa's Grand Boss Hall!
        for (int q = 0; q < 4; ++q) {
            f32 a0 = static_cast<f32>(q) * (kPi * 0.5f) + 0.36f;
            f32 a1 = static_cast<f32>(q + 1) * (kPi * 0.5f) - 0.36f;
            add_curved_wall_arc(out, 0.0f, 0.0f, 15.8f, 17.0f, 0.0f, 3.75f, a0, a1, 8, {0.82f, 0.10f, 0.16f}, MAT_TOY_ENAMEL, {1.0f, 0.84f, 0.24f}, MAT_ORNAMENT_BRASS, true, true);
        }
        // Colossal 10m Steaming Milk Mug Landmark + High Golden Sleigh Rafter Ring overhead for Santa Phase 3!
        mesh_add_cylinder(out.vertices, out.indices, {0.0f, 0.0f, -76.0f}, {0.0f, 9.5f, -76.0f}, 5.2f, 5.5f, 16, {0.92f, 0.10f, 0.16f}, MAT_TOY_ENAMEL, 0.25f);
        mesh_add_cylinder(out.vertices, out.indices, {0.0f, 9.0f, -76.0f}, {0.0f, 9.8f, -76.0f}, 5.0f, 5.0f, 16, {1.0f, 0.99f, 0.96f}, MAT_ICING_CREAM, 2.2f);
        add_collider_and_rt(out, {-5.5f, 0.0f, -81.5f}, {5.5f, 9.8f, -70.5f}, MAT_TOY_ENAMEL, true);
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

    // DJ desk colliders emitted automatically by add_specials_fps for all 4 booths below!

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

    // Sealed Roofed Exit Sanctum Chamber on L2, L4, L6, L7, L9, L10 + Dedicated Sanctum Guardians!
    add_sealed_exit_sanctum(out, {0.0f, 0.0f, -189.0f}, accent_c, wall_c, wall_m, trim_c, trim_m,
                            three_keys ? KeyColor::GoldenStar : KeyColor::GlacierBlue);
    add_target(out, (lvl <= 2u) ? CastKind::Penguin : CastKind::PolarBear, {-4.4f, 1.05f, -184.5f}, {1, 0, 0}, 1.8f, 1.45f, armor_tier_for_level(lvl, 0));
    add_target(out, (lvl <= 2u) ? CastKind::GigglyElf : CastKind::Reindeer, { 4.4f, 1.05f, -184.5f}, {1, 0, 0}, 1.8f, 1.45f, armor_tier_for_level(lvl, 1));

    // M4 ROOM-GUARD MULTI-STORY ENEMY ROSTER (Tucked inside rooms, basements, 2nd & 3rd stories — ZERO spawn LOS!)
    // Strictly level-appropriate enemy tiers so EVERY creature is 100% beatable with that level's unlocked weapons:
    //   L2: CandyCane, GigglyElf, Penguin (+ Pterodactyl Boss) — NO Polar Bears/Reindeer before L4 Grenade Launcher!
    //   L4..L10: Full tactical roster (CandyCane, GigglyElf, Penguin, Reindeer, PolarBear)!
    const CastKind l2_roster[4] = {CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::GigglyElf};
    const CastKind hi_roster[5] = {CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::Reindeer, CastKind::PolarBear};
    auto pick_cast = [&](int i, bool allow_heavy) -> CastKind {
        if (lvl <= 2u) return l2_roster[i % 4];
        if (!allow_heavy) return l2_roster[i % 4];
        return hi_roster[(i + static_cast<int>(lvl)) % 5];
    };

    for (int i = 0; i < 44; ++i) {
        f32 px = 0.0f, py = 1.05f, pz = 0.0f;
        bool heavy_ok = (lvl >= 6u) || (lvl == 4u && i >= 16);  // On L4, Polar Bears appear AFTER Grenade Control Room!
        if (i < 6) {
            // Inside South Guard Houses & behind blind corridor bends (NEVER in spawn foyer z >= 96!)
            static constexpr f32 kSouthPos[6][2] = {{-21, 92}, {21, 92}, {-21, 66}, {21, 66}, {-12, 68}, {12, 68}};
            px = kSouthPos[i][0]; pz = kSouthPos[i][1];
        } else if (i < 16) {
            // Central Multi-Story Stronghold Rooms: Ground (y=1.05), 2nd Story (y=5.85), 3rd Story on L2/L9 (y=10.45)!
            int k = i - 6;
            px = -18.0f + static_cast<f32>(k % 3) * 18.0f;
            pz = -6.0f + static_cast<f32>((k / 3) % 3) * 15.0f;
            if (k >= 6 && k < 8) py = 5.85f;                                       // 2nd-Story Upper Rooms!
            else if (k >= 8 && (lvl == 2u || lvl == 9u)) { py = 10.45f; px = (lvl == 2u) ? 32.0f : ((k == 8) ? -10.0f : 10.0f); pz = (k == 8) ? -4.0f : 18.0f; }
            else if (k >= 8) { py = 5.85f; px = (k == 8) ? -38.0f : 38.0f; pz = 0.0f; }
        } else if (i < 22) {
            // Deep -3.6m Sunken Ice Cellar / Caramel Basement Dungeon!
            px = -78.0f + static_cast<f32>(i - 16) * 2.2f;
            pz = -12.0f + static_cast<f32>((i - 16) % 3) * 11.0f;
            py = -2.55f;
        } else if (i < 28) {
            // West Igloo & Guardhouse Wing
            static constexpr f32 kWestPos[6][2] = {{-104, 26}, {-104, -26}, {-138, 22}, {-138, 0}, {-138, -22}, {-120, 0}};
            px = kWestPos[i - 22][0]; pz = kWestPos[i - 22][1];
        } else if (i < 36) {
            // East 4x4 Village House Maze (tucked inside individual houses!)
            int k = i - 28;
            px = 65.5f + static_cast<f32>(k % 4) * 27.0f;
            pz = -31.5f + static_cast<f32>(k / 4) * 42.0f;
            if (k == 2 || k == 6) py = 5.85f;
        } else {
            // North Twin Citadel Multi-Story Rooms
            int k = i - 36;
            px = (k % 2 == 0) ? -13.0f : 13.0f;
            pz = -68.0f - static_cast<f32>(k / 2) * 28.0f;
            if ((k == 2 || k == 3) && (lvl == 4u || lvl == 6u || lvl == 9u)) py = 5.85f;
        }
        add_target(out, pick_cast(i, heavy_ok), {px, py, pz}, {1.0f, 0.0f, 0.0f}, 1.4f, 1.35f, armor_tier_for_level(lvl, i));
    }
    // M4.1 Dedicated Upper-Level & Balcony Sniper Watch Guards (Armored elites on higher levels — makes every upper deck exciting!)
    static constexpr f32 kUpperSnipers[8][3] = {
        {-21.0f, 5.85f,  66.0f}, { 21.0f, 5.85f,  66.0f},  // South Guardhouse Sniper Rooftops!
        {-38.0f, 5.55f, -14.0f}, { 38.0f, 5.55f, -14.0f},  // Central Hall West & East 2nd-Story Balconies!
        { 38.0f, 5.55f,  14.0f}, {-75.0f, 5.65f,   0.0f},  // East Balcony South + West Overhead Catwalk!
        {-34.0f, 5.85f, -84.0f}, { 34.0f, 5.85f, -84.0f},  // Twin North Citadel Rooftops!
    };
    for (int u = 0; u < 8; ++u) {
        CastKind uck = (lvl <= 2u) ? ((u % 2 == 0) ? CastKind::GigglyElf : CastKind::Penguin)
                                   : ((u % 3 == 0) ? CastKind::GigglyElf : (u % 3 == 1 ? CastKind::Penguin : CastKind::Reindeer));
        u8 arm = (lvl <= 2u) ? 0u : min_val(static_cast<u8>(armor_tier_for_level(lvl, u * 2) + (lvl >= 6u ? 1u : 0u)), static_cast<u8>(3u));
        add_target(out, uck, {kUpperSnipers[u][0], kUpperSnipers[u][1], kUpperSnipers[u][2]}, {0, 0, 1}, 1.3f, 1.35f, arm);
    }
    if (lvl == 2u) {
        // L2 ICONIC BOSS: Giant Pterodactyl soaring over the Central Crystal Roost!
        add_target(out, CastKind::Pterodactyl, {0.0f, 11.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 12.0f, 0.9f);
    } else if (lvl == 10u) {
        // L10 FINAL BOSS: 3-Phase Santa Claus in Santa's Grand Workshop!
        add_target(out, CastKind::SantaBoss, {0.0f, 1.35f, -12.0f}, {1.0f, 0.0f, 0.0f}, 8.0f, 1.0f);
    }

    // Strict Level-Gated Scarce Weapons + Rewarding Upper-Level & Balcony Bonus Power-Ups!
    PickupKind tier_heavy = (lvl >= 7u) ? PickupKind::WhippedCreamTank
                          : (lvl >= 4u) ? PickupKind::ConfettiGrenadeCrate : PickupKind::PartyConfettiBox;
    PickupKind tier_mid   = (lvl >= 4u) ? PickupKind::ConfettiGrenadeCrate : PickupKind::PartyConfettiBox;
    out.pickups.push_back({PickupKind::PeppermintCandyJar,  { -21.0f, 1.1f,   92.0f}});
    out.pickups.push_back({PickupKind::PeppermintCandyJar,  {  16.0f, 1.1f,   44.0f}});  // Generous combat corridor ammo!
    out.pickups.push_back({PickupKind::PartyConfettiBox,    {  54.0f, 1.1f,    0.0f}});  // L2 Red-Key Armory: Unlocks Party Popper [3]!
    out.pickups.push_back({PickupKind::PartyConfettiBox,    { -21.0f, 1.1f,   66.0f}});
    out.pickups.push_back({PickupKind::PartyConfettiBox,    {   0.0f, 1.1f,   18.0f}});  // Central Plaza Popper shells!
    out.pickups.push_back({tier_mid,                        {  18.0f, 1.1f,  -22.0f}});  // L4 Control Room: Unlocks Confetti Grenade [4]!
    out.pickups.push_back({tier_mid,                        { -75.0f, -2.5f,   0.0f}});  // Basement ammo cache near cellar guards!
    out.pickups.push_back({PickupKind::WarmMilkMug,         { -62.0f, 1.1f,    0.0f}});
    out.pickups.push_back({PickupKind::SuperHotCocoa,       {-118.0f, 1.1f,    0.0f}});
    out.pickups.push_back({tier_mid,                        {  92.5f, 1.1f,   10.5f}});  // Inside East 4x4 Maze!
    out.pickups.push_back({PickupKind::PeppermintCandyJar,  { -18.0f, 1.1f,  -52.0f}});  // North Citadel approach candy!
    out.pickups.push_back({PickupKind::WarmMilkMug,         {   0.0f, 1.1f,  -88.0f}});
    out.pickups.push_back({tier_heavy,                      {   0.0f, 1.1f,  -68.0f}});  // L7 Gold-Key Vault: Whipped Cream BFG [5] DEBUTS!
    out.pickups.push_back({tier_heavy,                      {   0.0f, 1.1f, -148.0f}});
    out.pickups.push_back({tier_mid,                        {  22.0f, 1.1f, -118.0f}});  // Pre-sanctum heavy ammo!
    out.pickups.push_back({PickupKind::UltimateTreatJar,    {   0.0f, 5.6f,  -21.0f}});
    out.pickups.push_back({PickupKind::BubbleJetpack,       { -21.0f, 1.15f,  66.0f}});
    out.pickups.push_back({PickupKind::BubbleJetpack,       {-104.0f, 1.15f,  26.0f}});
    out.pickups.push_back({PickupKind::BubbleJetpack,       {  34.0f, 1.15f, -84.0f}});
    // Upper-Level Balconies, Rooftops, Catwalk & 3rd-Story Penthouse Bonus Power-Ups!
    out.pickups.push_back({PickupKind::FrostShieldBell,     { -21.0f, 5.85f,  66.0f}});  // SW Guardhouse Roof: +60 Frost Shield!
    out.pickups.push_back({PickupKind::SpringBootsBox,      {  21.0f, 5.85f,  66.0f}});  // SE Guardhouse Roof: 15s Super-Jump!
    out.pickups.push_back({PickupKind::RapidFireCandyClock, {  38.0f, 5.55f, -14.0f}});  // East 2nd-Story Balcony: Rapid-Fire!
    out.pickups.push_back({PickupKind::MagnetStarCharm,     { -38.0f, 5.55f, -14.0f}});  // West 2nd-Story Balcony: Magnet + 2x Score!
    out.pickups.push_back({PickupKind::FrostShieldBell,     { -75.0f, 5.65f,   0.0f}});  // West Overhead Catwalk: +60 Shield!
    out.pickups.push_back({tier_mid,                        { -34.0f, 5.85f, -84.0f}});  // NW Citadel Rooftop Ammo Stash!
    out.pickups.push_back({PickupKind::RapidFireCandyClock, {  34.0f, 5.85f, -84.0f}});  // NE Citadel Rooftop Rapid-Fire!
    if (lvl == 2u) {
        out.pickups.push_back({PickupKind::MagnetStarCharm, {  38.0f, 10.45f,  -4.0f}}); // L2 3rd-Story Ice Overlook Treasure!
    } else if (lvl == 9u) {
        out.pickups.push_back({PickupKind::UltimateTreatJar,{   0.0f, 10.45f,   0.0f}}); // L9 3rd-Story Skyscraper Penthouse!
    }

    add_secret(out, {-156.0f, 0.0f,  -36.0f}, 6.0f, PickupKind::GoldenStarCookie, "FAR-WEST GLACIER VAULT (1-UP!)");
    add_secret(out, {-156.0f, 0.0f,   36.0f}, 6.0f, PickupKind::SuperHotCocoa,    "SOUTHWEST HIGHLANDS GROTTO!");
    add_secret(out, { 156.0f, 0.0f,   36.0f}, 6.0f, PickupKind::UltimateTreatJar, "FAR-EAST MAZE TREAT ALCOVE!");
    // On L9 this stash opens the bonus maze. Keep it off the Gold Key at z = -21.
    add_secret(out, {-38.0f, 4.4f, lvl == 9u ? -8.0f : -24.0f}, 4.5f, tier_heavy, "UPPER BALCONY SECRET STASH!");
    add_secret(out, { -34.0f, 4.8f, -156.0f}, 4.5f, PickupKind::UltimateTreatJar, "CITADEL GUARDHOUSE ROOFTOP!");

    // M4 Balanced Reality-Bending FX: Strictly 1 Hidden Elf DJ Club Room + 3 Rotating Mode Props per Level!
    SpecialPropKind m0 = SpecialPropKind::NoirFilmReel;
    SpecialPropKind m1 = SpecialPropKind::RetroTvConsole;
    SpecialPropKind m2 = SpecialPropKind::BlizzardCrystal;
    Vec3 dj_pos{-76.0f, -3.6f, 10.0f};  // Hidden inside the -3.6m Basement Club Room!
    f32  dj_anchor = 6.5f;
    if (lvl == 4u) {
        m0 = SpecialPropKind::HallucinationPlant; m1 = SpecialPropKind::Comic2dBook; m2 = SpecialPropKind::Retro8BitGift;
    } else if (lvl == 6u) {
        m0 = SpecialPropKind::HallucinationPlant; m1 = SpecialPropKind::Comic2dBook; m2 = SpecialPropKind::RetroTvConsole;
        dj_pos = {0.0f, 4.8f, 10.0f}; dj_anchor = 15.5f;  // Hidden on 2nd-story Toy Labyrinth!
    } else if (lvl == 7u) {
        m0 = SpecialPropKind::BlizzardCrystal; m1 = SpecialPropKind::NoirFilmReel; m2 = SpecialPropKind::Retro8BitGift;
    } else if (lvl == 9u) {
        m0 = SpecialPropKind::NoirFilmReel; m1 = SpecialPropKind::Comic2dBook; m2 = SpecialPropKind::HallucinationPlant;
        dj_pos = {10.0f, 9.4f, 18.0f}; dj_anchor = 19.5f;  // Hidden in 3rd-story Penthouse VIP Lounge!
    } else if (lvl == 10u) {
        m0 = SpecialPropKind::Retro8BitGift; m1 = SpecialPropKind::BlizzardCrystal; m2 = SpecialPropKind::RetroTvConsole;
        dj_pos = {34.0f, 0.0f, -156.0f}; dj_anchor = 14.5f;  // Secret Workshop Backroom Club!
    }
    const SpecialRec kLvlFx[6] = {
        {static_cast<u8>(m0),  21.0f, 0.0f,   92.0f, 2.5f, 14.0f},
        {static_cast<u8>(m1), 120.0f, 0.0f,   10.5f, 2.5f, 14.0f},
        {static_cast<u8>(m2), -34.0f, 0.0f,  -84.0f, 2.5f, 14.0f},
        {static_cast<u8>(SpecialPropKind::ElfDjBooth), dj_pos.x, dj_pos.y, dj_pos.z, 3.4f, dj_anchor},
        // Keep the optional parties off the centerline: it runs through the factory entrance
        // and through solid partitions in the toy labyrinth and north citadel.
        {static_cast<u8>(SpecialPropKind::PinataStarSwitch),  5.0f, 0.0f,   31.0f, 2.8f, 14.5f},
        {static_cast<u8>(SpecialPropKind::PinataStarSwitch),  8.0f, 0.0f, -104.0f, 2.8f, 14.5f},
    };
    add_specials_fps(out, kLvlFx, 6);

    // M5 Duke-3D Interactive World Toys across L2, L4, L6, L7, L9, L10!
    out.jump_pads.push_back({{-14.8f, 0.0f,  66.0f}, 2.0f, 17.2f, {-2.0f, 0.0f, 0.0f}});
    out.jump_pads.push_back({{ 14.8f, 0.0f,  66.0f}, 2.0f, 17.2f, { 2.0f, 0.0f, 0.0f}});
    out.jump_pads.push_back({{-31.5f, 0.0f, -14.0f}, 2.1f, 17.6f, {-1.8f, 0.0f, 0.0f}});
    out.jump_pads.push_back({{ 31.5f, 0.0f, -14.0f}, 2.1f, 17.6f, { 1.8f, 0.0f, 0.0f}});
    out.jump_pads.push_back({{  0.0f, 0.0f, -84.0f}, 2.2f, 18.0f, { 0.0f, 0.0f, 0.0f}});

    out.elevators.push_back({{-28.5f, 0.0f,  79.0f}, {2.2f, 0.35f, 2.2f}, 5.0f, 0.85f, 0.0f});
    out.elevators.push_back({{-28.8f, 0.0f, -70.0f}, {2.2f, 0.35f, 2.2f}, 5.0f, 0.90f, 1.8f});  // Cleanly outside North Keep West edge!

    // Glacial Skating Ice Rink zones (huge on L2/L7 glacier worlds, dedicated West Skating Rink on warm levels!)
    out.ice_patches.push_back({{-112.0f, 0.0f, 0.0f}, (lvl == 2u || lvl == 7u) ? 44.0f : 22.0f, (lvl == 2u || lvl == 7u) ? 36.0f : 22.0f, 0.0f});
    if (lvl == 7u) {
        out.ice_patches.push_back({{0.0f, 0.0f, 0.0f}, 24.0f, 26.0f, 0.0f});
    } else if (lvl != 2u) {
        mesh_add_box(out.vertices, out.indices, {-134.0f, 0.01f, -22.0f}, {-90.0f, 0.07f, 22.0f}, {0.56f, 0.90f, 1.00f}, MAT_GLACIAL_ICE, 0.15f);
    }

    {
        CrackWallSpawn cw1{};
        cw1.box           = {{22.5f, 0.0f, 106.5f}, {25.7f, 3.6f, 109.7f}};
        cw1.reward_pickup = tier_heavy;
        cw1.reward_pos    = {24.1f, 1.15f, 108.1f};
        std::snprintf(cw1.label, sizeof(cw1.label), "CRACKED ARMORY STASH!");
        out.crack_walls.push_back(cw1);

        CrackWallSpawn cw2{};
        cw2.box           = {{-146.5f, 0.0f, 30.5f}, {-143.3f, 3.6f, 33.7f}};
        cw2.reward_pickup = PickupKind::UltimateTreatJar;
        cw2.reward_pos    = {-144.9f, 1.15f, 32.1f};
        std::snprintf(cw2.label, sizeof(cw2.label), "CRACKED GLACIER VAULT!");
        out.crack_walls.push_back(cw2);
    }

    // M10.3 Doom Chain-Reaction Holiday Barrels, Armored Seismic TNT Kegs (Easter Egg!) & Swirling Star Teleporters!
    out.barrels.push_back({{-11.0f, 0.0f,  82.0f}, false});  // South Plaza West chain pair
    out.barrels.push_back({{-11.0f, 0.0f,  74.5f}, false});
    out.barrels.push_back({{ 11.0f, 0.0f,  52.0f}, false});  // South Avenue East chain pair
    out.barrels.push_back({{ 11.0f, 0.0f,  44.5f}, false});
    out.barrels.push_back({{-30.5f, 0.0f,   9.0f}, false});  // Central Arena West Flank chain pair
    out.barrels.push_back({{-30.5f, 0.0f,   4.0f}, false});
    out.barrels.push_back({{ -4.0f, 0.0f, -56.0f}, false});  // North Citadel Chokepoint pair
    out.barrels.push_back({{  4.0f, 0.0f, -58.5f}, false});
    out.barrels.push_back({{ 48.0f, 0.0f, -18.0f}, true});   // Hidden Armored Seismic TNT Keg #1 (East Wing!)
    out.barrels.push_back({{-98.0f, 0.0f, -18.0f}, true});   // Hidden Armored Seismic TNT Keg #2 (West Highlands!)

    {
        TeleporterSpawn tp1{};
        tp1.src_pos = {-14.0f, 0.0f, 105.0f};  // Beside the foyer, off the westbound route to Red.
        tp1.dst_pos = {-21.0f, 4.80f, 63.5f};  // Straight onto SW Guardhouse Sniper Rooftop!
        tp1.dst_yaw = 0.0f;
        tp1.two_way = true;
        std::snprintf(tp1.label, sizeof(tp1.label), "GUARDHOUSE ROOFTOP");
        out.teleporters.push_back(tp1);

        TeleporterSpawn tp2{};
        tp2.src_pos = {-138.0f, 0.0f,  32.0f};  // Tucked cleanly in SW Glacier alcove (never interrupts Red Key road!)
        tp2.dst_pos = {  38.0f, 4.40f, 28.0f};  // South landing of East Balcony (clear of L2 3rd-story stairs & Skybridge!)
        tp2.dst_yaw = 0.0f;
        tp2.two_way = false;
        std::snprintf(tp2.label, sizeof(tp2.label), "EAST BALCONY OVERLOOK");
        out.teleporters.push_back(tp2);
    }

    out.spawn_pos = {0.0f, 1.3f, 114.0f};
    out.spawn_rot = Quat::identity();
}

// =================================================================================================
// ALL 3 CLAUSTROPHOBIC PURE-6DoF *DESCENT* 3D TUNNEL NETWORKS (L3 Ice Mine, L5 Plasma Shafts, L8 Comet Vaults!)
// Carved 7x4x11 3D Voxel Labyrinth (168m x 96m x 264m) with Vertical Elevator Shafts, Blind 90-deg 3D Bends,
// Floor-Tier Color-Coded Up/Down Orientation Strips, Sealed Iris Key Bulkheads & Vaulted Reactor Sanctums!
// =================================================================================================
void generate_6dof_megamap(u32 lvl, Rng& rng, LevelData& out) {
    const Vec3 col_snow  = {0.90f, 0.95f, 1.00f};
    const Vec3 col_ice   = {0.42f, 0.78f, 0.98f};
    const Vec3 col_gold  = {1.00f, 0.84f, 0.26f};
    const Vec3 col_pink  = {1.00f, 0.30f, 0.88f};

    // Distinct per-level palette, material & verticality personality (L3, L5, L8 never look or fly the same!)
    Vec3 wall_col = (lvl == 5u) ? Vec3{0.28f, 0.20f, 0.78f} : (lvl == 8u ? Vec3{0.18f, 0.30f, 0.62f} : col_ice);
    Vec3 rib_col  = (lvl == 5u) ? col_pink : (lvl == 8u ? col_gold : col_snow);

    // 7 x 4 x 11 3D Voxel Grid (cell = 24m -> roomy 24m flight shafts, zero wide-open rectangular halls!)
    constexpr int kNX = 7, kNY = 4, kNZ = 11;
    constexpr f32 kCell = 24.0f;
    constexpr f32 kHalf = kCell * 0.5f;
    const f32 hx = static_cast<f32>(kNX) * kHalf;  // 84.0m
    const f32 hy = static_cast<f32>(kNY) * kHalf;  // 48.0m
    const f32 hz = static_cast<f32>(kNZ) * kHalf;  // 132.0m

    auto c_center = [&](int x, int y, int z) -> Vec3 {
        return {(static_cast<f32>(x) - 3.0f) * kCell,
                (static_cast<f32>(y) - 1.5f) * kCell,
                (static_cast<f32>(z) - 5.0f) * kCell};
    };

    bool open[kNX][kNY][kNZ] = {};
    auto in_grid = [&](int x, int y, int z) -> bool {
        return x >= 0 && x < kNX && y >= 0 && y < kNY && z >= 0 && z < kNZ;
    };

    // Helper: 3D Recursive Backtracker constrained inside [x0..x1] x [0..3] x [z0..z1] with vertical-shaft bias!
    struct Cell3 { int x, y, z; };
    auto carve_3d_region = [&](int sx, int sy, int sz, int x0, int x1, int z0, int z1, int target_cells, int vert_weight) {
        std::vector<Cell3> stk;
        stk.push_back({sx, sy, sz});
        open[sx][sy][sz] = true;
        int carved = 1;
        static constexpr int kDx[6] = {1, -1, 0, 0, 0, 0};
        static constexpr int kDy[6] = {0, 0, 1, -1, 0, 0};
        static constexpr int kDz[6] = {0, 0, 0, 0, 1, -1};

        while (!stk.empty() && carved < target_cells) {
            Cell3 cur = stk.back();
            Cell3 cand[12];
            int ccnt = 0;
            for (int d = 0; d < 6; ++d) {
                int nx = cur.x + kDx[d], ny = cur.y + kDy[d], nz = cur.z + kDz[d];
                if (nx < x0 || nx > x1 || ny < 0 || ny >= kNY || nz < z0 || nz > z1) continue;
                if (open[nx][ny][nz]) continue;
                // Avoid turning the whole region into an open box: allow carving only if <= 1 already-open neighbor!
                int adj_open = 0;
                for (int k = 0; k < 6; ++k) {
                    int ax = nx + kDx[k], ay = ny + kDy[k], az = nz + kDz[k];
                    if (in_grid(ax, ay, az) && open[ax][ay][az]) ++adj_open;
                }
                if (adj_open > 1) continue;
                int reps = (kDy[d] != 0) ? vert_weight : 1;
                for (int r = 0; r < reps && ccnt < 12; ++r) cand[ccnt++] = {nx, ny, nz};
            }
            if (ccnt == 0) {
                stk.pop_back();
                continue;
            }
            Cell3 nxt = cand[rng.next_u32() % static_cast<u32>(ccnt)];
            open[nxt.x][nxt.y][nxt.z] = true;
            stk.push_back(nxt);
            ++carved;
        }
    };

    // Helper: Guarantee a winding Manhattan 3D tunnel connects (ax,ay,az) -> (bx,by,bz) inside z-bounds!
    auto tunnel_connect = [&](int ax, int ay, int az, int bx, int by, int bz) {
        int x = ax, y = ay, z = az;
        open[x][y][z] = true;
        while (x != bx || y != by || z != bz) {
            if (x != bx)      x += (bx > x) ? 1 : -1;
            else if (y != by) y += (by > y) ? 1 : -1;
            else if (z != bz) z += (bz > z) ? 1 : -1;
            open[x][y][z] = true;
        }
    };

    // Helper: 3D BFS inside a region to find the deepest winding dead-end cell (ideal for Keys & Hidden DJ Club!)
    auto find_farthest_cell = [&](int sx, int sy, int sz, int x0, int x1, int z0, int z1, std::vector<Cell3>& out_cells) -> Cell3 {
        bool vis[kNX][kNY][kNZ] = {};
        std::vector<Cell3> q;
        q.push_back({sx, sy, sz});
        vis[sx][sy][sz] = true;
        static constexpr int kDx[6] = {1, -1, 0, 0, 0, 0};
        static constexpr int kDy[6] = {0, 0, 1, -1, 0, 0};
        static constexpr int kDz[6] = {0, 0, 0, 0, 1, -1};
        for (std::size_t h = 0; h < q.size(); ++h) {
            Cell3 c = q[h];
            for (int d = 0; d < 6; ++d) {
                int nx = c.x + kDx[d], ny = c.y + kDy[d], nz = c.z + kDz[d];
                if (nx < x0 || nx > x1 || ny < 0 || ny >= kNY || nz < z0 || nz > z1) continue;
                if (!open[nx][ny][nz] || vis[nx][ny][nz]) continue;
                vis[nx][ny][nz] = true;
                q.push_back({nx, ny, nz});
            }
        }
        out_cells = q;
        return q.back();
    };

    // Per-level distinct 3D bulkhead coordinates & verticality bias (L3 Ice Mine, L5 Plasma Shafts, L8 Comet Vaults!)
    const int vert_bias = (lvl == 5u) ? 3 : (lvl == 8u ? 2 : 1);
    const int g1x = (lvl == 5u) ? 5 : 1;
    const int g1y = (lvl == 5u) ? 0 : (lvl == 8u ? 3 : 2);
    const int g2x = (lvl == 5u) ? 1 : 5;
    const int g2y = (lvl == 5u) ? 3 : (lvl == 8u ? 0 : 1);
    const bool three_sky_keys = (lvl >= 5u);

    // --- BAND 0 (South Spawn & Main Mine Shafts, iz in [6..10]) ---
    // Spawn Airlock at (3,1,10) -> blind bend right at (3,1,9) forcing immediate 90-deg or vertical pitch!
    open[3][1][10] = true;
    open[3][1][9]  = true;
    // Force an immediate side-bend right out of spawn so (3,1,8) stays solid rock!
    int first_x = (lvl == 5u) ? 4 : 2;
    open[first_x][1][9] = true;
    carve_3d_region(first_x, 1, 9, 0, kNX - 1, 6, 10, 20, vert_bias);
    // Guarantee dramatic vertical elevator shaft in Band 0 (all 4 vertical floors y=0..3!) + connection to Red Gate!
    int shaft0_x = (lvl == 5u) ? 5 : 1;
    for (int y = 0; y < kNY; ++y) open[shaft0_x][y][7] = true;
    tunnel_connect(first_x, 1, 9, shaft0_x, 1, 7);
    tunnel_connect(shaft0_x, g1y, 7, g1x, g1y, 6);

    std::vector<Cell3> band0_cells;
    Cell3 red_key_cell = find_farthest_cell(3, 1, 10, 0, kNX - 1, 6, 10, band0_cells);

    // --- PORTAL 1: Sealed Peppermint Red Iris Bulkhead at (g1x, g1y, 5) (ONLY passage through solid iz=5 rock wall!) ---
    open[g1x][g1y][5] = true;
    Vec3 p1c = c_center(g1x, g1y, 5);
    add_key_spawn(out, KeyColor::PeppermintRed, c_center(red_key_cell.x, red_key_cell.y, red_key_cell.z));
    add_locked_door(out, KeyColor::PeppermintRed,
                    {p1c.x - kHalf + 0.1f, p1c.y - kHalf + 0.1f, p1c.z - 1.4f},
                    {p1c.x + kHalf - 0.1f, p1c.y + kHalf - 0.1f, p1c.z + 1.4f}, kCell + 2.0f);

    // --- BAND 1 (Mid Reactor Caverns & Vertical Corkscrew, iz in [3..4]) ---
    // On 3-key levels (L5 & L8), reserve ix == 6 as the Blue-Key-Locked Gold Vault Spur (separated by ix == 5)!
    int b1_xmax = three_sky_keys ? 4 : (kNX - 1);
    int b1_entry_x = min_val(g1x, b1_xmax);
    if (g1x > b1_xmax) {
        // Connect portal (5, g1y, 5) -> (5, g1y, 4) -> (4, g1y, 4) cleanly while keeping ix=6 sealed!
        open[g1x][g1y][4] = true;
        open[b1_xmax][g1y][4] = true;
    }
    carve_3d_region(b1_entry_x, g1y, 4, 0, b1_xmax, 3, 4, 14, vert_bias);
    // Carve an iconic 2x2x2 Enclosed Crystal Reactor Atrium in the heart of Band 1 (tension -> reveal -> tighten!)
    for (int ax = 2; ax <= 3; ++ax) {
        for (int ay = 1; ay <= 2; ++ay) {
            for (int az = 3; az <= 4; ++az) open[ax][ay][az] = true;
        }
    }
    tunnel_connect(b1_entry_x, g1y, 4, 2, 1, 4);
    int g2_eff_x = min_val(g2x, b1_xmax);
    tunnel_connect(3, 2, 3, g2_eff_x, g2y, 3);

    std::vector<Cell3> band1_cells;
    Cell3 blue_key_cell = find_farthest_cell(b1_entry_x, g1y, 4, 0, b1_xmax, 3, 4, band1_cells);
    add_key_spawn(out, KeyColor::GlacierBlue, c_center(blue_key_cell.x, blue_key_cell.y, blue_key_cell.z));

    if (three_sky_keys) {
        // Blue-Locked Iris Bulkhead at x-face between (4, 2, 3) and (5, 2, 3) -> Gold Key Crystal Spur (6, 2..3, 3..4)!
        tunnel_connect(3, 2, 3, 4, 2, 3);
        open[5][2][3] = true;
        open[6][2][3] = true;
        open[6][3][3] = true;
        open[6][3][4] = true;
        Vec3 bdc = c_center(5, 2, 3);
        add_locked_door(out, KeyColor::GlacierBlue,
                        {bdc.x - 1.4f, bdc.y - kHalf + 0.1f, bdc.z - kHalf + 0.1f},
                        {bdc.x + 1.4f, bdc.y + kHalf - 0.1f, bdc.z + kHalf - 0.1f}, kCell + 2.0f);
        add_key_spawn(out, KeyColor::GoldenStar, c_center(6, 3, 4));
    }

    // --- PORTAL 2: Final Sealed Iris Bulkhead at (g2_eff_x, g2y, 2) -> Band 2 Map Piece Reactor Sanctum! ---
    open[g2_eff_x][g2y][2] = true;
    Vec3 p2c = c_center(g2_eff_x, g2y, 2);
    add_locked_door(out, three_sky_keys ? KeyColor::GoldenStar : KeyColor::GlacierBlue,
                    {p2c.x - kHalf + 0.1f, p2c.y - kHalf + 0.1f, p2c.z - 1.4f},
                    {p2c.x + kHalf - 0.1f, p2c.y + kHalf - 0.1f, p2c.z + 1.4f}, kCell + 2.0f);

    // --- BAND 2 (North Vaulted 2x2x2 Map Piece Reactor Sanctum, iz in [0..1]) ---
    open[g2_eff_x][g2y][1] = true;
    for (int rx = 2; rx <= 4; ++rx) {
        for (int ry = 1; ry <= 2; ++ry) {
            for (int rz = 0; rz <= 1; ++rz) open[rx][ry][rz] = true;
        }
    }
    tunnel_connect(g2_eff_x, g2y, 1, 3, 1, 1);

    // Export voxel occupancy for 3D per-cell fog-of-war, Guide Pulse BFS & per-deck slice automap.
    for (int z = 0; z < kNZ; ++z) {
        for (int y = 0; y < kNY; ++y) {
            for (int x = 0; x < kNX; ++x) {
                out.dof6_open[LevelData::dof6_idx(x, y, z)] = open[x][y][z] ? 1u : 0u;
            }
        }
    }

    const MaterialId deck_mat[4] = {
        (lvl == 5u) ? MAT_TOY_ENAMEL  : MAT_GLACIAL_ICE,  // Deck 1: Sapphire Ice/Enamel
        (lvl == 8u) ? MAT_GLACIAL_ICE : MAT_TOY_ENAMEL,   // Deck 2: Mint Enamel/Ice
        MAT_GINGERBREAD,                                  // Deck 3: Warm Gold Gingerbread
        MAT_VELVET_WOOL,                                  // Deck 4: Royal Magenta Velvet
    };
    auto deck_wall_col = [&](int y) -> Vec3 {
        return lerp(wall_col, dof6_deck_color(y) * 0.72f, 0.68f);
    };

    // 1. WATERTIGHT 6-FACE OUTER ROCK/ICE SHELL (Zero leaks in 3D space!)
    out.colliders.push_back({{-hx - 4.0f, -hy - 4.0f, -hz - 4.0f}, {hx + 4.0f, -hy, hz + 4.0f}});
    out.colliders.push_back({{-hx - 4.0f,  hy,        -hz - 4.0f}, {hx + 4.0f,  hy + 4.0f, hz + 4.0f}});
    out.colliders.push_back({{-hx - 4.0f, -hy - 4.0f, -hz - 4.0f}, {-hx,        hy + 4.0f, hz + 4.0f}});
    out.colliders.push_back({{ hx,        -hy - 4.0f, -hz - 4.0f}, { hx + 4.0f, hy + 4.0f, hz + 4.0f}});
    out.colliders.push_back({{-hx - 4.0f, -hy - 4.0f, -hz - 4.0f}, { hx + 4.0f, hy + 4.0f, -hz}});
    out.colliders.push_back({{-hx - 4.0f, -hy - 4.0f,  hz},        { hx + 4.0f, hy + 4.0f,  hz + 4.0f}});
    // Visible inner skin on outer shell walls (split into 4 deck bands so boundary walls match deck identity!)
    mesh_add_box(out.vertices, out.indices, {-hx, -hy - 1.5f, -hz}, {hx, -hy, hz}, col_snow, MAT_POWDER_SNOW);
    mesh_add_box(out.vertices, out.indices, {-hx,  hy,        -hz}, {hx,  hy + 1.5f, hz}, {0.06f, 0.08f, 0.16f}, MAT_VELVET_WOOL);
    for (int y = 0; y < kNY; ++y) {
        f32 y0 = -hy + static_cast<f32>(y) * kCell;
        f32 y1 = y0 + kCell;
        Vec3 dc = deck_wall_col(y);
        MaterialId dm = deck_mat[y];
        mesh_add_box(out.vertices, out.indices, {-hx - 1.5f, y0, -hz}, {-hx, y1, hz}, dc, dm);
        mesh_add_box(out.vertices, out.indices, { hx,        y0, -hz}, { hx + 1.5f, y1, hz}, dc, dm);
        mesh_add_box(out.vertices, out.indices, {-hx, y0, -hz - 1.5f}, {hx, y1, -hz}, dc, dm);
        mesh_add_box(out.vertices, out.indices, {-hx, y0,  hz},        {hx, y1,  hz + 1.5f}, dc, dm);
    }

    // 2. X-RUN MERGED SOLID VOXEL CAVERN WALLS (Emits ONLY solid rock cells adjacent to carved tunnels!)
    auto has_open_neighbor = [&](int x, int y, int z) -> bool {
        static constexpr int kDx[6] = {1, -1, 0, 0, 0, 0};
        static constexpr int kDy[6] = {0, 0, 1, -1, 0, 0};
        static constexpr int kDz[6] = {0, 0, 0, 0, 1, -1};
        for (int d = 0; d < 6; ++d) {
            int nx = x + kDx[d], ny = y + kDy[d], nz = z + kDz[d];
            if (in_grid(nx, ny, nz) && open[nx][ny][nz]) return true;
        }
        return false;
    };
    for (int z = 0; z < kNZ; ++z) {
        for (int y = 0; y < kNY; ++y) {
            int x = 0;
            Vec3 bcol = deck_wall_col(y);
            MaterialId bmat = deck_mat[y];
            while (x < kNX) {
                if (open[x][y][z] || !has_open_neighbor(x, y, z)) { ++x; continue; }
                int x0 = x;
                while (x + 1 < kNX && !open[x + 1][y][z] && has_open_neighbor(x + 1, y, z)) ++x;
                Vec3 c0 = c_center(x0, y, z);
                Vec3 c1 = c_center(x,  y, z);
                add_solid_box(out,
                              {c0.x - kHalf, c0.y - kHalf, c0.z - kHalf},
                              {c1.x + kHalf, c1.y + kHalf, c1.z + kHalf},
                              bcol, bmat, 0.0f, true);
                ++x;
            }
        }
    }

    // 3. RICH *DESCENT* UP/DOWN ORIENTATION GRAPHICS, VERTICAL SHAFT RINGS & FESTIVE LANDMARKS IN OPEN CELLS!
    std::vector<Cell3> open_list;
    for (int z = 0; z < kNZ; ++z) {
        for (int y = 0; y < kNY; ++y) {
            for (int x = 0; x < kNX; ++x) {
                if (!open[x][y][z]) continue;
                open_list.push_back({x, y, z});
                Vec3 c = c_center(x, y, z);
                Vec3 tc = dof6_deck_color(y);

                // Distinct Floor-vs-Ceiling contrast so UP vs DOWN reads instantaneously even upside-down!
                // Solid floor below -> bright white snowy deck pad + glowing dual rails!
                if (y == 0 || !open[x][y - 1][z]) {
                    mesh_add_box(out.vertices, out.indices, {c.x - 10.4f, c.y - kHalf + 0.05f, c.z - 10.4f},
                                 {c.x + 10.4f, c.y - kHalf + 0.55f, c.z + 10.4f}, col_snow, MAT_POWDER_SNOW);
                    mesh_add_box(out.vertices, out.indices, {c.x - 4.4f, c.y - kHalf + 0.55f, c.z - 10.6f},
                                 {c.x - 3.3f, c.y - kHalf + 1.05f, c.z + 10.6f}, tc, MAT_ORNAMENT_BRASS, 3.2f);
                    mesh_add_box(out.vertices, out.indices, {c.x + 3.3f, c.y - kHalf + 0.55f, c.z - 10.6f},
                                 {c.x + 4.4f, c.y - kHalf + 1.05f, c.z + 10.6f}, tc, MAT_ORNAMENT_BRASS, 3.2f);
                    mesh_add_box(out.vertices, out.indices, {c.x - 10.6f, c.y - kHalf + 0.55f, c.z - 0.65f},
                                 {c.x + 10.6f, c.y - kHalf + 0.95f, c.z + 0.65f}, tc * 0.9f, MAT_ORNAMENT_BRASS, 2.4f);
                }
                // Solid ceiling above -> dark midnight overhead panel + bright gold-lit vault arch ribs!
                if (y == kNY - 1 || !open[x][y + 1][z]) {
                    mesh_add_box(out.vertices, out.indices, {c.x - 11.4f, c.y + kHalf - 0.42f, c.z - 11.4f},
                                 {c.x + 11.4f, c.y + kHalf - 0.04f, c.z + 11.4f}, {0.05f, 0.07f, 0.14f}, MAT_VELVET_WOOL);
                    add_vault_arch_rib(out, {c.x, c.y + kHalf - 5.2f, c.z}, {1, 0, 0}, {0, 0, 1}, kHalf - 0.45f, 5.0f, 0.95f, 0.52f, 8, lerp(rib_col, col_gold, 0.55f), MAT_ORNAMENT_BRASS, 1.35f);
                    mesh_add_box(out.vertices, out.indices, {c.x - 2.6f, c.y + kHalf - 1.45f, c.z - 2.6f},
                                 {c.x + 2.6f, c.y + kHalf - 0.90f, c.z + 2.6f}, col_gold, MAT_ORNAMENT_BRASS, 4.8f);
                }
                // Distinct UP (emerald-cyan funnel) vs DOWN (amber-orange funnel) vertical shaft double-halos!
                if (y + 1 < kNY && open[x][y + 1][z]) {
                    const Vec3 up_col{0.18f, 1.00f, 0.66f};
                    mesh_add_torus_ring(out.vertices, out.indices, {c.x, c.y + kHalf - 1.90f, c.z}, {1, 0, 0}, {0, 0, 1},
                                        10.1f, 0.30f, 20, 6, up_col, MAT_ORNAMENT_BRASS, 4.2f);
                    mesh_add_torus_ring(out.vertices, out.indices, {c.x, c.y + kHalf - 0.45f, c.z}, {1, 0, 0}, {0, 0, 1},
                                        8.8f, 0.42f, 20, 6, up_col, MAT_ORNAMENT_BRASS, 5.4f);
                }
                if (y > 0 && open[x][y - 1][z]) {
                    const Vec3 dn_col{1.00f, 0.52f, 0.12f};
                    mesh_add_torus_ring(out.vertices, out.indices, {c.x, c.y - kHalf + 1.90f, c.z}, {1, 0, 0}, {0, 0, 1},
                                        10.1f, 0.30f, 20, 6, dn_col, MAT_ORNAMENT_BRASS, 4.2f);
                    mesh_add_torus_ring(out.vertices, out.indices, {c.x, c.y - kHalf + 0.45f, c.z}, {1, 0, 0}, {0, 0, 1},
                                        8.8f, 0.42f, 20, 6, dn_col, MAT_ORNAMENT_BRASS, 5.4f);
                }
                // Warm interior cavern light + corner Christmas ornaments/garlands (off center flight tube!)
                if (((x + y + z) & 1) == 0) {
                    add_light(out, c, 46.0f, ((x + z) & 1) ? tc : col_gold, 26.0f);
                }
                if (!(x == 3 && y == 1 && z >= 9)) {
                    // Lush illuminated tunnel holiday landmarks hugging outer 10.6m walls (18m center flight tube stays wide open!)
                    if (z > 0 && open[x][y][z - 1] && z != 5 && z != 2 && ((x + y + z) & 1) == 0) {
                        prop_add_giant_wreath_ring(out.vertices, out.indices, {c.x, c.y, c.z - kHalf}, {1, 0, 0}, {0, 1, 0}, 9.8f);
                    } else if (x > 0 && open[x - 1][y][z] && !(three_sky_keys && x == 5) && ((x + y + z) % 3) == 0) {
                        prop_add_giant_wreath_ring(out.vertices, out.indices, {c.x - kHalf, c.y, c.z}, {0, 0, 1}, {0, 1, 0}, 9.8f);
                    }
                    if ((y == kNY - 1 || !open[x][y + 1][z]) && ((x * 3 + z) & 1) == 0) {
                        prop_add_icicle_chandelier(out.vertices, out.indices, {c.x + 7.2f, c.y + kHalf - 0.3f, c.z + 7.2f}, 5.5f, 1.8f, tc);
                    }
                    if (x == 0 || !open[x - 1][y][z]) {
                        mesh_add_cylinder(out.vertices, out.indices,
                                          {c.x - kHalf + 0.55f, c.y - kHalf + 0.8f, c.z},
                                          {c.x - kHalf + 0.55f, c.y + kHalf - 0.8f, c.z}, 0.52f, 0.52f, 8, rib_col, MAT_CANDY_CANE);
                    }
                    if (x == kNX - 1 || !open[x + 1][y][z]) {
                        mesh_add_cylinder(out.vertices, out.indices,
                                          {c.x + kHalf - 0.55f, c.y - kHalf + 0.8f, c.z},
                                          {c.x + kHalf - 0.55f, c.y + kHalf - 0.8f, c.z}, 0.52f, 0.52f, 8, rib_col, MAT_CANDY_CANE);
                    }
                }
            }
        }
    }

    // 3B. GLOWING COLORED TORUS FRAMES ON BOTH SIDES OF EVERY LOCKED 6DoF IRIS DOOR!
    for (const auto& ld : out.locked_doors) {
        Vec3 dc = (ld.closed_box.min + ld.closed_box.max) * 0.5f;
        Vec3 dcol = key_color_rgb(ld.color);
        bool z_thin = (ld.closed_box.max.x - ld.closed_box.min.x) > (ld.closed_box.max.z - ld.closed_box.min.z);
        if (z_thin) {
            mesh_add_torus_ring(out.vertices, out.indices, dc + Vec3{0.0f, 0.0f, -2.1f}, {1, 0, 0}, {0, 1, 0},
                                10.6f, 0.46f, 24, 6, dcol, MAT_ORNAMENT_BRASS, 5.5f);
            mesh_add_torus_ring(out.vertices, out.indices, dc + Vec3{0.0f, 0.0f,  2.1f}, {1, 0, 0}, {0, 1, 0},
                                10.6f, 0.46f, 24, 6, dcol, MAT_ORNAMENT_BRASS, 5.5f);
            add_light(out, dc + Vec3{0.0f, 0.0f, 5.0f}, 44.0f, dcol, 30.0f);
        } else {
            mesh_add_torus_ring(out.vertices, out.indices, dc + Vec3{-2.1f, 0.0f, 0.0f}, {0, 0, 1}, {0, 1, 0},
                                10.6f, 0.46f, 24, 6, dcol, MAT_ORNAMENT_BRASS, 5.5f);
            mesh_add_torus_ring(out.vertices, out.indices, dc + Vec3{ 2.1f, 0.0f, 0.0f}, {0, 0, 1}, {0, 1, 0},
                                10.6f, 0.46f, 24, 6, dcol, MAT_ORNAMENT_BRASS, 5.5f);
            add_light(out, dc + Vec3{-5.0f, 0.0f, 0.0f}, 44.0f, dcol, 30.0f);
        }
    }

    // 3C. SUBWAY-STYLE COLORED DOOR GUIDE STRIPES (reverse 3D BFS pointing every cell toward each locked door!)
    auto add_door_subway_stripes = [&](int tx, int ty, int tz, int x0, int x1, int z0, int z1, KeyColor kc, f32 lane_off, Vec3 door_hint_dir) {
        if (!in_grid(tx, ty, tz) || !open[tx][ty][tz]) return;
        static constexpr int kDx[6] = {1, -1, 0, 0, 0, 0};
        static constexpr int kDy[6] = {0, 0, 1, -1, 0, 0};
        static constexpr int kDz[6] = {0, 0, 0, 0, 1, -1};
        static constexpr int kOpp[6] = {1, 0, 3, 2, 5, 4};
        i8 pdir[kNX][kNY][kNZ];
        std::memset(pdir, -1, sizeof(pdir));
        pdir[tx][ty][tz] = 6;  // root
        std::vector<Cell3> q;
        q.push_back({tx, ty, tz});
        for (std::size_t h = 0; h < q.size(); ++h) {
            Cell3 cur = q[h];
            for (int d = 0; d < 6; ++d) {
                int nx = cur.x + kDx[d], ny = cur.y + kDy[d], nz = cur.z + kDz[d];
                if (nx < x0 || nx > x1 || ny < 0 || ny >= kNY || nz < z0 || nz > z1) continue;
                if (!open[nx][ny][nz] || pdir[nx][ny][nz] >= 0) continue;
                pdir[nx][ny][nz] = static_cast<i8>(kOpp[d]);
                q.push_back({nx, ny, nz});
            }
        }
        const Vec3 scol = key_color_rgb(kc);
        const f32 wpos = kHalf - 0.55f;
        auto is_solid = [&](int x, int y, int z) -> bool {
            return !in_grid(x, y, z) || !open[x][y][z];
        };
        auto emit_stripe = [&](const Vec3& p0, const Vec3& p1, const Vec3& dir) {
            Vec3 mn{min_val(p0.x, p1.x) - 0.24f, min_val(p0.y, p1.y) - 0.28f, min_val(p0.z, p1.z) - 0.24f};
            Vec3 mx{max_val(p0.x, p1.x) + 0.24f, max_val(p0.y, p1.y) + 0.28f, max_val(p0.z, p1.z) + 0.24f};
            mesh_add_box(out.vertices, out.indices, mn, mx, scol, MAT_ORNAMENT_BRASS, 3.8f);
            Vec3 base = p1 - dir * 2.2f;
            Vec3 tip  = p1 + dir * 0.4f;
            mesh_add_cylinder(out.vertices, out.indices, base, tip, 0.78f, 0.0f, 6, scol, MAT_ORNAMENT_BRASS, 5.2f);
        };
        for (const auto& cell : q) {
            i8 pd = pdir[cell.x][cell.y][cell.z];
            Vec3 dir = (pd == 6) ? door_hint_dir : Vec3{static_cast<f32>(kDx[pd]), static_cast<f32>(kDy[pd]), static_cast<f32>(kDz[pd])};
            Vec3 c = c_center(cell.x, cell.y, cell.z);
            bool placed = false;
            if (std::fabs(dir.x) > 0.5f) {
                for (int s : {-1, 1}) {
                    if (!is_solid(cell.x, cell.y, cell.z + s)) continue;
                    Vec3 off{0.0f, lane_off, static_cast<f32>(s) * wpos};
                    emit_stripe(c + off - dir * 8.2f, c + off + dir * 8.8f, dir);
                    placed = true;
                }
                if (!placed) {
                    int sy = is_solid(cell.x, cell.y - 1, cell.z) ? -1 : (is_solid(cell.x, cell.y + 1, cell.z) ? 1 : 0);
                    if (sy != 0) {
                        Vec3 off{0.0f, static_cast<f32>(sy) * (kHalf - 0.85f), lane_off};
                        emit_stripe(c + off - dir * 8.2f, c + off + dir * 8.8f, dir);
                    }
                }
            } else if (std::fabs(dir.z) > 0.5f) {
                for (int s : {-1, 1}) {
                    if (!is_solid(cell.x + s, cell.y, cell.z)) continue;
                    Vec3 off{static_cast<f32>(s) * wpos, lane_off, 0.0f};
                    emit_stripe(c + off - dir * 8.2f, c + off + dir * 8.8f, dir);
                    placed = true;
                }
                if (!placed) {
                    int sy = is_solid(cell.x, cell.y - 1, cell.z) ? -1 : (is_solid(cell.x, cell.y + 1, cell.z) ? 1 : 0);
                    if (sy != 0) {
                        Vec3 off{lane_off, static_cast<f32>(sy) * (kHalf - 0.85f), 0.0f};
                        emit_stripe(c + off - dir * 8.2f, c + off + dir * 8.8f, dir);
                    }
                }
            } else if (std::fabs(dir.y) > 0.5f) {
                for (int s : {-1, 1}) {
                    if (is_solid(cell.x + s, cell.y, cell.z)) {
                        Vec3 off{static_cast<f32>(s) * wpos, 0.0f, lane_off};
                        emit_stripe(c + off - dir * 7.8f, c + off + dir * 8.4f, dir);
                        break;
                    }
                    if (is_solid(cell.x, cell.y, cell.z + s)) {
                        Vec3 off{lane_off, 0.0f, static_cast<f32>(s) * wpos};
                        emit_stripe(c + off - dir * 7.8f, c + off + dir * 8.4f, dir);
                        break;
                    }
                }
            }
        }
    };
    add_door_subway_stripes(g1x, g1y, 6, 0, kNX - 1, 6, 10, KeyColor::PeppermintRed, -2.4f, {0.0f, 0.0f, -1.0f});
    add_door_subway_stripes(g2_eff_x, g2y, 3, 0, b1_xmax, 3, 4,
                            three_sky_keys ? KeyColor::GoldenStar : KeyColor::GlacierBlue, -2.4f, {0.0f, 0.0f, -1.0f});
    if (three_sky_keys) {
        add_door_subway_stripes(4, 2, 3, 0, b1_xmax, 3, 4, KeyColor::GlacierBlue, 2.4f, {1.0f, 0.0f, 0.0f});
    }

    // 4. MAP PIECE REACTOR CORE inside the Vaulted North Sanctum!
    Vec3 mp = c_center(3, 1, 0) + Vec3{0.0f, kHalf, 0.0f};
    mesh_add_torus_ring(out.vertices, out.indices, mp, {1, 0, 0}, {0, 1, 0}, 7.2f, 0.36f, 22, 7, col_pink, MAT_ORNAMENT_BRASS, 5.4f);
    mesh_add_torus_ring(out.vertices, out.indices, mp, {0, 0, 1}, {0, 1, 0}, 5.4f, 0.30f, 18, 7, col_gold, MAT_ORNAMENT_BRASS, 5.4f);
    mesh_add_sphere(out.vertices, out.indices, mp, {2.3f, 2.3f, 2.3f}, 12, 8, col_pink, MAT_ORNAMENT_BRASS, 6.8f);
    out.has_map_piece = true;
    out.map_piece_pos = mp;
    add_light(out, mp, 58.0f, col_pink, 32.0f);

    // 5. 36 AMBUSHING NASTY BIRDS tucked around blind 3D tunnel bends & vertical shafts (ZERO spawn LOS!)
    u32 placed_birds = 0;
    for (u32 pass = 0; pass < 3u && placed_birds < 36u; ++pass) {
        for (std::size_t idx = 0; idx < open_list.size() && placed_birds < 36u; ++idx) {
            std::size_t pick = (idx * 5u + lvl * 3u + pass * 11u) % open_list.size();
            const auto& c3 = open_list[pick];
            int sdx = c3.x - 3, sdy = c3.y - 1, sdz = c3.z - 10;
            if ((sdx < 0 ? -sdx : sdx) + (sdy < 0 ? -sdy : sdy) + (sdz < 0 ? -sdz : sdz) <= 2) continue;  // Keep Spawn Airlock & entry corner free of instant LOS!
            if (c3.z == 5 || c3.z == 2 || (three_sky_keys && c3.x == 5 && c3.y == 2 && c3.z == 3)) continue;
            Vec3 bp = c_center(c3.x, c3.y, c3.z) + Vec3{rng.range_f32(-4.5f, 4.5f), rng.range_f32(-3.5f, 3.5f), rng.range_f32(-4.5f, 4.5f)};
            add_target(out, CastKind::NastyBird, bp, {rng.range_f32(-1, 1), rng.range_f32(-1, 1), rng.range_f32(-1, 1)}, 3.0f, 1.8f, armor_tier_for_level(lvl, static_cast<int>(placed_birds)));
            ++placed_birds;
        }
    }
    // M5 Dedicated 6DoF Mid-Bosses guarding the North Reactor Sanctums on L5 & L8!
    if (lvl == 5u) {
        add_target(out, CastKind::NutcrackerMech, c_center(3, 1, 1) + Vec3{0.0f, 4.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 9.0f, 1.0f);
    } else if (lvl == 8u) {
        add_target(out, CastKind::FrostOwlQueen,  c_center(3, 1, 1) + Vec3{0.0f, 5.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 11.0f, 1.1f);
    }

    // 6. STRICT LEVEL-GATED 6DoF PICKUPS + UPPER-SHAFT BONUS POWER-UPS!
    PickupKind sky_heavy = (lvl >= 8u) ? PickupKind::WhippedCreamTank : PickupKind::ConfettiGrenadeCrate;
    auto pick_cell_pos = [&](const std::vector<Cell3>& list, std::size_t idx_hint) -> Vec3 {
        if (list.empty()) return c_center(3, 1, 9);
        const auto& c3 = list[idx_hint % list.size()];
        return c_center(c3.x, c3.y, c3.z);
    };
    out.pickups.push_back({PickupKind::PeppermintCandyJar,   pick_cell_pos(band0_cells, 2)});
    out.pickups.push_back({PickupKind::ConfettiGrenadeCrate, pick_cell_pos(band0_cells, 5)});  // L3: Unlocks Confetti Grenade [4]!
    out.pickups.push_back({PickupKind::FrostShieldBell,      pick_cell_pos(band0_cells, 7)});  // +60 Frost Shield Armor!
    out.pickups.push_back({PickupKind::PartyConfettiBox,     pick_cell_pos(band0_cells, 8)});
    out.pickups.push_back({PickupKind::PeppermintCandyJar,   pick_cell_pos(band0_cells, 10)}); // Extra 6DoF flight ammo!
    out.pickups.push_back({PickupKind::WarmMilkMug,          pick_cell_pos(band0_cells, 11)});
    out.pickups.push_back({PickupKind::SuperHotCocoa,        pick_cell_pos(band1_cells, 2)});
    out.pickups.push_back({PickupKind::RapidFireCandyClock,  pick_cell_pos(band1_cells, 3)});  // 12s 2.1x Rapid-Fire!
    out.pickups.push_back({PickupKind::PartyConfettiBox,     pick_cell_pos(band1_cells, 4)});  // Mid-cavern Popper resupply!
    out.pickups.push_back({PickupKind::UltimateTreatJar,     pick_cell_pos(band1_cells, 5)});
    out.pickups.push_back({sky_heavy,                        pick_cell_pos(band1_cells, 8)});
    out.pickups.push_back({PickupKind::MagnetStarCharm,      pick_cell_pos(band1_cells, 9)});  // 15s Magnet + 2x Score!
    out.pickups.push_back({PickupKind::WarmMilkMug,          pick_cell_pos(band1_cells, 11)});
    out.pickups.push_back({PickupKind::ConfettiGrenadeCrate, c_center(3, 2, 1)});

    // 7. 5 HIDDEN CRYSTAL SECRET ALCOVES inside winding tunnel dead-ends!
    add_secret(out, pick_cell_pos(band0_cells, band0_cells.size() / 2),     7.5f, PickupKind::GoldenStarCookie, "DEEP SHAFT ICE GROTTO (1-UP!)");
    add_secret(out, pick_cell_pos(band0_cells, (band0_cells.size() * 3)/4), 7.5f, PickupKind::UltimateTreatJar, "HIDDEN MINE TREAT ALCOVE!");
    add_secret(out, pick_cell_pos(band1_cells, band1_cells.size() / 3),     7.5f, sky_heavy,                    "REACTOR DUCT SECRET CACHE!");
    add_secret(out, pick_cell_pos(band1_cells, (band1_cells.size() * 2)/3), 7.5f, PickupKind::SuperHotCocoa,    "VERTICAL CHIMNEY SECRET LOFT!");
    add_secret(out, c_center(2, 2, 0),                                      7.5f, PickupKind::UltimateTreatJar, "SANCTUM CRYSTAL VAULT!");

    // 8. M4 BALANCED 6DoF FX: Strictly 1 Hidden Elf DJ Club Cavern + 3 Rotating Mode Props per 6DoF Level!
    SpecialPropKind s0 = (lvl == 3u) ? SpecialPropKind::BlizzardCrystal : (lvl == 5u ? SpecialPropKind::HallucinationPlant : SpecialPropKind::NoirFilmReel);
    SpecialPropKind s1 = (lvl == 3u) ? SpecialPropKind::Comic2dBook     : (lvl == 5u ? SpecialPropKind::Retro8BitGift      : SpecialPropKind::Comic2dBook);
    SpecialPropKind s2 = (lvl == 3u) ? SpecialPropKind::HallucinationPlant : (lvl == 5u ? SpecialPropKind::NoirFilmReel    : SpecialPropKind::BlizzardCrystal);
    Vec3 sp0 = pick_cell_pos(band0_cells, 4);
    Vec3 sp1 = pick_cell_pos(band0_cells, 9);
    Vec3 sp2 = pick_cell_pos(band1_cells, 4);
    Vec3 dj  = pick_cell_pos(band1_cells, band1_cells.size() > 1 ? band1_cells.size() - 2 : 0);
    Vec3 pin = pick_cell_pos(band0_cells, 6);
    out.special_props.push_back({s0, sp0, 5.5f, sp0.y + 9.5f});
    out.special_props.push_back({s1, sp1, 5.5f, sp1.y + 9.5f});
    out.special_props.push_back({s2, sp2, 5.5f, sp2.y + 9.5f});
    out.special_props.push_back({SpecialPropKind::ElfDjBooth, dj - Vec3{0.0f, 3.0f, 0.0f}, 6.5f, dj.y + 10.0f});
    out.special_props.push_back({SpecialPropKind::PinataStarSwitch, pin - Vec3{0.0f, 2.2f, 0.0f}, 6.2f, pin.y + 8.5f});

    // 9. M10.3 Floating 6DoF Chain-Reaction Firecracker Mines & Armored Seismic TNT Kegs (Drops all cavern bulkheads!)
    {
        Vec3 b0 = pick_cell_pos(band0_cells, 3);
        Vec3 b1 = pick_cell_pos(band0_cells, 8);
        Vec3 b2 = pick_cell_pos(band1_cells, 5);
        out.barrels.push_back({b0 + Vec3{-3.4f, 0.0f, 0.0f}, false});
        out.barrels.push_back({b0 + Vec3{ 3.4f, 0.0f, 0.0f}, false});
        out.barrels.push_back({b1 + Vec3{ 0.0f, -2.5f, -3.2f}, false});
        out.barrels.push_back({b1 + Vec3{ 0.0f,  2.5f,  3.2f}, false});
        out.barrels.push_back({b2 + Vec3{-3.4f, 0.0f, 0.0f}, false});
        out.barrels.push_back({b2 + Vec3{ 3.4f, 0.0f, 0.0f}, false});
        out.barrels.push_back({pick_cell_pos(band0_cells, 7) + Vec3{0.0f, -2.5f, 0.0f}, true});
        out.barrels.push_back({pick_cell_pos(band1_cells, 6) + Vec3{0.0f, -2.5f, 0.0f}, true});
    }

    out.spawn_pos = c_center(3, 1, 10);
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

    // Only test nearby geometry. Expand boxes by the exact sampling radius and
    // keep insertion order, so even the early-out sums match the full scan.
    constexpr int kSide = 32;
    auto cell = [](f32 x) {
        return clamp_val(static_cast<int>(std::floor(x / 16.0f)) + kSide / 2, 0, kSide - 1);
    };
    // Align the bins with the campaign's longer northward axis (z = -346..128).
    auto row = [&](f32 z) { return cell(z + 112.0f); };
    std::vector<std::vector<const Aabb*>> nearby(kSide * kSide);
    for (const auto& b : out.colliders) {
        if (is_fps && b.min.y > 7.5f) continue;
        for (int z = row(b.min.z - kAoRadius); z <= row(b.max.z + kAoRadius); ++z) {
            for (int x = cell(b.min.x - kAoRadius); x <= cell(b.max.x + kAoRadius); ++x) {
                nearby[z * kSide + x].push_back(&b);
            }
        }
    }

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
            for (const Aabb* box : nearby[row(Q.z) * kSide + cell(Q.x)]) {
                const Aabb& b = *box;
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
    // Hide one shimmering Ultra-Secret Pac-Man Warp Portal in a distinct secret alcove on EVERY level L1..L10!
    if (!out.secrets.empty()) {
        std::size_t idx = (lvl == 1u) ? 0u : static_cast<std::size_t>((lvl - 1u) % out.secrets.size());
        out.ultra_secret_portal_pos = out.secrets[idx].center;
        out.has_ultra_secret_portal = true;
    }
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

void generate_pacman_secret_level(u32 from_level_1_to_10, u64 seed, LevelData& out) {
    u32 from_lvl = clamp_val(from_level_1_to_10, 1u, 10u);
    out = LevelData{};
    out.level_index      = 11u;  // Activates L11 Ultra-Psychedelic C64 Kaleidoscope + Rainbow Maze Shader!
    out.mode             = LevelMode::OnFootFPS;
    out.seed             = seed ? seed : 0x20261225ULL;
    out.is_pacman_secret = true;

    // Snappy 11x11 classic arcade Pac-Land Candy Maze (4.2m cells = 46m x 46m, 31 candies, 4 iconic chasers!)
    static const char* kPacMaze[11] = {
        "###########",
        "#O . # . O#",
        "#.##.#.##.#",
        "# . . . . #",
        "#.##   ##.#",
        "# . G G . #",
        "# .#G G#. #",
        "# . .P. . #",
        "#.##.#.##.#",
        "#O . . . O#",
        "###########",
    };

    const f32 cell = 4.2f;
    const f32 half = 5.5f * cell;  // 23.1m
    // Distinct crisp neon Pac-Land arcade palette per parent level L1..L10!
    f32 hue = static_cast<f32>(from_lvl) * 0.6283f;
    Vec3 wall_col{0.30f + 0.45f * std::cos(hue + 3.8f), 0.25f + 0.45f * std::cos(hue + 1.8f), 0.68f + 0.30f * std::cos(hue)};
    Vec3 rail_col{0.55f + 0.45f * std::cos(hue),        0.55f + 0.45f * std::cos(hue + 2.1f), 0.55f + 0.45f * std::cos(hue + 4.2f)};

    // Watertight glowing neon floor + invisible sky cap so nobody can ever jump out!
    add_subdivided_floor_rect(out, -half - 2.0f, -half - 2.0f, half + 2.0f, half + 2.0f, 0.0f, 12, 12, {0.10f, 0.08f, 0.22f}, MAT_GLACIAL_ICE);
    out.colliders.push_back({{-half - 2.0f, 12.0f, -half - 2.0f}, {half + 2.0f, 13.5f, half + 2.0f}});

    // Classic 4 Pac-Man ghosts/chasers (Blinky, Pinky, Inky, Clyde)!
    const CastKind chasers[4] = {
        CastKind::CandyCane, CastKind::GigglyElf, CastKind::Penguin, CastKind::SantaBoss,
    };
    u32 chaser_i = 0;

    for (int r = 0; r < 11; ++r) {
        for (int c = 0; c < 11; ++c) {
            char ch = kPacMaze[r][c];
            f32 wx = (static_cast<f32>(c) - 5.0f) * cell;
            f32 wz = (static_cast<f32>(r) - 5.0f) * cell;
            if (ch == '#') {
                bool outer = (r == 0 || r == 10 || c == 0 || c == 10);
                f32 wh = outer ? 4.2f : 3.0f;
                f32 pad = cell * 0.5f + 0.04f;
                add_solid_box(out, {wx - pad, 0.0f, wz - pad}, {wx + pad, wh, wz + pad}, wall_col, MAT_TOY_ENAMEL, 0.28f, outer);
                mesh_add_box(out.vertices, out.indices, {wx - pad + 0.15f, wh, wz - pad + 0.15f}, {wx + pad - 0.15f, wh + 0.28f, wz + pad - 0.15f}, rail_col, MAT_ORNAMENT_BRASS, 3.8f);
            } else if (ch == '.' || ch == 'O') {
                out.pac_candies.push_back({{wx, 1.05f, wz}, ch == 'O'});
                if (ch == 'O') {
                    out.lights.push_back({{wx, 3.0f, wz}, 20.0f, rail_col, 24.0f});
                }
            } else if (ch == 'P') {
                out.spawn_pos = {wx, 1.35f, wz};
                out.spawn_rot = Quat::identity();
            } else if (ch == 'G') {
                if (chaser_i < 4u) {
                    CastKind ck = chasers[chaser_i++];
                    out.targets.push_back({ck, {wx, 1.15f, wz}, {1.0f, 0.0f, 0.0f}, 4.0f, 1.6f, (ck == CastKind::SantaBoss ? 1.10f : 0.88f), 100.0f});
                }
            }
        }
    }
    // Crisp neon overhead arcade maze lighting grid!
    for (f32 lx : {-14.0f, 0.0f, 14.0f}) {
        for (f32 lz : {-14.0f, 0.0f, 14.0f}) {
            Vec3 lc = ((static_cast<int>(lx + lz) & 8) == 0) ? rail_col : Vec3{0.20f, 0.96f, 1.0f};
            out.lights.push_back({{lx, 5.5f, lz}, 22.0f, lc, 18.0f});
        }
    }

    bake_vertex_contact_ao(out);
    Hasher32 h{};
    h.feed_u32(11u);
    h.feed_u32(from_lvl);
    h.feed_u32(static_cast<u32>(out.pac_candies.size()));
    out.level_checksum = h.hash;
}

void generate_level(LevelMode mode, u64 seed, LevelData& out) {
    generate_level_by_index(mode == LevelMode::Flight6DoF ? 3u : 1u, seed, out, PickupRuleMode::All7Standard);
}

}  // namespace cd
