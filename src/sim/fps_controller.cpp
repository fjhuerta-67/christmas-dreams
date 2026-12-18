#include "sim/fps_controller.h"

#include <cmath>

namespace cd {

void FpsController::reset(const Vec3& spawn_pos, f32 spawn_yaw) {
    pos            = spawn_pos;
    vel            = {0.0f, 0.0f, 0.0f};
    yaw            = spawn_yaw;
    pitch          = 0.0f;
    eye_offset_y   = 0.98f;
    crouch_t       = 0.0f;
    bob_phase      = 0.0f;
    coyote_timer   = 0.0f;
    jetpack_fuel   = 1.0f;
    grounded       = false;
    crouching      = false;
    jetpack_active = false;
    air_jump_armed = false;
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

    // Doom / Duke Nukem high-velocity horizontal tuning + responsive tactical Crouch!
    constexpr f32 kWalkSpeed      = 11.5f;
    constexpr f32 kSprintSpeed    = 16.0f;
    constexpr f32 kCrouchSpeed    = 6.4f;
    constexpr f32 kStandEyeOffset = 0.98f;  // Standing eye = 1.53m (peeks cleanly over 1.20m Snowball Forts!)
    constexpr f32 kCrouchEyeOffset= 0.28f;  // Crouched eye = 0.83m (tucked safely behind 1.20m cover!)
    constexpr f32 kGroundAccel    = 12.0f;  // proportional to max_speed
    constexpr f32 kAirAccel       = 2.2f;   // proportional to max_speed
    constexpr f32 kGroundFric     = 6.5f;
    constexpr f32 kGravity        = 23.0f;
    constexpr f32 kJumpVel        = 9.0f;
    constexpr f32 kStepHeight     = 0.55f;

    // Ceiling clearance check so releasing crouch under a low arch stays safely crouched until clear.
    bool want_crouch = in.crouch;
    if (!want_crouch && crouch_t > 0.10f) {
        const f32 hr = 0.40f;
        Aabb head_box{{pos.x - hr, pos.y + 0.52f, pos.z - hr}, {pos.x + hr, pos.y + 1.26f, pos.z + hr}};
        for (std::size_t i = 0; i < collider_count; ++i) {
            const Aabb& b = colliders[i];
            if (head_box.min.x < b.max.x && head_box.max.x > b.min.x &&
                head_box.min.y < b.max.y && head_box.max.y > b.min.y &&
                head_box.min.z < b.max.z && head_box.max.z > b.min.z) {
                want_crouch = true;
                break;
            }
        }
    }
    crouching = want_crouch;
    f32 target_ct = want_crouch ? 1.0f : 0.0f;
    crouch_t = lerp_val(crouch_t, target_ct, clamp_val(dt * 12.0f, 0.0f, 1.0f));
    eye_offset_y = lerp_val(kStandEyeOffset, kCrouchEyeOffset, crouch_t);

    Vec3 fwd{-std::sin(yaw), 0.0f, -std::cos(yaw)};
    Vec3 right{std::cos(yaw), 0.0f, -std::sin(yaw)};

    Vec3 wish = fwd * in.move_fwd + right * in.move_right;
    f32 wish_len = length(wish);
    if (wish_len > 1.0f) wish *= (1.0f / wish_len);

    f32 max_speed = crouching ? kCrouchSpeed : (in.sprint ? kSprintSpeed : kWalkSpeed);

    if (grounded) {
        // Apply crisp ground friction before acceleration.
        f32 hspeed = std::sqrt(vel.x * vel.x + vel.z * vel.z);
        if (hspeed > 0.001f) {
            f32 drop = hspeed * kGroundFric * dt;
            f32 next = max_val(0.0f, hspeed - drop) / hspeed;
            vel.x *= next;
            vel.z *= next;
        }
        coyote_timer   = 0.10f;
        air_jump_armed = false;
    } else {
        coyote_timer = max_val(0.0f, coyote_timer - dt);
        if (!in.jump) air_jump_armed = true;
    }

    // Optional Findable Bubble-Blower Jetpack: fire via Hold J anytime OR Hold Space mid-air!
    const bool want_jet = in.has_jetpack &&
                          (in.jetpack || (in.jump && !grounded && coyote_timer <= 0.0f && (air_jump_armed || vel.y < 1.5f)));
    const f32  min_fuel = jetpack_active ? 0.005f : 0.08f;  // Hysteresis prevents sputter on empty tank!
    const bool can_jet  = want_jet && (jetpack_fuel > min_fuel || in.infinite_jetpack);

    // Quake/Doom-style directional acceleration (responsive air control while Bubble Jetpack is firing!).
    if (wish_len > 0.001f) {
        Vec3 wish_dir = normalize_or(wish);
        f32 current_proj = vel.x * wish_dir.x + vel.z * wish_dir.z;
        f32 add_speed = max_speed - current_proj;
        if (add_speed > 0.0f) {
            f32 accel_mul = grounded ? kGroundAccel : (can_jet ? 5.6f : kAirAccel);
            f32 accel = accel_mul * max_speed * dt;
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

    // Buoyant upright Soap-Bubble vertical thrust (strictly FPS boost, never 6DoF roll flight!).
    if (can_jet) {
        jetpack_active = true;
        grounded       = false;
        coyote_timer   = 0.0f;
        vel.y = min_val(vel.y + 42.0f * dt, 9.2f);
        if (!in.infinite_jetpack) {
            jetpack_fuel = max_val(0.0f, jetpack_fuel - 0.24f * dt);
        }
    } else {
        jetpack_active = false;
        if (in.has_jetpack) {
            f32 recharge = grounded ? 0.38f : 0.06f;
            jetpack_fuel = min_val(1.0f, jetpack_fuel + recharge * dt);
        }
    }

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
    f32 bob_amp = lerp_val(0.055f, 0.022f, crouch_t);
    f32 bob = grounded ? std::sin(bob_phase) * bob_amp : 0.0f;
    return {pos.x, pos.y + eye_offset_y + bob, pos.z};
}

Quat FpsController::camera_rotation() const {
    return Quat::from_yaw_pitch(yaw, pitch);
}

}  // namespace cd
