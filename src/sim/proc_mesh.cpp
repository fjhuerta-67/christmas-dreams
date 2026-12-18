#include "sim/proc_mesh.h"

#include <cmath>

namespace cd {

namespace {
thread_local bool g_mesh_lod_coarse = false;
}  // namespace

void mesh_set_lod_coarse(bool coarse) { g_mesh_lod_coarse = coarse; }
bool mesh_is_lod_coarse() { return g_mesh_lod_coarse; }

void mesh_add_box(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn_in,
    const Vec3& mx_in,
    const Vec3& c,
    MaterialId mat,
    f32 emissive,
    f32 rough_hint) {
    Vec3 mn{min_val(mn_in.x, mx_in.x), min_val(mn_in.y, mx_in.y), min_val(mn_in.z, mx_in.z)};
    Vec3 mx{max_val(mn_in.x, mx_in.x), max_val(mn_in.y, mx_in.y), max_val(mn_in.z, mx_in.z)};
    struct Face { Vec3 n; Vec3 v[4]; };
    const Face faces[6] = {
        {{ 0, 0, 1}, {{mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}}},
        {{ 0, 0,-1}, {{mx.x, mn.y, mn.z}, {mn.x, mn.y, mn.z}, {mn.x, mx.y, mn.z}, {mx.x, mx.y, mn.z}}},
        {{ 1, 0, 0}, {{mx.x, mn.y, mx.z}, {mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z}, {mx.x, mx.y, mx.z}}},
        {{-1, 0, 0}, {{mn.x, mn.y, mn.z}, {mn.x, mn.y, mx.z}, {mn.x, mx.y, mx.z}, {mn.x, mx.y, mn.z}}},
        {{ 0, 1, 0}, {{mn.x, mx.y, mx.z}, {mx.x, mx.y, mx.z}, {mx.x, mx.y, mn.z}, {mn.x, mx.y, mn.z}}},
        {{ 0,-1, 0}, {{mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mn.y, mx.z}, {mn.x, mn.y, mx.z}}},
    };
    f32 m = static_cast<f32>(mat);
    for (const auto& f : faces) {
        u32 base = static_cast<u32>(verts.size());
        for (int i = 0; i < 4; ++i) {
            verts.push_back({f.v[i].x, f.v[i].y, f.v[i].z, m, f.n.x, f.n.y, f.n.z, emissive, c.x, c.y, c.z, rough_hint});
        }
        indices.push_back(base + 0); indices.push_back(base + 1); indices.push_back(base + 2);
        indices.push_back(base + 0); indices.push_back(base + 2); indices.push_back(base + 3);
    }
}

void mesh_add_oriented_box(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_r,
    const Vec3& axis_u,
    const Vec3& axis_b,
    const Vec3& half_ext,
    const Vec3& c,
    MaterialId mat,
    f32 emissive,
    f32 rough_hint) {
    // Enforce right-handed outward CCW winding automatically so NO box can EVER be inside-out/open!
    Vec3 b_safe = (dot(cross(axis_r, axis_u), axis_b) < 0.0f) ? (-axis_b) : axis_b;
    Vec3 rx = axis_r * std::fabs(half_ext.x);
    Vec3 uy = axis_u * std::fabs(half_ext.y);
    Vec3 bz = b_safe * std::fabs(half_ext.z);
    auto pt = [&](f32 sx, f32 sy, f32 sz) { return center + rx * sx + uy * sy + bz * sz; };

    struct Face { Vec3 n; Vec3 v[4]; };
    const Face faces[6] = {
        { b_safe, {pt(-1,-1, 1), pt( 1,-1, 1), pt( 1, 1, 1), pt(-1, 1, 1)}},
        {-b_safe, {pt( 1,-1,-1), pt(-1,-1,-1), pt(-1, 1,-1), pt( 1, 1,-1)}},
        { axis_r, {pt( 1,-1, 1), pt( 1,-1,-1), pt( 1, 1,-1), pt( 1, 1, 1)}},
        {-axis_r, {pt(-1,-1,-1), pt(-1,-1, 1), pt(-1, 1, 1), pt(-1, 1,-1)}},
        { axis_u, {pt(-1, 1, 1), pt( 1, 1, 1), pt( 1, 1,-1), pt(-1, 1,-1)}},
        {-axis_u, {pt(-1,-1,-1), pt( 1,-1,-1), pt( 1,-1, 1), pt(-1,-1, 1)}},
    };
    f32 m = static_cast<f32>(mat);
    for (const auto& f : faces) {
        u32 base = static_cast<u32>(verts.size());
        for (int i = 0; i < 4; ++i) {
            verts.push_back({f.v[i].x, f.v[i].y, f.v[i].z, m, f.n.x, f.n.y, f.n.z, emissive, c.x, c.y, c.z, rough_hint});
        }
        indices.push_back(base + 0); indices.push_back(base + 1); indices.push_back(base + 2);
        indices.push_back(base + 0); indices.push_back(base + 2); indices.push_back(base + 3);
    }
}

void mesh_add_sphere(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& radii,
    int segs_lon,
    int segs_lat,
    const Vec3& c,
    MaterialId mat,
    f32 emissive,
    f32 rough_hint) {
    if (g_mesh_lod_coarse) {
        if (segs_lon > 7) segs_lon = 7;
        if (segs_lat > 5) segs_lat = 5;
    }
    u32 base = static_cast<u32>(verts.size());
    f32 m = static_cast<f32>(mat);
    for (int iy = 0; iy <= segs_lat; ++iy) {
        f32 v = static_cast<f32>(iy) / static_cast<f32>(segs_lat);
        f32 phi = v * kPi;
        f32 sp = std::sin(phi), cp = std::cos(phi);
        for (int ix = 0; ix <= segs_lon; ++ix) {
            f32 u = static_cast<f32>(ix) / static_cast<f32>(segs_lon);
            f32 theta = u * kTwoPi;
            f32 st = std::sin(theta), ct = std::cos(theta);
            Vec3 unit{sp * ct, cp, sp * st};
            Vec3 p{center.x + unit.x * radii.x, center.y + unit.y * radii.y, center.z + unit.z * radii.z};
            Vec3 n = normalize_or({unit.x / max_val(radii.x, 1e-4f), unit.y / max_val(radii.y, 1e-4f), unit.z / max_val(radii.z, 1e-4f)});
            verts.push_back({p.x, p.y, p.z, m, n.x, n.y, n.z, emissive, c.x, c.y, c.z, rough_hint});
        }
    }
    int stride = segs_lon + 1;
    for (int iy = 0; iy < segs_lat; ++iy) {
        for (int ix = 0; ix < segs_lon; ++ix) {
            u32 a = base + static_cast<u32>(iy * stride + ix);
            u32 b = a + static_cast<u32>(stride);
            u32 d = a + 1;
            u32 e = b + 1;
            // Outward CCW winding
            indices.push_back(a); indices.push_back(d); indices.push_back(b);
            indices.push_back(d); indices.push_back(e); indices.push_back(b);
        }
    }
}

void mesh_add_cylinder(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& p0,
    const Vec3& p1,
    f32 r0,
    f32 r1,
    int segs,
    const Vec3& c,
    MaterialId mat,
    f32 emissive,
    f32 rough_hint) {
    if (g_mesh_lod_coarse && segs > 6) segs = 6;
    Vec3 axis = p1 - p0;
    f32 h = length(axis);
    if (h < 1e-5f) return;
    Vec3 up = axis * (1.0f / h);
    Vec3 ref = (std::fabs(up.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    Vec3 tx = normalize_or(cross(ref, up));
    Vec3 tz = cross(up, tx);
    f32 m = static_cast<f32>(mat);

    u32 base = static_cast<u32>(verts.size());
    for (int i = 0; i <= segs; ++i) {
        f32 ang = (static_cast<f32>(i) / static_cast<f32>(segs)) * kTwoPi;
        f32 ca = std::cos(ang), sa = std::sin(ang);
        Vec3 radial = tx * ca + tz * sa;
        Vec3 n = normalize_or(radial + up * ((r0 - r1) / max_val(h, 0.01f)));
        Vec3 v0 = p0 + radial * r0;
        Vec3 v1 = p1 + radial * r1;
        verts.push_back({v0.x, v0.y, v0.z, m, n.x, n.y, n.z, emissive, c.x, c.y, c.z, rough_hint});
        verts.push_back({v1.x, v1.y, v1.z, m, n.x, n.y, n.z, emissive, c.x, c.y, c.z, rough_hint});
    }
    for (int i = 0; i < segs; ++i) {
        u32 a = base + static_cast<u32>(i * 2);
        u32 b = a + 1;
        u32 d = a + 2;
        u32 e = a + 3;
        indices.push_back(a); indices.push_back(d); indices.push_back(b);
        indices.push_back(d); indices.push_back(e); indices.push_back(b);
    }

    // End caps so cylinders/barrels look watertight.
    if (r0 > 1e-4f) {
        u32 cidx = static_cast<u32>(verts.size());
        Vec3 dn = -up;
        verts.push_back({p0.x, p0.y, p0.z, m, dn.x, dn.y, dn.z, emissive, c.x, c.y, c.z, rough_hint});
        for (int i = 0; i <= segs; ++i) {
            f32 ang = (static_cast<f32>(i) / static_cast<f32>(segs)) * kTwoPi;
            Vec3 v = p0 + (tx * std::cos(ang) + tz * std::sin(ang)) * r0;
            verts.push_back({v.x, v.y, v.z, m, dn.x, dn.y, dn.z, emissive, c.x, c.y, c.z, rough_hint});
        }
        for (int i = 0; i < segs; ++i) {
            indices.push_back(cidx);
            indices.push_back(cidx + 1 + static_cast<u32>(i + 1));
            indices.push_back(cidx + 1 + static_cast<u32>(i));
        }
    }
    if (r1 > 1e-4f) {
        u32 cidx = static_cast<u32>(verts.size());
        verts.push_back({p1.x, p1.y, p1.z, m, up.x, up.y, up.z, emissive, c.x, c.y, c.z, rough_hint});
        for (int i = 0; i <= segs; ++i) {
            f32 ang = (static_cast<f32>(i) / static_cast<f32>(segs)) * kTwoPi;
            Vec3 v = p1 + (tx * std::cos(ang) + tz * std::sin(ang)) * r1;
            verts.push_back({v.x, v.y, v.z, m, up.x, up.y, up.z, emissive, c.x, c.y, c.z, rough_hint});
        }
        for (int i = 0; i < segs; ++i) {
            indices.push_back(cidx);
            indices.push_back(cidx + 1 + static_cast<u32>(i));
            indices.push_back(cidx + 1 + static_cast<u32>(i + 1));
        }
    }
}

void mesh_add_torus_ring(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_r,
    const Vec3& axis_u,
    f32 major_r,
    f32 minor_r,
    int major_segs,
    int minor_segs,
    const Vec3& c,
    MaterialId mat,
    f32 emissive) {
    if (g_mesh_lod_coarse) {
        if (major_segs > 8) major_segs = 8;
        if (minor_segs > 4) minor_segs = 4;
    }
    Vec3 axis_n = normalize_or(cross(axis_r, axis_u));
    f32 m = static_cast<f32>(mat);
    u32 base = static_cast<u32>(verts.size());
    for (int i = 0; i <= major_segs; ++i) {
        f32 u = (static_cast<f32>(i) / static_cast<f32>(major_segs)) * kTwoPi;
        f32 cu = std::cos(u), su = std::sin(u);
        Vec3 rad = axis_r * cu + axis_u * su;
        Vec3 ring_c = center + rad * major_r;
        for (int j = 0; j <= minor_segs; ++j) {
            f32 v = (static_cast<f32>(j) / static_cast<f32>(minor_segs)) * kTwoPi;
            Vec3 n = normalize_or(rad * std::cos(v) + axis_n * std::sin(v));
            Vec3 p = ring_c + n * minor_r;
            verts.push_back({p.x, p.y, p.z, m, n.x, n.y, n.z, emissive, c.x, c.y, c.z, 0.0f});
        }
    }
    int stride = minor_segs + 1;
    for (int i = 0; i < major_segs; ++i) {
        for (int j = 0; j < minor_segs; ++j) {
            u32 a = base + static_cast<u32>(i * stride + j);
            u32 b = a + static_cast<u32>(stride);
            u32 d = a + 1;
            u32 e = b + 1;
            indices.push_back(a); indices.push_back(b); indices.push_back(d);
            indices.push_back(d); indices.push_back(b); indices.push_back(e);
        }
    }
}

namespace {

// Helper adding Toy-Story glossy button eyes with happy squint when befriended!
void add_toy_eyes(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& face_center,
    const Vec3& fwd,
    const Vec3& right,
    f32 eye_sep,
    f32 eye_r,
    bool is_ally) {
    // Pure Toy-Story smooth Gouraud glossy button eyes (-2.0f = glossy enamel, ZERO swimming textures!)
    f32 y_scale = is_ally ? 0.42f : 1.05f;
    Vec3 eye_col = {0.03f, 0.03f, 0.05f};
    Vec3 glint_c = {1.00f, 1.00f, 1.00f};
    Vec3 el = face_center + fwd * 0.02f - right * eye_sep;
    Vec3 er = face_center + fwd * 0.02f + right * eye_sep;
    mesh_add_sphere(verts, indices, el, {eye_r, eye_r * y_scale, eye_r}, 8, 6, eye_col, MAT_TOY_ENAMEL, 0.0f, -2.0f);
    mesh_add_sphere(verts, indices, er, {eye_r, eye_r * y_scale, eye_r}, 8, 6, eye_col, MAT_TOY_ENAMEL, 0.0f, -2.0f);
    if (g_mesh_lod_coarse) return;  // Skip sub-pixel eye catchlights & cheek beads beyond 28m!
    // Crisp Pixar specular eye catchlights!
    if (!is_ally) {
        f32 gr = eye_r * 0.34f;
        Vec3 goff = fwd * (eye_r * 0.85f) + Vec3{0.0f, eye_r * 0.32f, 0.0f} + right * (eye_r * 0.24f);
        mesh_add_sphere(verts, indices, el + goff, {gr, gr, gr}, 6, 4, glint_c, MAT_TOY_ENAMEL, 2.2f, -2.0f);
        mesh_add_sphere(verts, indices, er + goff, {gr, gr, gr}, 6, 4, glint_c, MAT_TOY_ENAMEL, 2.2f, -2.0f);
    }
    // Rosy joyful Pixar cheeks (subtle always, extra rosy & glowing when befriended!)
    Vec3 cheek_col = is_ally ? Vec3{1.0f, 0.34f, 0.48f} : Vec3{0.96f, 0.48f, 0.52f};
    f32 cheek_em = is_ally ? 0.55f : 0.05f;
    mesh_add_sphere(verts, indices, face_center - right * (eye_sep * 1.42f) - Vec3{0.0f, eye_r * 0.92f, 0.0f}, {eye_r * 0.80f, eye_r * 0.52f, eye_r * 0.45f}, 6, 4, cheek_col, MAT_ICING_CREAM, cheek_em, -1.0f);
    mesh_add_sphere(verts, indices, face_center + right * (eye_sep * 1.42f) - Vec3{0.0f, eye_r * 0.92f, 0.0f}, {eye_r * 0.80f, eye_r * 0.52f, eye_r * 0.45f}, 6, 4, cheek_col, MAT_ICING_CREAM, cheek_em, -1.0f);
}

// Crisp billboarded 3D Floating Life/Hunger Meter directly over every enemy's head!
// Drains smoothly from bright Crimson -> Amber -> Pulsing Lime-Gold as you cheer them up!
void add_overhead_life_meter(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& bar_center,
    const Vec3& fwd,
    const Vec3& right,
    f32 half_w,
    f32 half_h,
    f32 joy_ratio,
    f32 anim_phase) {
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 back = -fwd;
    f32 rem = clamp_val(1.0f - joy_ratio, 0.0f, 1.0f);

    // High-contrast golden-trimmed dark frame backing (always legible against snow OR dark aurora!)
    mesh_add_oriented_box(verts, indices, bar_center - fwd * 0.03f, right, up, back,
                          {half_w + 0.055f, half_h + 0.045f, 0.020f}, {0.98f, 0.80f, 0.22f}, MAT_ORNAMENT_BRASS, 1.2f, -2.0f);
    mesh_add_oriented_box(verts, indices, bar_center - fwd * 0.01f, right, up, back,
                          {half_w + 0.015f, half_h + 0.012f, 0.024f}, {0.06f, 0.05f, 0.10f}, MAT_TOY_ENAMEL, 0.05f, -2.0f);

    // Draining Remaining-to-Befriend Bar (anchored on left side of meter!)
    if (rem > 0.01f) {
        Vec3 fill_col = (rem > 0.55f) ? Vec3{1.00f, 0.12f, 0.18f}
                      : (rem > 0.25f) ? Vec3{1.00f, 0.68f, 0.10f}
                                      : Vec3{0.28f, 1.00f, 0.36f};
        f32 em = (rem < 0.25f) ? (3.6f + 1.6f * std::sin(anim_phase * 9.0f)) : 2.8f;
        f32 fw = half_w * rem;
        Vec3 fc = bar_center - right * (half_w - fw) + fwd * 0.025f;
        mesh_add_oriented_box(verts, indices, fc, right, up, back,
                              {fw, half_h, 0.022f}, fill_col, MAT_TOY_ENAMEL, em, -2.0f);
    }
    // Converted Joy portion glowing softly golden-mint on the right side!
    if (joy_ratio > 0.02f) {
        f32 jw = half_w * clamp_val(joy_ratio, 0.0f, 1.0f);
        Vec3 jc = bar_center + right * (half_w - jw) + fwd * 0.018f;
        mesh_add_oriented_box(verts, indices, jc, right, up, back,
                              {jw, half_h * 0.72f, 0.018f}, {0.18f, 0.88f, 0.52f}, MAT_TOY_ENAMEL, 0.9f, -2.0f);
    }
}

}  // namespace

void sculpt_character(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    CastKind kind,
    const Vec3& pos,
    f32 yaw_rad,
    f32 anim_phase,
    f32 joy_ratio,
    bool is_ally,
    EnemyAiState ai_state,
    f32 hit_flash,
    u32 boss_phase) {
    Vec3 fwd{std::sin(yaw_rad), 0.0f, std::cos(yaw_rad)};
    Vec3 right{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    f32 bounce = is_ally ? std::fabs(std::sin(anim_phase * 2.2f)) * 0.25f : std::sin(anim_phase) * 0.08f;
    if (hit_flash > 0.01f) bounce += hit_flash * 0.24f;
    Vec3 p = pos + Vec3{0.0f, bounce, 0.0f};
    f32 em_hit = hit_flash * 3.0f;

    // Height & width of overhead Life Meter OR Golden Ally Halo per character class!
    f32 top_y = 1.60f;
    f32 bar_hw = 0.62f;
    if (kind == CastKind::PolarBear)        { top_y = 1.95f; bar_hw = 0.88f; }
    else if (kind == CastKind::Reindeer)    { top_y = 2.45f; bar_hw = 0.80f; }
    else if (kind == CastKind::NastyBird)   { top_y = 1.25f; bar_hw = 0.72f; }
    else if (kind == CastKind::Pterodactyl) { top_y = 2.60f; bar_hw = 1.75f; }
    else if (kind == CastKind::SantaBoss)   { top_y = 3.65f; bar_hw = 1.65f; }

    if (is_ally) {
        mesh_add_torus_ring(verts, indices, p + Vec3{0.0f, top_y, 0.0f}, {1, 0, 0}, {0, 0, 1}, bar_hw * 0.85f, 0.06f, 14, 6, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 3.6f);
    } else {
        add_overhead_life_meter(verts, indices, p + Vec3{0.0f, top_y, 0.0f}, fwd, right, bar_hw, (bar_hw > 1.2f) ? 0.14f : 0.095f, joy_ratio, anim_phase);
    }

    // Orbiting dizzy golden stars whenever a charging Penguin or Reindeer bonks into a wall!
    if (ai_state == EnemyAiState::Stunned && !is_ally) {
        for (int s = 0; s < 3; ++s) {
            f32 sa = anim_phase * 5.0f + static_cast<f32>(s) * (kTwoPi / 3.0f);
            Vec3 sp = p + Vec3{std::cos(sa) * 0.55f, top_y - 0.35f, std::sin(sa) * 0.55f};
            mesh_add_sphere(verts, indices, sp, {0.10f, 0.10f, 0.10f}, 6, 4, {1.0f, 0.88f, 0.16f}, MAT_ORNAMENT_BRASS, 5.2f, -2.0f);
        }
    }

    // ALL characters use silky Toy-Story Gouraud shading (-1.0 soft plush/skin, -2.0 glossy Pixar vinyl/enamel -> ZERO swimming textures!)
    switch (kind) {
        case CastKind::CandyCane: {
            const Vec3 red{0.94f, 0.08f, 0.16f}, wht{0.98f, 0.97f, 0.96f};
            for (int k = 0; k < 5; ++k) {
                f32 y0 = -0.85f + static_cast<f32>(k) * 0.30f;
                mesh_add_cylinder(verts, indices, p + Vec3{0.0f, y0, 0.0f}, p + Vec3{0.0f, y0 + 0.31f, 0.0f},
                                  0.24f, 0.23f, 12, (k % 2 == 0) ? wht : red, MAT_TOY_ENAMEL, joy_ratio * 0.25f + em_hit, -2.0f);
            }
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.82f, 0.0f} + fwd * 0.14f, {0.22f, 0.22f, 0.22f}, 9, 6, red, MAT_TOY_ENAMEL, em_hit, -2.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.90f, 0.0f} + fwd * 0.36f, {0.21f, 0.21f, 0.21f}, 9, 6, wht, MAT_TOY_ENAMEL, em_hit, -2.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.72f, 0.0f} + fwd * 0.50f, {0.20f, 0.20f, 0.20f}, 9, 6, red, MAT_TOY_ENAMEL, em_hit, -2.0f);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.25f, 0.0f} + fwd * 0.22f, fwd, right, 0.10f, 0.07f, is_ally);
            break;
        }
        case CastKind::GigglyElf: {
            Vec3 tunic = is_ally ? Vec3{0.18f, 0.85f, 0.38f} : Vec3{0.10f, 0.58f, 0.24f};
            Vec3 skin  = {0.98f, 0.79f, 0.64f};
            mesh_add_cylinder(verts, indices, p - Vec3{0.0f, 0.85f, 0.0f}, p + Vec3{0.0f, 0.06f, 0.0f}, 0.42f, 0.25f, 12, tunic, MAT_VELVET_WOOL, em_hit, -1.0f);
            mesh_add_cylinder(verts, indices, p - Vec3{0.0f, 0.44f, 0.0f}, p - Vec3{0.0f, 0.30f, 0.0f}, 0.36f, 0.35f, 12, {0.10f, 0.08f, 0.08f}, MAT_TOY_ENAMEL, em_hit, -2.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.35f, 0.0f}, {0.32f, 0.31f, 0.30f}, 12, 8, skin, MAT_ICING_CREAM, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.32f, 0.0f} + fwd * 0.30f, {0.065f, 0.055f, 0.065f}, 7, 5, {1.0f, 0.66f, 0.56f}, MAT_ICING_CREAM, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.36f, 0.0f} - right * 0.33f, {0.10f, 0.06f, 0.06f}, 6, 4, skin, MAT_ICING_CREAM, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.36f, 0.0f} + right * 0.33f, {0.10f, 0.06f, 0.06f}, 6, 4, skin, MAT_ICING_CREAM, em_hit, -1.0f);
            mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.50f, 0.0f}, p + Vec3{0.0f, 0.62f, 0.0f}, 0.34f, 0.33f, 12, {0.97f, 0.98f, 1.0f}, MAT_POWDER_SNOW, em_hit, -1.0f);
            mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.60f, 0.0f}, p + Vec3{0.0f, 1.28f, 0.0f} - fwd * 0.14f, 0.29f, 0.04f, 12, {0.90f, 0.10f, 0.18f}, MAT_VELVET_WOOL, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 1.30f, 0.0f} - fwd * 0.16f, {0.10f, 0.10f, 0.10f}, 8, 6, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 1.6f + em_hit, -2.0f);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.39f, 0.0f} + fwd * 0.27f, fwd, right, 0.11f, 0.065f, is_ally);
            // Clear ranged snowball throw windup telegraph!
            if (ai_state == EnemyAiState::Windup && !is_ally) {
                mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.95f, 0.0f} + right * 0.36f + fwd * 0.25f, {0.22f, 0.22f, 0.22f}, 8, 6, {0.55f, 0.95f, 1.0f}, MAT_ICING_CREAM, 5.5f, -2.0f);
            }
            break;
        }
        case CastKind::Penguin: {
            Vec3 tux{0.09f, 0.13f, 0.22f}, belly{0.97f, 0.98f, 1.0f}, beak{1.0f, 0.54f, 0.06f};
            bool sliding = (ai_state == EnemyAiState::Charge && !is_ally);
            if (sliding) {
                // Sleek horizontal belly-slide rush pose!
                Vec3 sp = p - Vec3{0.0f, 0.44f, 0.0f};
                mesh_add_sphere(verts, indices, sp, {0.42f, 0.32f, 0.68f}, 11, 8, tux, MAT_TOY_ENAMEL, em_hit + 0.4f, -2.0f);
                mesh_add_sphere(verts, indices, sp - Vec3{0.0f, 0.14f, 0.0f}, {0.34f, 0.22f, 0.54f}, 9, 6, belly, MAT_ICING_CREAM, em_hit, -1.0f);
                mesh_add_cylinder(verts, indices, sp + fwd * 0.55f, sp + fwd * 0.88f, 0.11f, 0.02f, 8, beak, MAT_TOY_ENAMEL, 1.2f, -2.0f);
                add_toy_eyes(verts, indices, sp + fwd * 0.50f + Vec3{0.0f, 0.16f, 0.0f}, fwd, right, 0.13f, 0.068f, is_ally);
            } else {
                mesh_add_sphere(verts, indices, p - Vec3{0.0f, 0.12f, 0.0f}, {0.46f, 0.64f, 0.42f}, 12, 9, tux, MAT_TOY_ENAMEL, em_hit, -2.0f);
                mesh_add_sphere(verts, indices, p - Vec3{0.0f, 0.16f, 0.0f} + fwd * 0.15f, {0.34f, 0.50f, 0.34f}, 11, 8, belly, MAT_ICING_CREAM, em_hit, -1.0f);
                mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.30f, 0.0f} + fwd * 0.34f, p + Vec3{0.0f, 0.26f, 0.0f} + fwd * 0.62f, 0.11f, 0.02f, 9, beak, MAT_TOY_ENAMEL, em_hit + (ai_state == EnemyAiState::Windup ? 3.5f : 0.0f), -2.0f);
                mesh_add_sphere(verts, indices, p - Vec3{0.0f, 0.74f, 0.0f} + fwd * 0.14f - right * 0.18f, {0.14f, 0.06f, 0.20f}, 7, 5, beak, MAT_TOY_ENAMEL, em_hit, -2.0f);
                mesh_add_sphere(verts, indices, p - Vec3{0.0f, 0.74f, 0.0f} + fwd * 0.14f + right * 0.18f, {0.14f, 0.06f, 0.20f}, 7, 5, beak, MAT_TOY_ENAMEL, em_hit, -2.0f);
                f32 flap = std::sin(anim_phase * (ai_state == EnemyAiState::Windup ? 9.0f : 2.5f)) * 0.22f;
                mesh_add_sphere(verts, indices, p - right * 0.48f + Vec3{0.0f, flap, 0.0f}, {0.10f, 0.34f, 0.18f}, 8, 6, tux, MAT_TOY_ENAMEL, em_hit, -2.0f);
                mesh_add_sphere(verts, indices, p + right * 0.48f + Vec3{0.0f, flap, 0.0f}, {0.10f, 0.34f, 0.18f}, 8, 6, tux, MAT_TOY_ENAMEL, em_hit, -2.0f);
                add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.38f, 0.0f} + fwd * 0.33f, fwd, right, 0.13f, 0.068f, is_ally);
            }
            break;
        }
        case CastKind::PolarBear: {
            Vec3 fur{0.95f, 0.97f, 1.0f};
            mesh_add_sphere(verts, indices, p - Vec3{0.0f, 0.10f, 0.0f}, {0.72f, 0.82f, 0.66f}, 12, 9, fur, MAT_POWDER_SNOW, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.82f, 0.0f} + fwd * 0.18f, {0.46f, 0.42f, 0.44f}, 12, 8, fur, MAT_POWDER_SNOW, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.74f, 0.0f} + fwd * 0.56f, {0.22f, 0.17f, 0.20f}, 9, 6, {0.99f, 0.99f, 1.0f}, MAT_ICING_CREAM, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.80f, 0.0f} + fwd * 0.72f, {0.09f, 0.07f, 0.07f}, 7, 5, {0.04f, 0.04f, 0.06f}, MAT_TOY_ENAMEL, em_hit, -2.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 1.18f, 0.0f} + fwd * 0.12f - right * 0.32f, {0.14f, 0.14f, 0.10f}, 8, 6, fur, MAT_POWDER_SNOW, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 1.18f, 0.0f} + fwd * 0.12f + right * 0.32f, {0.14f, 0.14f, 0.10f}, 8, 6, fur, MAT_POWDER_SNOW, em_hit, -1.0f);
            mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.38f, 0.0f}, p + Vec3{0.0f, 0.54f, 0.0f}, 0.55f, 0.50f, 14, {0.92f, 0.10f, 0.16f}, MAT_VELVET_WOOL, em_hit, -1.0f);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.88f, 0.0f} + fwd * 0.56f, fwd, right, 0.18f, 0.075f, is_ally);
            if (ai_state == EnemyAiState::Windup && !is_ally) {
                mesh_add_sphere(verts, indices, p + Vec3{0.0f, 1.48f, 0.0f} + fwd * 0.35f, {0.42f, 0.42f, 0.42f}, 9, 6, {0.70f, 0.94f, 1.0f}, MAT_ICING_CREAM, 4.2f, -2.0f);
            }
            break;
        }
        case CastKind::NastyBird: {
            Vec3 body_col = is_ally ? Vec3{1.0f, 0.82f, 0.24f} : Vec3{0.24f, 0.34f, 0.62f};
            Vec3 wing_col = is_ally ? Vec3{1.0f, 0.92f, 0.52f} : Vec3{0.72f, 0.86f, 1.0f};
            mesh_add_sphere(verts, indices, p, {0.52f, 0.45f, 0.72f}, 11, 8, body_col, MAT_TOY_ENAMEL, (is_ally ? 0.8f : 0.0f) + em_hit, -2.0f);
            f32 wy = std::sin(anim_phase * 4.5f) * 0.48f;
            mesh_add_oriented_box(verts, indices, p - right * 1.05f + Vec3{0.0f, wy, 0.0f}, right, {0, 1, 0}, -fwd, {0.72f, 0.07f, 0.36f}, wing_col, MAT_TOY_ENAMEL, em_hit, -2.0f);
            mesh_add_oriented_box(verts, indices, p + right * 1.05f + Vec3{0.0f, wy, 0.0f}, right, {0, 1, 0}, -fwd, {0.72f, 0.07f, 0.36f}, wing_col, MAT_TOY_ENAMEL, em_hit, -2.0f);
            f32 beak_em = (ai_state == EnemyAiState::Windup || ai_state == EnemyAiState::Charge) ? 6.0f : 0.0f;
            mesh_add_cylinder(verts, indices, p + fwd * 0.62f, p + fwd * 1.05f, 0.15f, 0.02f, 9, {1.0f, 0.62f, 0.08f}, MAT_TOY_ENAMEL, beak_em + em_hit, -2.0f);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.15f, 0.0f} + fwd * 0.55f, fwd, right, 0.20f, 0.10f, is_ally);
            break;
        }
        case CastKind::Reindeer: {
            // Tall Toy-Story Reindeer with sculpted branching antlers & BLAZING RED RUDOLF NOSE!
            Vec3 coat{0.56f, 0.31f, 0.14f}, chest{0.92f, 0.82f, 0.68f}, antler{0.82f, 0.66f, 0.38f};
            f32 trot = std::sin(anim_phase * (ai_state == EnemyAiState::Charge ? 12.0f : 4.5f)) * 0.18f;
            // Body + creamy chest + 4 prancing legs!
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.08f, 0.0f}, {0.42f, 0.44f, 0.74f}, 11, 8, coat, MAT_VELVET_WOOL, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.14f, 0.0f} + fwd * 0.52f, {0.32f, 0.36f, 0.30f}, 9, 6, chest, MAT_POWDER_SNOW, em_hit, -1.0f);
            for (int l = 0; l < 4; ++l) {
                f32 sx = (l % 2 == 0) ? -0.26f : 0.26f;
                f32 sz = (l < 2) ? 0.44f : -0.44f;
                f32 lift = ((l == 0 || l == 3) ? trot : -trot);
                Vec3 hip = p + right * sx + fwd * sz - Vec3{0.0f, 0.18f, 0.0f};
                mesh_add_cylinder(verts, indices, hip, hip - Vec3{0.0f, 0.72f - lift, 0.0f}, 0.09f, 0.07f, 7, coat, MAT_VELVET_WOOL, em_hit, -1.0f);
            }
            // Neck, snout & glowing red Rudolf nose!
            Vec3 head = p + Vec3{0.0f, 0.95f, 0.0f} + fwd * 0.62f;
            mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.25f, 0.0f} + fwd * 0.48f, head, 0.20f, 0.16f, 9, coat, MAT_VELVET_WOOL, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, head, {0.26f, 0.26f, 0.34f}, 10, 7, coat, MAT_VELVET_WOOL, em_hit, -1.0f);
            f32 nose_em = (ai_state == EnemyAiState::Windup || ai_state == EnemyAiState::Charge) ? 11.5f : 3.2f;
            mesh_add_sphere(verts, indices, head + fwd * 0.36f, {0.12f, 0.11f, 0.12f}, 8, 6, {1.0f, 0.06f, 0.12f}, MAT_ORNAMENT_BRASS, nose_em, -2.0f);
            // Branching sculpted golden antlers!
            for (f32 s : {-1.0f, 1.0f}) {
                Vec3 ab = head + Vec3{0.0f, 0.22f, 0.0f} + right * (s * 0.16f);
                Vec3 at = ab + Vec3{0.0f, 0.65f, 0.0f} + right * (s * 0.42f) - fwd * 0.12f;
                mesh_add_cylinder(verts, indices, ab, at, 0.055f, 0.035f, 6, antler, MAT_ORNAMENT_BRASS, em_hit, -2.0f);
                mesh_add_cylinder(verts, indices, lerp(ab, at, 0.55f), lerp(ab, at, 0.55f) + Vec3{0.0f, 0.32f, 0.0f} + fwd * 0.22f, 0.04f, 0.025f, 6, antler, MAT_ORNAMENT_BRASS, em_hit, -2.0f);
            }
            // Festive red collar bell!
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.40f, 0.0f} + fwd * 0.72f, {0.11f, 0.11f, 0.11f}, 7, 5, {1.0f, 0.84f, 0.20f}, MAT_ORNAMENT_BRASS, 2.2f, -2.0f);
            add_toy_eyes(verts, indices, head + fwd * 0.24f + Vec3{0.0f, 0.08f, 0.0f}, fwd, right, 0.14f, 0.068f, is_ally);
            break;
        }
        case CastKind::Pterodactyl: {
            // L2 BOSS: Giant Majestic Friendly Toy-Story Pterodactyl (6.2m wingspan!)
            Vec3 body_c = is_ally ? Vec3{1.0f, 0.82f, 0.22f} : Vec3{0.12f, 0.68f, 0.78f};
            Vec3 wing_c = is_ally ? Vec3{1.0f, 0.94f, 0.50f} : Vec3{0.92f, 0.22f, 0.34f};
            Vec3 crest  = {1.0f, 0.78f, 0.18f};
            f32 flap = std::sin(anim_phase * 2.8f) * 1.15f;
            // Torso + elongated aerodynamic head crest + golden beak!
            mesh_add_sphere(verts, indices, p, {0.85f, 0.68f, 1.55f}, 12, 8, body_c, MAT_TOY_ENAMEL, em_hit + (is_ally ? 0.6f : 0.1f), -2.0f);
            Vec3 head = p + fwd * 1.65f + Vec3{0.0f, 0.45f, 0.0f};
            mesh_add_sphere(verts, indices, head, {0.52f, 0.48f, 0.68f}, 10, 7, body_c, MAT_TOY_ENAMEL, em_hit, -2.0f);
            mesh_add_cylinder(verts, indices, head + fwd * 0.45f, head + fwd * 1.75f - Vec3{0.0f, 0.15f, 0.0f}, 0.28f, 0.04f, 9, crest, MAT_TOY_ENAMEL, em_hit + (ai_state == EnemyAiState::Windup ? 4.5f : 0.3f), -2.0f);
            mesh_add_cylinder(verts, indices, head - fwd * 0.20f + Vec3{0.0f, 0.22f, 0.0f}, head - fwd * 1.45f + Vec3{0.0f, 0.75f, 0.0f}, 0.26f, 0.04f, 8, wing_c, MAT_TOY_ENAMEL, em_hit + 0.4f, -2.0f);
            // Sweeping Giant Articulated Wings!
            for (f32 s : {-1.0f, 1.0f}) {
                Vec3 w1 = p + right * (s * 1.85f) + Vec3{0.0f, flap * 0.45f, 0.0f};
                Vec3 w2 = p + right * (s * 3.35f) + Vec3{0.0f, flap, -0.25f};
                mesh_add_oriented_box(verts, indices, w1, right, {0, 1, 0}, -fwd, {1.15f, 0.10f, 0.78f}, wing_c, MAT_TOY_ENAMEL, em_hit + 0.2f, -2.0f);
                mesh_add_oriented_box(verts, indices, w2, right, {0, 1, 0}, -fwd, {0.95f, 0.08f, 0.56f}, body_c, MAT_TOY_ENAMEL, em_hit + 0.2f, -2.0f);
            }
            add_toy_eyes(verts, indices, head + fwd * 0.52f + Vec3{0.0f, 0.14f, 0.0f}, fwd, right, 0.28f, 0.14f, is_ally);
            break;
        }
        case CastKind::SantaBoss: {
            // L10 FINAL BOSS: Towering 3.4m Toy-Story Santa Claus (+ Gleaming Golden Hover-Sleigh in Phase 3!)
            Vec3 red{0.92f, 0.07f, 0.14f}, trim{0.99f, 0.99f, 1.0f}, gold{1.0f, 0.82f, 0.20f}, skin{0.99f, 0.80f, 0.66f};
            Vec3 blk{0.06f, 0.06f, 0.08f};
            // Jolly plump crimson velvet torso + black boots + white fur trim + gold belt buckle!
            mesh_add_cylinder(verts, indices, p - Vec3{0.0f, 0.85f, 0.0f}, p + Vec3{0.0f, 1.15f, 0.0f}, 1.15f, 0.88f, 14, red, MAT_VELVET_WOOL, em_hit, -1.0f);
            mesh_add_cylinder(verts, indices, p - Vec3{0.0f, 0.90f, 0.0f}, p - Vec3{0.0f, 0.62f, 0.0f}, 1.22f, 1.18f, 14, trim, MAT_POWDER_SNOW, em_hit, -1.0f);
            mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.00f, 0.0f}, p + Vec3{0.0f, 0.26f, 0.0f}, 1.08f, 1.06f, 14, blk, MAT_TOY_ENAMEL, em_hit, -2.0f);
            mesh_add_oriented_box(verts, indices, p + Vec3{0.0f, 0.13f, 0.0f} + fwd * 1.06f, right, {0, 1, 0}, -fwd, {0.26f, 0.22f, 0.08f}, gold, MAT_ORNAMENT_BRASS, 2.2f + em_hit, -2.0f);
            // Head, fluffy snow-white beard, mustache & Santa hat with glowing gold pom-pom!
            Vec3 head = p + Vec3{0.0f, 1.65f, 0.0f};
            mesh_add_sphere(verts, indices, head, {0.62f, 0.60f, 0.58f}, 12, 8, skin, MAT_ICING_CREAM, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, head - Vec3{0.0f, 0.42f, 0.0f} + fwd * 0.34f, {0.58f, 0.55f, 0.44f}, 11, 7, trim, MAT_POWDER_SNOW, em_hit, -1.0f);
            mesh_add_cylinder(verts, indices, head + Vec3{0.0f, 0.38f, 0.0f}, head + Vec3{0.0f, 0.62f, 0.0f}, 0.68f, 0.64f, 14, trim, MAT_POWDER_SNOW, em_hit, -1.0f);
            mesh_add_cylinder(verts, indices, head + Vec3{0.0f, 0.58f, 0.0f}, head + Vec3{0.0f, 1.48f, 0.0f} - fwd * 0.25f, 0.58f, 0.08f, 12, red, MAT_VELVET_WOOL, em_hit, -1.0f);
            mesh_add_sphere(verts, indices, head + Vec3{0.0f, 1.52f, 0.0f} - fwd * 0.28f, {0.18f, 0.18f, 0.18f}, 8, 6, trim, MAT_POWDER_SNOW, 1.8f + em_hit, -1.0f);
            add_toy_eyes(verts, indices, head + Vec3{0.0f, 0.10f, 0.0f} + fwd * 0.52f, fwd, right, 0.22f, 0.11f, is_ally);
            // Phase 3: Gleaming 3D Golden Hover-Sleigh beneath Santa!
            if (boss_phase >= 3u) {
                Vec3 sl = p - Vec3{0.0f, 1.15f, 0.0f};
                mesh_add_oriented_box(verts, indices, sl, right, {0, 1, 0}, -fwd, {1.55f, 0.42f, 2.15f}, red, MAT_TOY_ENAMEL, 0.8f, -2.0f);
                mesh_add_oriented_box(verts, indices, sl - Vec3{0.0f, 0.42f, 0.0f} - right * 1.35f, right, {0, 1, 0}, -fwd, {0.12f, 0.14f, 2.55f}, gold, MAT_ORNAMENT_BRASS, 3.6f, -2.0f);
                mesh_add_oriented_box(verts, indices, sl - Vec3{0.0f, 0.42f, 0.0f} + right * 1.35f, right, {0, 1, 0}, -fwd, {0.12f, 0.14f, 2.55f}, gold, MAT_ORNAMENT_BRASS, 3.6f, -2.0f);
            }
            if (ai_state == EnemyAiState::Windup && !is_ally) {
                mesh_add_sphere(verts, indices, head + Vec3{0.0f, 0.85f, 0.0f} + fwd * 0.65f, {0.48f, 0.48f, 0.48f}, 9, 6, gold, MAT_ORNAMENT_BRASS, 6.5f, -2.0f);
            }
            break;
        }
    }
}

