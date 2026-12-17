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
    weapon_recoil       = 0.0f;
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
    fire_cooldown  = max_val(0.0f, fire_cooldown - kSimDt);
    weapon_recoil  = max_val(0.0f, weapon_recoil - kSimDt * 6.5f);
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

        Vec3 muzzle = origin + curr_cam_rot.right() * 0.30f - curr_cam_rot.up() * 0.20f + dir * 0.85f;
        last_pulse.start      = muzzle;
        last_pulse.end        = origin + dir * best_t;
        last_pulse.ttl        = 0.24f;
        last_pulse.hit_target = (hit_idx >= 0);
        weapon_recoil         = 1.0f;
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

namespace {

// Appends an oriented 3D box (in arbitrary right/up/forward basis) for viewmodel, crosshair, and bolts.
void append_oriented_box(
    std::vector<GreyboxVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_r,
    const Vec3& axis_u,
    const Vec3& axis_f,
    const Vec3& half_ext,
    const Vec3& color,
    f32 emissive) {
    Vec3 rx = axis_r * half_ext.x;
    Vec3 uy = axis_u * half_ext.y;
    Vec3 fz = axis_f * half_ext.z;

    auto pt = [&](f32 sx, f32 sy, f32 sz) {
        return center + rx * sx + uy * sy + fz * sz;
    };

    struct Face {
        Vec3 n;
        Vec3 v[4];
    };
    const Face faces[6] = {
        { axis_f, {pt(-1,-1, 1), pt( 1,-1, 1), pt( 1, 1, 1), pt(-1, 1, 1)}},
        {-axis_f, {pt( 1,-1,-1), pt(-1,-1,-1), pt(-1, 1,-1), pt( 1, 1,-1)}},
        { axis_r, {pt( 1,-1, 1), pt( 1,-1,-1), pt( 1, 1,-1), pt( 1, 1, 1)}},
        {-axis_r, {pt(-1,-1,-1), pt(-1,-1, 1), pt(-1, 1, 1), pt(-1, 1,-1)}},
        { axis_u, {pt(-1, 1, 1), pt( 1, 1, 1), pt( 1, 1,-1), pt(-1, 1,-1)}},
        {-axis_u, {pt(-1,-1,-1), pt( 1,-1,-1), pt( 1,-1, 1), pt(-1,-1, 1)}},
    };
    for (const auto& f : faces) {
        u32 base = static_cast<u32>(verts.size());
        for (int i = 0; i < 4; ++i) {
            verts.push_back({f.v[i].x, f.v[i].y, f.v[i].z, f.n.x, f.n.y, f.n.z, color.x, color.y, color.z, emissive});
        }
        indices.push_back(base + 0); indices.push_back(base + 1); indices.push_back(base + 2);
        indices.push_back(base + 0); indices.push_back(base + 2); indices.push_back(base + 3);
    }
}

}  // namespace

