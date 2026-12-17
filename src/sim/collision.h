#pragma once

#include "core/math.h"

namespace cd {

struct Aabb {
    Vec3 min;
    Vec3 max;
};

struct SphereSlideResult {
    Vec3 pos;
    Vec3 vel;
    bool hit      = false;
    bool grounded = false;
};

// Pushes sphere center out of a single AABB in-place; returns true and sets out_normal if overlapped.
bool push_sphere_out_of_aabb(Vec3& center, f32 radius, const Aabb& box, Vec3& out_normal);

// Resolves sphere-vs-AABB array overlaps and slides velocity along contact normals (zero corner snag).
SphereSlideResult resolve_sphere_world(
    const Vec3& start_pos,
    const Vec3& vel,
    f32 radius,
    const Aabb* boxes,
    std::size_t box_count,
    f32 dt);

// Ray vs AABB slab test; returns true and sets out_t if hit in [0, max_t].
bool ray_vs_aabb(
    const Vec3& origin,
    const Vec3& dir_unit,
    f32 max_t,
    const Aabb& box,
    f32& out_t);

// Ray vs Sphere hit test; returns true and sets out_t if hit in [0, max_t].
bool ray_vs_sphere(
    const Vec3& origin,
    const Vec3& dir_unit,
    f32 max_t,
    const Vec3& center,
    f32 radius,
    f32& out_t);

}  // namespace cd
