#include "sim/fps_controller.h"

#include <cmath>

namespace cd {

void FpsController::reset(const Vec3& spawn_pos, f32 spawn_yaw) {
    pos          = spawn_pos;
    vel          = {0.0f, 0.0f, 0.0f};
    yaw          = spawn_yaw;
    pitch        = 0.0f;
    bob_phase    = 0.0f;
    coyote_timer = 0.0f;
    grounded     = false;
}

void FpsController::step(
    const FpsInput& in,
    const Aabb* colliders,
    std::size_t collider_count,
    f32 dt) {
    // Classic crisp FPS look (clamped pitch, wrapped yaw).
    yaw -= in.look_dx;
    if (yaw > kPi)  yaw -= kTwoPi;
    if (yaw < -kPi) yaw += kTwoPi;
    pitch = clamp_val(pitch - in.look_dy, -88.5f * kDeg2Rad, 88.5f * kDeg2Rad);

    // Doom / Duke Nukem high-velocity horizontal tuning (Quake-style proportional accel).
    constexpr f32 kWalkSpeed    = 11.5f;
    constexpr f32 kSprintSpeed  = 16.0f;
    constexpr f32 kGroundAccel  = 12.0f;  // proportional to max_speed
    constexpr f32 kAirAccel     = 2.2f;   // proportional to max_speed
    constexpr f32 kGroundFric   = 6.5f;
    constexpr f32 kGravity      = 23.0f;
    constexpr f32 kJumpVel      = 9.0f;
    constexpr f32 kStepHeight   = 0.55f;

    Vec3 fwd{-std::sin(yaw), 0.0f, -std::cos(yaw)};
    Vec3 right{std::cos(yaw), 0.0f, -std::sin(yaw)};

    Vec3 wish = fwd * in.move_fwd + right * in.move_right;
    f32 wish_len = length(wish);
    if (wish_len > 1.0f) wish *= (1.0f / wish_len);

    f32 max_speed = in.sprint ? kSprintSpeed : kWalkSpeed;

    if (grounded) {
        // Apply crisp ground friction before acceleration.
        f32 hspeed = std::sqrt(vel.x * vel.x + vel.z * vel.z);
        if (hspeed > 0.001f) {
            f32 drop = hspeed * kGroundFric * dt;
            f32 next = max_val(0.0f, hspeed - drop) / hspeed;
            vel.x *= next;
            vel.z *= next;
        }
        coyote_timer = 0.10f;
    } else {
        coyote_timer = max_val(0.0f, coyote_timer - dt);
    }

    // Quake/Doom-style directional acceleration (allows responsive air-strafe without speed exploit).
    if (wish_len > 0.001f) {
        Vec3 wish_dir = normalize_or(wish);
        f32 current_proj = vel.x * wish_dir.x + vel.z * wish_dir.z;
        f32 add_speed = max_speed - current_proj;
        if (add_speed > 0.0f) {
            f32 accel = (grounded ? kGroundAccel : kAirAccel) * max_speed * dt;
            if (accel > add_speed) accel = add_speed;
            vel.x += wish_dir.x * accel;
            vel.z += wish_dir.z * accel;
        }
    }

    // Crisp jump with brief coyote grace window.
    if (in.jump && coyote_timer > 0.0f) {
        vel.y = kJumpVel;
        grounded = false;
        coyote_timer = 0.0f;
    }

    vel.y -= kGravity * dt;

    // Primary sphere slide pass.
    SphereSlideResult base = resolve_sphere_world(pos, vel, radius, colliders, collider_count, dt);

    // Classic Quake PM_StepSlideMove: smoothly step up stairs/curbs without losing Doom velocity.
    f32 hspeed_pre = std::sqrt(vel.x * vel.x + vel.z * vel.z);
    if ((grounded || coyote_timer > 0.0f) && base.hit && hspeed_pre > 0.25f) {
        Vec3 flat_vel{vel.x, 0.0f, vel.z};
        SphereSlideResult rise    = resolve_sphere_world(pos, {0.0f, kStepHeight / dt, 0.0f}, radius, colliders, collider_count, dt);
        SphereSlideResult up_move = resolve_sphere_world(rise.pos, flat_vel, radius, colliders, collider_count, dt);
        SphereSlideResult settle  = resolve_sphere_world(up_move.pos, {0.0f, -(kStepHeight * 1.35f) / dt, 0.0f}, radius, colliders, collider_count, dt);

        f32 base_hdist = length_sq({base.pos.x - pos.x, 0.0f, base.pos.z - pos.z});
        f32 step_hdist = length_sq({settle.pos.x - pos.x, 0.0f, settle.pos.z - pos.z});
        f32 base_hvel  = std::sqrt(base.vel.x * base.vel.x + base.vel.z * base.vel.z);
        f32 step_hvel  = std::sqrt(up_move.vel.x * up_move.vel.x + up_move.vel.z * up_move.vel.z);

        bool stepped_higher = (settle.pos.y > base.pos.y + 0.01f) && (step_hdist >= base_hdist * 0.90f);
        bool moved_further  = (step_hdist > base_hdist + 0.0001f) || (step_hvel > base_hvel + 0.5f);
        if (settle.grounded && (stepped_higher || moved_further)) {
            base.pos      = settle.pos;
            base.vel.x    = up_move.vel.x;
            base.vel.z    = up_move.vel.z;
            base.vel.y    = max_val(0.0f, settle.vel.y);
            base.grounded = true;
        }
    }

    pos = base.pos;
    vel = base.vel;
    grounded = base.grounded;

    // Playful Doom-style stride bob when running on snow/gingerbread.
    f32 hspeed = std::sqrt(vel.x * vel.x + vel.z * vel.z);
    if (grounded && hspeed > 0.5f) {
        bob_phase += hspeed * dt * 1.15f;
    }
}

Vec3 FpsController::eye_position() const {
    f32 bob = grounded ? std::sin(bob_phase) * 0.055f : 0.0f;
    return {pos.x, pos.y + eye_offset_y + bob, pos.z};
}

Quat FpsController::camera_rotation() const {
    return Quat::from_yaw_pitch(yaw, pitch);
}

}  // namespace cd