void GameWorld::build_dynamic_mesh(
    const Vec3& cam_pos,
    const Quat& cam_rot,
    std::vector<GreyboxVertex>& verts,
    std::vector<u32>& indices) const {
    verts.clear();
    indices.clear();

    for (const auto& t : targets) {
        f32 r = t.radius * 0.78f;
        Vec3 mn = t.pos - Vec3{r, r, r};
        Vec3 mx = t.pos + Vec3{r, r, r};
        if (t.is_ally) {
            append_box_mesh(verts, indices, mn, mx, {1.0f, 0.78f, 0.12f}, 2.4f);
        } else {
            f32 jf = t.max_joy > 0.0f ? (t.joy / t.max_joy) : 0.0f;
            Vec3 col{lerp_val(0.92f, 1.00f, jf), lerp_val(0.14f, 0.65f, jf), lerp_val(0.20f, 0.18f, jf)};
            append_box_mesh(verts, indices, mn, mx, col, 0.3f + jf * 1.4f);
        }
    }

    // Vivid Peppermint-Crimson & Rich-Gold Friendship Pulse bolt + impact starburst (pops clearly on white snow!).
    if (last_pulse.ttl > 0.0f) {
        f32 fade = clamp_val(last_pulse.ttl / 0.24f, 0.0f, 1.0f);
        Vec3 d = last_pulse.end - last_pulse.start;
        f32 beam_len = length(d);
        if (beam_len > 0.05f) {
            Vec3 dir = d * (1.0f / beam_len);
            Vec3 up_ref = (std::fabs(dir.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
            Vec3 b_r = normalize_or(cross(dir, up_ref));
            Vec3 b_u = cross(b_r, dir);

            // Continuous glowing core beam (deep saturated magenta-crimson, never washes out to white!).
            f32 core_w = 0.055f * (0.4f + 0.6f * fade);
            Vec3 mid = (last_pulse.start + last_pulse.end) * 0.5f;
            append_oriented_box(verts, indices, mid, b_r, b_u, -dir,
                                {core_w, core_w, beam_len * 0.5f},
                                {0.98f, 0.04f, 0.28f}, 1.9f * fade);

            // Candy-striped golden & crimson pulse rings streaking along the beam.
            constexpr int kRings = 10;
            for (int s = 1; s <= kRings; ++s) {
                f32 u = static_cast<f32>(s) / static_cast<f32>(kRings + 1);
                Vec3 p = last_pulse.start + d * u;
                f32 rsz = 0.11f * (0.5f + 0.5f * fade);
                bool gold = (s % 2 == 0);
                Vec3 col = gold ? Vec3{1.0f, 0.52f, 0.02f} : Vec3{0.92f, 0.02f, 0.34f};
                append_oriented_box(verts, indices, p, b_r, b_u, -dir, {rsz, rsz, rsz * 1.4f}, col, 1.6f * fade);
            }

            // Juicy impact starburst at the hit point (extra festive gold burst when hitting a target!).
            f32 burst = (last_pulse.hit_target ? 0.52f : 0.28f) * (1.25f - 0.55f * fade);
            Vec3 imp_col = last_pulse.hit_target ? Vec3{1.0f, 0.65f, 0.04f} : Vec3{0.98f, 0.06f, 0.30f};
            append_oriented_box(verts, indices, last_pulse.end, b_r, b_u, -dir, {burst, burst * 0.28f, burst * 0.28f}, imp_col, 2.2f * fade);
            append_oriented_box(verts, indices, last_pulse.end, b_r, b_u, -dir, {burst * 0.28f, burst, burst * 0.28f}, imp_col, 2.2f * fade);
            append_oriented_box(verts, indices, last_pulse.end, b_r, b_u, -dir, {burst * 0.28f, burst * 0.28f, burst}, imp_col, 2.2f * fade);
        }
    }

    // Camera basis for viewmodel + high-contrast crosshair (note: +Z points back toward viewer in RH basis).
    Vec3 cam_r = cam_rot.right();
    Vec3 cam_u = cam_rot.up();
    Vec3 cam_f = cam_rot.forward();
    Vec3 cam_b = -cam_f;

    // High-contrast peppermint-crimson crosshair with dark outline (crystal clear over white snow & bright sky!).
    Vec3 ret = cam_pos + cam_f * 1.35f;
    // Dark outline behind crosshair bars
    append_oriented_box(verts, indices, ret + cam_f * 0.004f, cam_r, cam_u, cam_b, {0.030f, 0.0065f, 0.002f}, {0.08f, 0.02f, 0.04f}, 0.0f);
    append_oriented_box(verts, indices, ret + cam_f * 0.004f, cam_r, cam_u, cam_b, {0.0065f, 0.030f, 0.002f}, {0.08f, 0.02f, 0.04f}, 0.0f);
    // Vivid peppermint-crimson crosshair foreground
    append_oriented_box(verts, indices, ret, cam_r, cam_u, cam_b, {0.026f, 0.0038f, 0.002f}, {1.0f, 0.04f, 0.22f}, 1.35f);
    append_oriented_box(verts, indices, ret, cam_r, cam_u, cam_b, {0.0038f, 0.026f, 0.002f}, {1.0f, 0.04f, 0.22f}, 1.35f);

    // Simple M0 candy-striped test shooter barrel (bottom-right) with snappy firing recoil kick!
    f32 kick_back = weapon_recoil * 0.10f;
    f32 kick_up   = weapon_recoil * 0.025f;
    f32 sway      = std::sin(sim_time * 3.0f) * 0.006f;
    Vec3 gun_base = cam_pos + cam_r * (0.31f + sway) + cam_u * (-0.23f + kick_up) + cam_f * (0.58f - kick_back);

    // Main candy-crimson barrel body + golden brass collar + glowing muzzle tip
    append_oriented_box(verts, indices, gun_base, cam_r, cam_u, cam_b, {0.048f, 0.048f, 0.24f}, {0.86f, 0.08f, 0.18f}, 0.12f);
    append_oriented_box(verts, indices, gun_base + cam_f * 0.07f, cam_r, cam_u, cam_b, {0.056f, 0.056f, 0.045f}, {0.98f, 0.74f, 0.14f}, 0.25f);
    append_oriented_box(verts, indices, gun_base + cam_f * 0.19f, cam_r, cam_u, cam_b, {0.054f, 0.054f, 0.032f}, {0.98f, 0.74f, 0.14f}, 0.25f);
    if (weapon_recoil > 0.35f) {
        // Muzzle flash pop on firing!
        f32 mf = 0.065f * weapon_recoil;
        append_oriented_box(verts, indices, gun_base + cam_f * 0.28f, cam_r, cam_u, cam_b, {mf, mf, mf}, {1.0f, 0.58f, 0.04f}, 2.5f);
    }
}

}  // namespace cd
