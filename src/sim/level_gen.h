#pragma once

#include <vector>
#include "core/config.h"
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
    u8       armor_tier   = 0u;  // 0=None, 1=Tin Plate (L3-5), 2=Glacial Ice Mail (L6-8), 3=Royal Gold Plate (L9-10)!
};

struct PickupSpawn {
    PickupKind kind = PickupKind::PeppermintCandyJar;
    Vec3       pos;
};

struct SecretZone {
    Vec3 center;
    f32  radius = 4.5f;
    char label[40] = {};
};

struct SpecialPropSpawn {
    SpecialPropKind kind = SpecialPropKind::Retro8BitGift;
    Vec3            pos;
    f32             trigger_radius = 2.6f;
    f32             disco_anchor_y = 14.0f;  // Ceiling/sky height for lowering 3D Mirror Disco Ball!
};

struct KeySpawn {
    KeyColor color = KeyColor::PeppermintRed;
    Vec3     pos;
};

struct LockedDoorSpawn {
    KeyColor color = KeyColor::PeppermintRed;
    Aabb     closed_box;
    f32      open_height = 8.5f;
};

struct PacCandySpawn {
    Vec3 pos;
    bool power = false;
};

// M5 Interactive Duke-3D World Toys: Gumdrop Jump-Pads, Moving Candy Elevators, Ice Rinks & Crackable Secret Walls!
struct JumpPadSpawn {
    Vec3 pos;
    f32  radius    = 2.1f;
    f32  launch_vy = 18.0f;
    Vec3 launch_hz = {};
};

struct ElevatorSpawn {
    Vec3 base_pos;
    Vec3 half_ext = {2.3f, 0.35f, 2.3f};
    f32  travel_y = 4.8f;
    f32  speed    = 0.85f;
    f32  phase    = 0.0f;
};

struct IcePatchSpawn {
    Vec3 center;
    f32  half_x = 12.0f;
    f32  half_z = 12.0f;
    f32  y_level = 0.0f;
};

struct CrackWallSpawn {
    Aabb       box;
    PickupKind reward_pickup = PickupKind::UltimateTreatJar;
    Vec3       reward_pos    = {};
    char       label[36]     = {};
};

struct BarrelSpawn {
    Vec3 pos;
    bool is_seismic = false;  // false = Holiday Firecracker Barrel (chain-react!), true = Armored Seismic TNT Keg (Grenade [4] / BFG [5] -> Mag 9.5 Earthquake!)
};

struct TeleporterSpawn {
    Vec3 src_pos;
    Vec3 dst_pos;
    f32  dst_yaw = 0.0f;
    bool two_way = true;
    char label[32] = {};
};

struct LevelData {
    u32                           level_index    = 1;  // 1..10 main worlds, 11 = Ultra-Secret Pac-Man Maze!
    LevelMode                     mode           = LevelMode::OnFootFPS;
    u64                           seed           = 1225ULL;
    u32                           level_checksum = 0;
    Vec3                          spawn_pos      = {0.0f, 1.5f, 0.0f};
    Quat                          spawn_rot      = Quat::identity();
    std::vector<Aabb>             colliders;
    std::vector<SdfOccluder>      sdf_boxes;
    std::vector<LevelLight>       lights;
    std::vector<PbrVertex>        vertices;
    std::vector<u32>              indices;
    std::vector<TargetSpawn>      targets;
    std::vector<PickupSpawn>      pickups;
    std::vector<SecretZone>       secrets;
    std::vector<SpecialPropSpawn> special_props;
    std::vector<KeySpawn>         keys;
    std::vector<LockedDoorSpawn>  locked_doors;
    std::vector<PacCandySpawn>    pac_candies;
    std::vector<JumpPadSpawn>     jump_pads;
    std::vector<ElevatorSpawn>    elevators;
    std::vector<IcePatchSpawn>    ice_patches;
    std::vector<CrackWallSpawn>   crack_walls;
    std::vector<BarrelSpawn>      barrels;       // Doom Chain-Reaction Holiday Barrels & Armored Seismic TNT Kegs!
    std::vector<TeleporterSpawn>  teleporters;   // Doom Swirling North-Pole Star Teleporter Pads (+ Instant Telefrag!)
    std::vector<Vec3>             chimney_tops;  // M9 Cozy curling chimney woodsmoke emitters!
    Vec3                          map_piece_pos  = {0.0f, 0.0f, 0.0f};
    bool                          has_map_piece  = false;
    Vec3                          exit_pos       = {0.0f, 0.0f, 0.0f};
    bool                          has_exit       = false;
    Vec3                          ultra_secret_portal_pos = {0.0f, 0.0f, 0.0f};
    bool                          has_ultra_secret_portal = false;
    bool                          is_pacman_secret        = false;

