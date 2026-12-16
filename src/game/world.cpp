#include "game/world.h"

#include <cmath>

namespace cd {

void GameWorld::load_level(LevelMode mode, u64 seed) {
    generate_level(mode, seed, level);

    fps.reset(level.spawn_pos, 0.0f);
    dof6.reset(level.spawn_pos, level.spawn_rot);

    targets.clear();
    targets.reserve(level.targets.size());
    for (const auto& sp : level.targets) {
        TargetEntity e{};
        e.base_pos     = sp.pos;
        e.pos          = sp.pos;
        e.patrol_axis  = sp.patrol_axis;
        e.patrol_amp   = sp.patrol_amp;
        e.patrol_speed = sp.patrol_speed;
        e.radius       = sp.radius;
        e.max_joy      = sp.max_joy;
        targets.push_back(e);
    }

    last_pulse          = {};
    crumb_meter         = 100.0f;
    last_nibble_time    = -99.0f;
    last_nibble_source  = -1;
    bleep_used_in_level = false;
    map_piece_collected = false;
    sim_time            = 0.0f;
    fire_cooldown       = 0.0f;
    tick_count          = 0;

    if (level.mode == LevelMode::OnFootFPS) {
        curr_cam_pos = fps.eye_position();
        curr_cam_rot = fps.camera_rotation();
    } else {
        curr_cam_pos = dof6.eye_position();
        curr_cam_rot = dof6.camera_rotation();
    }
    prev_cam_pos = curr_cam_pos;
    prev_cam_rot = curr_cam_rot;
}

void GameWorld::step(const UnifiedInput& in, const Config& cfg) {
    prev_cam_pos = curr_cam_pos;
    prev_cam_rot = curr_cam_rot;

    sim_time += kSimDt;
    ++tick_count;
    fire_cooldown = max_val(0.0f, fire_cooldown - kSimDt);
    last_pulse.ttl = max_val(0.0f, last_pulse.ttl - kSimDt);

    if (level.mode == LevelMode::OnFootFPS) {
        FpsInput fi{};
        fi.move_right = in.move_right;
        fi.move_fwd   = in.move_fwd;
        fi.look_dx    = in.look_dx;
        fi.look_dy    = cfg.invert_pitch_fps ? -in.look_dy : in.look_dy;
        fi.jump       = in.jump;
        fi.sprint     = in.sprint_boost;
        fps.step(fi, level.colliders.data(), level.colliders.size(), kSimDt);
        curr_cam_pos = fps.eye_position();
        curr_cam_rot = fps.camera_rotation();
    } else {
        Dof6Input di{};
        di.thrust_right  = in.move_right;
        di.thrust_up     = in.move_up;
        di.thrust_fwd    = in.move_fwd;
        di.roll_input    = in.roll_input;
        di.look_dx       = in.look_dx;
        di.look_dy       = cfg.invert_pitch_6dof ? -in.look_dy : in.look_dy;
        di.boost         = in.sprint_boost;
        di.level_horizon = in.level_horizon;
        dof6.step(di, cfg.dof6_horizon_assist, level.colliders.data(), level.colliders.size(), kSimDt);
        curr_cam_pos = dof6.eye_position();
        curr_cam_rot = dof6.camera_rotation();

        if (level.has_map_piece && !map_piece_collected) {
            if (length(dof6.pos - level.map_piece_pos) < 4.5f) {
                map_piece_collected = true;
            }
        }
    }

    // Update patrolling hungry targets & bouncing golden allies.
    for (std::size_t i = 0; i < targets.size(); ++i) {
        auto& t = targets[i];
        if (t.is_ally) {
            t.laugh_phase += kSimDt * 8.5f;
            t.pos = t.base_pos + Vec3{0.0f, std::fabs(std::sin(t.laugh_phase)) * 0.85f, 0.0f};
        } else {
            f32 phase = sim_time * t.patrol_speed + static_cast<f32>(i) * 1.1f;
            t.pos = t.base_pos + t.patrol_axis * (std::sin(phase) * t.patrol_amp);
        }
    }

    // Test Friendship Pulse weapon (Left Click) -> fills Joy Meter, turns hungry block into golden Ally!
    if (in.fire_pulse && fire_cooldown <= 0.0f) {
        fire_cooldown = 0.16f;
        Vec3 origin = curr_cam_pos;
        Vec3 dir    = curr_cam_rot.forward();
        f32 best_t  = 140.0f;

        for (const auto& box : level.colliders) {
            f32 t = 0.0f;
            if (ray_vs_aabb(origin, dir, best_t, box, t)) {
                best_t = t;
            }
        }

        i32 hit_idx = -1;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (targets[i].is_ally) continue;
            f32 t = 0.0f;
            if (ray_vs_sphere(origin, dir, best_t, targets[i].pos, targets[i].radius * 1.15f, t)) {
                best_t = t;
                hit_idx = static_cast<i32>(i);
            }
        }

        if (hit_idx >= 0) {
            auto& target = targets[static_cast<std::size_t>(hit_idx)];
            target.joy = min_val(target.max_joy, target.joy + 40.0f);
            if (target.joy >= target.max_joy) {
                target.is_ally  = true;
                target.base_pos = target.pos;
            }
        }

        last_pulse.start = origin + curr_cam_rot.right() * 0.25f - curr_cam_rot.up() * 0.18f;
        last_pulse.end   = origin + dir * best_t;
        last_pulse.ttl   = 0.12f;
    }
}

