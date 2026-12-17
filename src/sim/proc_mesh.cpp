#include "sim/proc_mesh.h"

#include <cmath>

namespace cd {

void mesh_add_box(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn,
    const Vec3& mx,
    const Vec3& c,
    MaterialId mat,
    f32 emissive,
    f32 rough_hint) {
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
    Vec3 rx = axis_r * half_ext.x;
    Vec3 uy = axis_u * half_ext.y;
    Vec3 bz = axis_b * half_ext.z;
    auto pt = [&](f32 sx, f32 sy, f32 sz) { return center + rx * sx + uy * sy + bz * sz; };

    struct Face { Vec3 n; Vec3 v[4]; };
    const Face faces[6] = {
        { axis_b, {pt(-1,-1, 1), pt( 1,-1, 1), pt( 1, 1, 1), pt(-1, 1, 1)}},
        {-axis_b, {pt( 1,-1,-1), pt(-1,-1,-1), pt(-1, 1,-1), pt( 1, 1,-1)}},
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
    f32 y_scale = is_ally ? 0.42f : 1.05f;  // Pixar happy laughing eye squint when befriended!
    Vec3 eye_col = is_ally ? Vec3{0.05f, 0.04f, 0.06f} : Vec3{0.04f, 0.03f, 0.05f};
    mesh_add_sphere(verts, indices, face_center + fwd * 0.02f - right * eye_sep, {eye_r, eye_r * y_scale, eye_r}, 7, 5, eye_col, MAT_TOY_ENAMEL, 0.0f, 0.02f);
    mesh_add_sphere(verts, indices, face_center + fwd * 0.02f + right * eye_sep, {eye_r, eye_r * y_scale, eye_r}, 7, 5, eye_col, MAT_TOY_ENAMEL, 0.0f, 0.02f);
    // Rosy joyful cheeks!
    if (is_ally) {
        Vec3 cheek_col{1.0f, 0.36f, 0.48f};
        mesh_add_sphere(verts, indices, face_center - right * (eye_sep * 1.45f) - Vec3{0.0f, eye_r * 0.9f, 0.0f}, {eye_r * 0.8f, eye_r * 0.55f, eye_r * 0.5f}, 6, 4, cheek_col, MAT_ICING_CREAM, 0.4f);
        mesh_add_sphere(verts, indices, face_center + right * (eye_sep * 1.45f) - Vec3{0.0f, eye_r * 0.9f, 0.0f}, {eye_r * 0.8f, eye_r * 0.55f, eye_r * 0.5f}, 6, 4, cheek_col, MAT_ICING_CREAM, 0.4f);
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
    bool is_ally) {
    Vec3 fwd{std::sin(yaw_rad), 0.0f, std::cos(yaw_rad)};
    Vec3 right{std::cos(yaw_rad), 0.0f, -std::sin(yaw_rad)};
    f32 bounce = is_ally ? std::fabs(std::sin(anim_phase * 2.2f)) * 0.25f : std::sin(anim_phase) * 0.08f;
    Vec3 p = pos + Vec3{0.0f, bounce, 0.0f};

    // Golden Ally celebration halo floating over every befriended friend!
    if (is_ally) {
        mesh_add_torus_ring(verts, indices, p + Vec3{0.0f, 1.55f, 0.0f}, {1, 0, 0}, {0, 0, 1}, 0.52f, 0.055f, 14, 6, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 3.2f);
    }

    switch (kind) {
        case CastKind::CandyCane: {
            // Chunky glazed peppermint shaft + curved hook!
            mesh_add_cylinder(verts, indices, p - Vec3{0.0f, 0.85f, 0.0f}, p + Vec3{0.0f, 0.65f, 0.0f}, 0.24f, 0.22f, 10, {1.0f, 0.95f, 0.95f}, MAT_CANDY_CANE, joy_ratio * 0.25f);
            // Curved candy hook arch (4 rounded spheres forming Pixar hook silhouette)
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.82f, 0.0f} + fwd * 0.14f, {0.22f, 0.22f, 0.22f}, 8, 6, {1.0f, 0.95f, 0.95f}, MAT_CANDY_CANE);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.90f, 0.0f} + fwd * 0.36f, {0.21f, 0.21f, 0.21f}, 8, 6, {1.0f, 0.95f, 0.95f}, MAT_CANDY_CANE);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.72f, 0.0f} + fwd * 0.50f, {0.20f, 0.20f, 0.20f}, 8, 6, {1.0f, 0.95f, 0.95f}, MAT_CANDY_CANE);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.25f, 0.0f} + fwd * 0.22f, fwd, right, 0.10f, 0.07f, is_ally);
            break;
        }
        case CastKind::GigglyElf: {
            // Festive velvet tunic, round rosy head, pointy Toy-Story hat with golden pom-pom!
            Vec3 tunic = is_ally ? Vec3{0.18f, 0.85f, 0.38f} : Vec3{0.10f, 0.56f, 0.24f};
            mesh_add_cylinder(verts, indices, p - Vec3{0.0f, 0.85f, 0.0f}, p + Vec3{0.0f, 0.05f, 0.0f}, 0.42f, 0.24f, 10, tunic, MAT_VELVET_WOOL);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.35f, 0.0f}, {0.32f, 0.31f, 0.30f}, 10, 7, {0.98f, 0.80f, 0.66f}, MAT_ICING_CREAM);
            // Pointy Elf hat + snow-white brim + gold bell tip
            mesh_add_torus_ring(verts, indices, p + Vec3{0.0f, 0.55f, 0.0f}, {1, 0, 0}, {0, 0, 1}, 0.30f, 0.07f, 12, 5, {0.96f, 0.97f, 1.0f}, MAT_POWDER_SNOW);
            mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.56f, 0.0f}, p + Vec3{0.0f, 1.25f, 0.0f} - fwd * 0.14f, 0.29f, 0.04f, 10, {0.88f, 0.12f, 0.18f}, MAT_VELVET_WOOL);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 1.28f, 0.0f} - fwd * 0.16f, {0.10f, 0.10f, 0.10f}, 7, 5, {1.0f, 0.82f, 0.22f}, MAT_ORNAMENT_BRASS, 1.4f);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.38f, 0.0f} + fwd * 0.27f, fwd, right, 0.11f, 0.065f, is_ally);
            break;
        }
        case CastKind::Penguin: {
            // Plump glossy tuxedo Penguin with snowy belly, bright orange beak & clapping flippers!
            mesh_add_sphere(verts, indices, p - Vec3{0.0f, 0.12f, 0.0f}, {0.46f, 0.64f, 0.42f}, 10, 8, {0.10f, 0.14f, 0.22f}, MAT_TOY_ENAMEL);
            mesh_add_sphere(verts, indices, p - Vec3{0.0f, 0.16f, 0.0f} + fwd * 0.14f, {0.34f, 0.50f, 0.34f}, 9, 7, {0.95f, 0.97f, 1.0f}, MAT_POWDER_SNOW);
            // Bright orange conical beak
            mesh_add_cylinder(verts, indices, p + Vec3{0.0f, 0.30f, 0.0f} + fwd * 0.34f, p + Vec3{0.0f, 0.26f, 0.0f} + fwd * 0.60f, 0.11f, 0.02f, 8, {1.0f, 0.52f, 0.06f}, MAT_TOY_ENAMEL);
            // Flippers flapping happily
            f32 flap = std::sin(anim_phase * 2.5f) * 0.20f;
            mesh_add_sphere(verts, indices, p - right * 0.48f + Vec3{0.0f, flap, 0.0f}, {0.10f, 0.34f, 0.18f}, 7, 5, {0.10f, 0.14f, 0.22f}, MAT_TOY_ENAMEL);
            mesh_add_sphere(verts, indices, p + right * 0.48f + Vec3{0.0f, flap, 0.0f}, {0.10f, 0.34f, 0.18f}, 7, 5, {0.10f, 0.14f, 0.22f}, MAT_TOY_ENAMEL);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.36f, 0.0f} + fwd * 0.34f, fwd, right, 0.13f, 0.065f, is_ally);
            break;
        }
        case CastKind::PolarBear: {
            // Chunky Toy-Story Polar Bear with creamy-white snow coat, red festive scarf & rounded ears!
            Vec3 fur{0.94f, 0.96f, 1.0f};
            mesh_add_sphere(verts, indices, p - Vec3{0.0f, 0.10f, 0.0f}, {0.72f, 0.82f, 0.66f}, 12, 8, fur, MAT_POWDER_SNOW);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.82f, 0.0f} + fwd * 0.18f, {0.46f, 0.42f, 0.44f}, 10, 7, fur, MAT_POWDER_SNOW);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.74f, 0.0f} + fwd * 0.56f, {0.22f, 0.17f, 0.20f}, 8, 6, {0.98f, 0.98f, 1.0f}, MAT_ICING_CREAM);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 0.80f, 0.0f} + fwd * 0.72f, {0.09f, 0.07f, 0.07f}, 6, 4, {0.05f, 0.05f, 0.07f}, MAT_TOY_ENAMEL);
            // Rounded bear ears + festive red velvet scarf
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 1.18f, 0.0f} + fwd * 0.12f - right * 0.32f, {0.14f, 0.14f, 0.10f}, 7, 5, fur, MAT_POWDER_SNOW);
            mesh_add_sphere(verts, indices, p + Vec3{0.0f, 1.18f, 0.0f} + fwd * 0.12f + right * 0.32f, {0.14f, 0.14f, 0.10f}, 7, 5, fur, MAT_POWDER_SNOW);
            mesh_add_torus_ring(verts, indices, p + Vec3{0.0f, 0.45f, 0.0f}, {1, 0, 0}, {0, 0, 1}, 0.50f, 0.13f, 14, 6, {0.90f, 0.12f, 0.18f}, MAT_VELVET_WOOL);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.88f, 0.0f} + fwd * 0.56f, fwd, right, 0.18f, 0.075f, is_ally);
            break;
        }
        case CastKind::NastyBird: {
            // 6DoF Aerial Bird (Snowy Dive-Owl / Frost-Jay) with flapping iridescent wings & beak!
            Vec3 body_col = is_ally ? Vec3{1.0f, 0.82f, 0.24f} : Vec3{0.26f, 0.34f, 0.58f};
            Vec3 wing_col = is_ally ? Vec3{1.0f, 0.92f, 0.52f} : Vec3{0.72f, 0.84f, 1.0f};
            mesh_add_sphere(verts, indices, p, {0.52f, 0.45f, 0.72f}, 10, 7, body_col, MAT_TOY_ENAMEL, is_ally ? 0.8f : 0.0f);
            // Flapping outstretched wings
            f32 wy = std::sin(anim_phase * 4.5f) * 0.48f;
            mesh_add_oriented_box(verts, indices, p - right * 1.05f + Vec3{0.0f, wy, 0.0f}, right, {0, 1, 0}, -fwd, {0.72f, 0.07f, 0.36f}, wing_col, MAT_TOY_ENAMEL);
            mesh_add_oriented_box(verts, indices, p + right * 1.05f + Vec3{0.0f, wy, 0.0f}, right, {0, 1, 0}, -fwd, {0.72f, 0.07f, 0.36f}, wing_col, MAT_TOY_ENAMEL);
            // Sharp golden beak
            mesh_add_cylinder(verts, indices, p + fwd * 0.62f, p + fwd * 1.05f, 0.15f, 0.02f, 8, {1.0f, 0.62f, 0.08f}, MAT_TOY_ENAMEL);
            add_toy_eyes(verts, indices, p + Vec3{0.0f, 0.15f, 0.0f} + fwd * 0.55f, fwd, right, 0.20f, 0.10f, is_ally);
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
    f32 recoil) {
    Vec3 cam_r = cam_rot.right();
    Vec3 cam_u = cam_rot.up();
    Vec3 cam_f = cam_rot.forward();
    Vec3 cam_b = -cam_f;

    f32 kick_back = recoil * 0.11f;
    f32 kick_up   = recoil * 0.030f;
    f32 sway_x    = std::sin(sim_time * 2.6f) * 0.008f;
    f32 sway_y    = std::cos(sim_time * 5.2f) * 0.004f;
    Vec3 base     = cam_pos + cam_r * (0.31f + sway_x) + cam_u * (-0.24f + sway_y + kick_up) + cam_f * (0.58f - kick_back);

    switch (slot) {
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

}  // namespace cd
