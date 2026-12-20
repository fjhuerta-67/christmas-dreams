#include "sim/proc_mesh.h"

#include <cmath>

namespace cd {

namespace {
thread_local bool g_mesh_lod_coarse = false;

// All instances of a tessellation share their angles, including the seam.
// Build once in memory (not in the binary), then share read-only across workers.
struct CirclePoint { f32 c, s; };
CirclePoint circle_point(int step, int segments) {
    const f32 angle = (static_cast<f32>(step) / segments) * kTwoPi;
    return {std::cos(angle), std::sin(angle)};
}

struct Circle {
    static constexpr int kMax = 32;
    struct Table {
        CirclePoint points[kMax + 1][kMax + 1]{};
        Table() {
            for (int n = 1; n <= kMax; ++n) {
                for (int i = 0; i <= n; ++i) points[n][i] = circle_point(i, n);
            }
        }
    };
    int segments;
    const CirclePoint* row;
    explicit Circle(int n) : segments(n) {
        static const Table cache;
        row = (n > 0 && n <= kMax) ? cache.points[n] : nullptr;
    }
    CirclePoint operator[](int i) const { return row ? row[i] : circle_point(i, segments); }
};

// Emit an entire grid in one vector growth, preserving winding and index order.
void grid_indices(std::vector<u32>& indices, u32 base, int rows, int cols, bool reverse) {
    if (rows <= 0 || cols <= 0) return;
    const std::size_t start = indices.size();
    indices.resize(start + static_cast<std::size_t>(rows) * cols * 6);
    u32* dst = indices.data() + start;
    const u32 stride = static_cast<u32>(cols + 1);
    const u32 first = reverse ? stride : 1u, second = reverse ? 1u : stride;
    const u32 third = reverse ? stride : stride + 1, fourth = reverse ? stride + 1 : stride;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            const u32 a = base + y * stride + x;
            *dst++ = a;     *dst++ = a + first; *dst++ = a + second;
            *dst++ = a + 1; *dst++ = a + third; *dst++ = a + fourth;
        }
    }
}

// Compact 28-byte data-driven 3D primitive descriptor in local (right, up, fwd) basis.
// a/b in cm (0.01m), r0/r1 in mm (0.001m), rgb as 0xRRGGBB -> ~6x smaller than inline 10-arg calls!
struct SculptPart {
    u8  kind;    // 0=sphere, 1=cyl, 2=obox, 3=torus(r,u), 4=torus(r,f)
    u8  mat;
    u8  s0, s1;
    i8  rh;
    u8  em10;
    i16 a[3];
    i16 b[3];
    i16 r0, r1;
    u32 rgb;
};

Vec3 rgb24(u32 c) {
    return {static_cast<f32>((c >> 16) & 0xFFu) * (1.0f / 255.0f),
            static_cast<f32>((c >> 8)  & 0xFFu) * (1.0f / 255.0f),
            static_cast<f32>(c         & 0xFFu) * (1.0f / 255.0f)};
}

