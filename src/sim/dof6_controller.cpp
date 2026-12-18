#include "sim/dof6_controller.h"

#include <cmath>

namespace cd {

void Dof6Controller::reset(const Vec3& spawn_pos, const Quat& spawn_rot) {
    pos        = spawn_pos;
    vel        = {0.0f, 0.0f, 0.0f};
    rot        = Quat::normalize(spawn_rot);
    wing_phase = 0.0f;
}

void Dof6Controller::step(
    const Dof6Input& in,
    HorizonAssist assist_mode,
    const Aabb* colliders,
    std::size_t collider_count,
    f32 dt) {
    constexpr f32 kRollRate      = 2.85f;  // rad/s crisp Descent barrel-roll rate
    constexpr f32 kThrustAccel   = 44.0f;  // m/s^2
    constexpr f32 kBoostMult     = 1.65f;
    constexpr f32 kMaxSpeed      = 24.0f;
    constexpr f32 kLinearDrag    = 3.1f;   // Crisp Descent stop-on-a-dime feel

    // Local body-space incremental quaternion rotations -> zero gimbal lock, zero forced world-up!
    Quat dq_yaw   = Quat::from_axis_angle({0.0f, 1.0f, 0.0f}, -in.look_dx);
    Quat dq_pitch = Quat::from_axis_angle({1.0f, 0.0f, 0.0f}, -in.look_dy);
    Quat dq_roll  = Quat::from_axis_angle({0.0f, 0.0f, 1.0f}, -in.roll_input * kRollRate * dt);
    rot = Quat::normalize(rot * dq_yaw * dq_pitch * dq_roll);

    // Default HorizonAssist::Off = Pure Descent zero-auto-level 6DoF (Pterodactyl NEVER levels itself!).
    // Optional Gentle/Strong auto-level or manual 'R' horizon-level stays available if enabled.
    f32 assist_rate = 0.0f;
    if (assist_mode != HorizonAssist::Off) {
        if (in.level_horizon) {
            assist_rate = 4.5f;
        } else if (std::fabs(in.roll_input) < 0.05f) {
            if (assist_mode == HorizonAssist::Gentle) assist_rate = 0.75f;
            else if (assist_mode == HorizonAssist::Strong) assist_rate = 2.4f;
        }
    } else if (in.level_horizon) {
        assist_rate = 4.5f;
    }
    if (assist_rate > 0.0f) {
        Vec3 fwd = rot.forward();
        Vec3 world_up{0.0f, 1.0f, 0.0f};
        // Skip leveling near pure vertical climbs/dives so it never fights loops.
        if (std::fabs(dot(fwd, world_up)) < 0.88f) {
            Vec3 desired_right = normalize_or(cross(fwd, world_up), rot.right());
            Vec3 desired_up    = normalize_or(cross(desired_right, fwd), rot.up());
            Vec3 cur_up        = rot.up();
            Vec3 cur_right     = rot.right();
            f32 sin_err = dot(cur_right, desired_up);
            f32 cos_err = dot(cur_up, desired_up);
            f32 roll_err = std::atan2(sin_err, cos_err);
            f32 corr = clamp_val(roll_err * assist_rate * dt, -0.25f, 0.25f);
            rot = Quat::normalize(rot * Quat::from_axis_angle({0.0f, 0.0f, 1.0f}, -corr));
        }
    }

    // 6-axis local-space thruster acceleration (X right, Y up, -Z forward).
    Vec3 wish_local{in.thrust_right, in.thrust_up, -in.thrust_fwd};
    f32 wlen = length(wish_local);
    if (wlen > 1.0f) wish_local *= (1.0f / wlen);

    Vec3 accel_world = rot.rotate(wish_local) * (kThrustAccel * (in.boost ? kBoostMult : 1.0f));
    vel += accel_world * dt;

    // Exponential linear drag for responsive 6DoF hovering and crisp cornering.
    f32 drag = std::exp(-kLinearDrag * dt);
    vel *= drag;

    f32 max_v = kMaxSpeed * (in.boost ? kBoostMult : 1.0f);
    f32 speed = length(vel);
    if (speed > max_v) {
        vel *= (max_v / speed);
    }

    // 3D spherical collision slide against moonlit ice arches & tunnels.
    SphereSlideResult res = resolve_sphere_world(pos, vel, radius, colliders, collider_count, dt);
    pos = res.pos;
    vel = res.vel;

    // Gentle Pterodactyl wingbeat cadence.
    wing_phase += (2.4f + speed * 0.15f) * dt;
}

Vec3 Dof6Controller::eye_position() const {
    return pos + rot.up() * (std::sin(wing_phase) * 0.06f);
}

}  // namespace cd
