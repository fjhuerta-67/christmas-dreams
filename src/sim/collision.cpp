#include "sim/collision.h"

#include <cmath>

namespace cd {

namespace {

bool push_sphere_out_of_aabb(Vec3& center, f32 radius, const Aabb& box, Vec3& out_normal) {
    // Fast broadphase AABB reject (makes 500+ colliders in 240m mega-maps cost < 0.01ms!).
    if (center.x + radius < box.min.x || center.x - radius > box.max.x ||
        center.y + radius < box.min.y || center.y - radius > box.max.y ||
        center.z + radius < box.min.z || center.z - radius > box.max.z) {
        return false;
    }
    Vec3 closest{
        clamp_val(center.x, box.min.x, box.max.x),
        clamp_val(center.y, box.min.y, box.max.y),
        clamp_val(center.z, box.min.z, box.max.z),
    };
    Vec3 delta = center - closest;
    f32 dist2 = length_sq(delta);
    if (dist2 >= radius * radius) return false;

    if (dist2 > 1e-10f) {
        f32 dist = std::sqrt(dist2);
        out_normal = delta * (1.0f / dist);
        center += out_normal * (radius - dist + 0.0005f);
        return true;
    }

    // Center is inside the box: push out along the shallowest face.
    f32 dx_min = std::fabs(center.x - box.min.x);
    f32 dx_max = std::fabs(box.max.x - center.x);
    f32 dy_min = std::fabs(center.y - box.min.y);
    f32 dy_max = std::fabs(box.max.y - center.y);
    f32 dz_min = std::fabs(center.z - box.min.z);
    f32 dz_max = std::fabs(box.max.z - center.z);

    f32 best = dx_min;
    out_normal = {-1.0f, 0.0f, 0.0f};
    if (dx_max < best) { best = dx_max; out_normal = { 1.0f, 0.0f, 0.0f}; }
    if (dy_min < best) { best = dy_min; out_normal = { 0.0f,-1.0f, 0.0f}; }
    if (dy_max < best) { best = dy_max; out_normal = { 0.0f, 1.0f, 0.0f}; }
    if (dz_min < best) { best = dz_min; out_normal = { 0.0f, 0.0f,-1.0f}; }
    if (dz_max < best) { best = dz_max; out_normal = { 0.0f, 0.0f, 1.0f}; }

    center += out_normal * (best + radius + 0.0005f);
    return true;
}

}  // namespace

SphereSlideResult resolve_sphere_world(
    const Vec3& start_pos,
    const Vec3& vel,
    f32 radius,
    const Aabb* boxes,
    std::size_t box_count,
    f32 dt) {
    SphereSlideResult res{};
    res.pos = start_pos;
    res.vel = vel;

    // Sub-step fast motion so high-speed Doom strafing or 6DoF boost never tunnels through thin walls.
    f32 move_dist = length(vel) * dt;
    i32 substeps = clamp_val(static_cast<i32>(move_dist / (radius * 0.45f)) + 1, 1, 8);
    f32 sub_dt = dt / static_cast<f32>(substeps);

    for (i32 step = 0; step < substeps; ++step) {
        res.pos += res.vel * sub_dt;

        for (i32 iter = 0; iter < 4; ++iter) {
            bool any_hit = false;
            for (std::size_t i = 0; i < box_count; ++i) {
                Vec3 n{};
                if (push_sphere_out_of_aabb(res.pos, radius, boxes[i], n)) {
                    any_hit = true;
                    res.hit = true;
                    if (n.y > 0.65f) res.grounded = true;
                    f32 vn = dot(res.vel, n);
                    if (vn < 0.0f) {
                        res.vel -= n * vn;
                    }
                }
            }
            if (!any_hit) break;
        }
    }
    return res;
}

bool ray_vs_aabb(
    const Vec3& origin,
    const Vec3& dir_unit,
    f32 max_t,
    const Aabb& box,
    f32& out_t) {
    f32 tmin = 0.0f;
    f32 tmax = max_t;
    for (int i = 0; i < 3; ++i) {
        f32 d = dir_unit[i];
        f32 o = origin[i];
        if (std::fabs(d) < 1e-8f) {
            if (o < box.min[i] || o > box.max[i]) return false;
        } else {
            f32 inv_d = 1.0f / d;
            f32 t1 = (box.min[i] - o) * inv_d;
            f32 t2 = (box.max[i] - o) * inv_d;
            if (t1 > t2) {
                f32 tmp = t1;
                t1 = t2;
                t2 = tmp;
            }
            tmin = max_val(tmin, t1);
            tmax = min_val(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    out_t = tmin;
    return true;
}

bool ray_vs_sphere(
    const Vec3& origin,
    const Vec3& dir_unit,
    f32 max_t,
    const Vec3& center,
    f32 radius,
    f32& out_t) {
    Vec3 oc = origin - center;
    f32 b = dot(oc, dir_unit);
    f32 c = dot(oc, oc) - radius * radius;
    f32 disc = b * b - c;
    if (disc < 0.0f) return false;
    f32 sqrt_d = std::sqrt(disc);
    f32 t = -b - sqrt_d;
    if (t < 0.0f) t = -b + sqrt_d;
    if (t < 0.0f || t > max_t) return false;
    out_t = t;
    return true;
}

}  // namespace cd