void sculpt_projectile(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    ProjectileKind kind,
    const Vec3& pos,
    f32 sim_time) {
    f32 s = sim_time * 6.0f;
    Vec3 r{std::cos(s), 0.0f, -std::sin(s)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b{-std::sin(s), 0.0f, -std::cos(s)};
    switch (kind) {
        case ProjectileKind::Snowball:
            mesh_add_sphere(verts, indices, pos, {0.26f, 0.26f, 0.26f}, 8, 6, {0.65f, 0.96f, 1.0f}, MAT_ICING_CREAM, 3.2f, -2.0f);
            break;
        case ProjectileKind::SnowBoulder:
            mesh_add_sphere(verts, indices, pos, {0.56f, 0.56f, 0.56f}, 9, 6, {0.82f, 0.96f, 1.0f}, MAT_POWDER_SNOW, 2.4f, -1.0f);
            mesh_add_torus_ring(verts, indices, pos, r, u, 0.62f, 0.06f, 12, 4, {0.28f, 0.90f, 1.0f}, MAT_ORNAMENT_BRASS, 4.2f);
            break;
        case ProjectileKind::IceDart:
            mesh_add_sphere(verts, indices, pos, {0.32f, 0.22f, 0.52f}, 8, 5, {0.25f, 0.92f, 1.0f}, MAT_ORNAMENT_BRASS, 5.2f, -2.0f);
            break;
        case ProjectileKind::GiftBomb:
            mesh_add_oriented_box(verts, indices, pos, r, u, b, {0.38f, 0.38f, 0.38f}, {1.0f, 0.14f, 0.24f}, MAT_TOY_ENAMEL, 3.0f, -2.0f);
            mesh_add_torus_ring(verts, indices, pos, r, u, 0.52f, 0.06f, 12, 4, {1.0f, 0.84f, 0.18f}, MAT_ORNAMENT_BRASS, 4.8f);
            break;
        case ProjectileKind::PeppermintWave:
            mesh_add_sphere(verts, indices, pos, {0.48f, 0.24f, 0.48f}, 9, 5, {1.0f, 0.12f, 0.28f}, MAT_TOY_ENAMEL, 4.6f, -2.0f);
            break;
        case ProjectileKind::AllySparkle:
            mesh_add_sphere(verts, indices, pos, {0.22f, 0.22f, 0.22f}, 7, 5, {1.0f, 0.86f, 0.20f}, MAT_ORNAMENT_BRASS, 6.2f, -2.0f);
            break;
        case ProjectileKind::ConfettiGrenade: {
            // Tumbling Festive Glitter-Confetti Grenade with golden belly-band & sizzling rainbow spark fuse!
            f32 pulse = 2.6f + 2.2f * std::sin(sim_time * 22.0f);
            mesh_add_sphere(verts, indices, pos, {0.30f, 0.30f, 0.30f}, 9, 6, {0.98f, 0.16f, 0.72f}, MAT_TOY_ENAMEL, 1.4f, -2.0f);
            mesh_add_torus_ring(verts, indices, pos, r, u, 0.32f, 0.055f, 12, 4, {1.0f, 0.84f, 0.18f}, MAT_ORNAMENT_BRASS, 3.8f);
            mesh_add_sphere(verts, indices, pos + u * 0.32f, {0.11f, 0.11f, 0.11f}, 6, 4, {0.22f, 0.96f, 1.0f}, MAT_ORNAMENT_BRASS, pulse, -2.0f);
            break;
        }
    }
}

void sculpt_weapon_viewmodel(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    WeaponSlot slot,
    const Vec3& cam_pos,
    const Quat& cam_rot,
    f32 sim_time,
    f32 recoil,
    bool draw_gun) {
    Vec3 cam_r = cam_rot.right();
    Vec3 cam_u = cam_rot.up();
    Vec3 cam_f = cam_rot.forward();
    Vec3 cam_b = -cam_f;

    f32 kick_back = recoil * 0.11f;
    f32 kick_up   = recoil * 0.030f;
    f32 sway_x    = std::sin(sim_time * 2.6f) * 0.008f;
    f32 sway_y    = std::cos(sim_time * 5.2f) * 0.004f;
    Vec3 base     = cam_pos + cam_r * (0.31f + sway_x) + cam_u * (-0.24f + sway_y + kick_up) + cam_f * (0.58f - kick_back);

    if (draw_gun) switch (slot) {
        case WeaponSlot::ChristmasFlute: {
            // Gleaming gold & silver concert Christmas Flute with tone keys & glowing musical ring!
            Vec3 p0 = base - cam_f * 0.22f - cam_r * 0.04f;
            Vec3 p1 = base + cam_f * 0.32f + cam_r * 0.02f;
            mesh_add_cylinder(verts, indices, p0, p1, 0.026f, 0.022f, 12, {0.98f, 0.84f, 0.38f}, MAT_ORNAMENT_BRASS, 0.10f);
            for (int k = 0; k < 4; ++k) {
                f32 t = 0.25f + static_cast<f32>(k) * 0.16f;
                Vec3 kp = lerp(p0, p1, t) + cam_u * 0.028f;
                mesh_add_sphere(verts, indices, kp, {0.015f, 0.010f, 0.015f}, 6, 4, {0.95f, 0.98f, 1.0f}, MAT_ORNAMENT_BRASS, recoil * 1.5f);
            }
            if (recoil > 0.1f) {
                mesh_add_torus_ring(verts, indices, p1 + cam_f * 0.04f, cam_r, cam_u, 0.06f * (1.2f - recoil * 0.4f), 0.012f, 12, 5, {1.0f, 0.86f, 0.25f}, MAT_ORNAMENT_BRASS, 3.8f);
            }
            break;
        }
        case WeaponSlot::CandyThrower: {
            // Glazed Candy-Cane twin-rail launcher with brass collar & peppermint hopper!
            Vec3 p0 = base - cam_f * 0.24f;
            Vec3 p1 = base + cam_f * 0.28f;
            mesh_add_cylinder(verts, indices, p0, p1, 0.054f, 0.048f, 12, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);
            mesh_add_cylinder(verts, indices, base + cam_f * 0.04f, base + cam_f * 0.12f, 0.064f, 0.064f, 12, {0.98f, 0.76f, 0.22f}, MAT_ORNAMENT_BRASS);
            // Top candy hopper sphere
            mesh_add_sphere(verts, indices, base + cam_u * 0.085f - cam_f * 0.04f, {0.062f, 0.055f, 0.072f}, 9, 7, {0.95f, 0.10f, 0.26f}, MAT_CANDY_CANE, 0.25f);
            if (recoil > 0.3f) {
                mesh_add_sphere(verts, indices, p1 + cam_f * 0.05f, {0.065f * recoil, 0.065f * recoil, 0.065f * recoil}, 8, 6, {1.0f, 0.22f, 0.35f}, MAT_TOY_ENAMEL, 4.0f);
            }
            break;
        }
        case WeaponSlot::PartyPopper: {
            // Wide flared festive Party Popper cannon with velvet body & golden confetti rim!
            Vec3 p0 = base - cam_f * 0.22f;
            Vec3 p1 = base + cam_f * 0.26f;
            mesh_add_cylinder(verts, indices, p0, p1, 0.042f, 0.098f, 14, {0.86f, 0.10f, 0.36f}, MAT_VELVET_WOOL);
            mesh_add_torus_ring(verts, indices, p1, cam_r, cam_u, 0.098f, 0.016f, 14, 6, {1.0f, 0.80f, 0.18f}, MAT_ORNAMENT_BRASS, 0.4f);
            if (recoil > 0.2f) {
                mesh_add_sphere(verts, indices, p1 + cam_f * 0.08f, {0.11f * recoil, 0.11f * recoil, 0.08f * recoil}, 8, 6, {1.0f, 0.55f, 0.12f}, MAT_TOY_ENAMEL, 5.0f);
            }
            break;
        }
        case WeaponSlot::ConfettiGrenadeLauncher: {
            // Chunky Revolving 6-Chamber Confetti Grenade Launcher with golden drum & wide festive mortar barrel!
            Vec3 p0 = base - cam_f * 0.24f;
            Vec3 p1 = base + cam_f * 0.30f;
            mesh_add_cylinder(verts, indices, p0, p1, 0.068f, 0.076f, 12, {0.14f, 0.44f, 0.94f}, MAT_TOY_ENAMEL, 0.2f);
            mesh_add_torus_ring(verts, indices, p1, cam_r, cam_u, 0.080f, 0.016f, 14, 5, {1.0f, 0.82f, 0.18f}, MAT_ORNAMENT_BRASS, 0.9f);
            Vec3 drum_c = base - cam_u * 0.045f - cam_f * 0.05f;
            mesh_add_cylinder(verts, indices, drum_c - cam_f * 0.08f, drum_c + cam_f * 0.08f, 0.098f, 0.098f, 12, {1.0f, 0.78f, 0.20f}, MAT_ORNAMENT_BRASS, 0.35f);
            mesh_add_torus_ring(verts, indices, base + cam_u * 0.09f + cam_f * 0.12f, cam_r, cam_u, 0.038f, 0.008f, 10, 4, {1.0f, 0.24f, 0.82f}, MAT_ORNAMENT_BRASS, 2.8f);
            if (recoil > 0.2f) {
                mesh_add_sphere(verts, indices, p1 + cam_f * 0.07f, {0.12f * recoil, 0.12f * recoil, 0.10f * recoil}, 8, 6, {1.0f, 0.32f, 0.86f}, MAT_TOY_ENAMEL, 5.2f);
            }
            break;
        }
        case WeaponSlot::WhippedCreamLauncher: {
            // Heavy BFG-tier Pressurized Whipped Cream Cannon: chrome canister + frosty icing nozzle!
            Vec3 p0 = base - cam_f * 0.26f;
            Vec3 p1 = base + cam_f * 0.30f;
            mesh_add_cylinder(verts, indices, p0, base + cam_f * 0.12f, 0.075f, 0.075f, 14, {0.90f, 0.94f, 0.98f}, MAT_ORNAMENT_BRASS);
            mesh_add_cylinder(verts, indices, base + cam_f * 0.10f, p1, 0.052f, 0.036f, 12, {0.98f, 0.14f, 0.22f}, MAT_TOY_ENAMEL);
            // Creamy glowing whipped-cream dome tank on top!
            mesh_add_sphere(verts, indices, base + cam_u * 0.095f - cam_f * 0.06f, {0.078f, 0.072f, 0.12f}, 10, 7, {1.0f, 0.98f, 0.94f}, MAT_ICING_CREAM, 0.5f + recoil * 1.5f);
            if (recoil > 0.2f) {
                mesh_add_sphere(verts, indices, p1 + cam_f * 0.06f, {0.12f * recoil, 0.12f * recoil, 0.12f * recoil}, 9, 6, {1.0f, 0.96f, 0.88f}, MAT_ICING_CREAM, 3.8f);
            }
            break;
        }
    }

    // Crisp high-contrast peppermint-crimson crosshair with dark outline (always pops on snow/ice!).
    Vec3 ret = cam_pos + cam_f * 1.35f;
    mesh_add_oriented_box(verts, indices, ret + cam_f * 0.004f, cam_r, cam_u, cam_b, {0.030f, 0.0065f, 0.002f}, {0.06f, 0.01f, 0.03f}, MAT_TOY_ENAMEL, 0.0f);
    mesh_add_oriented_box(verts, indices, ret + cam_f * 0.004f, cam_r, cam_u, cam_b, {0.0065f, 0.030f, 0.002f}, {0.06f, 0.01f, 0.03f}, MAT_TOY_ENAMEL, 0.0f);
    mesh_add_oriented_box(verts, indices, ret, cam_r, cam_u, cam_b, {0.026f, 0.0038f, 0.002f}, {1.0f, 0.04f, 0.22f}, MAT_TOY_ENAMEL, 1.4f);
    mesh_add_oriented_box(verts, indices, ret, cam_r, cam_u, cam_b, {0.0038f, 0.026f, 0.002f}, {1.0f, 0.04f, 0.22f}, MAT_TOY_ENAMEL, 1.4f);
}

// ==================== ICONIC TOY-STORY CHRISTMASLAND PROPS ====================

void prop_add_gingerbread_house(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 width,
    f32 depth,
    f32 wall_h,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b{std::sin(yaw_rad), 0.0f, std::cos(yaw_rad)};  // Front face points along +b

    const Vec3 col_cookie  = {0.62f, 0.31f, 0.13f};
    const Vec3 col_icing   = {0.98f, 0.96f, 0.95f};
    const Vec3 col_roof    = {0.92f, 0.96f, 1.00f};
    const Vec3 col_window  = {1.00f, 0.78f, 0.28f};
    const Vec3 col_ribbon  = {0.92f, 0.08f, 0.16f};
    const Vec3 col_door    = {0.42f, 0.16f, 0.08f};
    const Vec3 col_bulbs[4] = {
        {1.00f, 0.78f, 0.22f},  // Warm Gold
        {1.00f, 0.12f, 0.20f},  // Ruby Red
        {0.15f, 0.95f, 0.38f},  // Emerald Green
        {0.18f, 0.88f, 1.00f},  // Polar Cyan
    };

    f32 hw = width * 0.5f;
    f32 hd = depth * 0.5f;

    // 1. Cozy baked gingerbread cottage walls + thick piped royal-icing corner trims!
    mesh_add_oriented_box(verts, indices, base_center + u * (wall_h * 0.5f), r, u, b, {hw, wall_h * 0.5f, hd}, col_cookie, MAT_GINGERBREAD);
    for (f32 sx : {-1.0f, 1.0f}) {
        for (f32 sz : {-1.0f, 1.0f}) {
            Vec3 cp = base_center + r * (sx * hw) + b * (sz * hd);
            mesh_add_cylinder(verts, indices, cp, cp + u * wall_h, 0.26f, 0.26f, 8, col_icing, MAT_ICING_CREAM);
        }
    }

    // 2. Pitched snowy gingerbread roof (two sloped thick frosting slabs + crimson ridge ribbon + chimney!).
    f32 ridge_h = wall_h + width * 0.42f;
    f32 slope_ang = std::atan2(width * 0.42f, hw + 0.55f);
    f32 slope_len = std::sqrt((hw + 0.55f) * (hw + 0.55f) + (width * 0.42f) * (width * 0.42f));
    for (f32 side : {-1.0f, 1.0f}) {
        f32 ang = -side * slope_ang;
        Vec3 sr = r * std::cos(ang) + u * std::sin(ang);
        Vec3 su = -r * std::sin(ang) + u * std::cos(ang);
        Vec3 roof_c = base_center + r * (side * (hw + 0.55f) * 0.5f) + u * ((wall_h + ridge_h) * 0.5f + 0.16f);
        mesh_add_oriented_box(verts, indices, roof_c, sr, su, b, {slope_len * 0.52f, 0.28f, hd + 0.55f}, col_roof, MAT_ICING_CREAM);
    }
    // Gable triangles filled cleanly with cookie wall + bright peppermint ridge beam!
    mesh_add_oriented_box(verts, indices, base_center + u * (wall_h + width * 0.16f), r, u, b, {hw * 0.62f, width * 0.17f, hd * 0.96f}, col_cookie, MAT_GINGERBREAD);
    mesh_add_oriented_box(verts, indices, base_center + u * (ridge_h + 0.25f), r, u, b, {0.22f, 0.22f, hd + 0.62f}, col_ribbon, MAT_CANDY_CANE);

    // Brick-cookie chimney + fluffy puff of glowing icing smoke!
    Vec3 chim_p = base_center + r * (hw * 0.48f) - b * (hd * 0.35f) + u * (wall_h + width * 0.25f);
    mesh_add_oriented_box(verts, indices, chim_p, r, u, b, {0.48f, 1.25f, 0.48f}, col_cookie, MAT_GINGERBREAD);
    mesh_add_oriented_box(verts, indices, chim_p + u * 1.32f, r, u, b, {0.58f, 0.18f, 0.58f}, col_icing, MAT_ICING_CREAM);

    // 3. Cozy wooden front door with golden wreath + glowing warm multi-pane windows on all 4 sides!
    Vec3 door_c = base_center + b * (hd + 0.06f) + u * 1.15f;
    mesh_add_oriented_box(verts, indices, door_c, r, u, b, {0.72f, 1.15f, 0.12f}, col_door, MAT_GINGERBREAD);
    mesh_add_torus_ring(verts, indices, door_c + b * 0.15f + u * 0.25f, r, u, 0.34f, 0.09f, 12, 5, {0.10f, 0.58f, 0.22f}, MAT_VELVET_WOOL);
    mesh_add_sphere(verts, indices, door_c + b * 0.20f + u * 0.56f, {0.14f, 0.10f, 0.08f}, 6, 4, col_ribbon, MAT_VELVET_WOOL, 0.4f);

    // Glowing warm golden cottage windows with crimson shutters!
    auto add_window = [&](const Vec3& wc, const Vec3& wr, const Vec3& wb) {
        mesh_add_oriented_box(verts, indices, wc, wr, u, wb, {0.68f, 0.68f, 0.10f}, col_icing, MAT_ICING_CREAM);
        mesh_add_oriented_box(verts, indices, wc + wb * 0.05f, wr, u, wb, {0.54f, 0.54f, 0.08f}, col_window, MAT_TOY_ENAMEL, 5.2f);
        // Dark crisp window cross-mullions + cheerful red velvet shutters
        mesh_add_oriented_box(verts, indices, wc + wb * 0.11f, wr, u, wb, {0.54f, 0.05f, 0.04f}, col_door, MAT_GINGERBREAD);
        mesh_add_oriented_box(verts, indices, wc + wb * 0.11f, wr, u, wb, {0.05f, 0.54f, 0.04f}, col_door, MAT_GINGERBREAD);
        mesh_add_oriented_box(verts, indices, wc - wr * 0.86f + wb * 0.04f, wr, u, wb, {0.20f, 0.68f, 0.08f}, col_ribbon, MAT_VELVET_WOOL);
        mesh_add_oriented_box(verts, indices, wc + wr * 0.86f + wb * 0.04f, wr, u, wb, {0.20f, 0.68f, 0.08f}, col_ribbon, MAT_VELVET_WOOL);
    };
    f32 wy = wall_h * 0.55f;
    if (width >= 5.0f) {
        add_window(base_center + b * (hd + 0.05f) - r * (hw * 0.56f) + u * wy, r, b);
        add_window(base_center + b * (hd + 0.05f) + r * (hw * 0.56f) + u * wy, r, b);
    }
    add_window(base_center - b * (hd + 0.05f) + u * wy, -r, -b);
    add_window(base_center + r * (hw + 0.05f) + u * wy, -b, r);
    add_window(base_center - r * (hw + 0.05f) + u * wy,  b, -r);

    // 4. Colorful twinkling fairy-light bulbs & gumdrops lining the eaves!
    for (int i = -3; i <= 3; ++i) {
        f32 t = static_cast<f32>(i) / 3.0f;
        Vec3 c = col_bulbs[(i + 8) % 4];
        Vec3 p_front = base_center + r * (t * hw) + b * (hd + 0.45f) + u * (wall_h + 0.05f);
        Vec3 p_back  = base_center + r * (t * hw) - b * (hd + 0.45f) + u * (wall_h + 0.05f);
        mesh_add_sphere(verts, indices, p_front, {0.20f, 0.24f, 0.20f}, 7, 5, c, MAT_ORNAMENT_BRASS, 7.5f);
        mesh_add_sphere(verts, indices, p_back,  {0.20f, 0.24f, 0.20f}, 7, 5, c, MAT_ORNAMENT_BRASS, 7.5f);
    }
}

void prop_add_snow_igloo(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 radius,
    f32 door_yaw_rad) {
    Vec3 r{std::cos(door_yaw_rad), 0.0f, -std::sin(door_yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b{std::sin(door_yaw_rad), 0.0f, std::cos(door_yaw_rad)};

    // Translucent sparkling Glacial Ice & Snow dome!
    mesh_add_sphere(verts, indices, base_center + u * (radius * 0.08f), {radius, radius * 0.88f, radius}, 18, 10, {0.72f, 0.92f, 1.00f}, MAT_GLACIAL_ICE);
    // Frosted snow-cap blanket + festive red-and-gold fairy ring around dome!
    mesh_add_sphere(verts, indices, base_center + u * (radius * 0.72f), {radius * 0.62f, radius * 0.28f, radius * 0.62f}, 14, 6, {0.96f, 0.98f, 1.00f}, MAT_POWDER_SNOW);

    // Classic arched igloo entry tunnel + cozy warm glowing golden doorway interior!
    Vec3 tun_c = base_center + b * (radius * 0.92f) + u * (radius * 0.30f);
    mesh_add_oriented_box(verts, indices, tun_c, r, u, b, {radius * 0.36f, radius * 0.32f, radius * 0.38f}, {0.76f, 0.93f, 1.00f}, MAT_GLACIAL_ICE);
    mesh_add_sphere(verts, indices, tun_c + u * (radius * 0.24f), {radius * 0.37f, radius * 0.22f, radius * 0.40f}, 10, 6, {0.95f, 0.98f, 1.00f}, MAT_POWDER_SNOW);
    // Warm cozy golden firelight glowing inside the igloo doorway!
    mesh_add_oriented_box(verts, indices, tun_c + b * (radius * 0.36f) - u * (radius * 0.04f), r, u, b, {radius * 0.24f, radius * 0.24f, 0.06f}, {1.00f, 0.72f, 0.24f}, MAT_TOY_ENAMEL, 6.0f);

    // Cheerful festive red ribbon garland & glowing bulbs draped around the igloo!
    mesh_add_torus_ring(verts, indices, base_center + u * (radius * 0.46f), {1, 0, 0}, {0, 0, 1}, radius * 0.89f, 0.09f, 18, 5, {0.92f, 0.08f, 0.16f}, MAT_VELVET_WOOL);
    for (int i = 0; i < 8; ++i) {
        f32 a = static_cast<f32>(i) * (kTwoPi / 8.0f);
        Vec3 bp = base_center + Vec3{std::cos(a) * radius * 0.91f, radius * 0.48f, std::sin(a) * radius * 0.91f};
        Vec3 bc = (i % 2 == 0) ? Vec3{1.0f, 0.78f, 0.24f} : Vec3{0.25f, 0.94f, 1.0f};
        mesh_add_sphere(verts, indices, bp, {0.18f, 0.18f, 0.18f}, 6, 4, bc, MAT_ORNAMENT_BRASS, 7.5f);
    }
}

void prop_add_giant_candy_cane(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    f32 shaft_r,
    f32 yaw_rad,
    bool with_red_bow) {
    Vec3 fwd{std::sin(yaw_rad), 0.0f, std::cos(yaw_rad)};
    Vec3 right{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};

    f32 straight_h = height * 0.74f;
    f32 hook_r = height * 0.20f;

    // Glossy peppermint straight shaft!
    mesh_add_cylinder(verts, indices, base_center, base_center + u * straight_h, shaft_r, shaft_r * 0.96f, 14, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);

    // Smooth curved J-hook arch (7 cylindrical segments + smooth joint spheres)!
    Vec3 arch_c = base_center + u * straight_h + fwd * hook_r;
    Vec3 prev_p = base_center + u * straight_h;
    constexpr int kSegs = 7;
    for (int s = 1; s <= kSegs; ++s) {
        f32 a = (static_cast<f32>(s) / static_cast<f32>(kSegs)) * kPi * 1.08f;
        Vec3 next_p = arch_c - fwd * (std::cos(a) * hook_r) + u * (std::sin(a) * hook_r);
        mesh_add_cylinder(verts, indices, prev_p, next_p, shaft_r * 0.95f, shaft_r * 0.95f, 12, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);
        mesh_add_sphere(verts, indices, next_p, {shaft_r * 0.96f, shaft_r * 0.96f, shaft_r * 0.96f}, 8, 6, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);
        prev_p = next_p;
    }

    // Lush Crimson Velvet Ribbon Bow tied proudly around the candy cane!
    if (with_red_bow) {
        Vec3 bow_p = base_center + u * (straight_h * 0.78f);
        Vec3 red{0.92f, 0.06f, 0.14f};
        Vec3 gold{1.00f, 0.80f, 0.20f};
        mesh_add_torus_ring(verts, indices, bow_p, {1, 0, 0}, {0, 0, 1}, shaft_r * 1.15f, shaft_r * 0.34f, 12, 5, red, MAT_VELVET_WOOL);
        // Fluffy left & right bow loops + central golden knot + streaming ribbon tails!
        mesh_add_sphere(verts, indices, bow_p + fwd * (shaft_r * 1.15f) - right * (shaft_r * 1.25f), {shaft_r * 1.1f, shaft_r * 0.75f, shaft_r * 0.55f}, 8, 6, red, MAT_VELVET_WOOL, 0.25f);
        mesh_add_sphere(verts, indices, bow_p + fwd * (shaft_r * 1.15f) + right * (shaft_r * 1.25f), {shaft_r * 1.1f, shaft_r * 0.75f, shaft_r * 0.55f}, 8, 6, red, MAT_VELVET_WOOL, 0.25f);
        mesh_add_sphere(verts, indices, bow_p + fwd * (shaft_r * 1.22f), {shaft_r * 0.52f, shaft_r * 0.52f, shaft_r * 0.48f}, 8, 6, gold, MAT_ORNAMENT_BRASS, 0.6f);
        mesh_add_oriented_box(verts, indices, bow_p + fwd * (shaft_r * 1.1f) - right * (shaft_r * 0.55f) - u * (shaft_r * 1.6f), right, u, fwd, {shaft_r * 0.35f, shaft_r * 1.35f, shaft_r * 0.12f}, red, MAT_VELVET_WOOL);
        mesh_add_oriented_box(verts, indices, bow_p + fwd * (shaft_r * 1.1f) + right * (shaft_r * 0.55f) - u * (shaft_r * 1.6f), right, u, fwd, {shaft_r * 0.35f, shaft_r * 1.35f, shaft_r * 0.12f}, red, MAT_VELVET_WOOL);
    }
}

void prop_add_wrapped_present(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    const Vec3& size,
    const Vec3& paper_col,
    const Vec3& ribbon_col,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;

    Vec3 h = size * 0.5f;
    Vec3 c = base_center + u * h.y;

    // Glossy festive gift box + protruding lid (oriented at playful Toy-Story yaw!).
    mesh_add_oriented_box(verts, indices, c, r, u, b, h, paper_col, MAT_TOY_ENAMEL);
    mesh_add_oriented_box(verts, indices, base_center + u * (size.y - 0.14f), r, u, b,
                          {h.x + 0.07f, 0.17f, h.z + 0.07f}, paper_col * 1.08f, MAT_TOY_ENAMEL);

    // Bold crossed Velvet/Tartan Christmas Ribbons wrapping all 4 sides & top!
    f32 min_xz = min_val(size.x, size.z);
    f32 rw = min_xz * 0.14f;
    mesh_add_oriented_box(verts, indices, c + u * 0.03f, r, u, b, {rw, h.y + 0.06f, h.z + 0.10f}, ribbon_col, MAT_VELVET_WOOL, 0.22f);
    mesh_add_oriented_box(verts, indices, c + u * 0.03f, r, u, b, {h.x + 0.10f, h.y + 0.06f, rw}, ribbon_col, MAT_VELVET_WOOL, 0.22f);

    // BIG, LUSH, UNMISTAKABLE 3D ARCHED RIBBON BOW ON TOP OF EVERY GIFT BOX!
    // 4 proud upright hollow torus-ring ribbon loops (+2 diagonal inner loops) + ribbon streamers + golden knot!
    Vec3 top = base_center + u * (size.y + 0.09f);
    f32 loop_r = min_xz * 0.24f;
    f32 tube_r = loop_r * 0.26f;

    // 4 primary tall arched loops extending cleanly outward & upward so you see right through every loop!
    Vec3 dirs[4] = { r, -r, f, -f };
    for (int k = 0; k < 4; ++k) {
        Vec3 d = dirs[k];
        Vec3 loop_center = top + d * (loop_r * 0.88f) + u * (loop_r * 0.82f);
        Vec3 loop_u = normalize_or(u * 0.86f + d * 0.50f);
        mesh_add_torus_ring(verts, indices, loop_center, d, loop_u, loop_r * 0.85f, tube_r, 14, 6, ribbon_col, MAT_VELVET_WOOL, 0.30f);
    }
    // 2 diagonal upper fluff loops for lush Toy-Story fullness!
    Vec3 diag1 = normalize_or(r + f);
    Vec3 diag2 = normalize_or(r - f);
    mesh_add_torus_ring(verts, indices, top + diag1 * (loop_r * 0.55f) + u * (loop_r * 1.05f), diag1, u, loop_r * 0.62f, tube_r * 0.88f, 12, 5, ribbon_col * 1.08f, MAT_VELVET_WOOL, 0.32f);
    mesh_add_torus_ring(verts, indices, top - diag1 * (loop_r * 0.55f) + u * (loop_r * 1.05f), diag1, u, loop_r * 0.62f, tube_r * 0.88f, 12, 5, ribbon_col * 1.08f, MAT_VELVET_WOOL, 0.32f);

    // Two playful angled ribbon tail streamers curving cleanly across the lid!
    mesh_add_oriented_box(verts, indices, top + diag2 * (loop_r * 1.15f) + u * (tube_r * 0.55f),
                          diag2, u, diag1, {loop_r * 0.95f, tube_r * 0.42f, rw * 0.65f}, ribbon_col, MAT_VELVET_WOOL, 0.25f);
    mesh_add_oriented_box(verts, indices, top - diag2 * (loop_r * 1.15f) + u * (tube_r * 0.55f),
                          diag2, u, diag1, {loop_r * 0.95f, tube_r * 0.42f, rw * 0.65f}, ribbon_col, MAT_VELVET_WOOL, 0.25f);

    // Gleaming central bow knot tying all loops together!
    mesh_add_sphere(verts, indices, top + u * (loop_r * 0.42f), {loop_r * 0.44f, loop_r * 0.38f, loop_r * 0.44f}, 9, 6, ribbon_col * 1.12f, MAT_VELVET_WOOL, 0.35f);
    mesh_add_sphere(verts, indices, top + u * (loop_r * 0.46f), {loop_r * 0.24f, loop_r * 0.24f, loop_r * 0.24f}, 8, 5, {1.0f, 0.84f, 0.24f}, MAT_ORNAMENT_BRASS, 1.3f);
}

void prop_add_christmas_tree(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    f32 base_radius) {
    Vec3 u{0.0f, 1.0f, 0.0f};
    const Vec3 trunk_col{0.36f, 0.18f, 0.08f};
    const Vec3 pine_col{0.06f, 0.42f, 0.18f};
    const Vec3 orn_cols[4] = {
        {0.96f, 0.10f, 0.18f},  // Glossy Crimson
        {1.00f, 0.80f, 0.20f},  // Brushed Gold
        {0.18f, 0.88f, 1.00f},  // Polar Cyan
        {1.00f, 0.35f, 0.78f},  // Candy Magenta
    };

    // Cozy trunk
    mesh_add_cylinder(verts, indices, base_center, base_center + u * (height * 0.22f), base_radius * 0.22f, base_radius * 0.18f, 8, trunk_col, MAT_GINGERBREAD);

    // 4 lush tiered evergreen pine boughs draped in snow & ornaments!
    constexpr int kTiers = 4;
    for (int t = 0; t < kTiers; ++t) {
        f32 f0 = 0.16f + static_cast<f32>(t) * 0.20f;
        f32 f1 = f0 + 0.30f;
        f32 r0 = base_radius * (1.0f - static_cast<f32>(t) * 0.21f);
        f32 r1 = (t == kTiers - 1) ? 0.06f : (r0 * 0.24f);
        mesh_add_cylinder(verts, indices, base_center + u * (height * f0), base_center + u * (height * f1), r0, r1, 12, pine_col, MAT_VELVET_WOOL);

        // Ring of festive fairy lights & glossy mirror ornaments on each tier!
        int orn_count = 6 - t;
        for (int k = 0; k < orn_count; ++k) {
            f32 ang = static_cast<f32>(k) * (kTwoPi / static_cast<f32>(orn_count)) + static_cast<f32>(t) * 0.6f;
            Vec3 op = base_center + Vec3{std::cos(ang) * (r0 * 0.92f), height * (f0 + 0.04f), std::sin(ang) * (r0 * 0.92f)};
            bool is_bulb = (k % 2 == 0);
            mesh_add_sphere(verts, indices, op, {0.20f, 0.20f, 0.20f}, 7, 5, orn_cols[(k + t) % 4], MAT_ORNAMENT_BRASS, is_bulb ? 6.0f : 0.6f);
        }
    }

    // Blazing HDR Golden Christmas Star crowning the treetop!
    Vec3 top = base_center + u * (height * 1.03f);
    mesh_add_sphere(verts, indices, top, {0.42f, 0.42f, 0.42f}, 10, 6, {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 9.5f);
    mesh_add_torus_ring(verts, indices, top, {1, 0, 0}, {0, 1, 0}, 0.62f, 0.09f, 12, 5, {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 7.5f);
}

void mesh_add_subdivided_snow_floor(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    f32 half_x,
    f32 half_z,
    f32 y_level,
    int segs_x,
    int segs_z,
    const Vec3& color) {
    u32 base = static_cast<u32>(verts.size());
    for (int iz = 0; iz <= segs_z; ++iz) {
        f32 fz = static_cast<f32>(iz) / static_cast<f32>(segs_z);
        f32 z = -half_z + fz * (2.0f * half_z);
        for (int ix = 0; ix <= segs_x; ++ix) {
            f32 fx = static_cast<f32>(ix) / static_cast<f32>(segs_x);
            f32 x = -half_x + fx * (2.0f * half_x);
            // Subtle normal undulation for wind-sculpted snow drifts while keeping collision plane exact!
            f32 nx = std::sin(x * 0.22f + z * 0.14f) * 0.06f;
            f32 nz = std::cos(z * 0.20f - x * 0.11f) * 0.06f;
            Vec3 n = normalize_or(Vec3{nx, 1.0f, nz}, Vec3{0.0f, 1.0f, 0.0f});
            verts.push_back({x, y_level, z, static_cast<f32>(MAT_POWDER_SNOW), n.x, n.y, n.z, 0.0f, color.x, color.y, color.z, 0.0f});
        }
    }
    int stride = segs_x + 1;
    for (int iz = 0; iz < segs_z; ++iz) {
        for (int ix = 0; ix < segs_x; ++ix) {
            u32 a = base + static_cast<u32>(iz * stride + ix);
            u32 b = a + 1u;
            u32 c = a + static_cast<u32>(stride);
            u32 d = c + 1u;
            // CCW winding viewed from +Y above: (a, c, d), (a, d, b)
            indices.push_back(a); indices.push_back(c); indices.push_back(d);
            indices.push_back(a); indices.push_back(d); indices.push_back(b);
        }
    }
}

void prop_add_snowman(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 scale,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    const Vec3 snow{0.96f, 0.98f, 1.00f};
    const Vec3 coal{0.06f, 0.06f, 0.08f};
    const Vec3 scarf{0.94f, 0.06f, 0.14f};

    // 3 plump smooth Gouraud snowballs!
    mesh_add_sphere(verts, indices, base_center + u * (0.68f * scale), {0.78f * scale, 0.72f * scale, 0.78f * scale}, 10, 7, snow, MAT_POWDER_SNOW, 0.0f, -1.0f);
    mesh_add_sphere(verts, indices, base_center + u * (1.62f * scale), {0.58f * scale, 0.54f * scale, 0.58f * scale}, 10, 7, snow, MAT_POWDER_SNOW, 0.0f, -1.0f);
    mesh_add_sphere(verts, indices, base_center + u * (2.36f * scale), {0.42f * scale, 0.40f * scale, 0.42f * scale}, 9, 6, snow, MAT_POWDER_SNOW, 0.0f, -1.0f);

    // Plush crimson velvet scarf + dangling scarf tail!
    mesh_add_torus_ring(verts, indices, base_center + u * (2.02f * scale), r, f, 0.42f * scale, 0.11f * scale, 12, 5, scarf, MAT_VELVET_WOOL, 0.15f);
    mesh_add_oriented_box(verts, indices, base_center + u * (1.66f * scale) + f * (0.50f * scale) + r * (0.18f * scale),
                          r, u, -f, {0.10f * scale, 0.34f * scale, 0.06f * scale}, scarf, MAT_VELVET_WOOL, 0.15f, -1.0f);

    // Bright orange carrot nose, glossy coal eyes & 3 belly buttons!
    Vec3 nose_p = base_center + u * (2.36f * scale) + f * (0.36f * scale);
    mesh_add_cylinder(verts, indices, nose_p, nose_p + f * (0.44f * scale) - u * (0.04f * scale), 0.09f * scale, 0.015f * scale, 7, {1.00f, 0.44f, 0.05f}, MAT_TOY_ENAMEL, 0.0f, -2.0f);
    mesh_add_sphere(verts, indices, base_center + u * (2.48f * scale) + f * (0.36f * scale) - r * (0.14f * scale), Vec3{0.06f, 0.06f, 0.06f} * scale, 6, 4, coal, MAT_TOY_ENAMEL, 0.0f, -2.0f);
    mesh_add_sphere(verts, indices, base_center + u * (2.48f * scale) + f * (0.36f * scale) + r * (0.14f * scale), Vec3{0.06f, 0.06f, 0.06f} * scale, 6, 4, coal, MAT_TOY_ENAMEL, 0.0f, -2.0f);
    for (int k = 0; k < 3; ++k) {
        f32 by = (1.34f + static_cast<f32>(k) * 0.24f) * scale;
        mesh_add_sphere(verts, indices, base_center + u * by + f * (0.55f * scale), Vec3{0.065f, 0.065f, 0.065f} * scale, 6, 4, coal, MAT_TOY_ENAMEL, 0.0f, -2.0f);
    }

    // Playful gingerbread-twig arms waving hello!
    Vec3 l_sh = base_center + u * (1.72f * scale) - r * (0.52f * scale);
    Vec3 r_sh = base_center + u * (1.72f * scale) + r * (0.52f * scale);
    mesh_add_cylinder(verts, indices, l_sh, l_sh - r * (0.68f * scale) + u * (0.42f * scale), 0.05f * scale, 0.03f * scale, 6, {0.42f, 0.20f, 0.09f}, MAT_GINGERBREAD);
    mesh_add_cylinder(verts, indices, r_sh, r_sh + r * (0.68f * scale) + u * (0.42f * scale), 0.05f * scale, 0.03f * scale, 6, {0.42f, 0.20f, 0.09f}, MAT_GINGERBREAD);

    // Classic jaunty top hat with crimson ribbon band!
    Vec3 hat_b = base_center + u * (2.72f * scale);
    mesh_add_cylinder(verts, indices, hat_b, hat_b + u * (0.09f * scale), 0.56f * scale, 0.56f * scale, 10, coal, MAT_VELVET_WOOL);
    mesh_add_cylinder(verts, indices, hat_b + u * (0.08f * scale), hat_b + u * (0.24f * scale), 0.37f * scale, 0.37f * scale, 10, scarf, MAT_VELVET_WOOL, 0.15f);
    mesh_add_cylinder(verts, indices, hat_b + u * (0.22f * scale), hat_b + u * (0.76f * scale), 0.35f * scale, 0.40f * scale, 10, coal, MAT_VELVET_WOOL);
}

void prop_add_toy_nutcracker(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 scale,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;

    const Vec3 black{0.07f, 0.08f, 0.10f};
    const Vec3 royal_blue{0.12f, 0.28f, 0.78f};
    const Vec3 red_coat{0.92f, 0.08f, 0.14f};
    const Vec3 gold{1.00f, 0.80f, 0.22f};
    const Vec3 peach{0.98f, 0.80f, 0.66f};

    // Painted wooden pedestal + shiny black boots & blue trousers!
    mesh_add_cylinder(verts, indices, base_center, base_center + u * (0.16f * scale), 0.55f * scale, 0.52f * scale, 10, gold, MAT_ORNAMENT_BRASS);
    for (f32 s : {-0.18f, 0.18f}) {
        mesh_add_cylinder(verts, indices, base_center + u * (0.16f * scale) + r * (s * scale),
                          base_center + u * (0.70f * scale) + r * (s * scale), 0.13f * scale, 0.12f * scale, 8, black, MAT_TOY_ENAMEL, 0.0f, 0.06f);
        mesh_add_cylinder(verts, indices, base_center + u * (0.70f * scale) + r * (s * scale),
                          base_center + u * (1.25f * scale) + r * (s * scale), 0.13f * scale, 0.14f * scale, 8, royal_blue, MAT_VELVET_WOOL);
    }

    // Crimson velvet soldier tunic + brass belt + golden epaulets!
    mesh_add_cylinder(verts, indices, base_center + u * (1.20f * scale), base_center + u * (2.15f * scale), 0.34f * scale, 0.38f * scale, 10, red_coat, MAT_VELVET_WOOL, 0.12f);
    mesh_add_cylinder(verts, indices, base_center + u * (1.34f * scale), base_center + u * (1.46f * scale), 0.37f * scale, 0.37f * scale, 10, black, MAT_TOY_ENAMEL, 0.0f, 0.08f);
    mesh_add_oriented_box(verts, indices, base_center + u * (1.40f * scale) + f * (0.37f * scale), r, u, b, Vec3{0.10f, 0.09f, 0.04f} * scale, gold, MAT_ORNAMENT_BRASS, 0.5f);
    for (f32 s : {-0.40f, 0.40f}) {
        mesh_add_sphere(verts, indices, base_center + u * (2.06f * scale) + r * (s * scale), Vec3{0.15f, 0.11f, 0.15f} * scale, 7, 5, gold, MAT_ORNAMENT_BRASS, 0.4f);
        mesh_add_cylinder(verts, indices, base_center + u * (2.00f * scale) + r * (s * 1.1f * scale),
                          base_center + u * (1.30f * scale) + r * (s * 1.15f * scale), 0.11f * scale, 0.09f * scale, 7, red_coat, MAT_VELVET_WOOL);
    }

    // Wooden carved Gouraud head, rosy cheeks, snow-white beard & tall black shako hat with gold emblem!
    mesh_add_sphere(verts, indices, base_center + u * (2.48f * scale), Vec3{0.31f, 0.34f, 0.30f} * scale, 10, 7, peach, MAT_ICING_CREAM, 0.0f, -1.0f);
    mesh_add_oriented_box(verts, indices, base_center + u * (2.26f * scale) + f * (0.28f * scale), r, u, b, Vec3{0.17f, 0.18f, 0.08f} * scale, {0.98f, 0.98f, 1.0f}, MAT_POWDER_SNOW, 0.0f, -1.0f);
    mesh_add_sphere(verts, indices, base_center + u * (2.56f * scale) + f * (0.26f * scale) - r * (0.11f * scale), Vec3{0.05f, 0.05f, 0.05f} * scale, 6, 4, black, MAT_TOY_ENAMEL, 0.0f, -2.0f);
    mesh_add_sphere(verts, indices, base_center + u * (2.56f * scale) + f * (0.26f * scale) + r * (0.11f * scale), Vec3{0.05f, 0.05f, 0.05f} * scale, 6, 4, black, MAT_TOY_ENAMEL, 0.0f, -2.0f);
    mesh_add_cylinder(verts, indices, base_center + u * (2.76f * scale), base_center + u * (3.42f * scale), 0.30f * scale, 0.35f * scale, 10, black, MAT_VELVET_WOOL, 0.0f, -1.0f);
    mesh_add_sphere(verts, indices, base_center + u * (3.12f * scale) + f * (0.33f * scale), Vec3{0.10f, 0.14f, 0.06f} * scale, 7, 5, gold, MAT_ORNAMENT_BRASS, 1.4f, -2.0f);
}

void prop_add_giant_lollipop(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    f32 disc_radius,
    f32 yaw_rad,
    const Vec3& candy_col) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};

    // Crisp sugar-white stick!
    f32 stick_h = height - disc_radius * 0.85f;
    mesh_add_cylinder(verts, indices, base_center, base_center + u * stick_h, 0.11f, 0.10f, 8, {0.98f, 0.98f, 1.0f}, MAT_ICING_CREAM);

    // Glossy swirled candy lollipop disc (flattened cylinder facing forward + decorative ring!)
    Vec3 c = base_center + u * (stick_h + disc_radius * 0.85f);
    mesh_add_cylinder(verts, indices, c - f * 0.18f, c + f * 0.18f, disc_radius, disc_radius, 14, candy_col, MAT_CANDY_CANE, 0.25f);
    mesh_add_torus_ring(verts, indices, c, r, u, disc_radius * 0.96f, 0.14f, 16, 6, {1.0f, 0.98f, 0.96f}, MAT_ICING_CREAM);
    mesh_add_torus_ring(verts, indices, c, r, u, disc_radius * 0.54f, 0.11f, 14, 5, candy_col, MAT_TOY_ENAMEL, 0.35f);

    // Cute festive crimson velvet bow tied under the candy disc!
    Vec3 bow_p = base_center + u * (stick_h - 0.06f);
    mesh_add_sphere(verts, indices, bow_p - r * 0.34f, {0.34f, 0.20f, 0.16f}, 7, 5, {0.94f, 0.06f, 0.14f}, MAT_VELVET_WOOL, 0.25f);
    mesh_add_sphere(verts, indices, bow_p + r * 0.34f, {0.34f, 0.20f, 0.16f}, 7, 5, {0.94f, 0.06f, 0.14f}, MAT_VELVET_WOOL, 0.25f);
    mesh_add_sphere(verts, indices, bow_p, {0.14f, 0.14f, 0.14f}, 6, 4, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 1.0f);
}

void prop_add_toy_cluster(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 scale,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;

    // Stacked colorful glossy wooden Toy-Story ABC blocks!
    f32 s = 0.55f * scale;
    mesh_add_oriented_box(verts, indices, base_center + u * s - r * (0.62f * scale), r, u, b, {s, s, s}, {0.94f, 0.14f, 0.20f}, MAT_TOY_ENAMEL);
    mesh_add_oriented_box(verts, indices, base_center + u * s + r * (0.62f * scale), r, u, b, {s, s, s}, {0.14f, 0.54f, 0.96f}, MAT_TOY_ENAMEL);
    f32 yaw2 = yaw_rad + 0.42f;
    Vec3 r2{std::cos(yaw2), 0.0f, -std::sin(yaw2)}, f2{std::sin(yaw2), 0.0f, std::cos(yaw2)};
    mesh_add_oriented_box(verts, indices, base_center + u * (s * 3.0f), r2, u, -f2, {s * 0.92f, s * 0.92f, s * 0.92f}, {1.00f, 0.80f, 0.16f}, MAT_TOY_ENAMEL);

    // Two oversized mirror-polished Christmas Ornament Baubles with golden caps resting beside the blocks!
    Vec3 b1 = base_center + f * (0.95f * scale) - r * (0.30f * scale) + u * (0.58f * scale);
    mesh_add_sphere(verts, indices, b1, Vec3{0.58f, 0.58f, 0.58f} * scale, 10, 7, {0.96f, 0.10f, 0.18f}, MAT_ORNAMENT_BRASS, 0.35f);
    mesh_add_cylinder(verts, indices, b1 + u * (0.54f * scale), b1 + u * (0.74f * scale), 0.18f * scale, 0.14f * scale, 8, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 0.6f);

    Vec3 b2 = base_center + f * (0.75f * scale) + r * (0.78f * scale) + u * (0.44f * scale);
    mesh_add_sphere(verts, indices, b2, Vec3{0.44f, 0.44f, 0.44f} * scale, 9, 6, {0.20f, 0.90f, 1.00f}, MAT_ORNAMENT_BRASS, 0.55f);
    mesh_add_cylinder(verts, indices, b2 + u * (0.40f * scale), b2 + u * (0.56f * scale), 0.14f * scale, 0.11f * scale, 8, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 0.6f);
}

void prop_add_north_pole_lamp(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    const Vec3& glow_col) {
    Vec3 u{0.0f, 1.0f, 0.0f};
    // Brass pedestal + candy-cane striped North Pole post!
    mesh_add_cylinder(verts, indices, base_center, base_center + u * 0.45f, 0.42f, 0.26f, 8, {0.98f, 0.78f, 0.24f}, MAT_ORNAMENT_BRASS);
    mesh_add_cylinder(verts, indices, base_center + u * 0.40f, base_center + u * (height - 0.65f), 0.15f, 0.13f, 8, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);

    // Festive red velvet ribbon bow mid-post!
    Vec3 bow_p = base_center + u * (height - 1.35f);
    mesh_add_sphere(verts, indices, bow_p + Vec3{ 0.30f, 0.0f, 0.0f}, {0.30f, 0.18f, 0.16f}, 7, 5, {0.94f, 0.06f, 0.14f}, MAT_VELVET_WOOL, 0.25f);
    mesh_add_sphere(verts, indices, bow_p + Vec3{-0.30f, 0.0f, 0.0f}, {0.30f, 0.18f, 0.16f}, 7, 5, {0.94f, 0.06f, 0.14f}, MAT_VELVET_WOOL, 0.25f);

    // Warm HDR glowing lantern globe + brass crown + snowy finial cap!
    Vec3 lamp_c = base_center + u * (height - 0.15f);
    mesh_add_cylinder(verts, indices, lamp_c - u * 0.55f, lamp_c - u * 0.35f, 0.18f, 0.36f, 8, {0.98f, 0.78f, 0.24f}, MAT_ORNAMENT_BRASS);
    mesh_add_sphere(verts, indices, lamp_c, {0.42f, 0.48f, 0.42f}, 10, 7, glow_col, MAT_ORNAMENT_BRASS, 8.0f);
    mesh_add_cylinder(verts, indices, lamp_c + u * 0.42f, lamp_c + u * 0.85f, 0.56f, 0.06f, 8, {0.96f, 0.98f, 1.0f}, MAT_POWDER_SNOW);
    mesh_add_sphere(verts, indices, lamp_c + u * 0.88f, {0.14f, 0.14f, 0.14f}, 7, 5, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 2.0f);
}

void sculpt_pickup(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    PickupKind kind,
    const Vec3& pos,
    f32 spin_rad) {
    Vec3 r{std::cos(spin_rad), 0.0f, -std::sin(spin_rad)};
    Vec3 f{std::sin(spin_rad), 0.0f,  std::cos(spin_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;

    // Distinct glowing floating halo pedestal ring under every bonus pickup!
    Vec3 halo_col = {1.0f, 0.82f, 0.24f};
    switch (kind) {
        case PickupKind::PeppermintCandyJar: halo_col = {1.00f, 0.14f, 0.22f}; break;
        case PickupKind::PartyConfettiBox:   halo_col = {1.00f, 0.34f, 0.86f}; break;
        case PickupKind::WhippedCreamTank:   halo_col = {1.00f, 0.94f, 0.72f}; break;
        case PickupKind::WarmMilkMug:        halo_col = {0.42f, 0.88f, 1.00f}; break;
        case PickupKind::GoldenStarCookie:   halo_col = {1.00f, 0.84f, 0.18f}; break;
        case PickupKind::SuperHotCocoa:      halo_col = {0.22f, 0.96f, 1.00f}; break;
        case PickupKind::UltimateTreatJar:     halo_col = {1.00f, 0.82f, 0.24f}; break;
        case PickupKind::BubbleJetpack:        halo_col = {0.24f, 0.96f, 1.00f}; break;
        case PickupKind::ConfettiGrenadeCrate: halo_col = {1.00f, 0.48f, 0.14f}; break;
    }
    mesh_add_torus_ring(verts, indices, pos - u * 0.42f, {1, 0, 0}, {0, 0, 1}, 0.56f, 0.055f, 14, 5, halo_col, MAT_ORNAMENT_BRASS, 3.6f);

    switch (kind) {
        case PickupKind::PeppermintCandyJar: {
            // Swirling red & white peppermint candy jar with glossy crimson lid!
            mesh_add_cylinder(verts, indices, pos - u * 0.32f, pos + u * 0.28f, 0.30f, 0.30f, 10, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.35f);
            mesh_add_cylinder(verts, indices, pos + u * 0.28f, pos + u * 0.42f, 0.33f, 0.33f, 10, {0.94f, 0.08f, 0.16f}, MAT_VELVET_WOOL, 0.45f);
            mesh_add_sphere(verts, indices, pos + u * 0.48f, {0.14f, 0.14f, 0.14f}, 7, 5, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 1.8f);
            break;
        }
        case PickupKind::PartyConfettiBox: {
            // Classic Christmas Party Cracker / Confetti Box with flared gold-striped ends & orbiting sparkles!
            mesh_add_cylinder(verts, indices, pos - r * 0.38f, pos + r * 0.38f, 0.24f, 0.24f, 10, {0.96f, 0.20f, 0.76f}, MAT_TOY_ENAMEL, 0.55f);
            mesh_add_cylinder(verts, indices, pos - r * 0.62f, pos - r * 0.38f, 0.30f, 0.14f, 8, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 1.2f);
            mesh_add_cylinder(verts, indices, pos + r * 0.38f, pos + r * 0.62f, 0.14f, 0.30f, 8, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 1.2f);
            mesh_add_sphere(verts, indices, pos + u * 0.38f + f * 0.22f, {0.10f, 0.10f, 0.10f}, 6, 4, {0.20f, 0.94f, 1.0f}, MAT_ORNAMENT_BRASS, 4.0f);
            mesh_add_sphere(verts, indices, pos + u * 0.32f - f * 0.24f, {0.10f, 0.10f, 0.10f}, 6, 4, {1.0f, 0.84f, 0.20f}, MAT_ORNAMENT_BRASS, 4.0f);
            break;
        }
        case PickupKind::WhippedCreamTank: {
            // Gleaming pressurized brass BFG cream canister topped with snowy whipped cream swirl!
            mesh_add_cylinder(verts, indices, pos - u * 0.36f, pos + u * 0.24f, 0.28f, 0.28f, 10, {1.0f, 0.82f, 0.24f}, MAT_ORNAMENT_BRASS, 0.65f);
            mesh_add_sphere(verts, indices, pos + u * 0.34f, {0.26f, 0.20f, 0.26f}, 8, 6, {1.0f, 0.99f, 0.96f}, MAT_ICING_CREAM, 0.45f);
            mesh_add_sphere(verts, indices, pos + u * 0.50f, {0.16f, 0.15f, 0.16f}, 7, 5, {1.0f, 0.99f, 0.96f}, MAT_ICING_CREAM, 0.65f);
            break;
        }
        case PickupKind::WarmMilkMug: {
            // Cozy crimson festive mug filled with glowing warm milk & frosting foam!
            mesh_add_cylinder(verts, indices, pos - u * 0.30f, pos + u * 0.24f, 0.28f, 0.30f, 10, {0.90f, 0.10f, 0.18f}, MAT_TOY_ENAMEL, 0.30f);
            mesh_add_cylinder(verts, indices, pos + u * 0.18f, pos + u * 0.28f, 0.27f, 0.27f, 10, {1.0f, 0.98f, 0.94f}, MAT_ICING_CREAM, 1.4f);
            mesh_add_torus_ring(verts, indices, pos + r * 0.30f, r, u, 0.16f, 0.055f, 10, 5, {0.96f, 0.96f, 1.0f}, MAT_ICING_CREAM);
            break;
        }
        case PickupKind::GoldenStarCookie: {
            // Radiant 1-UP Golden Star Cookie with crimson heart jewel center!
            mesh_add_oriented_box(verts, indices, pos, r, u, b, {0.38f, 0.38f, 0.10f}, {1.0f, 0.82f, 0.18f}, MAT_ORNAMENT_BRASS, 2.2f);
            Vec3 r45 = normalize_or(r + u);
            Vec3 u45 = normalize_or(u - r);
            mesh_add_oriented_box(verts, indices, pos, r45, u45, b, {0.38f, 0.38f, 0.10f}, {1.0f, 0.82f, 0.18f}, MAT_ORNAMENT_BRASS, 2.2f);
            mesh_add_sphere(verts, indices, pos, {0.18f, 0.18f, 0.16f}, 7, 5, {1.0f, 0.16f, 0.26f}, MAT_TOY_ENAMEL, 2.8f);
            break;
        }
        case PickupKind::SuperHotCocoa: {
            // Radiant cyan-gold Turbo Hot Cocoa mug with glowing marshmallows!
            mesh_add_cylinder(verts, indices, pos - u * 0.30f, pos + u * 0.24f, 0.28f, 0.32f, 10, {0.18f, 0.78f, 1.0f}, MAT_ORNAMENT_BRASS, 1.1f);
            mesh_add_cylinder(verts, indices, pos + u * 0.18f, pos + u * 0.26f, 0.28f, 0.28f, 10, {0.42f, 0.20f, 0.08f}, MAT_GINGERBREAD);
            for (int k = 0; k < 3; ++k) {
                f32 a = static_cast<f32>(k) * (kTwoPi / 3.0f);
                Vec3 mp = pos + u * 0.31f + r * (std::cos(a) * 0.14f) + f * (std::sin(a) * 0.14f);
                mesh_add_sphere(verts, indices, mp, {0.09f, 0.08f, 0.09f}, 6, 4, {1.0f, 0.99f, 0.96f}, MAT_ICING_CREAM, 1.8f);
            }
            break;
        }
        case PickupKind::UltimateTreatJar: {
            // LEGENDARY INVINCIBILITY BONUS: Gleaming crystal jar overflowing with whipped cream,
            // gingerbread cookies, colorful candies & mini candy canes + golden rainbow aura!
            mesh_add_cylinder(verts, indices, pos - u * 0.38f, pos + u * 0.22f, 0.40f, 0.42f, 12, {0.72f, 0.94f, 1.0f}, MAT_GLACIAL_ICE, 0.65f);
            mesh_add_torus_ring(verts, indices, pos + u * 0.22f, r, f, 0.42f, 0.065f, 12, 5, {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 2.2f);
            // Overflowing snowy whipped-cream mountain on top of the jar!
            mesh_add_sphere(verts, indices, pos + u * 0.34f, {0.38f, 0.24f, 0.38f}, 9, 6, {1.0f, 0.99f, 0.96f}, MAT_ICING_CREAM, 0.65f);
            mesh_add_sphere(verts, indices, pos + u * 0.52f, {0.24f, 0.18f, 0.24f}, 8, 5, {1.0f, 0.99f, 0.96f}, MAT_ICING_CREAM, 0.95f);
            // Crispy gingerbread cookies tucked into the whipped cream!
            mesh_add_oriented_box(verts, indices, pos + u * 0.42f + r * 0.24f, r, u, b, {0.16f, 0.18f, 0.05f}, {0.64f, 0.32f, 0.14f}, MAT_GINGERBREAD, 0.45f);
            mesh_add_oriented_box(verts, indices, pos + u * 0.40f - f * 0.24f, f, u, r, {0.16f, 0.18f, 0.05f}, {0.64f, 0.32f, 0.14f}, MAT_GINGERBREAD, 0.45f);
            // Two mini peppermint candy canes poking jauntily out of the jar!
            mesh_add_cylinder(verts, indices, pos + u * 0.26f - r * 0.20f, pos + u * 0.78f - r * 0.34f, 0.055f, 0.05f, 7, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.75f);
            mesh_add_cylinder(verts, indices, pos + u * 0.26f + f * 0.18f, pos + u * 0.76f + f * 0.32f, 0.055f, 0.05f, 7, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.75f);
            // Jewel-bright colorful candies brimming inside & around the top!
            const Vec3 candy_c[4] = {{1.0f, 0.12f, 0.20f}, {0.16f, 0.94f, 0.36f}, {0.20f, 0.88f, 1.0f}, {1.0f, 0.35f, 0.86f}};
            for (int k = 0; k < 4; ++k) {
                f32 a = static_cast<f32>(k) * (kTwoPi / 4.0f) + 0.4f;
                Vec3 cp = pos + u * 0.30f + r * (std::cos(a) * 0.32f) + f * (std::sin(a) * 0.32f);
                mesh_add_sphere(verts, indices, cp, {0.10f, 0.10f, 0.10f}, 6, 4, candy_c[k], MAT_TOY_ENAMEL, 3.2f);
            }
            // Spinning golden double-halo crown signifying Invincibility!
            mesh_add_torus_ring(verts, indices, pos + u * 0.15f, r, u, 0.68f, 0.045f, 14, 5, {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 4.8f);
            break;
        }
        case PickupKind::BubbleJetpack: {
            // OPTIONAL FINDABLE EQUIPMENT: Colorful Twin-Tank Bubble-Blower Jetpack Pickup!
            const Vec3 cyan{0.18f, 0.92f, 1.00f};
            const Vec3 pink{1.00f, 0.28f, 0.86f};
            const Vec3 gold{1.00f, 0.84f, 0.22f};
            // Twin gleaming iridescent Cyan & Magenta Soap-Bubble Tanks + Brass Caps!
            mesh_add_cylinder(verts, indices, pos - r * 0.20f - u * 0.30f, pos - r * 0.20f + u * 0.26f, 0.15f, 0.15f, 10, cyan, MAT_GLACIAL_ICE, 1.15f);
            mesh_add_cylinder(verts, indices, pos + r * 0.20f - u * 0.30f, pos + r * 0.20f + u * 0.26f, 0.15f, 0.15f, 10, pink, MAT_GLACIAL_ICE, 1.15f);
            for (f32 s : {-1.0f, 1.0f}) {
                Vec3 tc = pos + r * (s * 0.20f);
                mesh_add_sphere(verts, indices, tc + u * 0.28f, {0.15f, 0.10f, 0.15f}, 7, 5, gold, MAT_ORNAMENT_BRASS, 1.6f);
                mesh_add_sphere(verts, indices, tc - u * 0.30f, {0.14f, 0.09f, 0.14f}, 7, 5, gold, MAT_ORNAMENT_BRASS, 1.2f);
                // Golden circular Bubble-Blower Wands poking from the nozzles!
                mesh_add_torus_ring(verts, indices, tc - u * 0.42f + b * 0.10f, r, b, 0.12f, 0.028f, 10, 4, gold, MAT_ORNAMENT_BRASS, 3.6f);
            }
            // Candy-cane pressure crossbar + glowing rainbow harness straps!
            mesh_add_cylinder(verts, indices, pos - r * 0.28f + u * 0.04f, pos + r * 0.28f + u * 0.04f, 0.055f, 0.055f, 8, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.65f);
            mesh_add_oriented_box(verts, indices, pos + f * 0.12f, r, u, b, {0.30f, 0.24f, 0.04f}, {0.92f, 0.08f, 0.18f}, MAT_VELVET_WOOL, 0.45f);
            // Three playful iridescent mini soap bubbles hovering right above the pickup!
            const Vec3 bc[3] = {cyan, pink, {0.42f, 1.00f, 0.64f}};
            for (int k = 0; k < 3; ++k) {
                f32 a = spin_rad * 1.4f + static_cast<f32>(k) * (kTwoPi / 3.0f);
                Vec3 bp = pos + u * (0.48f + static_cast<f32>(k) * 0.10f) + Vec3{std::cos(a) * 0.22f, 0.0f, std::sin(a) * 0.22f};
                mesh_add_sphere(verts, indices, bp, {0.10f, 0.10f, 0.10f}, 7, 5, bc[k], MAT_GLACIAL_ICE, 2.8f, -2.0f);
            }
            break;
        }
        case PickupKind::ConfettiGrenadeCrate: {
            // Festive Brass & Cobalt Confetti Grenade Launcher Drum Crate topped with 3 glowing Glitter Grenades!
            mesh_add_oriented_box(verts, indices, pos - u * 0.14f, r, u, b, {0.38f, 0.22f, 0.30f}, {0.14f, 0.44f, 0.94f}, MAT_TOY_ENAMEL, 0.45f);
            mesh_add_oriented_box(verts, indices, pos - u * 0.14f, r, u, b, {0.40f, 0.06f, 0.32f}, {1.00f, 0.82f, 0.20f}, MAT_ORNAMENT_BRASS, 1.4f);
            const Vec3 gc[3] = {{1.0f, 0.18f, 0.72f}, {0.18f, 0.94f, 1.0f}, {1.0f, 0.72f, 0.12f}};
            for (int k = -1; k <= 1; ++k) {
                Vec3 gp = pos + u * 0.24f + r * (static_cast<f32>(k) * 0.24f);
                mesh_add_sphere(verts, indices, gp, {0.14f, 0.14f, 0.14f}, 7, 5, gc[k + 1], MAT_TOY_ENAMEL, 2.2f);
                mesh_add_torus_ring(verts, indices, gp, r, f, 0.15f, 0.025f, 8, 4, {1.0f, 0.84f, 0.20f}, MAT_ORNAMENT_BRASS, 3.2f);
            }
            break;
        }
    }
}

void sculpt_special_prop(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    SpecialPropKind kind,
    const Vec3& base_pos,
    f32 sim_time,
    bool active_fx) {
    Vec3 u{0.0f, 1.0f, 0.0f};
    f32 spin = sim_time * (active_fx ? 2.8f : 1.1f);
    Vec3 r{std::cos(spin), 0.0f, -std::sin(spin)};
    Vec3 f{std::sin(spin), 0.0f,  std::cos(spin)};
    Vec3 b = -f;

    if (kind == SpecialPropKind::Retro8BitGift) {
        // Chunky Commodore 64 / 8-Bit Pixel Mystery Gift Box with stepped golden voxel bow!
        f32 bob = std::sin(sim_time * 3.0f) * 0.14f;
        Vec3 c = base_pos + u * (0.85f + bob);
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, {1, 0, 0}, {0, 0, 1}, 1.25f, 0.08f, 14, 5, {0.14f, 0.94f, 1.0f}, MAT_ORNAMENT_BRASS, active_fx ? 6.5f : 3.4f);

        // Stepped cyan/magenta 8-bit cube body!
        mesh_add_oriented_box(verts, indices, c, r, u, b, {0.68f, 0.68f, 0.68f}, {0.14f, 0.72f, 0.98f}, MAT_TOY_ENAMEL, active_fx ? 1.8f : 0.75f, 1.0f);
        // Chunky pixel-stepped golden cross ribbons!
        mesh_add_oriented_box(verts, indices, c, r, u, b, {0.74f, 0.74f, 0.18f}, {1.0f, 0.84f, 0.16f}, MAT_ORNAMENT_BRASS, 2.2f);
        mesh_add_oriented_box(verts, indices, c, r, u, b, {0.18f, 0.74f, 0.74f}, {1.0f, 0.84f, 0.16f}, MAT_ORNAMENT_BRASS, 2.2f);
        // Stepped 8-bit voxel bow on top!
        Vec3 top = c + u * 0.88f;
        mesh_add_oriented_box(verts, indices, top, r, u, b, {0.18f, 0.18f, 0.18f}, {1.0f, 0.22f, 0.76f}, MAT_TOY_ENAMEL, 3.6f, 1.0f);
        mesh_add_oriented_box(verts, indices, top + r * 0.36f + u * 0.14f, r, u, b, {0.22f, 0.22f, 0.14f}, {1.0f, 0.22f, 0.76f}, MAT_TOY_ENAMEL, 3.2f, 1.0f);
        mesh_add_oriented_box(verts, indices, top - r * 0.36f + u * 0.14f, r, u, b, {0.22f, 0.22f, 0.14f}, {1.0f, 0.22f, 0.76f}, MAT_TOY_ENAMEL, 3.2f, 1.0f);
        mesh_add_oriented_box(verts, indices, top + f * 0.36f + u * 0.14f, r, u, b, {0.14f, 0.22f, 0.22f}, {0.18f, 0.96f, 0.45f}, MAT_TOY_ENAMEL, 3.2f, 1.0f);
        mesh_add_oriented_box(verts, indices, top - f * 0.36f + u * 0.14f, r, u, b, {0.14f, 0.22f, 0.22f}, {0.18f, 0.96f, 0.45f}, MAT_TOY_ENAMEL, 3.2f, 1.0f);
        // Orbiting glowing 8-bit floating pixels!
        const Vec3 pc[4] = {{1.0f, 0.22f, 0.76f}, {0.14f, 0.96f, 1.0f}, {1.0f, 0.86f, 0.18f}, {0.24f, 0.98f, 0.44f}};
        for (int k = 0; k < 4; ++k) {
            f32 a = spin * 1.4f + static_cast<f32>(k) * (kTwoPi * 0.25f);
            Vec3 qp = c + Vec3{std::cos(a) * 1.15f, 0.35f + std::sin(sim_time * 4.0f + k) * 0.25f, std::sin(a) * 1.15f};
            mesh_add_box(verts, indices, qp - Vec3{0.12f, 0.12f, 0.12f}, qp + Vec3{0.12f, 0.12f, 0.12f}, pc[k], MAT_TOY_ENAMEL, 5.0f, 1.0f);
        }
    } else if (kind == SpecialPropKind::HallucinationPlant) {
        // Shimmering Rainbow Sugar-Poinsettia / Glowing Candy-Cap Mushroom Planter!
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, {1, 0, 0}, {0, 0, 1}, 1.25f, 0.08f, 14, 5, {1.0f, 0.22f, 0.88f}, MAT_ORNAMENT_BRASS, active_fx ? 6.5f : 3.4f);
        // Festive brass-trimmed planter pot!
        mesh_add_cylinder(verts, indices, base_pos, base_pos + u * 0.72f, 0.56f, 0.74f, 10, {0.82f, 0.16f, 0.24f}, MAT_TOY_ENAMEL, 0.25f, 1.0f);
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.72f, {1, 0, 0}, {0, 0, 1}, 0.74f, 0.08f, 12, 5, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 1.4f);
        // Emerald stem + lush fanned leaves!
        mesh_add_cylinder(verts, indices, base_pos + u * 0.65f, base_pos + u * 1.65f, 0.14f, 0.10f, 8, {0.14f, 0.78f, 0.32f}, MAT_VELVET_WOOL, 0.45f);
        for (int k = 0; k < 5; ++k) {
            f32 a = static_cast<f32>(k) * (kTwoPi / 5.0f) + std::sin(sim_time * 1.8f) * 0.15f;
            Vec3 dir{std::cos(a), 0.15f, std::sin(a)};
            mesh_add_sphere(verts, indices, base_pos + u * 1.15f + dir * 0.58f, {0.42f, 0.14f, 0.42f}, 7, 5, {0.10f, 0.68f, 0.28f}, MAT_VELVET_WOOL, 0.35f);
        }
        // Swirling psychedelic rainbow flower petals & glowing golden center orb!
        Vec3 bloom = base_pos + u * (1.72f + std::sin(sim_time * 2.6f) * 0.08f);
        for (int k = 0; k < 6; ++k) {
            f32 a = spin * 0.75f + static_cast<f32>(k) * (kTwoPi / 6.0f);
            f32 h = sim_time * 0.85f + static_cast<f32>(k) * 0.17f;
            Vec3 col{0.52f + 0.48f * std::cos(kTwoPi * h),
                     0.52f + 0.48f * std::cos(kTwoPi * (h + 0.33f)),
                     0.52f + 0.48f * std::cos(kTwoPi * (h + 0.67f))};
            Vec3 p = bloom + Vec3{std::cos(a) * 0.56f, std::sin(sim_time * 3.5f + k) * 0.10f, std::sin(a) * 0.56f};
            mesh_add_sphere(verts, indices, p, {0.34f, 0.16f, 0.34f}, 8, 5, col, MAT_TOY_ENAMEL, active_fx ? 4.8f : 2.8f, 1.0f);
        }
        mesh_add_sphere(verts, indices, bloom + u * 0.12f, {0.28f, 0.24f, 0.28f}, 8, 6, {1.0f, 0.90f, 0.22f}, MAT_ORNAMENT_BRASS, 5.2f);
        // Floating glowing rainbow pollen spores!
        for (int k = 0; k < 3; ++k) {
            f32 a = -spin * 1.3f + static_cast<f32>(k) * (kTwoPi / 3.0f);
            Vec3 sp = bloom + Vec3{std::cos(a) * 0.85f, 0.55f + std::sin(sim_time * 3.2f + k * 2.0f) * 0.28f, std::sin(a) * 0.85f};
            mesh_add_sphere(verts, indices, sp, {0.10f, 0.10f, 0.10f}, 6, 4, {0.98f, 0.32f, 0.95f}, MAT_ORNAMENT_BRASS, 5.5f);
        }
    } else {
        // NORTH POLE ELF DJ BOOTH / RETRO CHRISTMAS JUKEBOX (Twin spinning vinyl decks + bouncing VU meters!)
        Vec3 dr{1, 0, 0}, df{0, 0, 1}, db{0, 0, -1};
        f32 beat = 0.5f + 0.5f * std::sin(sim_time * 12.98f);  // 124 BPM disco beat!
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, dr, df, 1.95f, 0.09f, 18, 5,
                            active_fx ? Vec3{1.0f, 0.24f, 0.92f} : Vec3{1.0f, 0.80f, 0.22f}, MAT_ORNAMENT_BRASS, active_fx ? 7.0f : 3.2f);

        // Candy-striped neon DJ console cabinet!
        mesh_add_box(verts, indices, base_pos + Vec3{-1.45f, 0.0f, -0.68f}, base_pos + Vec3{1.45f, 1.18f, 0.68f}, {0.18f, 0.10f, 0.34f}, MAT_TOY_ENAMEL, 0.35f, 1.0f);
        mesh_add_box(verts, indices, base_pos + Vec3{-1.54f, 1.16f, -0.76f}, base_pos + Vec3{1.54f, 1.28f, 0.76f}, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 0.85f);
        // Candy-cane neon corner pillars!
        mesh_add_cylinder(verts, indices, base_pos + Vec3{-1.45f, 0.0f,  0.68f}, base_pos + Vec3{-1.45f, 1.24f,  0.68f}, 0.12f, 0.12f, 8, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.65f);
        mesh_add_cylinder(verts, indices, base_pos + Vec3{ 1.45f, 0.0f,  0.68f}, base_pos + Vec3{ 1.45f, 1.24f,  0.68f}, 0.12f, 0.12f, 8, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.65f);

        // Twin Spinning Glossy Black Vinyl Turntables + Peppermint Labels!
        for (int s = -1; s <= 1; s += 2) {
            Vec3 tp = base_pos + Vec3{static_cast<f32>(s) * 0.76f, 1.32f, 0.0f};
            mesh_add_cylinder(verts, indices, tp, tp + u * 0.09f, 0.46f, 0.46f, 12, {0.06f, 0.06f, 0.09f}, MAT_TOY_ENAMEL, 0.15f, 1.0f);
            mesh_add_cylinder(verts, indices, tp + u * 0.08f, tp + u * 0.12f, 0.16f, 0.16f, 10, {1.0f, 0.14f, 0.28f}, MAT_CANDY_CANE, 1.6f);
            // Spinning shiny vinyl glint arm!
            f32 va = sim_time * (active_fx ? 6.0f : 2.5f) * static_cast<f32>(s);
            mesh_add_sphere(verts, indices, tp + Vec3{std::cos(va) * 0.30f, 0.12f, std::sin(va) * 0.30f}, {0.07f, 0.05f, 0.07f}, 6, 4, {0.22f, 0.96f, 1.0f}, MAT_ORNAMENT_BRASS, 4.2f);

            // Giant side Subwoofer Speaker Towers with pulsing golden bass cones!
            Vec3 sp = base_pos + Vec3{static_cast<f32>(s) * 1.88f, 0.0f, 0.0f};
            mesh_add_box(verts, indices, sp + Vec3{-0.42f, 0.0f, -0.46f}, sp + Vec3{0.42f, 1.72f, 0.46f}, {0.12f, 0.14f, 0.24f}, MAT_TOY_ENAMEL, 0.20f, 1.0f);
            f32 cone_r = 0.26f + (active_fx ? beat * 0.07f : 0.02f);
            mesh_add_sphere(verts, indices, sp + Vec3{0.0f, 0.62f, 0.44f}, {cone_r, cone_r, 0.12f}, 8, 6, {1.0f, 0.80f, 0.20f}, MAT_ORNAMENT_BRASS, active_fx ? 2.8f : 1.0f);
            mesh_add_sphere(verts, indices, sp + Vec3{0.0f, 1.28f, 0.44f}, {0.18f, 0.18f, 0.10f}, 8, 6, {0.18f, 0.92f, 1.0f}, MAT_ORNAMENT_BRASS, active_fx ? 3.2f : 1.2f);
        }

        // 5 Animated Bouncing Neon RGB LED EQ / VU-Meter Columns on the Front Panel!
        const Vec3 eq_col[5] = {{0.16f, 0.98f, 0.42f}, {0.20f, 0.92f, 1.0f}, {1.0f, 0.86f, 0.18f}, {1.0f, 0.34f, 0.86f}, {1.0f, 0.18f, 0.28f}};
        for (int k = 0; k < 5; ++k) {
            f32 x = -0.84f + static_cast<f32>(k) * 0.42f;
            f32 h = 0.22f + (active_fx ? 0.72f : 0.38f) * (0.5f + 0.5f * std::sin(sim_time * (active_fx ? 11.5f : 5.2f) + static_cast<f32>(k) * 1.3f));
            mesh_add_box(verts, indices, base_pos + Vec3{x - 0.12f, 0.18f, 0.66f}, base_pos + Vec3{x + 0.12f, 0.18f + h, 0.76f}, eq_col[k], MAT_ORNAMENT_BRASS, active_fx ? 5.6f : 2.8f);
            mesh_add_box(verts, indices, base_pos + Vec3{x - 0.12f, 0.18f, -0.76f}, base_pos + Vec3{x + 0.12f, 0.18f + h, -0.66f}, eq_col[k], MAT_ORNAMENT_BRASS, active_fx ? 5.6f : 2.8f);
        }
        // Central glowing DJ mixer crossfader!
        mesh_add_oriented_box(verts, indices, base_pos + Vec3{0.0f, 1.34f, 0.0f}, dr, u, db, {0.22f, 0.07f, 0.32f}, {0.98f, 0.24f, 0.86f}, MAT_ORNAMENT_BRASS, 3.2f);
    }
}

void sculpt_disco_ball(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& anchor_top,
    const Vec3& ball_pos,
    f32 spin_rad,
    f32 beat_pulse) {
    // Gleaming chrome drop-cable from ceiling/sky down to the lowering Mirror Disco Ball!
    if (anchor_top.y > ball_pos.y + 0.4f) {
        mesh_add_cylinder(verts, indices, ball_pos + Vec3{0.0f, 1.05f, 0.0f}, anchor_top, 0.07f, 0.07f, 7, {0.92f, 0.96f, 1.0f}, MAT_ORNAMENT_BRASS, 1.6f);
        // Glowing motorized ceiling disco winch housing!
        mesh_add_cylinder(verts, indices, anchor_top - Vec3{0.0f, 0.45f, 0.0f}, anchor_top + Vec3{0.0f, 0.15f, 0.0f}, 0.55f, 0.42f, 10, {1.0f, 0.82f, 0.24f}, MAT_ORNAMENT_BRASS, 2.4f);
    }

    // Core gleaming Chrome Mirror Sphere!
    f32 r = 1.05f + beat_pulse * 0.05f;
    mesh_add_sphere(verts, indices, ball_pos, {r, r, r}, 14, 10, {0.94f, 0.97f, 1.0f}, MAT_ORNAMENT_BRASS, 1.8f + beat_pulse * 0.8f);

    // 3 Spinning Rings of Vivid Glowing Mirror Facet Tiles!
    const Vec3 fc[4] = {{1.0f, 0.22f, 0.90f}, {0.16f, 0.96f, 1.0f}, {1.0f, 0.86f, 0.20f}, {0.22f, 0.98f, 0.46f}};
    const f32 lat_vals[3] = {-0.52f, 0.0f, 0.52f};
    const int ring_n[3]   = {8, 12, 8};
    for (int band = 0; band < 3; ++band) {
        f32 lat = lat_vals[band];
        f32 cy  = std::sin(lat) * (r + 0.03f);
        f32 cr  = std::cos(lat) * (r + 0.03f);
        int cnt = ring_n[band];
        for (int k = 0; k < cnt; ++k) {
            f32 a = spin_rad + static_cast<f32>(k) * (kTwoPi / static_cast<f32>(cnt)) + static_cast<f32>(band) * 0.4f;
            Vec3 p = ball_pos + Vec3{std::cos(a) * cr, cy, std::sin(a) * cr};
            f32 twinkle = ((k + band) % 2 == 0) ? (3.2f + 2.8f * beat_pulse) : (5.5f - 2.2f * beat_pulse);
            mesh_add_box(verts, indices, p - Vec3{0.13f, 0.13f, 0.13f}, p + Vec3{0.13f, 0.13f, 0.13f}, fc[(k + band) % 4], MAT_ORNAMENT_BRASS, twinkle);
        }
    }
    // Rotating outer celebratory halo rings around the spinning disco ball!
    Vec3 ar{std::cos(spin_rad), 0.0f, -std::sin(spin_rad)};
    Vec3 au{0.0f, 1.0f, 0.0f};
    mesh_add_torus_ring(verts, indices, ball_pos, ar, au, r + 0.48f, 0.055f, 18, 5, {1.0f, 0.24f, 0.92f}, MAT_ORNAMENT_BRASS, 4.8f);
    mesh_add_torus_ring(verts, indices, ball_pos, {1, 0, 0}, {0, 0, 1}, r + 0.48f, 0.055f, 18, 5, {0.16f, 0.96f, 1.0f}, MAT_ORNAMENT_BRASS, 4.8f);
}

Vec3 key_color_rgb(KeyColor kc) {
    switch (kc) {
        case KeyColor::PeppermintRed: return {1.00f, 0.12f, 0.22f};
        case KeyColor::GlacierBlue:   return {0.16f, 0.86f, 1.00f};
        case KeyColor::GoldenStar:    return {1.00f, 0.84f, 0.16f};
    }
    return {1.0f, 0.84f, 0.16f};
}

const char* key_color_name(KeyColor kc) {
    switch (kc) {
        case KeyColor::PeppermintRed: return "PEPPERMINT RED KEY";
        case KeyColor::GlacierBlue:   return "GLACIER BLUE KEY";
        case KeyColor::GoldenStar:    return "GOLDEN STAR KEY";
    }
    return "HOLIDAY KEY";
}

void sculpt_holiday_key(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    KeyColor color,
    const Vec3& pos,
    f32 spin_rad) {
    Vec3 col = key_color_rgb(color);
    Vec3 r{std::cos(spin_rad), 0.0f, -std::sin(spin_rad)};
    Vec3 f{std::sin(spin_rad), 0.0f,  std::cos(spin_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;

    // Towering vertical beacon pillar ring + glowing ground halo so Keys catch your eye across rooms & ledges!
    mesh_add_torus_ring(verts, indices, pos - u * 0.65f, {1, 0, 0}, {0, 0, 1}, 0.95f, 0.08f, 16, 5, col, MAT_ORNAMENT_BRASS, 5.2f);
    mesh_add_torus_ring(verts, indices, pos, r, u, 1.05f, 0.05f, 16, 5, col, MAT_ORNAMENT_BRASS, 4.4f);

    // Ornate giant 3D Christmas Skeleton Key (bow ring + gleaming shaft + twin holiday teeth + crown jewel!)
    mesh_add_torus_ring(verts, indices, pos + u * 0.42f, r, u, 0.36f, 0.09f, 14, 6, col, MAT_ORNAMENT_BRASS, 3.4f);
    mesh_add_cylinder(verts, indices, pos + u * 0.06f, pos - u * 0.68f, 0.09f, 0.09f, 10, col, MAT_ORNAMENT_BRASS, 3.0f);
    mesh_add_oriented_box(verts, indices, pos - u * 0.42f + r * 0.22f, r, u, b, {0.22f, 0.07f, 0.07f}, col, MAT_ORNAMENT_BRASS, 3.6f);
    mesh_add_oriented_box(verts, indices, pos - u * 0.60f + r * 0.26f, r, u, b, {0.26f, 0.08f, 0.07f}, col, MAT_ORNAMENT_BRASS, 3.6f);
    mesh_add_sphere(verts, indices, pos + u * 0.42f, {0.14f, 0.14f, 0.14f}, 8, 6, {1.0f, 0.98f, 0.90f}, MAT_ORNAMENT_BRASS, 6.2f);
}

void sculpt_locked_door(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn,
    const Vec3& mx,
    KeyColor color,
    f32 sim_time) {
    Vec3 col = key_color_rgb(color);
    f32 pulse = 0.75f + 0.25f * std::sin(sim_time * 4.5f);
    // Solid glowing frosted barrier slab!
    mesh_add_box(verts, indices, mn, mx, col * 0.48f, MAT_GLACIAL_ICE, 0.85f * pulse);
    // Glowing candy/brass outer frame + bright central keyhole emblem on BOTH faces!
    Vec3 c = (mn + mx) * 0.5f;
    Vec3 sz = mx - mn;
    bool along_x = sz.x >= sz.z;
    if (along_x) {
        mesh_add_box(verts, indices, {mn.x, mn.y, mn.z - 0.16f}, {mx.x, mn.y + 0.45f, mx.z + 0.16f}, col, MAT_ORNAMENT_BRASS, 3.8f * pulse);
        mesh_add_box(verts, indices, {mn.x, mx.y - 0.45f, mn.z - 0.16f}, {mx.x, mx.y, mx.z + 0.16f}, col, MAT_ORNAMENT_BRASS, 3.8f * pulse);
        for (f32 s : {-1.0f, 1.0f}) {
            Vec3 kp{c.x, c.y + 0.3f, c.z + s * (sz.z * 0.5f + 0.16f)};
            mesh_add_torus_ring(verts, indices, kp, {1, 0, 0}, {0, 1, 0}, 1.05f, 0.14f, 14, 5, col, MAT_ORNAMENT_BRASS, 5.5f * pulse);
            mesh_add_sphere(verts, indices, kp + Vec3{0.0f, 0.22f, 0.0f}, {0.32f, 0.32f, 0.14f}, 8, 5, {1.0f, 0.98f, 0.92f}, MAT_ORNAMENT_BRASS, 6.0f);
            mesh_add_box(verts, indices, kp + Vec3{-0.18f, -0.70f, -0.10f}, kp + Vec3{0.18f, 0.15f, 0.10f}, {1.0f, 0.98f, 0.92f}, MAT_ORNAMENT_BRASS, 6.0f);
        }
    } else {
        mesh_add_box(verts, indices, {mn.x - 0.16f, mn.y, mn.z}, {mx.x + 0.16f, mn.y + 0.45f, mx.z}, col, MAT_ORNAMENT_BRASS, 3.8f * pulse);
        mesh_add_box(verts, indices, {mn.x - 0.16f, mx.y - 0.45f, mn.z}, {mx.x + 0.16f, mx.y, mx.z}, col, MAT_ORNAMENT_BRASS, 3.8f * pulse);
        for (f32 s : {-1.0f, 1.0f}) {
            Vec3 kp{c.x + s * (sz.x * 0.5f + 0.16f), c.y + 0.3f, c.z};
            mesh_add_torus_ring(verts, indices, kp, {0, 0, 1}, {0, 1, 0}, 1.05f, 0.14f, 14, 5, col, MAT_ORNAMENT_BRASS, 5.5f * pulse);
            mesh_add_sphere(verts, indices, kp + Vec3{0.0f, 0.22f, 0.0f}, {0.14f, 0.32f, 0.32f}, 8, 5, {1.0f, 0.98f, 0.92f}, MAT_ORNAMENT_BRASS, 6.0f);
            mesh_add_box(verts, indices, kp + Vec3{-0.10f, -0.70f, -0.18f}, kp + Vec3{0.10f, 0.15f, 0.18f}, {1.0f, 0.98f, 0.92f}, MAT_ORNAMENT_BRASS, 6.0f);
        }
    }
}

// ==================== WAIST-HIGH (1.20M) FPS TACTICAL COVER PROPS ====================

void prop_add_snowball_fort(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 width,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;
    f32 hw = width * 0.5f;

    // Carved Snow-Brick low bunker parapet (1.18m tall so standing 1.53m sees cleanly over, crouching 0.83m hides!)
    mesh_add_oriented_box(verts, indices, base_center + u * 0.56f, r, u, b, {hw, 0.56f, 0.44f}, {0.93f, 0.97f, 1.00f}, MAT_POWDER_SNOW);
    mesh_add_oriented_box(verts, indices, base_center + u * 1.15f, r, u, b, {hw + 0.08f, 0.09f, 0.52f}, {0.72f, 0.92f, 1.00f}, MAT_GLACIAL_ICE);
    // Flanking curved snow-fort wing piers + festive candy-cane corner posts!
    for (f32 s : {-1.0f, 1.0f}) {
        Vec3 wing = base_center + r * (s * (hw + 0.20f)) - f * 0.35f;
        mesh_add_oriented_box(verts, indices, wing + u * 0.62f, r, u, b, {0.34f, 0.62f, 0.68f}, {0.90f, 0.96f, 1.00f}, MAT_POWDER_SNOW);
        mesh_add_cylinder(verts, indices, wing + u * 0.05f, wing + u * 1.38f, 0.11f, 0.10f, 7, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE);
        mesh_add_sphere(verts, indices, wing + u * 1.44f, {0.14f, 0.14f, 0.14f}, 6, 4, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 2.2f);
    }
    // Cozy decorative ammo pyramid of snowballs stacked right inside the fort!
    for (int k = -1; k <= 1; ++k) {
        mesh_add_sphere(verts, indices, base_center - f * 0.62f + r * (static_cast<f32>(k) * 0.32f) + u * 0.18f, {0.18f, 0.18f, 0.18f}, 6, 4, {0.96f, 0.98f, 1.0f}, MAT_POWDER_SNOW, 0.0f, -1.0f);
    }
}

void prop_add_gift_barricade(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;

    // Waist-high (1.20m) tactical row of Gingerbread Supply Crates, Wrapped Gift Chest & Candy Barrel!
    mesh_add_oriented_box(verts, indices, base_center + u * 0.58f, r, u, b, {0.72f, 0.58f, 0.52f}, {0.88f, 0.10f, 0.18f}, MAT_TOY_ENAMEL);
    mesh_add_oriented_box(verts, indices, base_center + u * 0.60f, r, u, b, {0.16f, 0.61f, 0.56f}, {1.00f, 0.82f, 0.20f}, MAT_ORNAMENT_BRASS, 0.45f);
    mesh_add_oriented_box(verts, indices, base_center - r * 1.15f + u * 0.54f, r, u, b, {0.50f, 0.54f, 0.48f}, {0.62f, 0.31f, 0.13f}, MAT_GINGERBREAD);
    mesh_add_oriented_box(verts, indices, base_center - r * 1.15f + u * 1.12f, r, u, b, {0.54f, 0.08f, 0.52f}, {0.98f, 0.96f, 0.94f}, MAT_ICING_CREAM);
    mesh_add_cylinder(verts, indices, base_center + r * 1.12f, base_center + r * 1.12f + u * 1.18f, 0.46f, 0.44f, 9, {0.10f, 0.58f, 0.26f}, MAT_VELVET_WOOL);
    mesh_add_torus_ring(verts, indices, base_center + r * 1.12f + u * 0.92f, r, f, 0.46f, 0.055f, 10, 4, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 0.8f);
}

void prop_add_parked_sleigh(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;
    const Vec3 red{0.90f, 0.07f, 0.14f}, gold{1.00f, 0.82f, 0.20f}, trim{0.98f, 0.96f, 0.94f};

    // Gleaming twin golden sleigh runners + crimson hull (1.20m cover height!)
    for (f32 s : {-0.58f, 0.58f}) {
        mesh_add_oriented_box(verts, indices, base_center + f * s + u * 0.10f, r, u, b, {1.80f, 0.07f, 0.07f}, gold, MAT_ORNAMENT_BRASS, 0.8f);
        mesh_add_oriented_box(verts, indices, base_center + f * s + r * 1.65f + u * 0.34f, r, u, b, {0.22f, 0.28f, 0.07f}, gold, MAT_ORNAMENT_BRASS, 0.8f);
    }
    mesh_add_oriented_box(verts, indices, base_center + u * 0.68f, r, u, b, {1.50f, 0.46f, 0.62f}, red, MAT_VELVET_WOOL, 0.12f);
    mesh_add_oriented_box(verts, indices, base_center + u * 1.16f, r, u, b, {1.56f, 0.07f, 0.66f}, gold, MAT_ORNAMENT_BRASS, 1.1f);
    // Stuffed holiday gift parcels peeking out of the back seat!
    mesh_add_oriented_box(verts, indices, base_center - r * 0.72f + u * 1.10f, r, u, b, {0.48f, 0.36f, 0.46f}, {0.14f, 0.56f, 0.96f}, MAT_TOY_ENAMEL);
    mesh_add_sphere(verts, indices, base_center + r * 0.55f + u * 1.05f, {0.42f, 0.34f, 0.44f}, 8, 6, trim, MAT_ICING_CREAM, 0.0f, -1.0f);
}

// ==================== 6DoF FLYING WONDERLAND SPECTACLES & PTERODACTYL COCKPIT ====================

void sculpt_pterodactyl_cockpit(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& cam_pos,
    const Quat& cam_rot,
    f32 sim_time,
    f32 speed) {
    Vec3 r = cam_rot.right();
    Vec3 u = cam_rot.up();
    Vec3 f = cam_rot.forward();
    Vec3 b = -f;

    const Vec3 teal{0.12f, 0.74f, 0.84f};
    const Vec3 coral{0.95f, 0.24f, 0.36f};
    const Vec3 gold{1.00f, 0.82f, 0.22f};

    f32 flap_freq = 3.2f + clamp_val(speed * 0.08f, 0.0f, 3.0f);
    f32 flap = std::sin(sim_time * flap_freq) * 0.14f;

    // Friendly Pterodactyl's sculpted head crest & shoulders low-center-left (never blocks the crosshair!)
    Vec3 neck_base = cam_pos - u * 0.58f + f * 0.92f - r * 0.20f;
    Vec3 head_pos  = cam_pos - u * 0.40f + f * 1.38f - r * 0.22f + u * (flap * 0.20f);
    mesh_add_cylinder(verts, indices, neck_base, head_pos, 0.12f, 0.09f, 8, teal, MAT_TOY_ENAMEL, 0.15f, -2.0f);
    mesh_add_sphere(verts, indices, head_pos, {0.11f, 0.10f, 0.16f}, 8, 6, teal, MAT_TOY_ENAMEL, 0.15f, -2.0f);
    mesh_add_cylinder(verts, indices, head_pos + f * 0.10f, head_pos + f * 0.42f - u * 0.03f, 0.06f, 0.015f, 7, gold, MAT_ORNAMENT_BRASS, 0.45f, -2.0f);
    mesh_add_cylinder(verts, indices, head_pos - f * 0.04f + u * 0.05f, head_pos - f * 0.28f + u * 0.18f, 0.06f, 0.015f, 7, coral, MAT_TOY_ENAMEL, 0.35f, -2.0f);

    // Sweeping Articulated Left & Right Pterodactyl Wings framing the lower peripheral cockpit!
    for (f32 s : {-1.0f, 1.0f}) {
        Vec3 inner = cam_pos + r * (s * 0.72f) - u * 0.46f + f * 1.05f + u * (flap * 0.45f);
        Vec3 outer = cam_pos + r * (s * 1.48f) - u * 0.34f + f * 0.96f + u * flap;
        mesh_add_oriented_box(verts, indices, inner, r, u, b, {0.42f, 0.025f, 0.24f}, coral, MAT_TOY_ENAMEL, 0.22f, -2.0f);
        mesh_add_oriented_box(verts, indices, outer, r, u, b, {0.40f, 0.020f, 0.18f}, teal, MAT_TOY_ENAMEL, 0.25f, -2.0f);
        // Gleaming festive golden wingtip stars!
        mesh_add_sphere(verts, indices, outer + r * (s * 0.38f), {0.045f, 0.045f, 0.045f}, 6, 4, gold, MAT_ORNAMENT_BRASS, 2.8f, -2.0f);
    }
}

namespace {

void add_held_weapon_3p(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    WeaponSlot slot,
    const Vec3& grip,
    const Vec3& fwd,
    const Vec3& right,
    const Vec3& up,
    f32 recoil) {
    Vec3 p0 = grip - fwd * (0.14f + recoil * 0.08f);
    Vec3 p1 = grip + fwd * (0.56f - recoil * 0.08f);
    if (slot == WeaponSlot::ChristmasFlute) {
        mesh_add_cylinder(verts, indices, p0, p1, 0.032f, 0.028f, 8, {1.0f, 0.84f, 0.30f}, MAT_ORNAMENT_BRASS, 0.45f, -2.0f);
    } else if (slot == WeaponSlot::CandyThrower) {
        mesh_add_cylinder(verts, indices, p0, p1, 0.068f, 0.060f, 9, {1.0f, 0.14f, 0.24f}, MAT_TOY_ENAMEL, 0.25f, -2.0f);
        mesh_add_sphere(verts, indices, grip + up * 0.10f, {0.075f, 0.068f, 0.085f}, 7, 5, {0.98f, 0.96f, 0.96f}, MAT_ICING_CREAM, 0.25f, -1.0f);
    } else if (slot == WeaponSlot::PartyPopper) {
        mesh_add_cylinder(verts, indices, p0, p1, 0.055f, 0.125f, 10, {0.88f, 0.12f, 0.42f}, MAT_VELVET_WOOL, 0.25f, -1.0f);
        mesh_add_torus_ring(verts, indices, p1, right, up, 0.125f, 0.022f, 10, 4, {1.0f, 0.82f, 0.20f}, MAT_ORNAMENT_BRASS, 0.8f);
    } else if (slot == WeaponSlot::ConfettiGrenadeLauncher) {
        mesh_add_cylinder(verts, indices, p0, p1, 0.082f, 0.092f, 10, {0.14f, 0.44f, 0.94f}, MAT_TOY_ENAMEL, 0.30f, -2.0f);
        mesh_add_cylinder(verts, indices, grip - fwd * 0.06f - up * 0.06f, grip + fwd * 0.14f - up * 0.06f, 0.115f, 0.115f, 10, {1.0f, 0.80f, 0.20f}, MAT_ORNAMENT_BRASS, 0.55f, -2.0f);
        mesh_add_torus_ring(verts, indices, p1, right, up, 0.095f, 0.020f, 10, 4, {1.0f, 0.28f, 0.86f}, MAT_ORNAMENT_BRASS, 1.6f);
    } else {
        mesh_add_cylinder(verts, indices, p0, p1, 0.095f, 0.070f, 10, {0.92f, 0.96f, 1.00f}, MAT_ORNAMENT_BRASS, 0.30f, -2.0f);
        mesh_add_sphere(verts, indices, grip + up * 0.12f, {0.10f, 0.09f, 0.14f}, 8, 6, {1.0f, 0.98f, 0.94f}, MAT_ICING_CREAM, 0.75f, -1.0f);
    }
    if (recoil > 0.25f) {
        mesh_add_sphere(verts, indices, p1 + fwd * 0.06f, {0.10f * recoil, 0.10f * recoil, 0.10f * recoil}, 6, 4, {1.0f, 0.84f, 0.24f}, MAT_ORNAMENT_BRASS, 5.2f, -2.0f);
    }
}

}  // namespace

void sculpt_gingerbread_hero(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& feet_pos,
    f32 yaw_rad,
    f32 pitch_rad,
    f32 stride_phase,
    f32 speed,
    f32 crouch_t,
    WeaponSlot weapon,
    f32 recoil,
    f32 sim_time,
    bool invincible,
    bool has_jetpack,
    bool jetpack_active) {
    // Player forward matches FpsController: (-sin(yaw), 0, -cos(yaw))
    Vec3 fwd{-std::sin(yaw_rad), 0.0f, -std::cos(yaw_rad)};
    Vec3 right{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 back = -fwd;

    const Vec3 cookie{0.70f, 0.35f, 0.14f};
    const Vec3 icing{0.99f, 0.98f, 0.96f};
    const Vec3 red{0.94f, 0.08f, 0.16f};
    const Vec3 green{0.14f, 0.86f, 0.36f};
    const Vec3 gold{1.00f, 0.82f, 0.20f};

    f32 move_f  = clamp_val(speed / 10.0f, 0.0f, 1.0f);
    f32 swing   = std::sin(stride_phase) * 0.24f * move_f;
    f32 bounce  = std::fabs(std::cos(stride_phase)) * 0.06f * move_f * (1.0f - crouch_t * 0.5f);
    f32 duck_y  = crouch_t * 0.44f;  // Smoothly drops entire Gingerbread Man behind 1.20m Snowball Forts!
    f32 lean_f  = crouch_t * 0.14f;
    f32 inv_em  = invincible ? (0.45f + 0.25f * std::sin(sim_time * 9.0f)) : 0.0f;

    Vec3 hip_c = feet_pos + u * (0.52f - duck_y * 0.60f + bounce);
    // Swinging Cookie Legs + White Royal-Icing Ankle Squiggle Rings!
    for (int side = -1; side <= 1; side += 2) {
        f32 fs = static_cast<f32>(side);
        f32 leg_sw = (side < 0) ? swing : -swing;
        Vec3 hip  = hip_c + right * (fs * 0.17f);
        Vec3 foot = feet_pos + right * (fs * 0.18f) + fwd * leg_sw + u * (0.07f + max_val(0.0f, leg_sw) * 0.22f);
        mesh_add_cylinder(verts, indices, foot, hip, 0.115f, 0.125f, 9, cookie, MAT_GINGERBREAD, inv_em, -1.0f);
        mesh_add_sphere(verts, indices, foot, {0.12f, 0.09f, 0.15f}, 7, 5, cookie, MAT_GINGERBREAD, inv_em, -1.0f);
        mesh_add_torus_ring(verts, indices, lerp(foot, hip, 0.30f), right, back, 0.125f, 0.028f, 9, 4, icing, MAT_ICING_CREAM, 0.15f);
    }

    // Baked Cookie Torso + Festive Red Bow Tie + 3 Glowing Gumdrop Buttons!
    Vec3 torso_c = feet_pos + u * (0.86f - duck_y * 0.82f + bounce) + fwd * lean_f;
    mesh_add_sphere(verts, indices, torso_c, {0.32f, 0.36f, 0.20f}, 11, 8, cookie, MAT_GINGERBREAD, inv_em, -1.0f);
    // Frosted Royal Icing Waist Sash (looks super sharp from behind in 3rd-person!)
    mesh_add_torus_ring(verts, indices, torso_c - u * 0.14f, right, back, 0.28f, 0.036f, 12, 4, icing, MAT_ICING_CREAM, 0.18f);
    // Cute Candy Gumdrop Buttons on front & little frosted Santa backpack/sash star on back!
    const Vec3 gums[3] = {red, green, gold};
    for (int g = 0; g < 3; ++g) {
        Vec3 gp = torso_c + u * (0.14f - static_cast<f32>(g) * 0.13f) + fwd * 0.18f;
        mesh_add_sphere(verts, indices, gp, {0.055f, 0.055f, 0.045f}, 6, 4, gums[g], MAT_TOY_ENAMEL, 0.6f, -2.0f);
    }
    // Festive Red Velvet Cape/Scarf Tail fluttering behind his shoulders!
    f32 flutter = std::sin(sim_time * 8.0f + stride_phase) * (0.04f + 0.06f * move_f);
    Vec3 collar = torso_c + u * 0.28f;
    mesh_add_torus_ring(verts, indices, collar, right, back, 0.22f, 0.052f, 12, 5, red, MAT_VELVET_WOOL, 0.20f);
    mesh_add_oriented_box(verts, indices, collar + back * (0.20f + flutter * 0.5f) - u * 0.16f,
                          right, u, back, {0.11f, 0.20f, 0.03f}, red, MAT_VELVET_WOOL, 0.22f, -1.0f);

    // Expressive Baked Gingerbread Head + Scalloped Royal-Icing Hairline + Glossy Pixar Eyes & Rosy Cheeks!
    Vec3 head_c = torso_c + u * 0.54f + fwd * (lean_f * 0.4f);
    mesh_add_sphere(verts, indices, head_c, {0.29f, 0.28f, 0.24f}, 11, 8, cookie, MAT_GINGERBREAD, inv_em, -1.0f);
    mesh_add_torus_ring(verts, indices, head_c + u * 0.17f, right, back, 0.22f, 0.040f, 12, 5, icing, MAT_ICING_CREAM, 0.25f);
    // Jaunty little festive Holiday Elf/Santa pom-pom beret tilted on his head!
    mesh_add_cylinder(verts, indices, head_c + u * 0.22f, head_c + u * 0.48f + back * 0.10f - right * 0.06f, 0.22f, 0.04f, 9, red, MAT_VELVET_WOOL, 0.20f, -1.0f);
    mesh_add_sphere(verts, indices, head_c + u * 0.50f + back * 0.12f - right * 0.06f, {0.075f, 0.075f, 0.075f}, 7, 5, icing, MAT_POWDER_SNOW, 0.8f, -1.0f);
    add_toy_eyes(verts, indices, head_c + fwd * 0.21f + u * 0.02f, fwd, right, 0.10f, 0.055f, false);

    // Left Swinging Cookie Arm + Right Aiming Arm Holding Equipped Friendship Weapon!
    Vec3 l_sh = torso_c + u * 0.20f - right * 0.30f;
    Vec3 l_hd = l_sh - u * 0.30f - right * 0.08f + fwd * (0.10f - swing * 0.8f);
    mesh_add_cylinder(verts, indices, l_sh, l_hd, 0.095f, 0.088f, 8, cookie, MAT_GINGERBREAD, inv_em, -1.0f);
    mesh_add_sphere(verts, indices, l_hd, {0.095f, 0.095f, 0.095f}, 7, 5, cookie, MAT_GINGERBREAD, inv_em, -1.0f);
    mesh_add_torus_ring(verts, indices, lerp(l_sh, l_hd, 0.72f), right, back, 0.095f, 0.024f, 8, 4, icing, MAT_ICING_CREAM, 0.15f);

    Vec3 aim_dir = normalize_or(fwd * std::cos(pitch_rad) + u * std::sin(pitch_rad), fwd);
    Vec3 aim_up  = normalize_or(cross(right, aim_dir), u);
    Vec3 r_sh = torso_c + u * 0.20f + right * 0.30f;
    Vec3 r_hd = r_sh + right * 0.08f + aim_dir * 0.34f - u * 0.06f;
    mesh_add_cylinder(verts, indices, r_sh, r_hd, 0.095f, 0.088f, 8, cookie, MAT_GINGERBREAD, inv_em, -1.0f);
    mesh_add_sphere(verts, indices, r_hd, {0.095f, 0.095f, 0.095f}, 7, 5, cookie, MAT_GINGERBREAD, inv_em, -1.0f);
    add_held_weapon_3p(verts, indices, weapon, r_hd + aim_dir * 0.08f, aim_dir, right, aim_up, recoil);

    // Optional Findable Colorful Bubble-Blower Jetpack strapped right onto the Gingerbread Man's back!
    if (has_jetpack) {
        Vec3 pack_c = torso_c + back * 0.24f + u * 0.04f;
        const Vec3 j_cyan{0.18f, 0.92f, 1.00f};
        const Vec3 j_pink{1.00f, 0.28f, 0.86f};
        f32 glow = jetpack_active ? (2.6f + 1.4f * std::sin(sim_time * 18.0f)) : 0.75f;
        // Crimson & gold harness straps wrapping over both gingerbread shoulders!
        for (f32 s : {-1.0f, 1.0f}) {
            Vec3 strap_top = torso_c + right * (s * 0.18f) + u * 0.26f;
            mesh_add_oriented_box(verts, indices, strap_top + back * 0.06f, right, u, back, {0.045f, 0.045f, 0.22f}, gold, MAT_ORNAMENT_BRASS, 0.8f);
            // Twin glossy Cyan (left) & Magenta (right) Soap-Bubble Tanks!
            Vec3 tc = pack_c + right * (s * 0.15f);
            Vec3 tcol = (s < 0.0f) ? j_cyan : j_pink;
            mesh_add_cylinder(verts, indices, tc - u * 0.22f, tc + u * 0.20f, 0.105f, 0.105f, 9, tcol, MAT_GLACIAL_ICE, glow * 0.55f, -2.0f);
            mesh_add_sphere(verts, indices, tc + u * 0.21f, {0.105f, 0.07f, 0.105f}, 7, 5, gold, MAT_ORNAMENT_BRASS, 1.1f, -2.0f);
            mesh_add_sphere(verts, indices, tc - u * 0.22f, {0.095f, 0.06f, 0.095f}, 7, 5, gold, MAT_ORNAMENT_BRASS, 0.9f, -2.0f);
            // Angled Bubble-Blower Nozzle + Golden Circular Bubble Wand with shimmering rainbow soap film!
            Vec3 wand_c = tc - u * 0.30f + back * 0.08f;
            mesh_add_cylinder(verts, indices, tc - u * 0.20f, wand_c, 0.045f, 0.032f, 7, gold, MAT_ORNAMENT_BRASS, 1.2f, -2.0f);
            mesh_add_torus_ring(verts, indices, wand_c, right, back, 0.095f, 0.022f, 10, 4, gold, MAT_ORNAMENT_BRASS, jetpack_active ? 4.8f : 1.8f);
            if (jetpack_active) {
                f32 ph = sim_time * 9.0f + s * 1.5f;
                Vec3 film{0.55f + 0.45f * std::sin(ph), 0.55f + 0.45f * std::sin(ph + 2.1f), 0.55f + 0.45f * std::sin(ph + 4.2f)};
                mesh_add_sphere(verts, indices, wand_c - u * 0.05f, {0.085f, 0.06f, 0.085f}, 6, 4, film, MAT_GLACIAL_ICE, 5.2f, -2.0f);
            }
        }
        // Candy-cane pressure crossbar connecting the twin soap tanks!
        mesh_add_cylinder(verts, indices, pack_c - right * 0.22f + u * 0.02f, pack_c + right * 0.22f + u * 0.02f, 0.045f, 0.045f, 7, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.55f);
    }

    // Ultimate Christmas Treat Jar Shimmering Rainbow Invincibility Aura Rings!
    if (invincible) {
        f32 a = sim_time * 4.5f;
        Vec3 ar{std::cos(a), 0.0f, -std::sin(a)};
        Vec3 rb{0.6f + 0.4f * std::sin(a), 0.6f + 0.4f * std::sin(a + 2.1f), 0.6f + 0.4f * std::sin(a + 4.2f)};
        mesh_add_torus_ring(verts, indices, torso_c + u * 0.12f, ar, u, 0.92f, 0.045f, 16, 4, rb, MAT_ORNAMENT_BRASS, 5.5f);
        mesh_add_torus_ring(verts, indices, torso_c + u * 0.12f, right, fwd, 0.85f, 0.040f, 16, 4, gold, MAT_ORNAMENT_BRASS, 5.0f);
    }
}

void sculpt_soap_bubble(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& pos,
    f32 radius,
    f32 hue,
    bool popping,
    f32 pop_t) {
    // Iridescent pastel-rainbow soap-film palette (crisp, joyful Toy-Story sheen!)
    f32 h = hue * kTwoPi;
    Vec3 col{
        0.58f + 0.42f * std::cos(h),
        0.58f + 0.42f * std::cos(h + 2.094f),
        0.58f + 0.42f * std::cos(h + 4.188f),
    };
    if (!popping) {
        mesh_add_sphere(verts, indices, pos, {radius, radius * 0.96f, radius}, 8, 6, col, MAT_GLACIAL_ICE, 1.95f, -2.0f);
        // Glossy white soap-bubble highlight glint!
        f32 hr = radius * 0.30f;
        mesh_add_sphere(verts, indices, pos + Vec3{radius * 0.38f, radius * 0.42f, radius * 0.25f}, {hr, hr, hr}, 5, 4, {1.0f, 1.0f, 1.0f}, MAT_ORNAMENT_BRASS, 4.8f, -2.0f);
    } else {
        // Crisp 0.11s *POP!* expanding rainbow mist ring + 3 bursting micro-droplets!
        f32 fade = clamp_val(1.0f - pop_t, 0.05f, 1.0f);
        f32 rr   = radius * (1.15f + pop_t * 1.10f);
        mesh_add_torus_ring(verts, indices, pos, {1, 0, 0}, {0, 0, 1}, rr, max_val(0.015f, radius * 0.14f * fade), 10, 4, col, MAT_ORNAMENT_BRASS, 5.6f * fade);
        for (int k = 0; k < 3; ++k) {
            f32 a = h + static_cast<f32>(k) * (kTwoPi / 3.0f);
            Vec3 dp = pos + Vec3{std::cos(a) * rr * 1.15f, (pop_t - 0.3f) * radius, std::sin(a) * rr * 1.15f};
            f32 dr = max_val(0.02f, radius * 0.22f * fade);
            mesh_add_sphere(verts, indices, dp, {dr, dr, dr}, 5, 4, {1.0f, 0.98f, 1.0f}, MAT_ORNAMENT_BRASS, 5.2f * fade, -2.0f);
        }
    }
}

void sculpt_pterodactyl_rider(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center_pos,
    const Quat& rot,
    f32 sim_time,
    f32 speed,
    WeaponSlot weapon,
    f32 recoil,
    bool invincible) {
    Vec3 r = rot.right();
    Vec3 u = rot.up();
    Vec3 f = rot.forward();
    Vec3 b = -f;

    const Vec3 teal{0.12f, 0.74f, 0.84f};
    const Vec3 coral{0.95f, 0.24f, 0.36f};
    const Vec3 gold{1.00f, 0.82f, 0.22f};
    const Vec3 cookie{0.70f, 0.35f, 0.14f};
    const Vec3 icing{0.99f, 0.98f, 0.96f};
    const Vec3 red{0.92f, 0.08f, 0.16f};

    f32 flap_freq = 3.6f + clamp_val(speed * 0.10f, 0.0f, 4.0f);
    f32 flap = std::sin(sim_time * flap_freq) * 0.95f;
    f32 boost_em = (speed > 26.0f ? 1.8f : 0.35f) + (invincible ? 1.2f : 0.0f);

    // Full 360-deg Oriented Toy-Story Giant Friendly Pterodactyl Body, Tail, Crest & Beak!
    mesh_add_oriented_box(verts, indices, center_pos, r, u, b, {0.58f, 0.44f, 1.35f}, teal, MAT_TOY_ENAMEL, 0.18f, -2.0f);
    mesh_add_cylinder(verts, indices, center_pos - f * 1.15f, center_pos - f * 2.55f + u * 0.18f, 0.28f, 0.05f, 8, coral, MAT_TOY_ENAMEL, 0.22f, -2.0f);
    Vec3 head = center_pos + f * 1.85f + u * 0.32f;
    mesh_add_cylinder(verts, indices, center_pos + f * 1.05f, head, 0.28f, 0.22f, 8, teal, MAT_TOY_ENAMEL, 0.18f, -2.0f);
    mesh_add_sphere(verts, indices, head, {0.34f, 0.30f, 0.46f}, 9, 6, teal, MAT_TOY_ENAMEL, 0.18f, -2.0f);
    mesh_add_cylinder(verts, indices, head + f * 0.32f, head + f * 1.35f - u * 0.10f, 0.18f, 0.03f, 8, gold, MAT_ORNAMENT_BRASS, 0.65f, -2.0f);
    mesh_add_cylinder(verts, indices, head - f * 0.12f + u * 0.15f, head - f * 1.15f + u * 0.56f, 0.18f, 0.03f, 7, coral, MAT_TOY_ENAMEL, 0.45f, -2.0f);

    // Sweeping Articulated 6m Wings flapping smoothly with velocity + Blazing Wingtip Star Trails!
    for (f32 s : {-1.0f, 1.0f}) {
        Vec3 w1 = center_pos + r * (s * 1.48f) + u * (flap * 0.42f);
        Vec3 w2 = center_pos + r * (s * 2.85f) + u * flap - f * 0.22f;
        mesh_add_oriented_box(verts, indices, w1, r, u, b, {0.98f, 0.08f, 0.68f}, coral, MAT_TOY_ENAMEL, 0.25f, -2.0f);
        mesh_add_oriented_box(verts, indices, w2, r, u, b, {0.86f, 0.06f, 0.48f}, teal,  MAT_TOY_ENAMEL, 0.28f, -2.0f);
        mesh_add_sphere(verts, indices, w2 + r * (s * 0.85f), {0.16f, 0.16f, 0.16f}, 6, 4, gold, MAT_ORNAMENT_BRASS, 3.2f + boost_em, -2.0f);
    }

    // Crimson & Gold Saddle + Adorable Little Gingerbread Man Rider perched proudly on top!
    Vec3 sad = center_pos + u * 0.50f + f * 0.10f;
    mesh_add_oriented_box(verts, indices, sad, r, u, b, {0.42f, 0.14f, 0.52f}, red, MAT_VELVET_WOOL, 0.25f, -1.0f);
    Vec3 g_torso = sad + u * 0.48f;
    mesh_add_sphere(verts, indices, g_torso, {0.26f, 0.30f, 0.20f}, 9, 6, cookie, MAT_GINGERBREAD, 0.15f, -1.0f);
    mesh_add_torus_ring(verts, indices, g_torso + u * 0.22f, r, f, 0.20f, 0.045f, 10, 4, red, MAT_VELVET_WOOL, 0.35f);
    Vec3 g_head = g_torso + u * 0.46f;
    mesh_add_sphere(verts, indices, g_head, {0.24f, 0.24f, 0.22f}, 9, 6, cookie, MAT_GINGERBREAD, 0.15f, -1.0f);
    mesh_add_torus_ring(verts, indices, g_head + u * 0.14f, r, f, 0.18f, 0.035f, 10, 4, icing, MAT_ICING_CREAM, 0.35f);
    mesh_add_cylinder(verts, indices, g_head + u * 0.18f, g_head + u * 0.42f - f * 0.14f, 0.18f, 0.03f, 8, red, MAT_VELVET_WOOL, 0.30f, -1.0f);
    add_held_weapon_3p(verts, indices, weapon, g_torso + r * 0.30f + f * 0.26f, f, r, u, recoil);

    if (invincible) {
        mesh_add_torus_ring(verts, indices, center_pos, r, u, 2.6f, 0.10f, 18, 5, gold, MAT_ORNAMENT_BRASS, 5.5f);
    }
}

void prop_add_giant_wreath_ring(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_r,
    const Vec3& axis_u,
    f32 radius) {
    Vec3 axis_n = normalize_or(cross(axis_r, axis_u));
    // Lush emerald pine wreath torus!
    mesh_add_torus_ring(verts, indices, center, axis_r, axis_u, radius, radius * 0.11f, 22, 6, {0.06f, 0.54f, 0.22f}, MAT_VELVET_WOOL, 0.12f);
    // 10 Glowing Christmas Ornaments & Fairy Bulbs encircling the giant wreath!
    const Vec3 bc[4] = {{1.0f, 0.12f, 0.20f}, {1.0f, 0.82f, 0.20f}, {0.20f, 0.94f, 1.0f}, {1.0f, 0.32f, 0.86f}};
    for (int k = 0; k < 10; ++k) {
        f32 a = static_cast<f32>(k) * (kTwoPi / 10.0f);
        Vec3 op = center + (axis_r * std::cos(a) + axis_u * std::sin(a)) * radius + axis_n * (radius * 0.08f);
        mesh_add_sphere(verts, indices, op, {radius * 0.075f, radius * 0.075f, radius * 0.075f}, 7, 5, bc[k % 4], MAT_ORNAMENT_BRASS, 6.2f);
    }
    // Giant Iconic Crimson Ribbon Bow crowning the top of the wreath!
    Vec3 top = center + axis_u * radius;
    const Vec3 red{0.94f, 0.06f, 0.14f}, gold{1.0f, 0.82f, 0.20f};
    mesh_add_sphere(verts, indices, top - axis_r * (radius * 0.18f), {radius * 0.18f, radius * 0.12f, radius * 0.10f}, 7, 5, red, MAT_VELVET_WOOL, 0.35f);
    mesh_add_sphere(verts, indices, top + axis_r * (radius * 0.18f), {radius * 0.18f, radius * 0.12f, radius * 0.10f}, 7, 5, red, MAT_VELVET_WOOL, 0.35f);
    mesh_add_sphere(verts, indices, top, {radius * 0.09f, radius * 0.09f, radius * 0.09f}, 7, 5, gold, MAT_ORNAMENT_BRASS, 2.2f);
}

void prop_add_hot_air_balloon(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    f32 radius,
    const Vec3& col_a,
    const Vec3& col_b) {
    Vec3 u{0.0f, 1.0f, 0.0f};
    // Striped Toy-Story Balloon Envelope (main sphere + festive contrasting waist band + crown finial!)
    mesh_add_sphere(verts, indices, center, {radius, radius * 1.15f, radius}, 14, 9, col_a, MAT_TOY_ENAMEL, 0.30f);
    mesh_add_torus_ring(verts, indices, center + u * (radius * 0.10f), {1, 0, 0}, {0, 0, 1}, radius * 0.98f, radius * 0.14f, 16, 5, col_b, MAT_VELVET_WOOL, 0.40f);
    mesh_add_torus_ring(verts, indices, center - u * (radius * 0.45f), {1, 0, 0}, {0, 0, 1}, radius * 0.84f, radius * 0.11f, 14, 5, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 2.4f);
    // Warm HDR glowing burner flame lighting the throat!
    Vec3 throat = center - u * (radius * 1.16f);
    mesh_add_sphere(verts, indices, throat, {radius * 0.26f, radius * 0.32f, radius * 0.26f}, 7, 5, {1.0f, 0.72f, 0.18f}, MAT_ORNAMENT_BRASS, 9.0f);
    // Woven Gingerbread Wicker Basket & twin suspension ropes!
    Vec3 basket = center - u * (radius * 1.88f);
    mesh_add_box(verts, indices, basket - Vec3{radius * 0.32f, radius * 0.28f, radius * 0.32f},
                 basket + Vec3{radius * 0.32f, radius * 0.28f, radius * 0.32f}, {0.62f, 0.34f, 0.15f}, MAT_GINGERBREAD);
    for (f32 s : {-1.0f, 1.0f}) {
        mesh_add_cylinder(verts, indices, basket + Vec3{s * radius * 0.26f, radius * 0.26f, 0.0f},
                          throat + Vec3{s * radius * 0.36f, 0.0f, 0.0f}, 0.06f, 0.06f, 5, {1.0f, 0.84f, 0.24f}, MAT_ORNAMENT_BRASS);
    }
}

void prop_add_cloud_bank(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    f32 scale,
    const Vec3& tint) {
    // 6 overlapping soft matte-Gouraud Pixar cloud puffs (-1.0f smooth shading -> dreamy moonlight volume!)
    const Vec3 offs[6] = {
        { 0.0f,  0.4f,  0.0f},
        {-2.6f, -0.2f,  0.5f},
        { 2.7f, -0.1f, -0.4f},
        {-1.3f,  0.9f, -0.7f},
        { 1.4f,  0.8f,  0.8f},
        { 0.0f, -0.5f, -1.2f},
    };
    const Vec3 rads[6] = {
        {2.8f, 1.5f, 2.3f},
        {2.2f, 1.2f, 1.9f},
        {2.3f, 1.2f, 2.0f},
        {1.9f, 1.2f, 1.7f},
        {1.8f, 1.1f, 1.7f},
        {2.4f, 1.0f, 1.8f},
    };
    for (int k = 0; k < 6; ++k) {
        mesh_add_sphere(verts, indices, center + offs[k] * scale, rads[k] * scale, 9, 6, tint, MAT_POWDER_SNOW, 0.22f, -1.0f);
    }
}

void prop_add_sky_train_viaduct(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    f32 y_deck,
    f32 z_pos,
    f32 half_span,
    const Vec3& pier_col,
    const Vec3& trim_col) {
    // Glowing candy-trimmed Sky-Viaduct Track Deck spanning across the canyon!
    mesh_add_box(verts, indices, {-half_span, y_deck - 1.6f, z_pos - 3.6f}, {half_span, y_deck, z_pos + 3.6f}, pier_col, MAT_GINGERBREAD);
    mesh_add_box(verts, indices, {-half_span, y_deck, z_pos - 3.9f}, {half_span, y_deck + 0.45f, z_pos - 3.1f}, trim_col, MAT_CANDY_CANE, 0.35f);
    mesh_add_box(verts, indices, {-half_span, y_deck, z_pos + 3.1f}, {half_span, y_deck + 0.45f, z_pos + 3.9f}, trim_col, MAT_CANDY_CANE, 0.35f);
    // Illuminated hanging railway arch lamps along the underside!
    for (f32 x = -half_span + 18.0f; x <= half_span - 18.0f; x += 26.0f) {
        mesh_add_box(verts, indices, {x - 1.6f, y_deck - 14.0f, z_pos - 2.6f}, {x + 1.6f, y_deck - 1.6f, z_pos + 2.6f}, pier_col, MAT_GLACIAL_ICE);
        mesh_add_sphere(verts, indices, {x, y_deck - 2.4f, z_pos + 3.4f}, {0.65f, 0.65f, 0.65f}, 6, 4, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 7.5f);
        mesh_add_sphere(verts, indices, {x, y_deck - 2.4f, z_pos - 3.4f}, {0.65f, 0.65f, 0.65f}, 6, 4, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 7.5f);
    }

    // Iconic Toy-Story NORTH POLE STEAM EXPRESS perched right on the viaduct!
    const Vec3 red{0.92f, 0.08f, 0.16f}, gold{1.0f, 0.82f, 0.20f}, grn{0.10f, 0.58f, 0.24f}, blu{0.14f, 0.46f, 0.94f};
    f32 ty = y_deck + 0.45f;
    // Crimson Steam Locomotive Engine (facing +X!)
    mesh_add_cylinder(verts, indices, {10.0f, ty + 2.2f, z_pos}, {21.0f, ty + 2.2f, z_pos}, 2.1f, 2.0f, 12, red, MAT_TOY_ENAMEL, 0.20f);
    mesh_add_box(verts, indices, {3.5f, ty + 0.4f, z_pos - 2.4f}, {11.0f, ty + 5.8f, z_pos + 2.4f}, grn, MAT_TOY_ENAMEL, 0.15f);
    mesh_add_box(verts, indices, {2.8f, ty + 5.8f, z_pos - 2.7f}, {11.6f, ty + 6.4f, z_pos + 2.7f}, gold, MAT_ORNAMENT_BRASS, 0.8f);
    // Warm glowing golden cab windows + blazing locomotive headlamp + chimney puffing icing steam!
    mesh_add_box(verts, indices, {5.2f, ty + 3.0f, z_pos - 2.52f}, {9.4f, ty + 5.0f, z_pos + 2.52f}, {1.0f, 0.80f, 0.28f}, MAT_TOY_ENAMEL, 5.5f);
    mesh_add_sphere(verts, indices, {21.2f, ty + 2.6f, z_pos}, {0.85f, 0.85f, 0.85f}, 8, 6, {1.0f, 0.92f, 0.45f}, MAT_ORNAMENT_BRASS, 9.5f);
    mesh_add_cylinder(verts, indices, {17.5f, ty + 3.8f, z_pos}, {17.5f, ty + 7.2f, z_pos}, 0.75f, 1.15f, 9, gold, MAT_ORNAMENT_BRASS, 0.5f);
    for (int p = 0; p < 4; ++p) {
        f32 fp = static_cast<f32>(p);
        mesh_add_sphere(verts, indices, {16.8f - fp * 2.8f, ty + 8.6f + fp * 1.4f, z_pos}, {1.4f + fp * 0.4f, 1.1f + fp * 0.3f, 1.3f + fp * 0.3f}, 7, 5, {0.98f, 0.98f, 1.0f}, MAT_POWDER_SNOW, 0.35f, -1.0f);
    }
    // 3 Festive Wrapped-Gift Passenger & Toy Freight Cars trailing behind!
    const Vec3 car_c[3] = {blu, red, grn};
    for (int c = 0; c < 3; ++c) {
        f32 cx = -7.0f - static_cast<f32>(c) * 14.5f;
        mesh_add_box(verts, indices, {cx - 5.5f, ty + 0.5f, z_pos - 2.3f}, {cx + 5.5f, ty + 4.4f, z_pos + 2.3f}, car_c[c], MAT_TOY_ENAMEL, 0.18f);
        mesh_add_box(verts, indices, {cx - 5.8f, ty + 4.4f, z_pos - 2.5f}, {cx + 5.8f, ty + 5.0f, z_pos + 2.5f}, {0.98f, 0.98f, 1.0f}, MAT_ICING_CREAM);
        mesh_add_box(verts, indices, {cx - 3.6f, ty + 1.8f, z_pos - 2.42f}, {cx + 3.6f, ty + 3.4f, z_pos + 2.42f}, {1.0f, 0.80f, 0.28f}, MAT_TOY_ENAMEL, 4.2f);
    }
}

void prop_add_garland_cable(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& p0,
    const Vec3& p1,
    f32 sag,
    int bulbs) {
    const Vec3 bc[4] = {{1.0f, 0.82f, 0.20f}, {1.0f, 0.12f, 0.24f}, {0.18f, 0.94f, 1.0f}, {0.20f, 0.96f, 0.42f}};
    Vec3 prev = p0;
    for (int i = 1; i <= bulbs; ++i) {
        f32 t = static_cast<f32>(i) / static_cast<f32>(bulbs);
        f32 drop = 4.0f * t * (1.0f - t) * sag;
        Vec3 cur = lerp(p0, p1, t) - Vec3{0.0f, drop, 0.0f};
        mesh_add_cylinder(verts, indices, prev, cur, 0.18f, 0.18f, 5, {0.08f, 0.48f, 0.20f}, MAT_VELVET_WOOL);
        if (i < bulbs) {
            mesh_add_sphere(verts, indices, cur - Vec3{0.0f, 0.35f, 0.0f}, {0.42f, 0.52f, 0.42f}, 6, 4, bc[i % 4], MAT_ORNAMENT_BRASS, 7.8f);
        }
        prev = cur;
    }
}

void prop_add_icicle_chandelier(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& top_anchor,
    f32 length_y,
    f32 spread_r,
    const Vec3& glow_col) {
    // Central tapering crystal stalactite + glowing crown ring + 5 orbiting jagged icicle spears!
    mesh_add_cylinder(verts, indices, top_anchor, top_anchor - Vec3{0.0f, length_y, 0.0f}, spread_r * 0.42f, 0.12f, 8, {0.55f, 0.90f, 1.0f}, MAT_GLACIAL_ICE, 0.45f);
    mesh_add_torus_ring(verts, indices, top_anchor - Vec3{0.0f, length_y * 0.25f, 0.0f}, {1, 0, 0}, {0, 0, 1}, spread_r * 0.95f, 0.22f, 14, 5, glow_col, MAT_ORNAMENT_BRASS, 5.2f);
    for (int k = 0; k < 5; ++k) {
        f32 a = static_cast<f32>(k) * (kTwoPi / 5.0f);
        Vec3 p = top_anchor + Vec3{std::cos(a) * spread_r * 0.78f, 0.0f, std::sin(a) * spread_r * 0.78f};
        f32 ly = length_y * (0.55f + 0.18f * static_cast<f32>(k % 2));
        mesh_add_cylinder(verts, indices, p, p - Vec3{0.0f, ly, 0.0f}, spread_r * 0.22f, 0.08f, 6, {0.68f, 0.94f, 1.0f}, MAT_GLACIAL_ICE, 0.35f);
        mesh_add_sphere(verts, indices, p - Vec3{0.0f, ly, 0.0f}, {0.36f, 0.36f, 0.36f}, 6, 4, glow_col, MAT_ORNAMENT_BRASS, 6.0f);
    }
}

void prop_add_candy_windmill(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;

    // Tapered Gingerbread & Icing Windmill Tower with 4 festive peppermint sails!
    mesh_add_cylinder(verts, indices, base_center, base_center + u * height, 2.2f, 1.35f, 10, {0.62f, 0.31f, 0.14f}, MAT_GINGERBREAD);
    mesh_add_cylinder(verts, indices, base_center + u * height, base_center + u * (height + 2.4f), 1.65f, 0.12f, 10, {0.92f, 0.08f, 0.16f}, MAT_VELVET_WOOL);
    Vec3 hub = base_center + u * (height * 0.82f) + f * 1.65f;
    mesh_add_sphere(verts, indices, hub, {0.55f, 0.55f, 0.55f}, 8, 6, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 3.2f);
    for (int k = 0; k < 4; ++k) {
        f32 a = static_cast<f32>(k) * (kPi * 0.5f) + 0.38f;
        Vec3 sr = r * std::cos(a) + u * std::sin(a);
        Vec3 su = -r * std::sin(a) + u * std::cos(a);
        mesh_add_oriented_box(verts, indices, hub + sr * 2.5f, sr, su, b, {2.3f, 0.52f, 0.10f}, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.45f);
    }
}

}  // namespace cd
