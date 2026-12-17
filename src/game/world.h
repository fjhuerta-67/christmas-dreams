#pragma once

#include <vector>
#include "core/config.h"
#include "core/math.h"
#include "sim/dof6_controller.h"
#include "sim/fps_controller.h"
#include "sim/level_gen.h"

namespace cd {

struct UnifiedInput {
    f32  move_right    = 0.0f;
    f32  move_fwd      = 0.0f;
    f32  move_up       = 0.0f;  // 6DoF Space/Ctrl vertical thrust
    f32  roll_input    = 0.0f;  // 6DoF Q/E roll
    f32  look_dx       = 0.0f;  // radians
    f32  look_dy       = 0.0f;  // radians
    bool jump          = false;
    bool sprint_boost  = false;
    bool level_horizon = false;
    bool fire_pulse    = false;
};

struct TargetEntity {
    Vec3 base_pos;
    Vec3 pos;
    Vec3 patrol_axis;
    f32  patrol_amp   = 3.0f;
    f32  patrol_speed = 1.2f;
    f32  radius       = 0.9f;
    f32  joy          = 0.0f;
    f32  max_joy      = 100.0f;
    f32  laugh_phase  = 0.0f;
    bool is_ally      = false;
};

struct PulseTracer {
    Vec3 start;
    Vec3 end;
    f32  ttl        = 0.0f;
    bool hit_target = false;
};

struct GameWorld {
    LevelData                 level;
    FpsController             fps;
    Dof6Controller            dof6;
    std::vector<TargetEntity> targets;
    PulseTracer               last_pulse{};

    // Non-violent Cookie Crispness ("Crumb Meter") & rare "F—(BLEEEP!)" Easter Egg state.
    f32  crumb_meter         = 100.0f;
    f32  last_nibble_time    = -99.0f;
    i32  last_nibble_source  = -1;
    bool bleep_used_in_level = false;
    u32  bleep_trigger_count = 0;

    // Map piece pickup (Pure 6DoF levels).
    bool map_piece_collected = false;

    // Fixed-tick interpolation state for silky 240+ FPS rendering.
    Vec3 prev_cam_pos{};
    Quat prev_cam_rot = Quat::identity();
    Vec3 curr_cam_pos{};
    Quat curr_cam_rot = Quat::identity();

    f32  sim_time      = 0.0f;
    f32  fire_cooldown = 0.0f;
    f32  weapon_recoil = 0.0f;
    u64  tick_count    = 0;

    // Strictly resets world into EITHER On-Foot FPS or Pure 6DoF Flight (never mixed).
    void load_level(LevelMode mode, u64 seed);

    // Advances deterministic 60 Hz simulation by 1 fixed tick.
    void step(const UnifiedInput& in, const Config& cfg);

    // Non-violent nibble hook; returns true if the rare "F—(BLEEEP!)" cue should play!
    bool record_nibble(i32 attacker_id, f32 crumb_loss);

    u32  allies_count() const;
    Vec3 interpolated_cam_pos(f32 alpha) const { return lerp(prev_cam_pos, curr_cam_pos, alpha); }
    Quat interpolated_cam_rot(f32 alpha) const { return Quat::slerp(prev_cam_rot, curr_cam_rot, alpha); }
    f32  current_speed() const;

    // Appends dynamic entities, vivid Friendship Pulse bolt, crosshair, and test barrel viewmodel.
    void build_dynamic_mesh(
        const Vec3& cam_pos,
        const Quat& cam_rot,
        std::vector<GreyboxVertex>& verts,
        std::vector<u32>& indices) const;
};

}  // namespace cd