bool GameWorld::record_nibble(i32 attacker_id, f32 crumb_loss) {
    crumb_meter = max_val(0.0f, crumb_meter - crumb_loss);

    bool double_nibble = (attacker_id == last_nibble_source) && ((sim_time - last_nibble_time) <= 2.0f);
    f32 clear_ratio = targets.empty() ? 0.0f : static_cast<f32>(allies_count()) / static_cast<f32>(targets.size());
    bool heartbreak_last_crumb = (crumb_meter <= 0.0f) && (clear_ratio >= 0.90f);

    last_nibble_time   = sim_time;
    last_nibble_source = attacker_id;

    if (!bleep_used_in_level && (double_nibble || heartbreak_last_crumb)) {
        bleep_used_in_level = true;
        ++bleep_trigger_count;
        return true;  // Play the rare discreet "F—(BLEEEP!)" cue!
    }
    return false;
}

u32 GameWorld::allies_count() const {
    u32 n = 0;
    for (const auto& t : targets) {
        if (t.is_ally) ++n;
    }
    return n;
}

f32 GameWorld::current_speed() const {
    return level.mode == LevelMode::OnFootFPS ? length(fps.vel) : length(dof6.vel);
}

void GameWorld::build_dynamic_mesh(std::vector<GreyboxVertex>& verts, std::vector<u32>& indices) const {
    verts.clear();
    indices.clear();

    for (const auto& t : targets) {
        f32 r = t.radius * 0.78f;
        Vec3 mn = t.pos - Vec3{r, r, r};
        Vec3 mx = t.pos + Vec3{r, r, r};
        if (t.is_ally) {
            // Cheering golden Ally glow!
            append_box_mesh(verts, indices, mn, mx, {1.0f, 0.85f, 0.25f}, 4.5f);
        } else {
            // Hungry crimson-candy target shifting warmer as Joy Meter rises.
            f32 jf = t.max_joy > 0.0f ? (t.joy / t.max_joy) : 0.0f;
            Vec3 col{lerp_val(0.92f, 1.00f, jf), lerp_val(0.18f, 0.70f, jf), lerp_val(0.24f, 0.28f, jf)};
            append_box_mesh(verts, indices, mn, mx, col, 0.4f + jf * 2.0f);
        }
    }

    // Glowing Friendship Pulse tracer beam (thin oriented box via midpoint marker boxes).
    if (last_pulse.ttl > 0.0f) {
        Vec3 d = last_pulse.end - last_pulse.start;
        for (int s = 1; s <= 12; ++s) {
            f32 u = static_cast<f32>(s) / 12.0f;
            Vec3 p = last_pulse.start + d * u;
            f32 sz = 0.08f;
            append_box_mesh(verts, indices, p - Vec3{sz, sz, sz}, p + Vec3{sz, sz, sz}, {0.45f, 0.96f, 1.0f}, 9.0f);
        }
    }
}

}  // namespace cd
