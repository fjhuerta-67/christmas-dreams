#include "game/benchmark.h"

#include <algorithm>
#include <cmath>

namespace cd {

void BenchmarkStats::record(f64 dt, f64 timeline) {
    if (!(dt > 0.0) || !std::isfinite(dt)) return;
    const u32 second = static_cast<u32>(clamp_val(timeline, 0.0, 59.0));
    const f32 ms = static_cast<f32>(dt * 1000.0);
    ++frames;
    seconds += dt;
    ++scene_frames[second / 10];
    scene_seconds[second / 10] += dt;
    // Compare in the same precision as the chart, including at exactly 30 Hz.
    if (ms > kSpikeMs) ++spikes;
    worst_ms = max_val(worst_ms, ms);
    peaks_ms[second] = max_val(peaks_ms[second], ms);
    samples_ms.push_back(ms);
}

f32 BenchmarkStats::scene_fps(u32 scene) const {
    return scene < 6 && scene_seconds[scene] > 0.0
               ? static_cast<f32>(scene_frames[scene] / scene_seconds[scene]) : 0.0f;
}

void BenchmarkStats::finish() {
    if (!frames) return;
    average_fps = static_cast<f32>(frames / seconds);
    // Reciprocal of the mean frame time of the slowest ceil(1%) of frames.
    // Partition only once, after timing is over, rather than sorting each frame.
    const auto n = (samples_ms.size() + 99) / 100;
    auto slowest = samples_ms.end() - n;
    std::nth_element(samples_ms.begin(), slowest, samples_ms.end());
    f64 tail_ms = 0.0;
    for (auto it = slowest; it != samples_ms.end(); ++it) tail_ms += *it;
    low_fps = static_cast<f32>(1000.0 * n / tail_ms);
}

const char* Benchmark::chapter_name(u32 scene) {
    static const char* const names[] = {"SNOW PATROL", "CANDY CROSSFIRE", "DISCO FEVER",
                                        "PINATA PARTY", "ICE MINE RUN", "BARREL ROLL"};
    return names[min_val(scene, 5u)];
}

bool Benchmark::start(const GameWorld& campaign) {
    if (campaign.party.role != PartyRole::Off) return false;
    stop();
    stats.prepare();
    demo = std::make_unique<GameWorld>();
    load_stage(1);
    return true;
}

void Benchmark::stop() { *this = Benchmark{}; }

void Benchmark::load_stage(u32 level) {
    // Both maps get their own upload and untimed warm-up. Never load a level
    // through the host's campaign progression or write its config/high scores.
    demo->load_level_index(level, 20261225ULL);
    demo->invincible_timer = 90.0f;
    demo->weapons_owned_mask = 0x1f;
    demo->ammo_confetti = demo->ammo_grenade = demo->ammo_cream = 60;
    // The route cues its own effects; walking near a bonus switch must not
    // replace a scene with a different minigame or start the party early.
    demo->ultra_secret_used = true;
    for (auto& cooldown : demo->special_cooldown) cooldown = 90.0f;
    measuring = false;
    last_present = -1;
    rate_time = 0;
    rate_frames = 0;
    rate = 0;
    step_script();
}

void Benchmark::presented(f64 now) {
    if (!active() || finished() || !std::isfinite(now)) return;
    if (last_present < 0) {
        warm_start = last_present = now;
        return;
    }
    const f64 dt = now - last_present;
    if (dt <= 0) return;
    last_present = now;
    if (!measuring) {
        measuring = now - warm_start >= 1.0 - 1e-8;
        return;
    }
    // This clock is intentionally independent of the gameplay dt clamp. Even
    // a stall longer than 100 ms must appear in the graph and the 1% low.
    stats.record(dt, time);
    ++rate_frames;
    rate_time += dt;
    if (rate_time >= 0.25) {
        rate = static_cast<f32>(rate_frames / rate_time);
        rate_time = 0;
        rate_frames = 0;
    }
    const bool flying = time >= 40.0;
    const f64 end = flying ? 60.0 : 40.0;
    time += dt;
    // Absorb floating-point noise at exact frame boundaries, not real stalls.
    if (time >= end - 1e-8) time = end;
    // One fixed, repeatable 3,600-tick workload at every display refresh rate.
    const u32 target = min_val(static_cast<u32>(time * kSimTickHz) + 1u,
                               static_cast<u32>(end * kSimTickHz));
    while (tick < target) step_script();
    if (time >= 60.0) stats.finish();
    else if (!flying && time >= 40.0) load_stage(3);
}

f32 Benchmark::alpha() const {
    if (!measuring || finished()) return 1.0f;
    return static_cast<f32>(clamp_val(time * kSimTickHz - (tick - 1), 0.0, 1.0));
}

namespace {
// Rounded corners down the mine's guaranteed entrance corridor and up its
// vertical shaft. All waypoints are in the open cells of the fixed L3 layout.
Vec3 mine_path(f32 t) {
    constexpr Vec3 points[] = {{0,-12,120}, {0,-12,96}, {-24,-12,96}, {-48,-12,96},
                               {-48,-12,72}, {-48,-12,48}, {-48,12,48}, {-48,36,48}};
    const f32 x = clamp_val(t * 0.7f, 0.0f, 7.0f);
    const int i = min_val(static_cast<int>(x), 6);
    const f32 a = x - i;
    const Vec3 p = points[i], q = points[i + 1];
    const Vec3 m = (q - points[max_val(i - 1, 0)]) * 0.5f;
    const Vec3 n = (points[min_val(i + 2, 7)] - p) * 0.5f;
    return lerp(p, q, a * a * (3 - 2 * a)) + (m * (1 - a) - n * a) * (a * (1 - a));
}
}  // namespace

void Benchmark::step_script() {
    GameWorld& w = *demo;
    constexpr u32 span = 10 * kSimTickHz;
    const u32 scene = tick / span, local = tick % span;
    const f32 t = static_cast<f32>(local) * kSimDt;
    Vec3 eye, aim;
    f32 roll = 0;
    UnifiedInput input{};
    auto orbit = [&](Vec3 focus, f32 radius, f32 angle, f32 height) {
        eye = {focus.x + radius * std::sin(angle), height, focus.z + radius * std::cos(angle)};
        aim = focus;
    };
    switch (scene) {
        case 0:  // Sweep over the snowy village and dive toward the square.
            orbit({0, 4, 0}, 26 - 1.3f * t, t * 0.34f - 1.5f, 17 - 0.95f * t);
            // Start in natural snowfall, then let a gust sweep across the camera.
            if (local == 7 * kSimTickHz) w.fx_snow_timer = 2.8f;
            break;
        case 1:  // Strafe across the plaza while two squads attack from the arch.
            eye = {6 * std::sin(t * 0.85f), 2.4f + 0.4f * std::sin(2 * t), -14 - 0.5f * t};
            aim = {3 * std::sin(t * 1.5f), 1.2f, -26};
            if (!local) {
                w.barrels.push_back({{-3, 0, -25}});
                w.barrels.push_back({{3, 0, -25}});
            }
            if (!local || local == 5 * kSimTickHz) {
                for (int i = -2; i <= 2; ++i) {
                    TargetEntity enemy{};
                    enemy.kind = (i % 2) ? CastKind::Penguin : CastKind::GigglyElf;
                    enemy.pos = enemy.base_pos = {i * 3.0f, 1.05f, -29.0f};
                    enemy.alerted = true;
                    enemy.attack_cooldown = 0.15f;
                    w.targets.push_back(enemy);
                }
            }
            input.select_weapon = static_cast<i32>(t < 6 ? WeaponSlot::ConfettiGrenadeLauncher : WeaponSlot::WhippedCreamLauncher);
            input.fire_pulse = local >= 60 && local % 48 == 0;
            if (local == 150) w.detonate_barrel(w.barrels.size() - 2);
            break;
        case 2:  // Disco lights over the North Keep's upper deck.
            orbit({-14, 8, -248}, 10, t * 0.52f, 8.5f + 1.5f * std::sin(t));
            if (!local) {
                w.toggle_special_fx(4);
                w.disco_anchor_pos = {-14, 17, -248};
                w.fx_disco_timer = 10.0f;
                for (int i = 0; i < 8; ++i) {
                    const f32 angle = i * (kTwoPi / 8);
                    TargetEntity dancer{};
                    dancer.kind = static_cast<CastKind>(i % 4);
                    dancer.pos = {-14 + 5 * std::sin(angle), 5.75f, -248 + 5 * std::cos(angle)};
                    dancer.is_ally = true;
                    dancer.patrol_amp = 0;
                    dancer.laugh_phase = angle;
                    w.targets.push_back(dancer);
                }
            }
            input.select_weapon = static_cast<i32>(WeaponSlot::PartyPopper);
            break;
        case 3:  // The crowd, collapsing world, swinging star and loot burst.
            if (!local) w.start_pinata_party({0, 0, 0}, 14.5f);
            orbit({0, 3, 0}, 15 - 0.7f * t, t * 0.46f, 7 - 0.4f * t);
            if (local && local % 90 == 0) w.whack_pinata(local >= 360 ? 100.f : 16.f, eye, true);
            break;
        case 4:
            eye = mine_path(t);
            aim = mine_path(t + 0.7f);
            // Keep a forward reference even when the path points straight up.
            aim.z -= clamp_val((t - 7.0f) * 4.0f, 0.0f, 2.5f);
            roll = 0.65f * std::sin(t * 1.3f);
            input.select_weapon = static_cast<i32>(WeaponSlot::CandyThrower);
            input.fire_pulse = local % 28 == 0;
            break;
        default:  // Bank around the open reactor atrium, then roll fully inverted.
            orbit({-12, 0, -36}, 17, t * 0.57f, 10 * std::sin(0.7f * t));
            roll = kTwoPi * (0.5f - 0.5f * std::cos(t * kPi / 10));
            input.select_weapon = static_cast<i32>(WeaponSlot::WhippedCreamLauncher);
            input.fire_pulse = local % 42 == 0;
            break;
    }
    const Vec3 d = aim - eye;
    const f32 yaw = std::atan2(-d.x, -d.z), pitch = std::atan2(d.y, std::hypot(d.x, d.z));
    const Quat rotation = Quat::from_yaw_pitch(yaw, pitch) * Quat::from_axis_angle({0, 0, 1}, roll);
    if (scene < 4) {
        w.fps.pos = eye - Vec3{0, w.fps.eye_offset_y, 0};
        w.fps.vel = {};
        w.fps.yaw = yaw;
        w.fps.pitch = pitch;
    } else {
        w.dof6.pos = eye;
        w.dof6.vel = {};
        w.dof6.rot = rotation;
    }
    // Use the real AI, physics, weapons, SFX and effects; keep the camera on
    // its rail instead of letting recoil or enemy contacts alter the route.
    w.step(input, Config{});
    w.curr_cam_pos = eye;
    w.curr_cam_rot = rotation;
    if (!local) {
        w.prev_cam_pos = eye;
        w.prev_cam_rot = rotation;
    }
    ++tick;
}

}  // namespace cd
