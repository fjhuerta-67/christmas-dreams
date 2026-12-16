#pragma once

#include <vector>
#include "core/math.h"
#include "sim/collision.h"

namespace cd {

struct GreyboxVertex {
    f32 px, py, pz;
    f32 nx, ny, nz;
    f32 r, g, b;
    f32 emissive;
};

struct TargetSpawn {
    Vec3 pos;
    Vec3 patrol_axis;
    f32  patrol_amp   = 3.0f;
    f32  patrol_speed = 1.2f;
    f32  radius       = 0.9f;
    f32  max_joy      = 100.0f;
};

struct LevelData {
    LevelMode                  mode           = LevelMode::OnFootFPS;
    u64                        seed           = 1225ULL;
    u32                        level_checksum = 0;
    Vec3                       spawn_pos      = {0.0f, 1.5f, 0.0f};
    Quat                       spawn_rot      = Quat::identity();
    std::vector<Aabb>          colliders;
    std::vector<GreyboxVertex> vertices;
    std::vector<u32>           indices;
    std::vector<TargetSpawn>   targets;
    Vec3                       map_piece_pos  = {0.0f, 0.0f, 0.0f};
    bool                       has_map_piece  = false;
};

// Generates strictly separated On-Foot FPS or Pure 6DoF Flight greybox levels from an 8-byte seed.
void generate_level(LevelMode mode, u64 seed, LevelData& out);

// Appends a lit/colored box mesh (used by both level gen and dynamic entities).
void append_box_mesh(
    std::vector<GreyboxVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& bmin,
    const Vec3& bmax,
    const Vec3& color,
    f32 emissive = 0.0f);

}  // namespace cd
