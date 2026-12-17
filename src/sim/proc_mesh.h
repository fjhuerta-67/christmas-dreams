#pragma once

#include <vector>
#include "core/math.h"
#include "gfx/gpu_types.h"

namespace cd {

// Procedural Toy-Story CGI mesh sculpting primitives (0 external mesh/FBX files!).
void mesh_add_box(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn,
    const Vec3& mx,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f,
    f32 rough_hint = 0.0f);

void mesh_add_oriented_box(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_r,
    const Vec3& axis_u,
    const Vec3& axis_b,  // +Z back (right-handed: axis_r x axis_u == axis_b)
    const Vec3& half_ext,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f,
    f32 rough_hint = 0.0f);

void mesh_add_sphere(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& radii,
    int segs_lon,
    int segs_lat,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f,
    f32 rough_hint = 0.0f);

void mesh_add_cylinder(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& p0,
    const Vec3& p1,
    f32 r0,
    f32 r1,
    int segs,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f,
    f32 rough_hint = 0.0f);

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
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f);

// Toy-Story sculpted ChristmasLand cast & first-person Friendship Arsenal!
enum class CastKind : u8 {
    CandyCane = 0,
    GigglyElf = 1,
    Penguin   = 2,
    PolarBear = 3,
    NastyBird = 4,
};

enum class WeaponSlot : u8 {
    ChristmasFlute       = 0,  // Key '1'
    CandyThrower         = 1,  // Key '2'
    PartyPopper          = 2,  // Key '3'
    WhippedCreamLauncher = 3,  // Key '4'
};

void sculpt_character(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    CastKind kind,
    const Vec3& pos,
    f32 yaw_rad,
    f32 anim_phase,
    f32 joy_ratio,
    bool is_ally);

void sculpt_weapon_viewmodel(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    WeaponSlot slot,
    const Vec3& cam_pos,
    const Quat& cam_rot,
    f32 sim_time,
    f32 recoil);

}  // namespace cd
