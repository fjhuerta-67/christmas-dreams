#pragma once

#include "core/config.h"
#include "core/math.h"
#include "sim/collision.h"

namespace cd {

struct FpsInput {
    f32  move_right = 0.0f;  // -1..+1 (A/D)
    f32  move_fwd   = 0.0f;  // -1..+1 (S/W)
    f32  look_dx    = 0.0f;  // raw radians (yaw delta)
    f32  look_dy    = 0.0f;  // raw radians (pitch delta)
    bool jump       = false;
    bool sprint     = false;
    bool crouch     = false; // Ctrl / C: duck behind waist-high Snowball Forts & cover!
};

struct FpsController {
    Vec3 pos           = {0.0f, 1.3f, 0.0f};
    Vec3 vel           = {0.0f, 0.0f, 0.0f};
    f32  yaw           = 0.0f;
    f32  pitch         = 0.0f;
    f32  radius        = 0.55f;
    f32  eye_offset_y  = 0.98f;  // Standing eye ~1.53m (peeks over 1.2m cover); crouched ~0.83m (hidden!)
    f32  crouch_t      = 0.0f;   // Smooth 0.0 (stand) -> 1.0 (crouched)
    f32  bob_phase     = 0.0f;
    f32  coyote_timer  = 0.0f;
    bool grounded      = false;
    bool crouching     = false;

    void reset(const Vec3& spawn_pos, f32 spawn_yaw = 0.0f);

    void step(
        const FpsInput& in,
        const Aabb* colliders,
        std::size_t collider_count,
        f32 dt);

    Vec3 eye_position() const;
    Quat camera_rotation() const;
};

}  // namespace cd
