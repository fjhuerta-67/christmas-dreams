#pragma once

#include <vector>
#include "core/math.h"
#include "gfx/gpu_types.h"
#include "sim/collision.h"
#include "sim/proc_mesh.h"

namespace cd {

struct LevelLight {
    Vec3 pos;
    f32  radius    = 14.0f;
    Vec3 color;
    f32  intensity = 10.0f;
};

struct SdfOccluder {
    Vec3       center;
    Vec3       half_ext;
    MaterialId mat = MAT_GINGERBREAD;
};

struct TargetSpawn {
    CastKind kind         = CastKind::CandyCane;
    Vec3     pos;
    Vec3     patrol_axis;
    f32      patrol_amp   = 3.0f;
    f32      patrol_speed = 1.2f;
    f32      radius       = 0.9f;
    f32      max_joy      = 100.0f;
};

struct PickupSpawn {
    PickupKind kind = PickupKind::PeppermintCandyJar;
    Vec3       pos;
};

struct LevelData {
    LevelMode                mode           = LevelMode::OnFootFPS;
    u64                      seed           = 1225ULL;
    u32                      level_checksum = 0;
    Vec3                     spawn_pos      = {0.0f, 1.5f, 0.0f};
    Quat                     spawn_rot      = Quat::identity();
    std::vector<Aabb>        colliders;
    std::vector<SdfOccluder> sdf_boxes;
    std::vector<LevelLight>  lights;
    std::vector<PbrVertex>   vertices;
    std::vector<u32>         indices;
    std::vector<TargetSpawn> targets;
    std::vector<PickupSpawn> pickups;
    Vec3                     map_piece_pos  = {0.0f, 0.0f, 0.0f};
    bool                     has_map_piece  = false;
};

// Generates strictly separated On-Foot FPS or Pure 6DoF Flight PBR worlds from an 8-byte seed.
void generate_level(LevelMode mode, u64 seed, LevelData& out);

}  // namespace cd
