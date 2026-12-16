#pragma once

#include "core/config.h"
#include "core/math.h"
#include "sim/collision.h"

namespace cd {

struct Dof6Input {
    f32  thrust_right  = 0.0f;  // -1..+1 (A/D lateral thrust)
    f32  thrust_up     = 0.0f;  // -1..+1 (Ctrl/Space vertical thrust)
    f32  thrust_fwd    = 0.0f;  // -1..+1 (S/W forward/back thrust)
    f32  roll_input    = 0.0f;  // -1..+1 (Q/E Pterodactyl banking)
    f32  look_dx       = 0.0f;  // local yaw delta (radians)
    f32  look_dy       = 0.0f;  // local pitch delta (radians)
    bool boost         = false;
    bool level_horizon = false;  // 'R' key active horizon-leveling assist
};

// Pure Descent-style quaternion 6DoF controller (zero gimbal lock at any pitch/roll/inverted attitude).
struct Dof6Controller {
    Vec3 pos     = {0.0f, 2.0f, 54.0f};
    Vec3 vel     = {0.0f, 0.0f, 0.0f};
    Quat rot     = Quat::identity();
    f32  radius  = 1.15f;
    f32  wing_phase = 0.0f;

    void reset(const Vec3& spawn_pos, const Quat& spawn_rot = Quat::identity());

    void step(
        const Dof6Input& in,
        HorizonAssist assist_mode,
        const Aabb* colliders,
        std::size_t collider_count,
        f32 dt);

    Vec3 eye_position() const;
    Quat camera_rotation() const { return rot; }
};

}  // namespace cd