    // 6DoF 3D Voxel Labyrinth metadata (shared by level_gen, 3D fog-of-war, Guide Pulse BFS & per-deck slice automap).
    static constexpr int kDof6X    = 7;
    static constexpr int kDof6Y    = 4;
    static constexpr int kDof6Z    = 11;
    static constexpr f32 kDof6Cell = 24.0f;
    u8 dof6_open[kDof6X * kDof6Y * kDof6Z] = {};

    static constexpr int dof6_idx(int x, int y, int z) {
        return (z * kDof6Y + y) * kDof6X + x;
    }
    static constexpr bool dof6_in_bounds(int x, int y, int z) {
        return x >= 0 && x < kDof6X && y >= 0 && y < kDof6Y && z >= 0 && z < kDof6Z;
    }
    static constexpr Vec3 dof6_cell_center(int x, int y, int z) {
        return {(static_cast<f32>(x) - 3.0f) * kDof6Cell,
                (static_cast<f32>(y) - 1.5f) * kDof6Cell,
                (static_cast<f32>(z) - 5.0f) * kDof6Cell};
    }
    static inline void dof6_cell_of(const Vec3& p, int& x, int& y, int& z) {
        x = clamp_val(static_cast<int>(std::floor(p.x / kDof6Cell + 3.5f)), 0, kDof6X - 1);
        y = clamp_val(static_cast<int>(std::floor(p.y / kDof6Cell + 2.0f)), 0, kDof6Y - 1);
        z = clamp_val(static_cast<int>(std::floor(p.z / kDof6Cell + 5.5f)), 0, kDof6Z - 1);
    }
};

inline Vec3 dof6_deck_color(int deck) {
    switch (clamp_val(deck, 0, LevelData::kDof6Y - 1)) {
        case 0:  return {0.16f, 0.50f, 1.00f};  // Deck 1 (Abyss): Sapphire Blue
        case 1:  return {0.16f, 0.92f, 0.78f};  // Deck 2 (Mid-Low): Mint / Polar Cyan
        case 2:  return {1.00f, 0.78f, 0.18f};  // Deck 3 (Mid-High): Warm Gold
        default: return {0.96f, 0.24f, 0.86f};  // Deck 4 (Crown): Aurora Magenta
    }
}

// Generates any of the 10 distinct 5-10 minute procedural ChristmasLand mega-maps (L1-L10)
// with strict FPS / Pure 6DoF separation, Secret Areas, and hidden Ultra-Secret Pac-Man Portal!
void generate_level_by_index(
    u32 level_1_to_10,
    u64 seed,
    LevelData& out,
    PickupRuleMode pickup_rules = PickupRuleMode::All7Standard);

// Generates the Ultra-Secret Psychedelic 3D Pac-Man Candy Maze unique to each level L1..L10!
void generate_pacman_secret_level(u32 from_level_1_to_10, u64 seed, LevelData& out);

// Backwards-compatible helper (maps OnFootFPS -> L1, Flight6DoF -> L3).
void generate_level(LevelMode mode, u64 seed, LevelData& out);

}  // namespace cd