void emit_parts(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& org,
    const Vec3& right,
    const Vec3& fwd,
    const SculptPart* parts,
    std::size_t count,
    f32 em_add = 0.0f,
    f32 scale = 1.0f,
    const Vec3* up_override = nullptr) {
    const Vec3 u = up_override ? *up_override : Vec3{0.0f, 1.0f, 0.0f};
    const Vec3 bk = -fwd;
    const f32 ps = 0.01f * scale;
    const f32 rs = 0.001f * scale;
    auto pt = [&](const i16 v[3]) -> Vec3 {
        return org + right * (v[0] * ps) + u * (v[1] * ps) + fwd * (v[2] * ps);
    };
    for (std::size_t i = 0; i < count; ++i) {
        const auto& q = parts[i];
        Vec3 c = rgb24(q.rgb);
        MaterialId m = static_cast<MaterialId>(q.mat);
        f32 em = q.em10 * 0.1f + em_add;
        f32 rh = static_cast<f32>(q.rh);
        Vec3 pa = pt(q.a);
        if (q.kind == 0u) {
            mesh_add_sphere(verts, indices, pa, {q.b[0] * ps, q.b[1] * ps, q.b[2] * ps}, q.s0, q.s1, c, m, em, rh);
        } else if (q.kind == 1u) {
            mesh_add_cylinder(verts, indices, pa, pt(q.b), q.r0 * rs, q.r1 * rs, q.s0, c, m, em, rh);
        } else if (q.kind == 2u) {
            mesh_add_oriented_box(verts, indices, pa, right, u, bk, {q.b[0] * ps, q.b[1] * ps, q.b[2] * ps}, c, m, em, rh);
        } else if (q.kind == 3u) {
            mesh_add_torus_ring(verts, indices, pa, right, u, q.r0 * rs, q.r1 * rs, q.s0, q.s1, c, m, em);
        } else {
            mesh_add_torus_ring(verts, indices, pa, right, fwd, q.r0 * rs, q.r1 * rs, q.s0, q.s1, c, m, em);
        }
    }
}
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
    const Circle longitude(segs_lon), latitude(2 * segs_lat);
    for (int iy = 0; iy <= segs_lat; ++iy) {
        const auto [cp, sp] = latitude[iy];
        for (int ix = 0; ix <= segs_lon; ++ix) {
            const auto [ct, st] = longitude[ix];
            Vec3 unit{sp * ct, cp, sp * st};
            Vec3 p{center.x + unit.x * radii.x, center.y + unit.y * radii.y, center.z + unit.z * radii.z};
            Vec3 n = normalize_or({unit.x / max_val(radii.x, 1e-4f), unit.y / max_val(radii.y, 1e-4f), unit.z / max_val(radii.z, 1e-4f)});
            verts.push_back({p.x, p.y, p.z, m, n.x, n.y, n.z, emissive, c.x, c.y, c.z, rough_hint});
        }
    }
    grid_indices(indices, base, segs_lat, segs_lon, false);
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
    const Circle circle(segs);
    for (int i = 0; i <= segs; ++i) {
        const auto [ca, sa] = circle[i];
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
            const auto& v = verts[base + 2 * i];
            verts.push_back({v.px, v.py, v.pz, m, dn.x, dn.y, dn.z, emissive, c.x, c.y, c.z, rough_hint});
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
            const auto& v = verts[base + 2 * i + 1];
            verts.push_back({v.px, v.py, v.pz, m, up.x, up.y, up.z, emissive, c.x, c.y, c.z, rough_hint});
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
    const Circle major(major_segs), minor(minor_segs);
    for (int i = 0; i <= major_segs; ++i) {
        const auto [cu, su] = major[i];
        Vec3 rad = axis_r * cu + axis_u * su;
        Vec3 ring_c = center + rad * major_r;
        for (int j = 0; j <= minor_segs; ++j) {
            const auto [cv, sv] = minor[j];
            Vec3 n = normalize_or(rad * cv + axis_n * sv);
            Vec3 p = ring_c + n * minor_r;
            verts.push_back({p.x, p.y, p.z, m, n.x, n.y, n.z, emissive, c.x, c.y, c.z, 0.0f});
        }
    }
    grid_indices(indices, base, major_segs, minor_segs, true);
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
    f32 anim_phase,
    u8 min_tier,
    u8 armor_tier = 0u) {
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 back = -fwd;
    f32 rem = clamp_val(1.0f - joy_ratio, 0.0f, 1.0f);

    // High-contrast golden-trimmed dark frame backing (always legible against snow OR dark aurora!)
    mesh_add_oriented_box(verts, indices, bar_center - fwd * 0.03f, right, up, back,
                          {half_w + 0.055f, half_h + 0.045f, 0.020f}, {0.98f, 0.80f, 0.22f}, MAT_ORNAMENT_BRASS, 1.2f, -2.0f);
    mesh_add_oriented_box(verts, indices, bar_center - fwd * 0.01f, right, up, back,
                          {half_w + 0.015f, half_h + 0.012f, 0.024f}, {0.06f, 0.05f, 0.10f}, MAT_TOY_ENAMEL, 0.05f, -2.0f);

    // Color-coded Minimum Weapon-Tier Armor Pip on left end (1=Gold Flute, 2=Red Candy, 3=Pink Popper, 4=Emerald Grenade/BFG!)
    if (!g_mesh_lod_coarse) {
        static constexpr u32 kTierRgb[4] = {0xFFD133u, 0xFA243Du, 0xFF47E0u, 0x2EEBB8u};
        u8 t_idx = (min_tier >= 1u && min_tier <= 4u) ? static_cast<u8>(min_tier - 1u) : 0u;
        Vec3 pip_c = bar_center - right * (half_w + half_h * 1.85f) + fwd * 0.02f;
        mesh_add_oriented_box(verts, indices, pip_c, right, up, back,
                              {half_h * 1.15f, half_h * 1.15f, 0.030f}, rgb24(kTierRgb[t_idx]), MAT_ORNAMENT_BRASS, 3.6f, -2.0f);
        // Armor Tier Chevrons above the meter for armored elites (1=Silver Tin, 2=Cyan Ice, 3=Royal Gold!)
        if (armor_tier > 0u) {
            static constexpr u32 kArmRgb[3] = {0xDCE6F0u, 0x3DF0FFu, 0xFFD42Eu};
            u32 ac = kArmRgb[min_val(static_cast<u32>(armor_tier - 1u), 2u)];
            u32 n_pips = min_val(static_cast<u32>(armor_tier), 3u);
            for (u32 k = 0; k < n_pips; ++k) {
                f32 ox = (static_cast<f32>(k) - static_cast<f32>(n_pips - 1u) * 0.5f) * (half_h * 2.5f);
                Vec3 ac_pos = bar_center + right * ox + up * (half_h * 2.15f) + fwd * 0.02f;
                mesh_add_oriented_box(verts, indices, ac_pos, right, up, back,
                                      {half_h * 0.90f, half_h * 0.65f, 0.025f}, rgb24(ac), MAT_ORNAMENT_BRASS, 3.4f, -2.0f);
            }
        }
    }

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

u8 min_weapon_tier_for_cast(CastKind kind, u32 boss_phase, u8 armor_tier) {
    u8 base = 1u;
    switch (kind) {
        case CastKind::CandyCane:      base = 1u; break;
        case CastKind::GigglyElf:
        case CastKind::NastyBird:      base = 2u; break;
        case CastKind::Penguin:
        case CastKind::Reindeer:
        case CastKind::Pterodactyl:
        case CastKind::NutcrackerMech: base = 3u; break;
        case CastKind::PolarBear:
        case CastKind::FrostOwlQueen:  base = 4u; break;
        case CastKind::SantaBoss:      base = (boss_phase >= 3u) ? 4u : 3u; break;
    }
    // Progressive Level Armor bumps weapon requirement (+1 tier on armored elites, capped at 4 so Grenade/BFG always work!)
    if (armor_tier >= 1u && kind != CastKind::Pterodactyl && kind != CastKind::SantaBoss &&
        kind != CastKind::NutcrackerMech && kind != CastKind::FrostOwlQueen) {
        if (armor_tier >= 2u || base <= 2u) {
            base = min_val(static_cast<u8>(base + 1u), static_cast<u8>(4u));
        }
    }
    return base;
}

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
    u32 boss_phase,
    u8 armor_tier) {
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
    else if (kind == CastKind::Pterodactyl)    { top_y = 2.60f; bar_hw = 1.75f; }
    else if (kind == CastKind::NutcrackerMech) { top_y = 3.55f; bar_hw = 1.60f; }
    else if (kind == CastKind::FrostOwlQueen)  { top_y = 2.85f; bar_hw = 1.70f; }
    else if (kind == CastKind::SantaBoss)      { top_y = 3.65f; bar_hw = 1.65f; }

    if (is_ally) {
        mesh_add_torus_ring(verts, indices, p + Vec3{0.0f, top_y, 0.0f}, {1, 0, 0}, {0, 0, 1}, bar_hw * 0.85f, 0.06f, 14, 6, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 3.6f);
    } else {
        add_overhead_life_meter(verts, indices, p + Vec3{0.0f, top_y, 0.0f}, fwd, right, bar_hw, (bar_hw > 1.2f) ? 0.14f : 0.095f,
                                joy_ratio, anim_phase, min_weapon_tier_for_cast(kind, boss_phase, armor_tier), armor_tier);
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
            for (int k = 0; k < 5; ++k) {
                f32 y0 = -0.85f + static_cast<f32>(k) * 0.30f;
                mesh_add_cylinder(verts, indices, p + Vec3{0.0f, y0, 0.0f}, p + Vec3{0.0f, y0 + 0.31f, 0.0f},
                                  0.24f, 0.23f, 12, rgb24((k % 2 == 0) ? 0xFAF7F5u : 0xF01429u), MAT_TOY_ENAMEL, joy_ratio * 0.25f + em_hit, -2.0f);
            }
            static constexpr SculptPart kHook[] = {
                {0, MAT_TOY_ENAMEL, 9, 6, -2, 0, {0, 82, 14}, {22, 22, 22}, 0, 0, 0xF01429u},
                {0, MAT_TOY_ENAMEL, 9, 6, -2, 0, {0, 90, 36}, {21, 21, 21}, 0, 0, 0xFAF7F5u},
                {0, MAT_TOY_ENAMEL, 9, 6, -2, 0, {0, 72, 50}, {20, 20, 20}, 0, 0, 0xF01429u},
            };
            emit_parts(verts, indices, p, right, fwd, kHook, 3, em_hit);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.25f, 0.0f} + fwd * 0.22f, fwd, right, 0.10f, 0.07f, is_ally);
            break;
        }
        case CastKind::GigglyElf: {
            mesh_add_cylinder(verts, indices, p - Vec3{0.0f, 0.85f, 0.0f}, p + Vec3{0.0f, 0.06f, 0.0f}, 0.42f, 0.25f, 12,
                              rgb24(is_ally ? 0x2ED961u : 0x1A943Du), MAT_VELVET_WOOL, em_hit, -1.0f);
            static constexpr SculptPart kElf[] = {
                {1, MAT_TOY_ENAMEL,    12, 0, -2, 0, {  0, -44,   0}, { 0, -30,   0}, 360, 350, 0x1A1414u},
                {0, MAT_ICING_CREAM,   12, 8, -1, 0, {  0,  35,   0}, {32,  31,  30},   0,   0, 0xFAC9A3u},
                {0, MAT_ICING_CREAM,    7, 5, -1, 0, {  0,  32,  30}, { 7,   6,   7},   0,   0, 0xFFA88Fu},
                {0, MAT_ICING_CREAM,    6, 4, -1, 0, {-33,  36,   0}, {10,   6,   6},   0,   0, 0xFAC9A3u},
                {0, MAT_ICING_CREAM,    6, 4, -1, 0, { 33,  36,   0}, {10,   6,   6},   0,   0, 0xFAC9A3u},
                {1, MAT_POWDER_SNOW,   12, 0, -1, 0, {  0,  50,   0}, { 0,  62,   0}, 340, 330, 0xF7FAFFu},
                {1, MAT_VELVET_WOOL,   12, 0, -1, 0, {  0,  60,   0}, { 0, 128, -14}, 290,  40, 0xE61A2Eu},
                {0, MAT_ORNAMENT_BRASS, 8, 6, -2, 16,{  0, 130, -16}, {10,  10,  10},   0,   0, 0xFFD138u},
            };
            emit_parts(verts, indices, p, right, fwd, kElf, 8, em_hit);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.39f, 0.0f} + fwd * 0.27f, fwd, right, 0.11f, 0.065f, is_ally);
            if (ai_state == EnemyAiState::Windup && !is_ally) {
                mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.95f, 0.0f} + right * 0.36f + fwd * 0.25f, {0.22f, 0.22f, 0.22f}, 8, 6, {0.55f, 0.95f, 1.0f}, MAT_ICING_CREAM, 5.5f, -2.0f);
            }
            break;
        }
        case CastKind::Penguin: {
            if (ai_state == EnemyAiState::Charge && !is_ally) {
                static constexpr SculptPart kSlide[] = {
                    {0, MAT_TOY_ENAMEL,  11, 8, -2, 4, {0, -44,  0}, {42, 32, 68},   0,  0, 0x172138u},
                    {0, MAT_ICING_CREAM,  9, 6, -1, 0, {0, -58,  0}, {34, 22, 54},   0,  0, 0xF7FAFFu},
                    {1, MAT_TOY_ENAMEL,   8, 0, -2,12, {0, -44, 55}, { 0,-44, 88}, 110, 20, 0xFF8A0Fu},
                };
                emit_parts(verts, indices, p, right, fwd, kSlide, 3, em_hit);
                add_toy_eyes(verts, indices, p + Vec3{0.0f, -0.28f, 0.0f} + fwd * 0.50f, fwd, right, 0.13f, 0.068f, is_ally);
            } else {
                static constexpr SculptPart kPeng[] = {
                    {0, MAT_TOY_ENAMEL,  12, 9, -2, 0, {  0, -12,  0}, {46, 64, 42}, 0, 0, 0x172138u},
                    {0, MAT_ICING_CREAM, 11, 8, -1, 0, {  0, -16, 15}, {34, 50, 34}, 0, 0, 0xF7FAFFu},
                    {0, MAT_TOY_ENAMEL,   7, 5, -2, 0, {-18, -74, 14}, {14,  6, 20}, 0, 0, 0xFF8A0Fu},
                    {0, MAT_TOY_ENAMEL,   7, 5, -2, 0, { 18, -74, 14}, {14,  6, 20}, 0, 0, 0xFF8A0Fu},
                };
                emit_parts(verts, indices, p, right, fwd, kPeng, 4, em_hit);
                mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.30f, 0.0f} + fwd * 0.34f, p + Vec3{0.0f, 0.26f, 0.0f} + fwd * 0.62f,
                                  0.11f, 0.02f, 9, rgb24(0xFF8A0Fu), MAT_TOY_ENAMEL, em_hit + (ai_state == EnemyAiState::Windup ? 3.5f : 0.0f), -2.0f);
                f32 flap = std::sin(anim_phase * (ai_state == EnemyAiState::Windup ? 9.0f : 2.5f)) * 0.22f;
                for (f32 s : {-0.48f, 0.48f}) {
                    mesh_add_sphere(verts, indices, p + right * s + Vec3{0.0f, flap, 0.0f}, {0.10f, 0.34f, 0.18f}, 8, 6, rgb24(0x172138u), MAT_TOY_ENAMEL, em_hit, -2.0f);
                }
                add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.38f, 0.0f} + fwd * 0.33f, fwd, right, 0.13f, 0.068f, is_ally);
            }
            break;
        }
        case CastKind::PolarBear: {
            static constexpr SculptPart kBear[] = {
                {0, MAT_POWDER_SNOW, 12, 9, -1, 0, {  0, -10,  0}, {72, 82, 66},   0,   0, 0xF2F7FFu},
                {0, MAT_POWDER_SNOW, 12, 8, -1, 0, {  0,  82, 18}, {46, 42, 44},   0,   0, 0xF2F7FFu},
                {0, MAT_ICING_CREAM,  9, 6, -1, 0, {  0,  74, 56}, {22, 17, 20},   0,   0, 0xFCFCFFu},
                {0, MAT_TOY_ENAMEL,   7, 5, -2, 0, {  0,  80, 72}, { 9,  7,  7},   0,   0, 0x0A0A0Fu},
                {0, MAT_POWDER_SNOW,  8, 6, -1, 0, {-32, 118, 12}, {14, 14, 10},   0,   0, 0xF2F7FFu},
                {0, MAT_POWDER_SNOW,  8, 6, -1, 0, { 32, 118, 12}, {14, 14, 10},   0,   0, 0xF2F7FFu},
                {1, MAT_VELVET_WOOL, 14, 0, -1, 0, {  0,  38,  0}, { 0, 54,  0}, 550, 500, 0xEB1A29u},
            };
            emit_parts(verts, indices, p, right, fwd, kBear, 7, em_hit);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.88f, 0.0f} + fwd * 0.56f, fwd, right, 0.18f, 0.075f, is_ally);
            if (ai_state == EnemyAiState::Windup && !is_ally) {
                mesh_add_sphere(verts, indices, p + Vec3{0.0f, 1.48f, 0.0f} + fwd * 0.35f, {0.42f, 0.42f, 0.42f}, 9, 6, {0.70f, 0.94f, 1.0f}, MAT_ICING_CREAM, 4.2f, -2.0f);
            }
            break;
        }
        case CastKind::NastyBird: {
            Vec3 body_col = rgb24(is_ally ? 0xFFD13Du : 0x3D579Eu);
            Vec3 wing_col = rgb24(is_ally ? 0xFFEB85u : 0xB8DBFFu);
            mesh_add_sphere(verts, indices, p, {0.52f, 0.45f, 0.72f}, 11, 8, body_col, MAT_TOY_ENAMEL, (is_ally ? 0.8f : 0.0f) + em_hit, -2.0f);
            f32 wy = std::sin(anim_phase * 4.5f) * 0.48f;
            for (f32 s : {-1.05f, 1.05f}) {
                mesh_add_oriented_box(verts, indices, p + right * s + Vec3{0.0f, wy, 0.0f}, right, {0, 1, 0}, -fwd, {0.72f, 0.07f, 0.36f}, wing_col, MAT_TOY_ENAMEL, em_hit, -2.0f);
            }
            f32 beak_em = (ai_state == EnemyAiState::Windup || ai_state == EnemyAiState::Charge) ? 6.0f : 0.0f;
            mesh_add_cylinder(verts, indices, p + fwd * 0.62f, p + fwd * 1.05f, 0.15f, 0.02f, 9, rgb24(0xFF9E14u), MAT_TOY_ENAMEL, beak_em + em_hit, -2.0f);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.15f, 0.0f} + fwd * 0.55f, fwd, right, 0.20f, 0.10f, is_ally);
            break;
        }
        case CastKind::Reindeer: {
            static constexpr SculptPart kDeer[] = {
                {0, MAT_VELVET_WOOL,   11, 8, -1, 0, {  0,   8,   0}, {42,  44, 74},   0,   0, 0x8F4F24u},
                {0, MAT_POWDER_SNOW,    9, 6, -1, 0, {  0,  14,  52}, {32,  36, 30},   0,   0, 0xEBD1ADu},
                {1, MAT_VELVET_WOOL,    9, 0, -1, 0, {  0,  25,  48}, { 0,  95, 62}, 200, 160, 0x8F4F24u},
                {0, MAT_VELVET_WOOL,   10, 7, -1, 0, {  0,  95,  62}, {26,  26, 34},   0,   0, 0x8F4F24u},
                {0, MAT_ORNAMENT_BRASS, 7, 5, -2,22, {  0,  40,  72}, {11,  11, 11},   0,   0, 0xFFD633u},
                {1, MAT_ORNAMENT_BRASS, 6, 0, -2, 0, {-16, 117,  62}, {-58,182, 50},  55,  35, 0xD1A861u},
                {1, MAT_ORNAMENT_BRASS, 6, 0, -2, 0, { 16, 117,  62}, { 58,182, 50},  55,  35, 0xD1A861u},
                {1, MAT_ORNAMENT_BRASS, 6, 0, -2, 0, {-39, 153,  55}, {-39,185, 77},  40,  25, 0xD1A861u},
                {1, MAT_ORNAMENT_BRASS, 6, 0, -2, 0, { 39, 153,  55}, { 39,185, 77},  40,  25, 0xD1A861u},
            };
            emit_parts(verts, indices, p, right, fwd, kDeer, 9, em_hit);
            f32 trot = std::sin(anim_phase * (ai_state == EnemyAiState::Charge ? 12.0f : 4.5f)) * 0.18f;
            for (int l = 0; l < 4; ++l) {
                f32 lift = ((l == 0 || l == 3) ? trot : -trot);
                Vec3 hip = p + right * ((l & 1) ? 0.26f : -0.26f) + fwd * (l < 2 ? 0.44f : -0.44f) - Vec3{0.0f, 0.18f, 0.0f};
                mesh_add_cylinder(verts, indices, hip, hip - Vec3{0.0f, 0.72f - lift, 0.0f}, 0.09f, 0.07f, 7, rgb24(0x8F4F24u), MAT_VELVET_WOOL, em_hit, -1.0f);
            }
            Vec3 head = p + Vec3{0.0f, 0.95f, 0.0f} + fwd * 0.62f;
            f32 nose_em = (ai_state == EnemyAiState::Windup || ai_state == EnemyAiState::Charge) ? 11.5f : 3.2f;
            mesh_add_sphere(verts, indices, head + fwd * 0.36f, {0.12f, 0.11f, 0.12f}, 8, 6, {1.0f, 0.06f, 0.12f}, MAT_ORNAMENT_BRASS, nose_em, -2.0f);
            add_toy_eyes(verts, indices, head + fwd * 0.24f + Vec3{0.0f, 0.08f, 0.0f}, fwd, right, 0.14f, 0.068f, is_ally);
            break;
        }
        case CastKind::Pterodactyl: {
            Vec3 body_c = rgb24(is_ally ? 0xFFD138u : 0x1FADC7u);
            Vec3 wing_c = rgb24(is_ally ? 0xFFF080u : 0xEB3857u);
            f32 flap = std::sin(anim_phase * 2.8f) * 1.15f;
            mesh_add_sphere(verts, indices, p, {0.85f, 0.68f, 1.55f}, 12, 8, body_c, MAT_TOY_ENAMEL, em_hit + (is_ally ? 0.6f : 0.1f), -2.0f);
            Vec3 head = p + fwd * 1.65f + Vec3{0.0f, 0.45f, 0.0f};
            mesh_add_sphere(verts, indices, head, {0.52f, 0.48f, 0.68f}, 10, 7, body_c, MAT_TOY_ENAMEL, em_hit, -2.0f);
            mesh_add_cylinder(verts, indices, head + fwd * 0.45f, head + fwd * 1.75f - Vec3{0.0f, 0.15f, 0.0f}, 0.28f, 0.04f, 9, rgb24(0xFFC72Eu), MAT_TOY_ENAMEL, em_hit + (ai_state == EnemyAiState::Windup ? 4.5f : 0.3f), -2.0f);
            mesh_add_cylinder(verts, indices, head - fwd * 0.20f + Vec3{0.0f, 0.22f, 0.0f}, head - fwd * 1.45f + Vec3{0.0f, 0.75f, 0.0f}, 0.26f, 0.04f, 8, wing_c, MAT_TOY_ENAMEL, em_hit + 0.4f, -2.0f);
            for (f32 s : {-1.0f, 1.0f}) {
                mesh_add_oriented_box(verts, indices, p + right * (s * 1.85f) + Vec3{0.0f, flap * 0.45f, 0.0f}, right, {0, 1, 0}, -fwd, {1.15f, 0.10f, 0.78f}, wing_c, MAT_TOY_ENAMEL, em_hit + 0.2f, -2.0f);
                mesh_add_oriented_box(verts, indices, p + right * (s * 3.35f) + Vec3{0.0f, flap, -0.25f},       right, {0, 1, 0}, -fwd, {0.95f, 0.08f, 0.56f}, body_c, MAT_TOY_ENAMEL, em_hit + 0.2f, -2.0f);
            }
            add_toy_eyes(verts, indices, head + fwd * 0.52f + Vec3{0.0f, 0.14f, 0.0f}, fwd, right, 0.28f, 0.14f, is_ally);
            break;
        }
        case CastKind::SantaBoss: {
            static constexpr SculptPart kSanta[] = {
                {1, MAT_VELVET_WOOL,   14, 0, -1, 0, {0, -85,   0}, {0, 115,   0}, 1150, 880, 0xEB1224u},
                {1, MAT_POWDER_SNOW,   14, 0, -1, 0, {0, -90,   0}, {0, -62,   0}, 1220,1180, 0xFCFCFFu},
                {1, MAT_TOY_ENAMEL,    14, 0, -2, 0, {0,   0,   0}, {0,  26,   0}, 1080,1060, 0x0F0F14u},
                {2, MAT_ORNAMENT_BRASS, 0, 0, -2,22, {0,  13, 106}, {26, 22,   8},    0,   0, 0xFFD133u},
                {0, MAT_ICING_CREAM,   12, 8, -1, 0, {0, 165,   0}, {62, 60,  58},    0,   0, 0xFCCCA8u},
                {0, MAT_POWDER_SNOW,   11, 7, -1, 0, {0, 123,  34}, {58, 55,  44},    0,   0, 0xFCFCFFu},
                {1, MAT_POWDER_SNOW,   14, 0, -1, 0, {0, 203,   0}, {0, 227,   0},  680, 640, 0xFCFCFFu},
                {1, MAT_VELVET_WOOL,   12, 0, -1, 0, {0, 223,   0}, {0, 313, -25},  580,  80, 0xEB1224u},
                {0, MAT_POWDER_SNOW,    8, 6, -1,18, {0, 317, -28}, {18, 18,  18},    0,   0, 0xFCFCFFu},
            };
            emit_parts(verts, indices, p, right, fwd, kSanta, 9, em_hit);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 1.75f, 0.0f} + fwd * 0.52f, fwd, right, 0.22f, 0.11f, is_ally);
            if (boss_phase >= 3u) {
                static constexpr SculptPart kSleigh[] = {
                    {2, MAT_TOY_ENAMEL,     0, 0, -2,  8, {   0,-115, 0}, {155, 42, 215}, 0, 0, 0xEB1224u},
                    {2, MAT_ORNAMENT_BRASS, 0, 0, -2, 36, {-135,-157, 0}, { 12, 14, 255}, 0, 0, 0xFFD133u},
                    {2, MAT_ORNAMENT_BRASS, 0, 0, -2, 36, { 135,-157, 0}, { 12, 14, 255}, 0, 0, 0xFFD133u},
                };
                emit_parts(verts, indices, p, right, fwd, kSleigh, 3, 0.0f);
            }
            if (ai_state == EnemyAiState::Windup && !is_ally) {
                mesh_add_sphere(verts, indices, p + Vec3{0.0f, 2.50f, 0.0f} + fwd * 0.65f, {0.48f, 0.48f, 0.48f}, 9, 6, rgb24(0xFFD133u), MAT_ORNAMENT_BRASS, 6.5f, -2.0f);
            }
            break;
        }
        case CastKind::NutcrackerMech: {
            // L5 MID-BOSS: Giant Clockwork Toy-Soldier Nutcracker Mech with Twin Candy Cannons & Spinning Gold Key!
            static constexpr SculptPart kNut[] = {
                {2, MAT_TOY_ENAMEL,     0, 0, -2,  6, {  0,  10,   0}, {95, 115, 72},    0,   0, 0xD81426u},  // Crimson armor torso
                {2, MAT_ORNAMENT_BRASS, 0, 0, -2, 24, {  0,  30,  75}, {78,  14, 10},    0,   0, 0xFFD433u},  // Gold braid
                {2, MAT_ORNAMENT_BRASS, 0, 0, -2, 24, {  0, -15,  75}, {78,  14, 10},    0,   0, 0xFFD433u},  // Gold belt
                {0, MAT_ICING_CREAM,   12, 8, -1,  0, {  0, 165,   0}, {62,  58, 58},    0,   0, 0xFACCA6u},  // Painted wooden head
                {2, MAT_POWDER_SNOW,    0, 0, -1,  0, {  0, 128,  52}, {48,  16, 16},    0,   0, 0xFCFCFFu},  // Handlebar mustache
                {1, MAT_TOY_ENAMEL,    12, 0, -2,  4, {  0, 205,   0}, { 0, 310,  0},  640, 720, 0x1A1E36u},  // Tall Shako hat
                {0, MAT_ORNAMENT_BRASS, 8, 6, -2, 36, {  0, 260,  66}, {22,  26, 10},    0,   0, 0xFFD433u},  // Gold Shako emblem
                {1, MAT_CANDY_CANE,    10, 0, -2, 10, {-125,  75, -10},{-125, 75,135}, 240, 200, 0xFAF7F5u},  // Left candy cannon
                {1, MAT_CANDY_CANE,    10, 0, -2, 10, { 125,  75, -10},{ 125, 75,135}, 240, 200, 0xFAF7F5u},  // Right candy cannon
                {1, MAT_TOY_ENAMEL,    10, 0, -2,  0, { -52,-105,   0},{ -52,-215, 0}, 300, 340, 0x1A1E36u},  // Left boot thruster
                {1, MAT_TOY_ENAMEL,    10, 0, -2,  0, {  52,-105,   0},{  52,-215, 0}, 300, 340, 0x1A1E36u},  // Right boot thruster
            };
            emit_parts(verts, indices, p, right, fwd, kNut, sizeof(kNut) / sizeof(kNut[0]), em_hit);
            // Spinning giant brass wind-up key on its back + glowing cyan jet flame!
            f32 ka = anim_phase * 2.8f;
            Vec3 kr = right * std::cos(ka) + Vec3{0, 1, 0} * std::sin(ka);
            Vec3 ku = -right * std::sin(ka) + Vec3{0, 1, 0} * std::cos(ka);
            Vec3 kpos = p - fwd * 1.15f + Vec3{0.0f, 0.35f, 0.0f};
            mesh_add_cylinder(verts, indices, p - fwd * 0.65f + Vec3{0.0f, 0.35f, 0.0f}, kpos, 0.14f, 0.14f, 8, rgb24(0xFFD433u), MAT_ORNAMENT_BRASS, 2.8f + em_hit, -2.0f);
            mesh_add_torus_ring(verts, indices, kpos + kr * 0.55f, kr, ku, 0.42f, 0.11f, 12, 5, rgb24(0xFFD433u), MAT_ORNAMENT_BRASS, 3.6f + em_hit);
            mesh_add_torus_ring(verts, indices, kpos - kr * 0.55f, kr, ku, 0.42f, 0.11f, 12, 5, rgb24(0xFFD433u), MAT_ORNAMENT_BRASS, 3.6f + em_hit);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 1.72f, 0.0f} + fwd * 0.54f, fwd, right, 0.22f, 0.11f, is_ally);
            if (ai_state == EnemyAiState::Windup && !is_ally) {
                for (f32 s : {-1.25f, 1.25f}) {
                    mesh_add_sphere(verts, indices, p + right * s + fwd * 1.45f + Vec3{0.0f, 0.75f, 0.0f}, {0.34f, 0.34f, 0.34f}, 8, 6, {1.0f, 0.20f, 0.32f}, MAT_ORNAMENT_BRASS, 7.0f, -2.0f);
                }
            }
            break;
        }
        case CastKind::FrostOwlQueen: {
            // L8 MID-BOSS: Majestic Crystalline Snowy Queen Frost-Owl with Sweeping Sapphire Wings & Golden Tiara!
            Vec3 plum_c = rgb24(is_ally ? 0xFFF29Cu : 0xECF6FFu);
            Vec3 wing_c = rgb24(is_ally ? 0xFFD433u : 0x3AD4FFu);
            f32 flap = std::sin(anim_phase * 2.5f) * 1.05f;
            mesh_add_sphere(verts, indices, p, {1.15f, 1.35f, 1.05f}, 12, 9, plum_c, MAT_POWDER_SNOW, em_hit + 0.35f, -1.0f);
            Vec3 head = p + Vec3{0.0f, 1.35f, 0.0f} + fwd * 0.30f;
            mesh_add_sphere(verts, indices, head, {0.82f, 0.76f, 0.78f}, 11, 8, plum_c, MAT_POWDER_SNOW, em_hit + 0.35f, -1.0f);
            // Glowing crystalline Golden Tiara crown + Ice-Sapphire crest gem!
            mesh_add_torus_ring(verts, indices, head + Vec3{0.0f, 0.68f, 0.0f}, right, fwd, 0.62f, 0.11f, 14, 5, rgb24(0xFFD433u), MAT_ORNAMENT_BRASS, 4.4f + em_hit);
            mesh_add_sphere(verts, indices, head + Vec3{0.0f, 0.88f, 0.0f} + fwd * 0.56f, {0.20f, 0.32f, 0.16f}, 8, 5, {0.24f, 0.96f, 1.0f}, MAT_GLACIAL_ICE, 7.2f + em_hit, -2.0f);
            // Curved golden owl beak + giant sweeping glacial wings!
            mesh_add_cylinder(verts, indices, head + fwd * 0.72f, head + fwd * 1.25f - Vec3{0.0f, 0.25f, 0.0f}, 0.24f, 0.04f, 8, rgb24(0xFFAE1Au), MAT_ORNAMENT_BRASS, em_hit + (ai_state == EnemyAiState::Windup ? 5.5f : 0.6f), -2.0f);
            for (f32 s : {-1.0f, 1.0f}) {
                mesh_add_oriented_box(verts, indices, p + right * (s * 1.95f) + Vec3{0.0f, 0.35f + flap * 0.45f, 0.0f}, right, {0, 1, 0}, -fwd, {1.25f, 0.14f, 0.82f}, wing_c, MAT_GLACIAL_ICE, em_hit + 1.4f, -2.0f);
                mesh_add_oriented_box(verts, indices, p + right * (s * 3.55f) + Vec3{0.0f, 0.35f + flap, -0.20f},       right, {0, 1, 0}, -fwd, {1.05f, 0.10f, 0.58f}, plum_c, MAT_POWDER_SNOW, em_hit + 0.8f, -1.0f);
            }
            add_toy_eyes(verts, indices, head + fwd * 0.68f + Vec3{0.0f, 0.10f, 0.0f}, fwd, right, 0.32f, 0.16f, is_ally);
            break;
        }
    }

    // Progressive Level 3D Sculpted Toy-Story Armor (Tier 1 Tin Plate, Tier 2 Glacial Ice Mail, Tier 3 Royal Gold Plate!)
    if (armor_tier > 0u && !is_ally && kind != CastKind::Pterodactyl && kind != CastKind::SantaBoss &&
        kind != CastKind::NutcrackerMech && kind != CastKind::FrostOwlQueen) {
        static constexpr u32 kPlateRgb[3] = {0xD4DFEBu, 0x4CEEFFu, 0xFFD433u};
        static constexpr u32 kTrimRgb[3]  = {0xFA243Du, 0xE6FCFFu, 0xEB1224u};
        u32 ti = min_val(static_cast<u32>(armor_tier - 1u), 2u);
        MaterialId amat = (armor_tier == 2u) ? MAT_GLACIAL_ICE : MAT_ORNAMENT_BRASS;
        Vec3 acol = rgb24(kPlateRgb[ti]);
        Vec3 tcol = rgb24(kTrimRgb[ti]);
        f32 a_em  = (armor_tier == 2u ? 1.8f : (armor_tier == 3u ? 1.4f : 0.6f)) + em_hit;

        f32 helm_y = 0.78f, chest_y = 0.05f, chest_z = 0.34f, sw = 0.44f, hr = 0.32f;
        if (kind == CastKind::CandyCane)     { helm_y = 0.96f; chest_y = 0.08f; chest_z = 0.28f; sw = 0.32f; hr = 0.26f; }
        else if (kind == CastKind::PolarBear){ helm_y = 1.15f; chest_y = 0.18f; chest_z = 0.66f; sw = 0.76f; hr = 0.44f; }
        else if (kind == CastKind::Reindeer) { helm_y = 1.45f; chest_y = 0.32f; chest_z = 0.50f; sw = 0.54f; hr = 0.36f; }
        else if (kind == CastKind::NastyBird){ helm_y = 0.44f; chest_y = 0.04f; chest_z = 0.48f; sw = 0.56f; hr = 0.30f; }

        mesh_add_oriented_box(verts, indices, p + Vec3{0.0f, chest_y, 0.0f} + fwd * chest_z, right, {0, 1, 0}, -fwd,
                              {sw * 0.62f, sw * 0.55f, 0.08f}, acol, amat, a_em, -2.0f);
        mesh_add_torus_ring(verts, indices, p + Vec3{0.0f, helm_y, 0.0f}, right, fwd, hr, 0.065f, 10, 4, acol, amat, a_em + 0.4f);
        if (armor_tier >= 2u) {
            for (f32 s : {-1.0f, 1.0f}) {
                mesh_add_sphere(verts, indices, p + Vec3{0.0f, chest_y + sw * 0.42f, 0.0f} + right * (s * sw),
                                {sw * 0.34f, sw * 0.28f, sw * 0.34f}, 7, 5, acol, amat, a_em, -2.0f);
            }
        }
        if (armor_tier >= 3u) {
            mesh_add_oriented_box(verts, indices, p + Vec3{0.0f, helm_y + hr * 0.72f, 0.0f} - fwd * 0.04f, right, {0, 1, 0}, -fwd,
                                  {0.07f, 0.24f, 0.22f}, tcol, MAT_VELVET_WOOL, 1.2f + em_hit, -1.0f);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, chest_y, 0.0f} + fwd * (chest_z + 0.09f),
                            {0.12f, 0.12f, 0.06f}, 6, 4, tcol, MAT_ORNAMENT_BRASS, 3.4f + em_hit, -2.0f);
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
    bool draw_gun,
    bool draw_crosshair) {
    Vec3 cam_r = cam_rot.right();
    Vec3 cam_u = cam_rot.up();
    Vec3 cam_f = cam_rot.forward();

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

    // Crosshair is now rendered as a bold, resolution-independent 2D HUD reticle in hud_menu.cpp
    // (zero wall depth-clipping, crisp high-DPI readability on 1080p, 1440p, 4K, 5120x1440 & Retina!).
    (void)draw_crosshair;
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
    static constexpr SculptPart kWin[] = {
        {2, MAT_ICING_CREAM, 0, 0, 0,  0, {  0, 0,   0}, {68, 68, 10}, 0, 0, 0xFAF5F2u},
        {2, MAT_TOY_ENAMEL,  0, 0, 0, 52, {  0, 0,  -5}, {54, 54,  8}, 0, 0, 0xFFC747u},
        {2, MAT_GINGERBREAD, 0, 0, 0,  0, {  0, 0, -11}, {54,  5,  4}, 0, 0, 0x6B2914u},
        {2, MAT_GINGERBREAD, 0, 0, 0,  0, {  0, 0, -11}, { 5, 54,  4}, 0, 0, 0x6B2914u},
        {2, MAT_VELVET_WOOL, 0, 0, 0,  0, {-86, 0,  -4}, {20, 68,  8}, 0, 0, 0xEB1429u},
        {2, MAT_VELVET_WOOL, 0, 0, 0,  0, { 86, 0,  -4}, {20, 68,  8}, 0, 0, 0xEB1429u},
    };
    auto add_window = [&](const Vec3& wc, const Vec3& wr, const Vec3& wb) {
        emit_parts(verts, indices, wc, wr, -wb, kWin, 6);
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
    static constexpr SculptPart kSnowman[] = {
        {0, MAT_POWDER_SNOW, 10, 7, -1, 0, {  0,  68,  0}, {  78,  72, 78},   0,   0, 0xF5FAFFu},
        {0, MAT_POWDER_SNOW, 10, 7, -1, 0, {  0, 162,  0}, {  58,  54, 58},   0,   0, 0xF5FAFFu},
        {0, MAT_POWDER_SNOW,  9, 6, -1, 0, {  0, 236,  0}, {  42,  40, 42},   0,   0, 0xF5FAFFu},
        {4, MAT_VELVET_WOOL, 12, 5,  0, 2, {  0, 202,  0}, {   0,   0,  0}, 420, 110, 0xF00F24u},
        {2, MAT_VELVET_WOOL,  0, 0, -1, 2, { 18, 166, 50}, {  10,  34,  6},   0,   0, 0xF00F24u},
        {1, MAT_TOY_ENAMEL,   7, 0, -2, 0, {  0, 236, 36}, {   0, 232, 80},  90,  15, 0xFF700Du},
        {0, MAT_TOY_ENAMEL,   6, 4, -2, 0, {-14, 248, 36}, {   6,   6,  6},   0,   0, 0x0F0F14u},
        {0, MAT_TOY_ENAMEL,   6, 4, -2, 0, { 14, 248, 36}, {   6,   6,  6},   0,   0, 0x0F0F14u},
        {0, MAT_TOY_ENAMEL,   6, 4, -2, 0, {  0, 134, 55}, {   7,   7,  7},   0,   0, 0x0F0F14u},
        {0, MAT_TOY_ENAMEL,   6, 4, -2, 0, {  0, 158, 55}, {   7,   7,  7},   0,   0, 0x0F0F14u},
        {0, MAT_TOY_ENAMEL,   6, 4, -2, 0, {  0, 182, 55}, {   7,   7,  7},   0,   0, 0x0F0F14u},
        {1, MAT_GINGERBREAD,  6, 0,  0, 0, {-52, 172,  0}, {-120, 214,  0},  50,  30, 0x6B3317u},
        {1, MAT_GINGERBREAD,  6, 0,  0, 0, { 52, 172,  0}, { 120, 214,  0},  50,  30, 0x6B3317u},
        {1, MAT_VELVET_WOOL, 10, 0,  0, 0, {  0, 272,  0}, {   0, 281,  0}, 560, 560, 0x0F0F14u},
        {1, MAT_VELVET_WOOL, 10, 0,  0, 2, {  0, 280,  0}, {   0, 296,  0}, 370, 370, 0xF00F24u},
        {1, MAT_VELVET_WOOL, 10, 0,  0, 0, {  0, 294,  0}, {   0, 348,  0}, 350, 400, 0x0F0F14u},
    };
    emit_parts(verts, indices, base_center, r, f, kSnowman, sizeof(kSnowman) / sizeof(kSnowman[0]), 0.0f, scale);
}

void prop_add_toy_nutcracker(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 scale,
    f32 yaw_rad) {
    Vec3 r{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    Vec3 f{std::sin(yaw_rad), 0.0f,  std::cos(yaw_rad)};
    static constexpr SculptPart kNut[] = {
        {1, MAT_ORNAMENT_BRASS, 10, 0,  0,  0, {  0,   0,  0}, {  0,  16,  0}, 550, 520, 0xFFCC38u},
        {1, MAT_TOY_ENAMEL,      8, 0,  0,  0, {-18,  16,  0}, {-18,  70,  0}, 130, 120, 0x12141Au},
        {1, MAT_TOY_ENAMEL,      8, 0,  0,  0, { 18,  16,  0}, { 18,  70,  0}, 130, 120, 0x12141Au},
        {1, MAT_VELVET_WOOL,     8, 0,  0,  0, {-18,  70,  0}, {-18, 125,  0}, 130, 140, 0x1F47C7u},
        {1, MAT_VELVET_WOOL,     8, 0,  0,  0, { 18,  70,  0}, { 18, 125,  0}, 130, 140, 0x1F47C7u},
        {1, MAT_VELVET_WOOL,    10, 0,  0,  1, {  0, 120,  0}, {  0, 215,  0}, 340, 380, 0xEB1424u},
        {1, MAT_TOY_ENAMEL,     10, 0,  0,  0, {  0, 134,  0}, {  0, 146,  0}, 370, 370, 0x12141Au},
        {2, MAT_ORNAMENT_BRASS,  0, 0,  0,  5, {  0, 140, 37}, { 10,   9,  4},   0,   0, 0xFFCC38u},
        {0, MAT_ORNAMENT_BRASS,  7, 5,  0,  4, {-40, 206,  0}, { 15,  11, 15},   0,   0, 0xFFCC38u},
        {0, MAT_ORNAMENT_BRASS,  7, 5,  0,  4, { 40, 206,  0}, { 15,  11, 15},   0,   0, 0xFFCC38u},
        {1, MAT_VELVET_WOOL,     7, 0,  0,  0, {-44, 200,  0}, {-46, 130,  0}, 110,  90, 0xEB1424u},
        {1, MAT_VELVET_WOOL,     7, 0,  0,  0, { 44, 200,  0}, { 46, 130,  0}, 110,  90, 0xEB1424u},
        {0, MAT_ICING_CREAM,    10, 7, -1,  0, {  0, 248,  0}, { 31,  34, 30},   0,   0, 0xFACCAAu},
        {2, MAT_POWDER_SNOW,     0, 0, -1,  0, {  0, 226, 28}, { 17,  18,  8},   0,   0, 0xFAFAFFu},
        {0, MAT_TOY_ENAMEL,      6, 4, -2,  0, {-11, 256, 26}, {  5,   5,  5},   0,   0, 0x12141Au},
        {0, MAT_TOY_ENAMEL,      6, 4, -2,  0, { 11, 256, 26}, {  5,   5,  5},   0,   0, 0x12141Au},
        {1, MAT_VELVET_WOOL,    10, 0, -1,  0, {  0, 276,  0}, {  0, 342,  0}, 300, 350, 0x12141Au},
        {0, MAT_ORNAMENT_BRASS,  7, 5, -2, 14, {  0, 312, 33}, { 10,  14,  6},   0,   0, 0xFFCC38u},
    };
    emit_parts(verts, indices, base_center, r, f, kNut, sizeof(kNut) / sizeof(kNut[0]), 0.0f, scale);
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

    static constexpr u32 kHaloRgb[13] = {
        0xFF2438u, 0xFF57DBu, 0xFFF0B8u, 0x6BE0FFu, 0xFFD62Eu, 0x38F5FFu, 0xFFD13Du, 0x3DF5FFu, 0xFF7A24u,
        0x4CEEFFu, 0xFF3370u, 0x2EF56Eu, 0xFFE038u
    };
    u32 ki = min_val(static_cast<u32>(kind), 12u);
    mesh_add_torus_ring(verts, indices, pos - u * 0.42f, {1, 0, 0}, {0, 0, 1}, 0.56f, 0.055f, 14, 5, rgb24(kHaloRgb[ki]), MAT_ORNAMENT_BRASS, 3.6f);

    static constexpr SculptPart kP0[] = {
        {1, MAT_CANDY_CANE,     10, 0, 0,  4, {0, -32, 0}, {0, 28, 0}, 300, 300, 0xFFF5F5u},
        {1, MAT_VELVET_WOOL,    10, 0, 0,  5, {0,  28, 0}, {0, 42, 0}, 330, 330, 0xF01429u},
        {0, MAT_ORNAMENT_BRASS,  7, 5, 0, 18, {0,  48, 0}, {14,14,14},   0,   0, 0xFFD138u},
    };
    static constexpr SculptPart kP1[] = {
        {1, MAT_TOY_ENAMEL,     10, 0, 0,  6, {-38,  0,  0}, { 38, 0, 0}, 240, 240, 0xF533C2u},
        {1, MAT_ORNAMENT_BRASS,  8, 0, 0, 12, {-62,  0,  0}, {-38, 0, 0}, 300, 140, 0xFFD138u},
        {1, MAT_ORNAMENT_BRASS,  8, 0, 0, 12, { 38,  0,  0}, { 62, 0, 0}, 140, 300, 0xFFD138u},
        {0, MAT_ORNAMENT_BRASS,  6, 4, 0, 40, {  0, 38, 22}, { 10,10,10},   0,   0, 0x33F0FFu},
        {0, MAT_ORNAMENT_BRASS,  6, 4, 0, 40, {  0, 32,-24}, { 10,10,10},   0,   0, 0xFFD633u},
    };
    static constexpr SculptPart kP2[] = {
        {1, MAT_ORNAMENT_BRASS, 10, 0, 0,  7, {0, -36, 0}, {0, 24, 0}, 280, 280, 0xFFD13Du},
        {0, MAT_ICING_CREAM,     8, 6, 0,  5, {0,  34, 0}, {26,20,26},   0,   0, 0xFFFCF5u},
        {0, MAT_ICING_CREAM,     7, 5, 0,  7, {0,  50, 0}, {16,15,16},   0,   0, 0xFFFCF5u},
    };
    static constexpr SculptPart kP3[] = {
        {1, MAT_TOY_ENAMEL,     10, 0, 0,  3, { 0, -30, 0}, {0, 24, 0}, 280, 300, 0xE61A2Eu},
        {1, MAT_ICING_CREAM,    10, 0, 0, 14, { 0,  18, 0}, {0, 28, 0}, 270, 270, 0xFFFAF0u},
        {3, MAT_ICING_CREAM,    10, 5, 0,  0, {30,   0, 0}, {0,  0, 0}, 160,  55, 0xF5F5FFu},
    };
    static constexpr SculptPart kP5[] = {
        {1, MAT_ORNAMENT_BRASS, 10, 0, 0, 11, {  0, -30,   0}, {0, 24, 0}, 280, 320, 0x2EC7FFu},
        {1, MAT_GINGERBREAD,    10, 0, 0,  0, {  0,  18,   0}, {0, 26, 0}, 280, 280, 0x6B3314u},
        {0, MAT_ICING_CREAM,     6, 4, 0, 18, { 14,  31,   0}, {9,  8, 9},   0,   0, 0xFFFCF5u},
        {0, MAT_ICING_CREAM,     6, 4, 0, 18, { -7,  31,  12}, {9,  8, 9},   0,   0, 0xFFFCF5u},
        {0, MAT_ICING_CREAM,     6, 4, 0, 18, { -7,  31, -12}, {9,  8, 9},   0,   0, 0xFFFCF5u},
    };
    static constexpr SculptPart kP6[] = {
        {1, MAT_GLACIAL_ICE,    12, 0, 0,  7, {  0, -38,  0}, {  0, 22,  0}, 400, 420, 0xB8F0FFu},
        {4, MAT_ORNAMENT_BRASS, 12, 5, 0, 22, {  0,  22,  0}, {  0,  0,  0}, 420,  65, 0xFFD638u},
        {0, MAT_ICING_CREAM,     9, 6, 0,  7, {  0,  34,  0}, { 38, 24, 38},   0,   0, 0xFFFCF5u},
        {0, MAT_ICING_CREAM,     8, 5, 0, 10, {  0,  52,  0}, { 24, 18, 24},   0,   0, 0xFFFCF5u},
        {2, MAT_GINGERBREAD,     0, 0, 0,  5, { 24,  42,  0}, { 16, 18,  5},   0,   0, 0xA35224u},
        {2, MAT_GINGERBREAD,     0, 0, 0,  5, {  0,  40,-24}, {  5, 18, 16},   0,   0, 0xA35224u},
        {1, MAT_CANDY_CANE,      7, 0, 0,  8, {-20,  26,  0}, {-34, 78,  0},  55,  50, 0xFFF5F5u},
        {1, MAT_CANDY_CANE,      7, 0, 0,  8, {  0,  26, 18}, {  0, 76, 32},  55,  50, 0xFFF5F5u},
        {0, MAT_TOY_ENAMEL,      6, 4, 0, 32, { 29,  30, 12}, { 10, 10, 10},   0,   0, 0xFF1F33u},
        {0, MAT_TOY_ENAMEL,      6, 4, 0, 32, {-12,  30, 29}, { 10, 10, 10},   0,   0, 0x29F05Cu},
        {0, MAT_TOY_ENAMEL,      6, 4, 0, 32, {-29,  30,-12}, { 10, 10, 10},   0,   0, 0x33E0FFu},
        {0, MAT_TOY_ENAMEL,      6, 4, 0, 32, { 12,  30,-29}, { 10, 10, 10},   0,   0, 0xFF59DBu},
        {3, MAT_ORNAMENT_BRASS, 14, 5, 0, 48, {  0,  15,  0}, {  0,  0,  0}, 680,  45, 0xFFD638u},
    };
    static constexpr SculptPart kP7[] = {
        {1, MAT_GLACIAL_ICE,    10, 0, 0, 12, {-20, -30,  0}, {-20, 26,  0}, 150, 150, 0x2EEBFFu},
        {1, MAT_GLACIAL_ICE,    10, 0, 0, 12, { 20, -30,  0}, { 20, 26,  0}, 150, 150, 0xFF47DBu},
        {0, MAT_ORNAMENT_BRASS,  7, 5, 0, 16, {-20,  28,  0}, { 15, 10, 15},   0,   0, 0xFFD638u},
        {0, MAT_ORNAMENT_BRASS,  7, 5, 0, 16, { 20,  28,  0}, { 15, 10, 15},   0,   0, 0xFFD638u},
        {0, MAT_ORNAMENT_BRASS,  7, 5, 0, 12, {-20, -30,  0}, { 14,  9, 14},   0,   0, 0xFFD638u},
        {0, MAT_ORNAMENT_BRASS,  7, 5, 0, 12, { 20, -30,  0}, { 14,  9, 14},   0,   0, 0xFFD638u},
        {4, MAT_ORNAMENT_BRASS, 10, 4, 0, 36, {-20, -42,-10}, {  0,  0,  0}, 120,  28, 0xFFD638u},
        {4, MAT_ORNAMENT_BRASS, 10, 4, 0, 36, { 20, -42,-10}, {  0,  0,  0}, 120,  28, 0xFFD638u},
        {1, MAT_CANDY_CANE,      8, 0, 0,  7, {-28,   4,  0}, { 28,  4,  0},  55,  55, 0xFFF5F5u},
        {2, MAT_VELVET_WOOL,     0, 0, 0,  5, {  0,   0, 12}, { 30, 24,  4},   0,   0, 0xEB142Eu},
    };
    static constexpr SculptPart kP8[] = {
        {2, MAT_TOY_ENAMEL,      0, 0, 0,  5, {  0, -14, 0}, {38, 22, 30},   0,  0, 0x2470F0u},
        {2, MAT_ORNAMENT_BRASS,  0, 0, 0, 14, {  0, -14, 0}, {40,  6, 32},   0,  0, 0xFFD133u},
        {0, MAT_TOY_ENAMEL,      7, 5, 0, 22, {-24,  24, 0}, {14, 14, 14},   0,  0, 0xFF2EB8u},
        {0, MAT_TOY_ENAMEL,      7, 5, 0, 22, {  0,  24, 0}, {14, 14, 14},   0,  0, 0x2EF0FFu},
        {0, MAT_TOY_ENAMEL,      7, 5, 0, 22, { 24,  24, 0}, {14, 14, 14},   0,  0, 0xFFB81Fu},
        {4, MAT_ORNAMENT_BRASS,  8, 4, 0, 32, {-24,  24, 0}, { 0,  0,  0}, 150, 25, 0xFFD633u},
        {4, MAT_ORNAMENT_BRASS,  8, 4, 0, 32, {  0,  24, 0}, { 0,  0,  0}, 150, 25, 0xFFD633u},
        {4, MAT_ORNAMENT_BRASS,  8, 4, 0, 32, { 24,  24, 0}, { 0,  0,  0}, 150, 25, 0xFFD633u},
    };

    switch (kind) {
        case PickupKind::PeppermintCandyJar:   emit_parts(verts, indices, pos, r, f, kP0, 3); break;
        case PickupKind::PartyConfettiBox:     emit_parts(verts, indices, pos, r, f, kP1, 5); break;
        case PickupKind::WhippedCreamTank:     emit_parts(verts, indices, pos, r, f, kP2, 3); break;
        case PickupKind::WarmMilkMug:          emit_parts(verts, indices, pos, r, f, kP3, 3); break;
        case PickupKind::GoldenStarCookie: {
            mesh_add_oriented_box(verts, indices, pos, r, u, b, {0.38f, 0.38f, 0.10f}, rgb24(0xFFD12Eu), MAT_ORNAMENT_BRASS, 2.2f);
            mesh_add_oriented_box(verts, indices, pos, normalize_or(r + u), normalize_or(u - r), b, {0.38f, 0.38f, 0.10f}, rgb24(0xFFD12Eu), MAT_ORNAMENT_BRASS, 2.2f);
            mesh_add_sphere(verts, indices, pos, {0.18f, 0.18f, 0.16f}, 7, 5, rgb24(0xFF2942u), MAT_TOY_ENAMEL, 2.8f);
            break;
        }
        case PickupKind::SuperHotCocoa:        emit_parts(verts, indices, pos, r, f, kP5, 5); break;
        case PickupKind::UltimateTreatJar:     emit_parts(verts, indices, pos, r, f, kP6, 13); break;
        case PickupKind::BubbleJetpack: {
            emit_parts(verts, indices, pos, r, f, kP7, 10);
            static constexpr u32 kBc[3] = {0x2EEBFFu, 0xFF47DBu, 0x6BFFA3u};
            for (int k = 0; k < 3; ++k) {
                f32 a = spin_rad * 1.4f + static_cast<f32>(k) * (kTwoPi / 3.0f);
                Vec3 bp = pos + u * (0.48f + static_cast<f32>(k) * 0.10f) + Vec3{std::cos(a) * 0.22f, 0.0f, std::sin(a) * 0.22f};
                mesh_add_sphere(verts, indices, bp, {0.10f, 0.10f, 0.10f}, 7, 5, rgb24(kBc[k]), MAT_GLACIAL_ICE, 2.8f, -2.0f);
            }
            break;
        }
        case PickupKind::ConfettiGrenadeCrate: emit_parts(verts, indices, pos, r, f, kP8, 8); break;
        case PickupKind::FrostShieldBell: {
            static constexpr SculptPart kP9[] = {
                {1, MAT_GLACIAL_ICE,    12, 0, -2, 18, {0, -26, 0}, {0, 26, 0}, 420, 180, 0x66EEFFu},
                {4, MAT_ORNAMENT_BRASS, 12, 5, -2, 28, {0, -24, 0}, {0,  0, 0}, 420,  55, 0xE6F8FFu},
                {0, MAT_ORNAMENT_BRASS,  8, 6, -2, 36, {0, -34, 0}, {14, 14, 14}, 0,   0, 0xFFD42Eu},
                {3, MAT_ORNAMENT_BRASS, 10, 4, -2, 24, {0,  34, 0}, {0,  0, 0}, 120,  35, 0xFFD42Eu},
            };
            emit_parts(verts, indices, pos, r, f, kP9, 4);
            break;
        }
        case PickupKind::RapidFireCandyClock: {
            static constexpr SculptPart kP10[] = {
                {1, MAT_ORNAMENT_BRASS, 12, 0, -2, 20, {0,  0,-12}, {0,  0, 12}, 380, 380, 0xFFD42Eu},
                {1, MAT_ICING_CREAM,    12, 0, -2, 26, {0,  0,-14}, {0,  0, 14}, 300, 300, 0xFFFDF8u},
                {2, MAT_TOY_ENAMEL,      0, 0, -2, 36, {0, 12, 16}, { 4, 16,  3},   0,   0, 0xFA1438u},
                {2, MAT_TOY_ENAMEL,      0, 0, -2, 36, {10, 0, 16}, {14,  4,  3},   0,   0, 0x1EE8FFu},
                {3, MAT_ORNAMENT_BRASS, 10, 4, -2, 28, {0, 44,  0}, {0,  0,  0}, 110,  32, 0xFFD42Eu},
            };
            emit_parts(verts, indices, pos, r, f, kP10, 5);
            break;
        }
        case PickupKind::SpringBootsBox: {
            static constexpr SculptPart kP11[] = {
                {2, MAT_TOY_ENAMEL,      0, 0, -2, 10, {-18,  14, 0}, {14, 20, 22},   0,  0, 0x18D858u},
                {2, MAT_TOY_ENAMEL,      0, 0, -2, 10, { 18,  14, 0}, {14, 20, 22},   0,  0, 0x18D858u},
                {4, MAT_CANDY_CANE,     10, 4, -2, 24, {-18, -12, 0}, { 0,  0,  0}, 150, 38, 0xFFF5F5u},
                {4, MAT_CANDY_CANE,     10, 4, -2, 24, {-18, -26, 0}, { 0,  0,  0}, 150, 38, 0xFA1438u},
                {4, MAT_CANDY_CANE,     10, 4, -2, 24, { 18, -12, 0}, { 0,  0,  0}, 150, 38, 0xFFF5F5u},
                {4, MAT_CANDY_CANE,     10, 4, -2, 24, { 18, -26, 0}, { 0,  0,  0}, 150, 38, 0xFA1438u},
            };
            emit_parts(verts, indices, pos, r, f, kP11, 6);
            break;
        }
        case PickupKind::MagnetStarCharm: {
            static constexpr SculptPart kP12[] = {
                {3, MAT_TOY_ENAMEL,     14, 5, -2, 18, {  0,  8, 0}, {  0,   0, 0}, 340,  78, 0xFA142Eu},
                {2, MAT_ORNAMENT_BRASS,  0, 0, -2, 34, {-34, -24, 0}, {10, 14, 10},   0,   0, 0xE8F2FFu},
                {2, MAT_ORNAMENT_BRASS,  0, 0, -2, 34, { 34, -24, 0}, {10, 14, 10},   0,   0, 0xE8F2FFu},
                {0, MAT_ORNAMENT_BRASS,  8, 5, -2, 48, {  0,  16, 0}, {16, 16, 16},   0,   0, 0xFFE033u},
            };
            emit_parts(verts, indices, pos, r, f, kP12, 4);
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

    if (kind == SpecialPropKind::Retro8BitGift) {
        Vec3 c = base_pos + u * (0.85f + std::sin(sim_time * 3.0f) * 0.14f);
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, {1, 0, 0}, {0, 0, 1}, 1.25f, 0.08f, 14, 5, rgb24(0x24F0FFu), MAT_ORNAMENT_BRASS, active_fx ? 6.5f : 3.4f);
        static constexpr SculptPart kGift[] = {
            {2, MAT_TOY_ENAMEL,     0, 0, 1,  8, {  0,   0,   0}, {68, 68, 68}, 0, 0, 0x24B8FAu},
            {2, MAT_ORNAMENT_BRASS, 0, 0, 0, 22, {  0,   0,   0}, {74, 74, 18}, 0, 0, 0xFFD629u},
            {2, MAT_ORNAMENT_BRASS, 0, 0, 0, 22, {  0,   0,   0}, {18, 74, 74}, 0, 0, 0xFFD629u},
            {2, MAT_TOY_ENAMEL,     0, 0, 1, 36, {  0,  88,   0}, {18, 18, 18}, 0, 0, 0xFF38C2u},
            {2, MAT_TOY_ENAMEL,     0, 0, 1, 32, { 36, 102,   0}, {22, 22, 14}, 0, 0, 0xFF38C2u},
            {2, MAT_TOY_ENAMEL,     0, 0, 1, 32, {-36, 102,   0}, {22, 22, 14}, 0, 0, 0xFF38C2u},
            {2, MAT_TOY_ENAMEL,     0, 0, 1, 32, {  0, 102,  36}, {14, 22, 22}, 0, 0, 0x2EF573u},
            {2, MAT_TOY_ENAMEL,     0, 0, 1, 32, {  0, 102, -36}, {14, 22, 22}, 0, 0, 0x2EF573u},
        };
        emit_parts(verts, indices, c, r, f, kGift, 8, active_fx ? 1.0f : 0.0f);
        static constexpr u32 kPc[4] = {0xFF38C2u, 0x24F5FFu, 0xFFDB2Eu, 0x3DFA70u};
        for (int k = 0; k < 4; ++k) {
            f32 a = spin * 1.4f + static_cast<f32>(k) * (kTwoPi * 0.25f);
            Vec3 qp = c + Vec3{std::cos(a) * 1.15f, 0.35f + std::sin(sim_time * 4.0f + k) * 0.25f, std::sin(a) * 1.15f};
            mesh_add_box(verts, indices, qp - Vec3{0.12f, 0.12f, 0.12f}, qp + Vec3{0.12f, 0.12f, 0.12f}, rgb24(kPc[k]), MAT_TOY_ENAMEL, 5.0f, 1.0f);
        }
    } else if (kind == SpecialPropKind::HallucinationPlant) {
        static constexpr SculptPart kPot[] = {
            {4, MAT_ORNAMENT_BRASS, 14, 5, 0, 34, {0,  8, 0}, {0,   0, 0}, 1250, 80, 0xFF38E0u},
            {1, MAT_TOY_ENAMEL,     10, 0, 1,  3, {0,  0, 0}, {0,  72, 0},  560, 740, 0xD1293Du},
            {4, MAT_ORNAMENT_BRASS, 12, 5, 0, 14, {0, 72, 0}, {0,   0, 0},  740,  80, 0xFFD138u},
            {1, MAT_VELVET_WOOL,     8, 0, 0,  5, {0, 65, 0}, {0, 165, 0},  140, 100, 0x24C752u},
        };
        emit_parts(verts, indices, base_pos, {1, 0, 0}, {0, 0, 1}, kPot, 4, active_fx ? 2.5f : 0.0f);
        for (int k = 0; k < 5; ++k) {
            f32 a = static_cast<f32>(k) * (kTwoPi / 5.0f) + std::sin(sim_time * 1.8f) * 0.15f;
            mesh_add_sphere(verts, indices, base_pos + Vec3{std::cos(a) * 0.58f, 1.24f, std::sin(a) * 0.58f}, {0.42f, 0.14f, 0.42f}, 7, 5, rgb24(0x1AAD47u), MAT_VELVET_WOOL, 0.35f);
        }
        Vec3 bloom = base_pos + u * (1.72f + std::sin(sim_time * 2.6f) * 0.08f);
        for (int k = 0; k < 6; ++k) {
            f32 a = spin * 0.75f + static_cast<f32>(k) * (kTwoPi / 6.0f);
            f32 h = sim_time * 0.85f + static_cast<f32>(k) * 0.17f;
            Vec3 col{0.52f + 0.48f * std::cos(kTwoPi * h), 0.52f + 0.48f * std::cos(kTwoPi * (h + 0.33f)), 0.52f + 0.48f * std::cos(kTwoPi * (h + 0.67f))};
            mesh_add_sphere(verts, indices, bloom + Vec3{std::cos(a) * 0.56f, std::sin(sim_time * 3.5f + k) * 0.10f, std::sin(a) * 0.56f}, {0.34f, 0.16f, 0.34f}, 8, 5, col, MAT_TOY_ENAMEL, active_fx ? 4.8f : 2.8f, 1.0f);
        }
        mesh_add_sphere(verts, indices, bloom + u * 0.12f, {0.28f, 0.24f, 0.28f}, 8, 6, rgb24(0xFFE638u), MAT_ORNAMENT_BRASS, 5.2f);
        for (int k = 0; k < 3; ++k) {
            f32 a = -spin * 1.3f + static_cast<f32>(k) * (kTwoPi / 3.0f);
            mesh_add_sphere(verts, indices, bloom + Vec3{std::cos(a) * 0.85f, 0.55f + std::sin(sim_time * 3.2f + k * 2.0f) * 0.28f, std::sin(a) * 0.85f}, {0.10f, 0.10f, 0.10f}, 6, 4, rgb24(0xFA52F2u), MAT_ORNAMENT_BRASS, 5.5f);
        }
    } else if (kind == SpecialPropKind::ElfDjBooth) {
        // NORTH POLE ELF DJ BOOTH / RETRO CHRISTMAS JUKEBOX
        f32 beat = 0.5f + 0.5f * std::sin(sim_time * 12.98f);
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, {1, 0, 0}, {0, 0, 1}, 1.95f, 0.09f, 18, 5,
                            rgb24(active_fx ? 0xFF3DEBu : 0xFFCC38u), MAT_ORNAMENT_BRASS, active_fx ? 7.0f : 3.2f);
        static constexpr SculptPart kDj[] = {
            {2, MAT_TOY_ENAMEL,     0, 0, 1,  4, {   0,  59,  0}, {145,  59, 68},   0,   0, 0x2E1A57u},
            {2, MAT_ORNAMENT_BRASS, 0, 0, 0,  9, {   0, 122,  0}, {154,   6, 76},   0,   0, 0xFFD138u},
            {1, MAT_CANDY_CANE,     8, 0, 0,  7, {-145,   0, 68}, {-145, 124, 68}, 120, 120, 0xFFF5F5u},
            {1, MAT_CANDY_CANE,     8, 0, 0,  7, { 145,   0, 68}, { 145, 124, 68}, 120, 120, 0xFFF5F5u},
            {2, MAT_ORNAMENT_BRASS, 0, 0, 0, 32, {   0, 134,  0}, { 22,   7, 32},   0,   0, 0xFA3DDBu},
        };
        emit_parts(verts, indices, base_pos, {1, 0, 0}, {0, 0, 1}, kDj, 5);
        for (int s = -1; s <= 1; s += 2) {
            f32 sf = static_cast<f32>(s);
            Vec3 tp = base_pos + Vec3{sf * 0.76f, 1.32f, 0.0f};
            static constexpr SculptPart kDeck[] = {
                {1, MAT_TOY_ENAMEL, 12, 0, 1,  2, {0, 0, 0}, {0,  9, 0}, 460, 460, 0x0F0F17u},
                {1, MAT_CANDY_CANE, 10, 0, 0, 16, {0, 8, 0}, {0, 12, 0}, 160, 160, 0xFF2447u},
            };
            emit_parts(verts, indices, tp, {1, 0, 0}, {0, 0, 1}, kDeck, 2);
            f32 va = sim_time * (active_fx ? 6.0f : 2.5f) * sf;
            mesh_add_sphere(verts, indices, tp + Vec3{std::cos(va) * 0.30f, 0.12f, std::sin(va) * 0.30f}, {0.07f, 0.05f, 0.07f}, 6, 4, rgb24(0x38F5FFu), MAT_ORNAMENT_BRASS, 4.2f);
            Vec3 sp = base_pos + Vec3{sf * 1.88f, 0.0f, 0.0f};
            mesh_add_box(verts, indices, sp + Vec3{-0.42f, 0.0f, -0.46f}, sp + Vec3{0.42f, 1.72f, 0.46f}, rgb24(0x1F243Du), MAT_TOY_ENAMEL, 0.20f, 1.0f);
            f32 cone_r = 0.26f + (active_fx ? beat * 0.07f : 0.02f);
            mesh_add_sphere(verts, indices, sp + Vec3{0.0f, 0.62f, 0.44f}, {cone_r, cone_r, 0.12f}, 8, 6, rgb24(0xFFCC33u), MAT_ORNAMENT_BRASS, active_fx ? 2.8f : 1.0f);
            mesh_add_sphere(verts, indices, sp + Vec3{0.0f, 1.28f, 0.44f}, {0.18f, 0.18f, 0.10f}, 8, 6, rgb24(0x2EEBFFu), MAT_ORNAMENT_BRASS, active_fx ? 3.2f : 1.2f);
        }
        static constexpr u32 kEq[5] = {0x29FA6Bu, 0x33EBFFu, 0xFFDB2Eu, 0xFF57DBu, 0xFF2E47u};
        for (int k = 0; k < 5; ++k) {
            f32 x = -0.84f + static_cast<f32>(k) * 0.42f;
            f32 h = 0.22f + (active_fx ? 0.72f : 0.38f) * (0.5f + 0.5f * std::sin(sim_time * (active_fx ? 11.5f : 5.2f) + static_cast<f32>(k) * 1.3f));
            for (f32 z0 : {0.66f, -0.76f}) {
                mesh_add_box(verts, indices, base_pos + Vec3{x - 0.12f, 0.18f, z0}, base_pos + Vec3{x + 0.12f, 0.18f + h, z0 + 0.10f}, rgb24(kEq[k]), MAT_ORNAMENT_BRASS, active_fx ? 5.6f : 2.8f);
            }
        }
    } else if (kind == SpecialPropKind::BlizzardCrystal) {
        // Swirling Glacial Blizzard Crystal Obelisk!
        Vec3 c = base_pos + u * (1.15f + std::sin(sim_time * 3.4f) * 0.16f);
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, {1, 0, 0}, {0, 0, 1}, 1.30f, 0.08f, 14, 5, rgb24(0x66EEFFu), MAT_GLACIAL_ICE, active_fx ? 6.8f : 3.4f);
        static constexpr SculptPart kIce[] = {
            {1, MAT_GLACIAL_ICE,     6, 0, 0, 26, {0, -90, 0}, {0, 95, 0}, 440,  40, 0x9EEBFFu},
            {1, MAT_POWDER_SNOW,     6, 0, 0, 32, {0,  95, 0}, {0, -90, 0}, 30, 440, 0xE6F8FFu},
            {4, MAT_ORNAMENT_BRASS, 12, 4, 0, 38, {0,   8, 0}, {0,  0, 0}, 660,  55, 0x4CE6FFu},
        };
        emit_parts(verts, indices, c, r, f, kIce, 3, active_fx ? 2.2f : 0.0f);
    } else if (kind == SpecialPropKind::NoirFilmReel) {
        // 1940s Holiday Noir Silver Cinema Projector Reel Pedestal!
        Vec3 c = base_pos + u * 1.15f;
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, {1, 0, 0}, {0, 0, 1}, 1.25f, 0.08f, 14, 5, rgb24(0xE0E5ECu), MAT_ORNAMENT_BRASS, active_fx ? 5.8f : 2.6f);
        static constexpr SculptPart kNoir[] = {
            {1, MAT_TOY_ENAMEL,     10, 0, -2,  4, {  0, -110, 0}, {  0, -15, 0}, 280, 180, 0x1A1C22u},
            {2, MAT_TOY_ENAMEL,      0, 0, -2,  6, {  0,    8, 0}, { 46,  28, 30},  0,   0, 0x22252Cu},
            {1, MAT_ORNAMENT_BRASS, 12, 0, -2, 22, {-26,   48, 0}, {-26,  48, 18}, 320, 320, 0xDFE4EAu},
            {1, MAT_ORNAMENT_BRASS, 12, 0, -2, 22, { 26,   48, 0}, { 26,  48, 18}, 320, 320, 0xDFE4EAu},
            {0, MAT_ORNAMENT_BRASS,  8, 5, -2, 48, { 52,    8, 0}, { 16,  16, 16},   0,   0, 0xFFFFFFu},
        };
        emit_parts(verts, indices, c, r, f, kNoir, 5, active_fx ? 1.8f : 0.0f);
    } else if (kind == SpecialPropKind::RetroTvConsole) {
        // Vintage 1970s Wooden CRT Television Console with Rabbit-Ear Antennas!
        Vec3 c = base_pos + u * 0.92f;
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, {1, 0, 0}, {0, 0, 1}, 1.30f, 0.08f, 14, 5, rgb24(0xFF9C2Eu), MAT_ORNAMENT_BRASS, active_fx ? 6.0f : 2.8f);
        static constexpr SculptPart kTv[] = {
            {2, MAT_GINGERBREAD,     0, 0,  0,  4, {  0, -10,  0}, {74, 56, 48},  0,  0, 0x7A421Cu},
            {2, MAT_GLACIAL_ICE,     0, 0, -2, 34, {-10, -10, 48}, {46, 38,  4},  0,  0, 0x62E6C8u},
            {0, MAT_ORNAMENT_BRASS,  6, 4, -2, 16, { 50,  10, 48}, { 8,  8,  6},  0,  0, 0xFFD133u},
            {0, MAT_ORNAMENT_BRASS,  6, 4, -2, 16, { 50, -12, 48}, { 8,  8,  6},  0,  0, 0xFFD133u},
            {1, MAT_ORNAMENT_BRASS,  6, 0, -2, 14, { -6,  46,  0}, {-46, 118, 0}, 35, 22, 0xD8E0E8u},
            {1, MAT_ORNAMENT_BRASS,  6, 0, -2, 14, {  6,  46,  0}, { 46, 118, 0}, 35, 22, 0xD8E0E8u},
        };
        emit_parts(verts, indices, c, r, f, kTv, 6, active_fx ? 2.2f : 0.0f);
    } else if (kind == SpecialPropKind::PinataStarSwitch) {
        // M10 Festive Glowing Mexican Posada 7-Point Star-Bell Pinata Switch (Shoot or Touch to trigger Piñata Party!)
        Vec3 c = base_pos + u * (1.35f + std::sin(sim_time * 3.8f) * 0.16f);
        f32 pulse = 0.72f + 0.28f * std::sin(sim_time * 8.0f);
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.10f, {1, 0, 0}, {0, 0, 1}, 1.45f, 0.10f, 16, 5,
                            rgb24(0xFF1EB8u), MAT_ORNAMENT_BRASS, (active_fx ? 8.0f : 4.8f) * pulse);
        mesh_add_cylinder(verts, indices, base_pos, c - u * 0.45f, 0.14f, 0.09f, 8, rgb24(0xFFD428u), MAT_ORNAMENT_BRASS, 1.8f);
        mesh_add_sphere(verts, indices, c, {0.42f, 0.42f, 0.42f}, 9, 6, rgb24(0xFF2896u), MAT_ORNAMENT_BRASS, 4.6f * pulse);
        static constexpr u32 kStarCols[6] = {0xFFE024u, 0x1EE8FFu, 0x26F06Au, 0xFF2244u, 0xC838FFu, 0xFF8818u};
        for (int s = 0; s < 6; ++s) {
            f32 a = spin * 1.4f + static_cast<f32>(s) * (kTwoPi / 6.0f);
            Vec3 dir{std::cos(a), (s % 2 == 0) ? 0.25f : -0.25f, std::sin(a)};
            dir = normalize_or(dir);
            mesh_add_cylinder(verts, indices, c + dir * 0.28f, c + dir * 0.92f, 0.18f, 0.02f, 6, rgb24(kStarCols[s]), MAT_ORNAMENT_BRASS, 3.8f);
        }
        mesh_add_cylinder(verts, indices, c + u * 0.28f, c + u * 0.96f, 0.18f, 0.02f, 6, rgb24(0xFFE838u), MAT_ORNAMENT_BRASS, 4.8f);
    } else {
        // Comic2dBook: Pop-Art Flat 2D Festive Comic Book Pedestal!
        Vec3 c = base_pos + u * (1.05f + std::sin(sim_time * 3.0f) * 0.14f);
        mesh_add_torus_ring(verts, indices, base_pos + u * 0.08f, {1, 0, 0}, {0, 0, 1}, 1.25f, 0.08f, 14, 5, rgb24(0xFFE029u), MAT_ORNAMENT_BRASS, active_fx ? 6.5f : 3.2f);
        static constexpr SculptPart kComic[] = {
            {2, MAT_TOY_ENAMEL,     0, 0, -2, 14, {  0,  0,   0}, {58, 72, 10}, 0, 0, 0x101218u},
            {2, MAT_TOY_ENAMEL,     0, 0, -2, 26, {  0,  0,  10}, {48, 62,  4}, 0, 0, 0xFFE62Eu},
            {2, MAT_TOY_ENAMEL,     0, 0, -2, 34, {-14, 18,  14}, {22, 24,  3}, 0, 0, 0xFF2447u},
            {2, MAT_TOY_ENAMEL,     0, 0, -2, 34, { 16,-14,  14}, {22, 26,  3}, 0, 0, 0x24D8FFu},
            {2, MAT_TOY_ENAMEL,     0, 0, -2, 26, {  0,  0, -10}, {48, 62,  4}, 0, 0, 0xFF47C8u},
        };
        emit_parts(verts, indices, c, r, f, kComic, 5, active_fx ? 1.8f : 0.0f);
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

void sculpt_pinata(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& anchor_top,
    const Vec3& pinata_pos,
    f32 spin_rad,
    f32 swing_x,
    f32 swing_z,
    f32 hit_flash,
    f32 beat_pulse) {
    // Glowing golden Posada fiesta rope hanging from sky anchor down to the swinging Star Pinata!
    if (anchor_top.y > pinata_pos.y + 0.6f) {
        mesh_add_cylinder(verts, indices, pinata_pos + Vec3{0.0f, 1.15f, 0.0f}, anchor_top, 0.065f, 0.065f, 7,
                          {1.0f, 0.86f, 0.28f}, MAT_ORNAMENT_BRASS, 2.4f);
    }

    // Swinging tilted local basis for dramatic rope-pendulum whip when struck by any weapon!
    Vec3 up = normalize_or(Vec3{swing_x * 0.72f, 1.0f, swing_z * 0.72f}, {0.0f, 1.0f, 0.0f});
    Vec3 r0{std::cos(spin_rad), 0.0f, -std::sin(spin_rad)};
    Vec3 rt = normalize_or(r0 - up * dot(r0, up), {1.0f, 0.0f, 0.0f});
    Vec3 fw = normalize_or(cross(up, rt), {0.0f, 0.0f, 1.0f});

    // Glittering faceted central Mexican clay-pot / papier-mache sphere!
    f32 sc  = 1.05f + beat_pulse * 0.08f + hit_flash * 0.14f;
    f32 em0 = 2.8f + beat_pulse * 1.8f + hit_flash * 4.5f;
    Vec3 core_c = (hit_flash > 0.25f) ? Vec3{1.0f, 0.98f, 0.82f} : Vec3{1.0f, 0.18f, 0.68f};
    mesh_add_sphere(verts, indices, pinata_pos, {sc * 0.92f, sc * 0.92f, sc * 0.92f}, 12, 8, core_c, MAT_ORNAMENT_BRASS, em0);

    // 7 Traditional Mexican Posada Star Cones (bright papel-picado rainbow glitter + golden crepe-paper tassels!)
    static constexpr u32 kConeCols[7] = {
        0xFFE024u,  // 0: Marigold Gold (Top)
        0x1EE8FFu,  // 1: Fiesta Turquoise (Bottom)
        0xFF1C7Eu,  // 2: Rosa Mexicano
        0x22EE66u,  // 3: Emerald Lime
        0xFF2828u,  // 4: Posada Crimson
        0xB832FFu,  // 5: Vibrant Violet
        0xFF8818u,  // 6: Cempasuchil Orange
    };
    const Vec3 dirs[7] = {
        up,
        -up,
        normalize_or(rt * std::cos(0.0f)      + fw * std::sin(0.0f)      + up * 0.18f),
        normalize_or(rt * std::cos(1.25664f)  + fw * std::sin(1.25664f)  - up * 0.14f),
        normalize_or(rt * std::cos(2.51327f)  + fw * std::sin(2.51327f)  + up * 0.18f),
        normalize_or(rt * std::cos(3.76991f)  + fw * std::sin(3.76991f)  - up * 0.14f),
        normalize_or(rt * std::cos(5.02655f)  + fw * std::sin(5.02655f)  + up * 0.16f),
    };
    for (int k = 0; k < 7; ++k) {
        Vec3 p0 = pinata_pos + dirs[k] * (sc * 0.68f);
        Vec3 p1 = pinata_pos + dirs[k] * (sc * 1.98f);
        Vec3 p2 = pinata_pos + dirs[k] * (sc * 2.42f);  // Fluttering metallic glitter streamer tassel!
        Vec3 cc = rgb24(kConeCols[k]);
        mesh_add_cylinder(verts, indices, p0, p1, sc * 0.44f, sc * 0.05f, 8, cc, MAT_ORNAMENT_BRASS, 2.6f + hit_flash * 3.0f);
        mesh_add_cylinder(verts, indices, p1, p2, sc * 0.05f, sc * 0.19f, 6, {1.0f, 0.94f, 0.48f}, MAT_ORNAMENT_BRASS, 4.2f + beat_pulse * 2.0f);
    }

    // Glittering disco-like rainbow sequin belt + festive outer confetti halo ring!
    for (int m = 0; m < 10; ++m) {
        f32 a = static_cast<f32>(m) * (kTwoPi / 10.0f);
        Vec3 sp = pinata_pos + (rt * std::cos(a) + fw * std::sin(a)) * (sc * 0.98f);
        mesh_add_sphere(verts, indices, sp, {0.13f, 0.13f, 0.13f}, 5, 4, rgb24(kConeCols[m % 7]), MAT_ORNAMENT_BRASS, 6.2f + beat_pulse * 3.0f);
    }
    mesh_add_torus_ring(verts, indices, pinata_pos, rt, fw, sc * 1.45f, 0.06f, 16, 4,
                        {1.0f, 0.86f, 0.24f}, MAT_ORNAMENT_BRASS, 5.2f + beat_pulse * 2.8f);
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
    f32 spin_rad,
    bool fps_sky_beacon) {
    Vec3 col = key_color_rgb(color);
    Vec3 r{std::cos(spin_rad), 0.0f, -std::sin(spin_rad)};
    Vec3 f{std::sin(spin_rad), 0.0f,  std::cos(spin_rad)};
    Vec3 u{0.0f, 1.0f, 0.0f};
    Vec3 b = -f;
    f32 pulse = 0.5f + 0.5f * std::sin(spin_rad * 2.4f);

    // Glowing ground halo + rotating key frame so Keys pop immediately at close range!
    mesh_add_torus_ring(verts, indices, pos - u * 0.65f, {1, 0, 0}, {0, 0, 1}, 0.95f, 0.08f, 16, 5, col, MAT_ORNAMENT_BRASS, 5.4f);
    mesh_add_torus_ring(verts, indices, pos, r, u, 1.08f, 0.055f, 16, 5, col, MAT_ORNAMENT_BRASS, 4.8f);

    // Ornate giant 3D Christmas Skeleton Key (bow ring + gleaming shaft + twin holiday teeth + crown jewel!)
    mesh_add_torus_ring(verts, indices, pos + u * 0.42f, r, u, 0.36f, 0.09f, 14, 6, col, MAT_ORNAMENT_BRASS, 3.6f);
    mesh_add_cylinder(verts, indices, pos + u * 0.06f, pos - u * 0.68f, 0.09f, 0.09f, 10, col, MAT_ORNAMENT_BRASS, 3.2f);
    mesh_add_oriented_box(verts, indices, pos - u * 0.42f + r * 0.22f, r, u, b, {0.22f, 0.07f, 0.07f}, col, MAT_ORNAMENT_BRASS, 3.8f);
    mesh_add_oriented_box(verts, indices, pos - u * 0.60f + r * 0.26f, r, u, b, {0.26f, 0.08f, 0.07f}, col, MAT_ORNAMENT_BRASS, 3.8f);
    mesh_add_sphere(verts, indices, pos + u * 0.42f, {0.15f, 0.15f, 0.15f}, 8, 6, {1.0f, 0.98f, 0.90f}, MAT_ORNAMENT_BRASS, 6.5f);

    if (fps_sky_beacon) {
        // Towering Color-Coded Key Sky-Beacon Spire (+12.5m above key -> rises ~8m above every 4.8m house/igloo roof!)
        // Vanishes automatically the instant the key is collected -> unmistakable district landmark with zero automap spoilers!
        Vec3 spire_top = pos + Vec3{0.0f, 12.2f, 0.0f};
        mesh_add_cylinder(verts, indices, pos + Vec3{0.0f, 0.8f, 0.0f}, spire_top,
                          0.13f + pulse * 0.04f, 0.06f, 8, col, MAT_ORNAMENT_BRASS, 5.2f + pulse * 2.4f);
        // Twin rotating rooftop-clearing halo rings so the key house/rooftop is visible across the entire district!
        mesh_add_torus_ring(verts, indices, pos + Vec3{0.0f, 5.8f, 0.0f}, {1, 0, 0}, {0, 0, 1},
                            1.45f + pulse * 0.18f, 0.09f, 14, 4, col, MAT_ORNAMENT_BRASS, 6.0f + pulse * 2.0f);
        mesh_add_torus_ring(verts, indices, pos + Vec3{0.0f, 9.2f, 0.0f}, r, u,
                            1.15f, 0.08f, 14, 4, col, MAT_ORNAMENT_BRASS, 6.2f + pulse * 2.2f);
        // Glowing Rotating Crown Diamond Star atop the beacon!
        mesh_add_sphere(verts, indices, spire_top + Vec3{0.0f, 0.45f, 0.0f}, {0.58f + pulse * 0.14f, 0.82f + pulse * 0.16f, 0.58f + pulse * 0.14f},
                        8, 5, col, MAT_ORNAMENT_BRASS, 7.8f + pulse * 2.8f, -2.0f);
    } else {
        // 6DoF Crystal Tunnel Radiant 3-Axis Beacon Cage (visible down long 3D flight shafts without poking through ceilings!)
        mesh_add_torus_ring(verts, indices, pos, f, u, 2.05f + pulse * 0.18f, 0.085f, 14, 4, col, MAT_ORNAMENT_BRASS, 6.2f + pulse * 2.2f);
        mesh_add_torus_ring(verts, indices, pos, {1, 0, 0}, {0, 0, 1}, 2.05f, 0.075f, 14, 4, col, MAT_ORNAMENT_BRASS, 5.6f);
    }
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

    // Baked Cookie Torso + Frosted Sash + 3 Gumdrops + Scarf + Head + Santa Hat (compact SculptPart table!)
    Vec3 torso_c = feet_pos + u * (0.86f - duck_y * 0.82f + bounce) + fwd * lean_f;
    static constexpr SculptPart kHeroBody[] = {
        {0, MAT_GINGERBREAD, 11, 8, -1, 0, { 0,   0,   0}, {32, 36, 20},   0,  0, 0xB35924u},
        {4, MAT_ICING_CREAM, 12, 4,  0, 2, { 0, -14,   0}, { 0,  0,  0}, 280, 36, 0xFCFAF5u},
        {0, MAT_TOY_ENAMEL,   6, 4, -2, 6, { 0,  14,  18}, { 6,  6,  5},   0,  0, 0xF01429u},
        {0, MAT_TOY_ENAMEL,   6, 4, -2, 6, { 0,   1,  18}, { 6,  6,  5},   0,  0, 0x24DB5Cu},
        {0, MAT_TOY_ENAMEL,   6, 4, -2, 6, { 0, -12,  18}, { 6,  6,  5},   0,  0, 0xFFD133u},
        {4, MAT_VELVET_WOOL, 12, 5,  0, 2, { 0,  28,   0}, { 0,  0,  0}, 220, 52, 0xF01429u},
    };
    emit_parts(verts, indices, torso_c, right, fwd, kHeroBody, 6, inv_em);
    f32 flutter = std::sin(sim_time * 8.0f + stride_phase) * (0.04f + 0.06f * move_f);
    mesh_add_oriented_box(verts, indices, torso_c + u * 0.12f + back * (0.20f + flutter * 0.5f),
                          right, u, back, {0.11f, 0.20f, 0.03f}, red, MAT_VELVET_WOOL, 0.22f, -1.0f);

    Vec3 head_c = torso_c + u * 0.54f + fwd * (lean_f * 0.4f);
    static constexpr SculptPart kHeroHead[] = {
        {0, MAT_GINGERBREAD, 11, 8, -1, 0, { 0,  0,   0}, {29, 28, 24},   0,  0, 0xB35924u},
        {4, MAT_ICING_CREAM, 12, 5,  0, 3, { 0, 17,   0}, { 0,  0,  0}, 220, 40, 0xFCFAF5u},
        {1, MAT_VELVET_WOOL,  9, 0, -1, 2, { 0, 22,   0}, {-6, 48, -10}, 220, 40, 0xF01429u},
        {0, MAT_POWDER_SNOW,  7, 5, -1, 8, {-6, 50, -12}, { 8,  8,  8},   0,  0, 0xFCFAF5u},
    };
    emit_parts(verts, indices, head_c, right, fwd, kHeroHead, 4, inv_em);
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
        f32 glow = jetpack_active ? (2.6f + 1.4f * std::sin(sim_time * 18.0f)) : 0.75f;
        static constexpr SculptPart kJet[] = {
            {2, MAT_ORNAMENT_BRASS,  0, 0,  0,  8, {-18,  22,  18}, {  5,   5,  22},   0,   0, 0xFFD133u},
            {2, MAT_ORNAMENT_BRASS,  0, 0,  0,  8, { 18,  22,  18}, {  5,   5,  22},   0,   0, 0xFFD133u},
            {1, MAT_GLACIAL_ICE,     9, 0, -2,  6, {-15, -22,   0}, {-15,  20,   0}, 105, 105, 0x2EEBFFu},
            {1, MAT_GLACIAL_ICE,     9, 0, -2,  6, { 15, -22,   0}, { 15,  20,   0}, 105, 105, 0xFF47DBu},
            {0, MAT_ORNAMENT_BRASS,  7, 5, -2, 11, {-15,  21,   0}, { 11,   7,  11},   0,   0, 0xFFD133u},
            {0, MAT_ORNAMENT_BRASS,  7, 5, -2, 11, { 15,  21,   0}, { 11,   7,  11},   0,   0, 0xFFD133u},
            {0, MAT_ORNAMENT_BRASS,  7, 5, -2,  9, {-15, -22,   0}, { 10,   6,  10},   0,   0, 0xFFD133u},
            {0, MAT_ORNAMENT_BRASS,  7, 5, -2,  9, { 15, -22,   0}, { 10,   6,  10},   0,   0, 0xFFD133u},
            {1, MAT_ORNAMENT_BRASS,  7, 0, -2, 12, {-15, -20,   0}, {-15, -30,  -8},  45,  32, 0xFFD133u},
            {1, MAT_ORNAMENT_BRASS,  7, 0, -2, 12, { 15, -20,   0}, { 15, -30,  -8},  45,  32, 0xFFD133u},
            {4, MAT_ORNAMENT_BRASS, 10, 4,  0, 18, {-15, -30,  -8}, {  0,   0,   0},  95,  22, 0xFFD133u},
            {4, MAT_ORNAMENT_BRASS, 10, 4,  0, 18, { 15, -30,  -8}, {  0,   0,   0},  95,  22, 0xFFD133u},
            {1, MAT_CANDY_CANE,      7, 0,  0,  6, {-22,   2,   0}, { 22,   2,   0},  45,  45, 0xFFF5F5u},
        };
        emit_parts(verts, indices, pack_c, right, fwd, kJet, 13, jetpack_active ? glow * 0.5f : 0.0f);
        if (jetpack_active) {
            for (f32 s : {-1.0f, 1.0f}) {
                f32 ph = sim_time * 9.0f + s * 1.5f;
                Vec3 film{0.55f + 0.45f * std::sin(ph), 0.55f + 0.45f * std::sin(ph + 2.1f), 0.55f + 0.45f * std::sin(ph + 4.2f)};
                mesh_add_sphere(verts, indices, pack_c + right * (s * 0.15f) - u * 0.35f + back * 0.08f, {0.085f, 0.06f, 0.085f}, 6, 4, film, MAT_GLACIAL_ICE, 5.2f, -2.0f);
            }
        }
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
        // M8 Physical Thin-Film Soap-Bubble Iridescence (rough_hint = -3.0 -> optical rainbow interference in pbr_fs!)
        mesh_add_sphere(verts, indices, pos, {radius, radius * 0.96f, radius}, 8, 6, col, MAT_GLACIAL_ICE, 1.95f, -3.0f);
        // Glossy white soap-bubble highlight glint!
        f32 hr = radius * 0.30f;
        mesh_add_sphere(verts, indices, pos + Vec3{radius * 0.38f, radius * 0.42f, radius * 0.25f}, {hr, hr, hr}, 5, 4, {1.0f, 1.0f, 1.0f}, MAT_ORNAMENT_BRASS, 4.8f, -3.0f);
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

    f32 flap_freq = 3.6f + clamp_val(speed * 0.10f, 0.0f, 4.0f);
    f32 flap = std::sin(sim_time * flap_freq) * 0.95f;
    f32 boost_em = (speed > 26.0f ? 1.8f : 0.35f) + (invincible ? 1.2f : 0.0f);

    // Full 360-deg Oriented Toy-Story Giant Friendly Pterodactyl Body + Saddle + Gingerbread Rider!
    static constexpr SculptPart kPteroRider[] = {
        {2, MAT_TOY_ENAMEL,     0, 0, -2, 2, {0,   0,    0}, {58,  44, 135},   0,   0, 0x1FBDD6u},
        {1, MAT_TOY_ENAMEL,     8, 0, -2, 2, {0,   0, -115}, { 0,  18, -255}, 280,  50, 0xF23D5Cu},
        {1, MAT_TOY_ENAMEL,     8, 0, -2, 2, {0,   0,  105}, { 0,  32,  185}, 280, 220, 0x1FBDD6u},
        {0, MAT_TOY_ENAMEL,     9, 6, -2, 2, {0,  32,  185}, {34,  30,  46},   0,   0, 0x1FBDD6u},
        {1, MAT_ORNAMENT_BRASS, 8, 0, -2, 7, {0,  32,  217}, { 0,  22,  320}, 180,  30, 0xFFD138u},
        {1, MAT_TOY_ENAMEL,     7, 0, -2, 5, {0,  47,  173}, { 0,  88,   70}, 180,  30, 0xF23D5Cu},
        {2, MAT_VELVET_WOOL,    0, 0, -1, 3, {0,  50,   10}, {42,  14,  52},   0,   0, 0xEB1429u},
        {0, MAT_GINGERBREAD,    9, 6, -1, 2, {0,  98,   10}, {26,  30,  20},   0,   0, 0xB35924u},
        {4, MAT_VELVET_WOOL,   10, 4,  0, 4, {0, 120,   10}, { 0,   0,   0}, 200,  45, 0xEB1429u},
        {0, MAT_GINGERBREAD,    9, 6, -1, 2, {0, 144,   10}, {24,  24,  22},   0,   0, 0xB35924u},
        {4, MAT_ICING_CREAM,   10, 4,  0, 4, {0, 158,   10}, { 0,   0,   0}, 180,  35, 0xFCFAF5u},
        {1, MAT_VELVET_WOOL,    8, 0, -1, 3, {0, 162,   10}, { 0, 186,   -4}, 180,  30, 0xEB1429u},
    };
    emit_parts(verts, indices, center_pos, r, f, kPteroRider, 12, 0.0f, 1.0f, &u);

    // Sweeping Articulated 6m Wings flapping smoothly with velocity + Blazing Wingtip Star Trails!
    for (f32 s : {-1.0f, 1.0f}) {
        Vec3 w1 = center_pos + r * (s * 1.48f) + u * (flap * 0.42f);
        Vec3 w2 = center_pos + r * (s * 2.85f) + u * flap - f * 0.22f;
        mesh_add_oriented_box(verts, indices, w1, r, u, b, {0.98f, 0.08f, 0.68f}, coral, MAT_TOY_ENAMEL, 0.25f, -2.0f);
        mesh_add_oriented_box(verts, indices, w2, r, u, b, {0.86f, 0.06f, 0.48f}, teal,  MAT_TOY_ENAMEL, 0.28f, -2.0f);
        mesh_add_sphere(verts, indices, w2 + r * (s * 0.85f), {0.16f, 0.16f, 0.16f}, 6, 4, gold, MAT_ORNAMENT_BRASS, 3.2f + boost_em, -2.0f);
    }
    add_held_weapon_3p(verts, indices, weapon, center_pos + u * 0.98f + r * 0.30f + f * 0.36f, f, r, u, recoil);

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

void sculpt_jump_pad(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& pos,
    f32 radius,
    f32 sim_time) {
    f32 pulse = 0.5f + 0.5f * std::sin(sim_time * 6.5f);
    // Brass candy-coil base + vibrant bouncing magenta-gumdrop cushion + levitating energy chevrons!
    mesh_add_cylinder(verts, indices, pos, pos + Vec3{0.0f, 0.26f, 0.0f}, radius, radius * 0.94f, 14, {0.98f, 0.78f, 0.22f}, MAT_ORNAMENT_BRASS, 0.8f);
    mesh_add_sphere(verts, indices, pos + Vec3{0.0f, 0.24f, 0.0f}, {radius * 0.84f, 0.32f + pulse * 0.08f, radius * 0.84f}, 12, 6, {1.0f, 0.14f, 0.62f}, MAT_TOY_ENAMEL, 2.2f + pulse * 2.0f, -2.0f);
    f32 ring_y = 0.45f + std::fmod(sim_time * 1.4f, 1.4f);
    mesh_add_torus_ring(verts, indices, pos + Vec3{0.0f, ring_y, 0.0f}, {1, 0, 0}, {0, 0, 1}, radius * 0.68f, 0.075f, 14, 4, {0.22f, 0.98f, 1.0f}, MAT_ORNAMENT_BRASS, 5.4f);
}

void sculpt_elevator_platform(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& half_ext,
    f32 base_y,
    f32 travel_y,
    f32 sim_time) {
    // Vertical Candy-Cane Guide Rails running along the rear corners + Solid Frosted Brass Platform!
    f32 top_y = base_y + travel_y + 1.1f;
    for (f32 sx : {-1.0f, 1.0f}) {
        Vec3 rp{center.x + sx * (half_ext.x + 0.20f), base_y, center.z - (half_ext.z + 0.15f)};
        mesh_add_cylinder(verts, indices, rp, {rp.x, top_y, rp.z}, 0.16f, 0.16f, 8, {1.0f, 0.96f, 0.96f}, MAT_CANDY_CANE, 0.3f);
    }
    mesh_add_box(verts, indices, center - half_ext, center + half_ext, {0.96f, 0.78f, 0.22f}, MAT_ORNAMENT_BRASS, 0.35f);
    mesh_add_box(verts, indices,
                 {center.x - half_ext.x + 0.22f, center.y + half_ext.y - 0.04f, center.z - half_ext.z + 0.22f},
                 {center.x + half_ext.x - 0.22f, center.y + half_ext.y + 0.06f, center.z + half_ext.z - 0.22f},
                 {0.86f, 0.10f, 0.20f}, MAT_VELVET_WOOL, 0.25f);
    // Glowing corner beacons pulsing with motion!
    f32 em = 4.2f + 1.6f * std::sin(sim_time * 5.0f);
    for (f32 sx : {-1.0f, 1.0f}) {
        for (f32 sz : {-1.0f, 1.0f}) {
            mesh_add_sphere(verts, indices,
                            {center.x + sx * (half_ext.x - 0.18f), center.y + half_ext.y + 0.14f, center.z + sz * (half_ext.z - 0.18f)},
                            {0.15f, 0.15f, 0.15f}, 6, 4, {0.22f, 0.98f, 1.0f}, MAT_ORNAMENT_BRASS, em, -2.0f);
        }
    }
}

void sculpt_crack_wall(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn,
    const Vec3& mx,
    f32 damage_ratio,
    f32 sim_time) {
    Vec3 ctr = (mn + mx) * 0.5f;
    Vec3 ext = (mx - mn) * 0.5f;
    // Cracked Gingerbread-Gold Vault Block with glowing amber fissure seams (Duke-3D crack tell!)
    mesh_add_box(verts, indices, mn, mx, {0.58f, 0.28f, 0.12f}, MAT_GINGERBREAD, damage_ratio * 1.4f);
    f32 em = 3.8f + damage_ratio * 5.0f + 1.4f * std::sin(sim_time * 6.0f);
    Vec3 crack_c{1.0f, 0.78f - damage_ratio * 0.35f, 0.14f};
    // Diagonal glowing crack bands across front & side faces so players immediately spot blastable walls!
    mesh_add_oriented_box(verts, indices, ctr, {0.707f, 0.707f, 0.0f}, {-0.707f, 0.707f, 0.0f}, {0.0f, 0.0f, 1.0f},
                          {ext.x * 0.85f, 0.10f + damage_ratio * 0.08f, ext.z + 0.05f}, crack_c, MAT_ORNAMENT_BRASS, em, -2.0f);
    mesh_add_oriented_box(verts, indices, ctr, {0.707f, -0.707f, 0.0f}, {0.707f, 0.707f, 0.0f}, {0.0f, 0.0f, 1.0f},
                          {ext.x * 0.75f, 0.09f + damage_ratio * 0.07f, ext.z + 0.05f}, crack_c, MAT_ORNAMENT_BRASS, em, -2.0f);
    mesh_add_oriented_box(verts, indices, ctr, {0.0f, 0.707f, 0.707f}, {0.0f, -0.707f, 0.707f}, {1.0f, 0.0f, 0.0f},
                          {ext.z * 0.80f, 0.09f + damage_ratio * 0.07f, ext.x + 0.05f}, crack_c, MAT_ORNAMENT_BRASS, em, -2.0f);
}

void sculpt_splat_decal(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& pos,
    const Vec3& normal,
    f32 radius,
    u8 kind,
    u32 seed,
    f32 fade_alpha) {
    if (fade_alpha <= 0.02f || radius <= 0.02f) return;
    Vec3 n = normalize_or(normal, {0.0f, 1.0f, 0.0f});
    Vec3 ref = (std::fabs(n.y) < 0.90f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    Vec3 tr = normalize_or(cross(ref, n));
    Vec3 tu = cross(n, tr);
    f32 r = radius * (0.45f + 0.55f * fade_alpha);

    // Choose festive surface splat palette & material:
    // 0=Flute Gold Star, 1=Candy Glaze, 2=Confetti Ring, 3=Whipped Cream BFG, 4=Frost Crater,
    // 5=Blue-Shadowed Snow Boot Footprint, 6=Crisp White Ice-Skate Blade Scratch Arc!
    Vec3 main_col{1.0f, 0.96f, 0.86f};
    Vec3 core_col{1.0f, 0.14f, 0.30f};
    MaterialId mat = MAT_ICING_CREAM;
    f32 em = 1.4f * fade_alpha;
    if (kind == 0u)      { main_col = {1.00f, 0.82f, 0.22f}; core_col = {0.22f, 0.96f, 1.00f}; mat = MAT_ORNAMENT_BRASS; em = 3.2f * fade_alpha; }
    else if (kind == 1u) { main_col = {0.98f, 0.10f, 0.26f}; core_col = {1.00f, 0.98f, 0.96f}; mat = MAT_CANDY_CANE;     em = 1.6f * fade_alpha; }
    else if (kind == 2u) { main_col = {0.98f, 0.22f, 0.86f}; core_col = {1.00f, 0.86f, 0.18f}; mat = MAT_TOY_ENAMEL;     em = 2.6f * fade_alpha; }
    else if (kind == 3u) { main_col = {1.00f, 0.97f, 0.90f}; core_col = {0.96f, 0.10f, 0.20f}; mat = MAT_ICING_CREAM;    em = 1.8f * fade_alpha; }
    else if (kind == 5u) { main_col = {0.58f, 0.74f, 0.94f}; core_col = {0.42f, 0.58f, 0.84f}; mat = MAT_POWDER_SNOW;    em = 0.0f; }
    else if (kind == 6u) { main_col = {0.92f, 0.98f, 1.00f}; core_col = {0.72f, 0.94f, 1.00f}; mat = MAT_GLACIAL_ICE;    em = 0.85f * fade_alpha; }
    else                 { main_col = {0.52f, 0.92f, 1.00f}; core_col = {0.94f, 0.99f, 1.00f}; mat = MAT_GLACIAL_ICE;    em = 2.0f * fade_alpha; }

    // Offset slightly along outward surface normal (0.035m) -> ZERO Z-fighting on snow/walls!
    Vec3 org = pos + n * ((kind >= 5u) ? 0.022f : 0.035f);
    constexpr int kSegs = 8;
    u32 base = static_cast<u32>(verts.size());
    f32 mf = static_cast<f32>(mat);
    verts.push_back({org.x, org.y, org.z, mf, n.x, n.y, n.z, em, core_col.x, core_col.y, core_col.z, -2.0f});
    for (int k = 0; k < kSegs; ++k) {
        f32 ang = static_cast<f32>(k) * (kTwoPi / static_cast<f32>(kSegs)) + static_cast<f32>(seed % 17u) * 0.37f;
        // Organic scalloped splat edge for Whipped Cream / Confetti, oval boot for snow prints, elongated blade scratch for ice!
        f32 rx = (kind == 6u) ? (r * 2.2f) : ((kind == 5u) ? (r * 1.45f) : r);
        f32 ry = (kind == 6u) ? (r * 0.24f) : ((kind == 5u) ? (r * 0.72f) : r);
        f32 lobe = (kind == 3u || kind == 2u) ? (0.76f + 0.32f * ((k & 1) ? 1.0f : 0.2f)) : 1.0f;
        Vec3 pt = org + (tr * (std::cos(ang) * rx) + tu * (std::sin(ang) * ry)) * lobe;
        verts.push_back({pt.x, pt.y, pt.z, mf, n.x, n.y, n.z, em * 0.72f, main_col.x, main_col.y, main_col.z, -2.0f});
    }
    for (int k = 0; k < kSegs; ++k) {
        u32 a = base + 1u + static_cast<u32>(k);
        u32 b = base + 1u + static_cast<u32>((k + 1) % kSegs);
        indices.push_back(base);
        indices.push_back(a);
        indices.push_back(b);
    }
}

void sculpt_plasma_portal(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_u,
    const Vec3& axis_v,
    f32 radius,
    const Vec3& tint_col) {
    // Double-sided 12-gon swirling demoscene plasma membrane (rough_hint = -4.0f triggers spiral plasma vortex in shader!)
    Vec3 u = normalize_or(axis_u, {1.0f, 0.0f, 0.0f});
    Vec3 v = normalize_or(axis_v, {0.0f, 1.0f, 0.0f});
    Vec3 n = normalize_or(cross(u, v), {0.0f, 0.0f, 1.0f});
    constexpr int kSegs = 12;
    const f32 mf = static_cast<f32>(MAT_ORNAMENT_BRASS);
    for (int side = 0; side < 2; ++side) {
        Vec3 sn = (side == 0) ? n : -n;
        Vec3 c_off = center + sn * 0.02f;
        u32 base = static_cast<u32>(verts.size());
        // Center vertex has emissive = 1.0 (inner core); rim vertices have emissive = 0.0 -> shader uses it as radial r!
        verts.push_back({c_off.x, c_off.y, c_off.z, mf, sn.x, sn.y, sn.z, 1.0f, tint_col.x, tint_col.y, tint_col.z, -4.0f});
        for (int k = 0; k < kSegs; ++k) {
            f32 ang = static_cast<f32>(k) * (kTwoPi / static_cast<f32>(kSegs));
            Vec3 pt = c_off + (u * std::cos(ang) + v * std::sin(ang)) * radius;
            verts.push_back({pt.x, pt.y, pt.z, mf, sn.x, sn.y, sn.z, 0.0f, tint_col.x, tint_col.y, tint_col.z, -4.0f});
        }
        for (int k = 0; k < kSegs; ++k) {
            u32 a = base + 1u + static_cast<u32>(k);
            u32 b = base + 1u + static_cast<u32>((k + 1) % kSegs);
            indices.push_back(base);
            if (side == 0) { indices.push_back(a); indices.push_back(b); }
            else           { indices.push_back(b); indices.push_back(a); }
        }
    }
}

void sculpt_chimney_smoke(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& chimney_top,
    f32 sim_time,
    u32 seed) {
    // 4 gentle curling woodsmoke puffs drifting upward from a gingerbread cottage chimney (rough_hint = -5.0f!)
    const f32 ph_base = static_cast<f32>(seed % 19u) * 0.37f;
    for (int k = 0; k < 4; ++k) {
        f32 u = std::fmod(sim_time * 0.24f + ph_base + static_cast<f32>(k) * 0.25f, 1.0f);
        f32 rise = u * 4.8f;
        f32 drift_x = std::sin(u * 4.2f + sim_time * 0.8f + ph_base) * (0.28f + u * 0.95f) + u * 0.85f;
        f32 drift_z = std::cos(u * 3.6f + sim_time * 0.6f + ph_base) * (0.24f + u * 0.72f);
        f32 rad = 0.22f + u * 0.56f;
        f32 fade = std::sin(u * kPi);
        Vec3 pos = chimney_top + Vec3{drift_x, rise, drift_z};
        Vec3 col{0.82f + 0.14f * fade, 0.86f + 0.10f * fade, 0.94f};
        mesh_add_sphere(verts, indices, pos, {rad, rad * 0.78f, rad}, 6, 4, col, MAT_POWDER_SNOW, fade * 0.55f, -5.0f);
    }
}

void sculpt_explosive_barrel(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_pos,
    bool is_seismic,
    bool igniting,
    f32 hit_flash,
    f32 sim_time) {
    // Festive Doom Chain-Reaction Holiday Firecracker Barrel vs. Armored Seismic TNT Keg (Mag 9.5 Earthquake)!
    const f32 rad = is_seismic ? 0.64f : 0.48f;
    const f32 h   = is_seismic ? 1.56f : 1.24f;
    const f32 pulse = 0.5f + 0.5f * std::sin(sim_time * (igniting ? 32.0f : (is_seismic ? 7.5f : 5.2f)));
    const f32 wobble = igniting ? (std::sin(sim_time * 48.0f) * 0.08f) : 0.0f;
    Vec3 p = base_pos + Vec3{wobble, 0.0f, -wobble * 0.7f};

    Vec3 body_col = is_seismic ? Vec3{0.18f, 0.15f, 0.20f} : Vec3{0.92f, 0.10f, 0.16f};
    Vec3 band_col = is_seismic ? Vec3{1.00f, 0.78f, 0.12f} : Vec3{0.98f, 0.82f, 0.20f};
    if (hit_flash > 0.05f || igniting) {
        f32 f = max_val(hit_flash, igniting ? (0.45f + 0.55f * pulse) : 0.0f);
        body_col = lerp(body_col, {1.0f, 0.96f, 0.72f}, f);
    }
    const f32 body_em = igniting ? (3.5f + 3.0f * pulse) : (hit_flash * 2.4f + (is_seismic ? 0.35f : 0.15f));

    // Main octagonal barrel drum + top/bottom dark-brass reinforcement hoops!
    mesh_add_cylinder(verts, indices, p, p + Vec3{0.0f, h, 0.0f}, rad, rad, 10, body_col,
                      is_seismic ? MAT_ORNAMENT_BRASS : MAT_TOY_ENAMEL, body_em);
    for (f32 frac : {0.14f, 0.50f, 0.86f}) {
        f32 y0 = p.y + h * frac - 0.07f;
        f32 y1 = p.y + h * frac + 0.07f;
        f32 br = rad + (is_seismic ? 0.055f : 0.035f);
        f32 bem = (frac == 0.50f) ? (is_seismic ? (2.8f + pulse * 2.8f) : (0.9f + pulse * 0.9f)) : 0.35f;
        Vec3 c = (frac == 0.50f) ? band_col : Vec3{0.26f, 0.22f, 0.18f};
        mesh_add_cylinder(verts, indices, {p.x, y0, p.z}, {p.x, y1, p.z}, br, br, 10, c, MAT_ORNAMENT_BRASS, bem);
    }

    // Glowing Fuse / Seismic Detonator Beacon Cap on top so players recognize explosive kegs at a glance!
    Vec3 top = p + Vec3{0.0f, h, 0.0f};
    if (is_seismic) {
        // Armored Detonator Dome + pulsing amber/crimson seismic hazard ring!
        mesh_add_cylinder(verts, indices, top, top + Vec3{0.0f, 0.22f, 0.0f}, rad * 0.58f, rad * 0.42f, 8,
                          {0.98f, 0.72f, 0.12f}, MAT_ORNAMENT_BRASS, 1.2f);
        mesh_add_sphere(verts, indices, top + Vec3{0.0f, 0.30f, 0.0f}, {0.22f, 0.22f, 0.22f}, 8, 5,
                        {1.0f, 0.22f + pulse * 0.55f, 0.06f}, MAT_ORNAMENT_BRASS, 4.8f + pulse * 4.5f, -2.0f);
        mesh_add_torus_ring(verts, indices, p + Vec3{0.0f, h * 0.50f, 0.0f}, {1, 0, 0}, {0, 0, 1},
                            rad + 0.14f, 0.055f, 12, 4, {1.0f, 0.62f, 0.10f}, MAT_ORNAMENT_BRASS, 3.6f + pulse * 2.8f);
    } else {
        // Classic Holiday Firecracker braided fuse cord + lively yellow-orange spark!
        Vec3 fuse_tip = top + Vec3{std::sin(sim_time * 9.0f) * 0.06f, 0.34f, std::cos(sim_time * 8.0f) * 0.06f};
        mesh_add_cylinder(verts, indices, top, fuse_tip, 0.055f, 0.04f, 6, {0.95f, 0.88f, 0.68f}, MAT_VELVET_WOOL, 0.2f);
        f32 sr = 0.11f + pulse * 0.07f;
        mesh_add_sphere(verts, indices, fuse_tip, {sr, sr, sr}, 6, 4,
                        {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 5.2f + pulse * 4.0f, -2.0f);
    }
}

void sculpt_teleporter_pad(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& pos,
    bool is_destination_tint,
    f32 sim_time) {
    // Classic Doom Glowing Star Teleporter Gate: brass octagonal rim + swirling demoscene plasma disk + rising energy rings!
    const Vec3 tint = is_destination_tint ? Vec3{0.22f, 0.92f, 1.00f} : Vec3{0.18f, 1.00f, 0.58f};
    const f32  rad  = 1.48f;
    mesh_add_cylinder(verts, indices, pos, pos + Vec3{0.0f, 0.14f, 0.0f}, rad + 0.14f, rad + 0.06f, 8,
                      {0.96f, 0.78f, 0.22f}, MAT_ORNAMENT_BRASS, 0.65f);
    // Swirling floor plasma portal (reuses existing rough_hint=-4.0f spiral plasma shader!)
    sculpt_plasma_portal(verts, indices, pos + Vec3{0.0f, 0.18f, 0.0f}, {1, 0, 0}, {0, 0, 1}, rad * 0.90f, tint);
    // Two staggered levitating shimmer rings climbing upward like a classic Doom teleport column!
    for (int k = 0; k < 2; ++k) {
        f32 phase = std::fmod(sim_time * 0.95f + static_cast<f32>(k) * 0.50f, 1.0f);
        f32 ry    = 0.26f + phase * 2.25f;
        f32 rr    = rad * (0.86f - phase * 0.30f);
        f32 em    = (1.0f - phase * 0.65f) * 5.2f;
        mesh_add_torus_ring(verts, indices, pos + Vec3{0.0f, ry, 0.0f}, {1, 0, 0}, {0, 0, 1},
                            rr, 0.055f, 12, 4, tint, MAT_ORNAMENT_BRASS, em);
    }
}

}  // namespace cd
