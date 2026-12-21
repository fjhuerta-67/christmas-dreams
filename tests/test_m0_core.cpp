#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "campaign_routes.h"
#include "audio/music_scores.h"
#include "audio/sound_engine.h"
#include "core/config.h"
#include "core/lz_unpack.h"
#include "core/math.h"
#include "core/rng.h"
#include "game/benchmark.h"
#include "game/world.h"
#include "gfx/mesh_batches.h"
#include "gfx/proc_tex.h"
#include "net/bitstream.h"
#include "net/net_socket.h"
#include "net/partymatch.h"
#include "ui/hud_menu.h"

namespace {

int g_failed = 0;

void check(bool cond, const char* msg, int line) {
    if (!cond) {
        std::printf("FAIL [line %d]: %s\n", line, msg);
        std::fflush(stdout);
        ++g_failed;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_math_and_quaternions() {
    using namespace cd;

    // 1. Verify Smallest-Three 29-bit quaternion compression accuracy (M2 6DoF netcode readiness).
    Quat q = Quat::normalize(
        Quat::from_axis_angle({0.3f, 0.8f, -0.5f}, 1.9f) *
        Quat::from_axis_angle({0.0f, 0.0f, 1.0f}, -0.7f));
    u32 packed = Quat::pack_smallest_three_29b(q);
    Quat unpacked = Quat::unpack_smallest_three_29b(packed);
    f32 dot_q = std::fabs(q.w * unpacked.w + q.x * unpacked.x + q.y * unpacked.y + q.z * unpacked.z);
    CHECK(dot_q > 0.9999f);

    // 2. Verify Reverse-Z infinite perspective maps z = -near to NDC z = 1.0 and far points toward 0.0.
    Mat4 proj = Mat4::perspective_vk_reverse_z(100.0f, 16.0f / 9.0f, 0.1f);
    Vec4 near_pt = proj.mul({0.0f, 0.0f, -0.1f, 1.0f});
    Vec4 far_pt  = proj.mul({0.0f, 0.0f, -1000.0f, 1.0f});
    f32 ndc_near = near_pt.z / near_pt.w;
    f32 ndc_far  = far_pt.z / far_pt.w;
    CHECK(std::fabs(ndc_near - 1.0f) < 1e-4f);
    CHECK(ndc_far > 0.0f && ndc_far < 0.001f);
    CHECK(ndc_near > ndc_far);
}

void test_static_batch_visibility() {
    using namespace cd;
    // Two front-facing batches, one behind the eye, then a partial batch
    // crossing both side planes. No vertex of that last triangle is onscreen.
    std::vector<PbrVertex> v(6);
    v[0].pz = v[1].pz = v[2].pz = -10;
    v[0].px = -30; v[1].px = 30; v[2].py = 30;
    v[3] = v[0]; v[4] = v[1]; v[5] = v[2];
    v[3].pz = v[4].pz = v[5].pz = 20;
    constexpr u32 batch = 512 * 3;
    std::vector<u32> indices;
    for (u32 i = 0; i < 3 * batch + 3; ++i) {
        indices.push_back(i % 3 + ((i >= 2 * batch && i < 3 * batch) ? 3 : 0));
    }
    StaticMeshBatches batches;
    batches.build(v, indices);
    for (bool vk : {false, true}) {
        SceneUniforms frame{};
        frame.view_proj = vk ? Mat4::perspective_vk_reverse_z(60, 1.0f, 0.08f)
                             : Mat4::perspective_metal_reverse_z(60, 1.0f, 0.08f);
        std::vector<u32> ranges;
        auto record = [&](u32 start, u32 count) { ranges.push_back(start); ranges.push_back(count); };
        batches.draw_visible(frame, record);
        CHECK(ranges == std::vector<u32>({0, 2 * batch, 3 * batch, 3}));
        ranges.clear();
        frame.flags_pad[3] = 128u << 24;  // Mid-collapse: the vertex shader moves these bounds.
        batches.draw_visible(frame, record);
        CHECK(ranges == std::vector<u32>({0, 3 * batch + 3}));
    }
    batches.build({}, {});
    batches.draw_visible({}, [](u32, u32) { CHECK(false); });
}

void test_benchmark() {
    using namespace cd;
    BenchmarkStats stats{};
    // 101 samples: ceil(1%) is two. A 200 ms hitch must survive the gameplay dt cap.
    for (int i = 0; i < 99; ++i) stats.record(0.010, 0);
    stats.record(0.050, 10.0);
    stats.record(0.200, 59.9);
    stats.finish();
    CHECK(stats.frames == 101 && stats.spikes == 2);
    CHECK(std::fabs(stats.average_fps - 101.0 / 1.24) < 0.001);
    CHECK(std::fabs(stats.low_fps - 8.0f) < 0.001f);
    CHECK(stats.worst_ms == 200 && stats.peaks_ms[59] == 200 && stats.peaks_ms[10] == 50);
    CHECK(stats.scene_fps(1) == 20 && stats.scene_fps(2) == 0);
    BenchmarkStats boundary{};
    boundary.record((500.0 + 1.0 / 30.0) - 500.0, 0);
    CHECK(boundary.spikes == 0);
    boundary.record(0.03334, 0);
    CHECK(boundary.spikes == 1);

    Config cfg{};
    UiState ui{};
    ui.menu_open = true;
    MenuEvents click{};
    click.mouse_click = true;
    click.mouse_x_01 = 0.5f;
    click.mouse_y_01 = 0.69f;
    const auto action = ui.handle_menu(click, cfg, 0.01f);
    CHECK(action.start_benchmark && ui.menu_open && !action.quit_game && !action.save_config_now);
    click.mouse_y_01 = 0.95f;
    CHECK(!ui.handle_menu(click, cfg, 0.01f).start_benchmark);

    GameWorld campaign{};
    campaign.load_level_index(1u, 42u);
    campaign.score = 1250;
    campaign.lives = 2;
    campaign.keys_owned_mask = 1;
    campaign.key_collected[0] = true;
    const Vec3 start = campaign.fps.pos;
    Benchmark b{};
    campaign.party.role = PartyRole::Host;
    CHECK(!b.start(campaign) && !b.active());
    campaign.party.role = PartyRole::Off;
    CHECK(b.start(campaign) && b.warming_up());
    // Two maps, two independent warm-ups. A five-second upload gap counts for neither.
    int uploads = 0;
    f64 now = 10.0;
    bool snow = false, exploded = false, disco = false, party = false, loot = false, rolled = false;
    for (int i = 0; i < 3600; ++i) {
        if (b.needs_upload()) {
            ++uploads;
            now += 5.0;
            b.presented(now);
            b.presented(now += 1.0);
            CHECK(!b.warming_up() && b.stats.frames == static_cast<u32>(i));
        }
        const auto& w = b.world();
        snow |= w.fx_snow_timer > 0;
        exploded |= w.barrels_exploded >= 2 && b.chapter() == 1;
        disco |= w.fx_disco_timer > 0;
        party |= w.pinata_phase == PinataPhase::Party;
        loot |= w.pinata_phase == PinataPhase::Loot;
        rolled |= b.chapter() == 5 && w.curr_cam_rot.up().y < -0.8f;
        b.world().pending_sfx.clear();
        b.presented(now += 1.0 / 60.0);
    }
    CHECK(snow && exploded && disco && party && loot && rolled);
    CHECK(uploads == 2 && b.finished() && b.stats.frames == 3600 && b.stats.spikes == 0);
    CHECK(std::fabs(b.stats.average_fps - 60) < 0.01f && std::fabs(b.stats.low_fps - 60) < 0.01f);
    for (u32 i = 0; i < 6; ++i) CHECK(std::fabs(b.stats.scene_fps(i) - 60) < 0.01f);
    b.presented(now + 1.0);
    CHECK(b.stats.frames == 3600);
    CHECK(b.start(campaign) && b.stats.frames == 0 && b.elapsed() == 0.0);
    b.stop();
    CHECK(!b.active() && campaign.score == 1250 && campaign.lives == 2);
    CHECK(campaign.keys_owned_mask == 1 && campaign.key_collected[0] && campaign.tick_count == 0);
    CHECK(campaign.level.seed == 42 && campaign.level.level_index == 1 && length(campaign.fps.pos - start) == 0);
}

void test_config_roundtrip() {
    using namespace cd;

    Config src{};
    src.dm_mode             = DeathmatchMode::LastSeriousCookie;
    src.dm_max_players      = 16;
    src.dm_arena_mode       = LevelMode::Flight6DoF;
    src.dm_seed             = 123456789ULL;
    src.fullscreen          = true;
    src.third_person        = true;
    src.hdr_mode            = HdrMode::Hdr10;
    src.hdr_peak_nits       = 1400;
    src.dof6_horizon_assist = HorizonAssist::Strong;
    src.spatial_mode        = SpatialAudioMode::OpenHrtfHeadphones;
    src.bleep_style         = BleepStyle::SleighBell;
    src.udp_port            = 27125;
    src.high_score          = 42500u;

    const char* tmp_path = "/tmp/christmas_dreams_test_config.ini";
#ifdef _WIN32
    tmp_path = "christmas_dreams_test_config.ini";
#endif
    CHECK(save_config(tmp_path, src));

    Config dst{};
    CHECK(load_config(tmp_path, dst));
    CHECK(dst.dm_mode == DeathmatchMode::LastSeriousCookie);
    CHECK(dst.dm_max_players == 16);
    CHECK(dst.dm_arena_mode == LevelMode::Flight6DoF);
    CHECK(dst.dm_seed == 123456789ULL);
    CHECK(dst.fullscreen == true);
    CHECK(dst.third_person == true);
    CHECK(dst.hdr_mode == HdrMode::Hdr10);
    CHECK(dst.hdr_peak_nits == 1400);
    CHECK(dst.dof6_horizon_assist == HorizonAssist::Strong);
    CHECK(dst.spatial_mode == SpatialAudioMode::OpenHrtfHeadphones);
    CHECK(dst.bleep_style == BleepStyle::SleighBell);
    CHECK(dst.udp_port == 27125);
    CHECK(dst.high_score == 42500u);
    std::remove(tmp_path);

    // Verify locked default options.
    Config def{};
    CHECK(def.dm_mode == DeathmatchMode::TimedJoyTag);
    CHECK(def.dm_max_players == 16);
    CHECK(def.bleep_style == BleepStyle::Classic1kHz);
    CHECK(def.udp_port == 27125);
}

void test_level_determinism_and_separation() {
    using namespace cd;

    LevelData fps1{}, fps2{}, dof1{}, dof2{};
    generate_level(LevelMode::OnFootFPS, 20261225ULL, fps1);
    generate_level(LevelMode::OnFootFPS, 20261225ULL, fps2);
    generate_level(LevelMode::Flight6DoF, 20261225ULL, dof1);
    generate_level(LevelMode::Flight6DoF, 20261225ULL, dof2);

    // Identical seeds produce bit-exact checksums and geometry.
    CHECK(fps1.level_checksum == fps2.level_checksum);
    CHECK(fps1.colliders.size() == fps2.colliders.size());
    CHECK(dof1.level_checksum == dof2.level_checksum);
    CHECK(dof1.colliders.size() == dof2.colliders.size());

    // Strict mode separation: FPS and 6DoF levels are completely distinct.
    CHECK(fps1.level_checksum != dof1.level_checksum);
    CHECK(fps1.mode == LevelMode::OnFootFPS && !fps1.has_map_piece);
    CHECK(dof1.mode == LevelMode::Flight6DoF && dof1.has_map_piece);
    CHECK(!fps1.vertices.empty() && !fps1.indices.empty());
    CHECK(!dof1.vertices.empty() && !dof1.indices.empty());
}

void test_fps_movement_and_collision() {
    using namespace cd;

    GameWorld w{};
    Config cfg{};
    w.load_level(LevelMode::OnFootFPS, 20261225ULL);

    // Settle onto the snowy floor.
    UnifiedInput idle{};
    for (int i = 0; i < 60; ++i) w.step(idle, cfg);
    CHECK(w.fps.grounded);
    CHECK(w.fps.pos.y >= w.fps.radius - 0.02f);

    // Sprint forward straight up the central pavilion stairs at Doom speed!
    UnifiedInput run{};
    run.move_fwd     = 1.0f;
    run.sprint_boost = true;
    f32 start_z = w.fps.pos.z;
    f32 peak_y  = w.fps.pos.y;
    for (int i = 0; i < 65; ++i) {
        w.step(run, cfg);
        if (w.fps.pos.y > peak_y) peak_y = w.fps.pos.y;
    }
    CHECK(w.fps.pos.z < start_z - 12.0f);  // Full Doom-speed sprint progress!
    CHECK(w.current_speed() > 13.0f);      // Reaches crisp high sprint velocity!
    CHECK(peak_y > 1.8f);                  // Smooth automatic stair climb onto central pavilion!

    // Settle onto ground/pavilion, then verify crisp jump impulse.
    for (int i = 0; i < 45; ++i) w.step(idle, cfg);
    CHECK(w.fps.grounded);
    UnifiedInput jmp{};
    jmp.jump = true;
    f32 y_before = w.fps.pos.y;
    w.step(jmp, cfg);
    for (int i = 0; i < 12; ++i) w.step(idle, cfg);
    CHECK(w.fps.pos.y > y_before + 0.5f);

    // Sprint straight into perimeter wall -> must never clip outside [-32, 32].
    UnifiedInput wall_push{};
    wall_push.move_right   = 1.0f;
    wall_push.sprint_boost = true;
    for (int i = 0; i < 300; ++i) w.step(wall_push, cfg);
    CHECK(w.fps.pos.x <= 32.0f - w.fps.radius + 0.02f);
}

void test_6dof_full_360_loop_no_gimbal_lock() {
    using namespace cd;

    GameWorld w{};
    Config cfg{};
    cfg.dof6_horizon_assist = HorizonAssist::Off;
    w.load_level(LevelMode::Flight6DoF, 20261225ULL);

    // Execute a full 360-degree vertical pitch loop (60 ticks * 6 deg = 360 deg).
    UnifiedInput loop_in{};
    loop_in.look_dy = -6.0f * kDeg2Rad;  // Pitch upward continuously
    Vec3 start_fwd  = w.dof6.rot.forward();
    bool passed_straight_up = false;
    bool passed_inverted    = false;
    for (int i = 0; i < 60; ++i) {
        w.step(loop_in, cfg);
        Vec3 fwd = w.dof6.rot.forward();
        Vec3 up  = w.dof6.rot.up();
        if (fwd.y > 0.95f) passed_straight_up = true;
        if (up.y < -0.95f) passed_inverted    = true;
    }
    Vec3 end_fwd = w.dof6.rot.forward();
    CHECK(passed_straight_up);
    CHECK(passed_inverted);
    CHECK(dot(start_fwd, end_fwd) > 0.999f);  // Returned seamlessly with zero gimbal lock!

    // Test 6-axis flight + roll banking + enclosed 6DoF sky mega-map visible boundary safety (hx=180, hy=70, hz=280).
    UnifiedInput fly{};
    fly.move_fwd     = 1.0f;
    fly.move_up      = 0.5f;
    fly.roll_input   = 1.0f;
    fly.sprint_boost = true;
    for (int i = 0; i < 600; ++i) w.step(fly, cfg);
    CHECK(std::fabs(w.dof6.pos.x) <= 180.0f);
    CHECK(std::fabs(w.dof6.pos.y) <= 70.0f);
    CHECK(std::fabs(w.dof6.pos.z) <= 280.0f);
}

void test_friendship_conversion_and_rare_bleep() {
    using namespace cd;

    GameWorld w{};
    Config cfg{};
    w.load_level(LevelMode::OnFootFPS, 20261225ULL);
    CHECK(w.allies_count() == 0);

    // Aim directly at target 0 and fire Friendship Pulses until it becomes a bouncing golden Ally!
    Vec3 to_t0 = normalize_or(w.targets[0].pos - w.fps.eye_position());
    w.fps.yaw   = std::atan2(-to_t0.x, -to_t0.z);
    w.fps.pitch = std::asin(clamp_val(to_t0.y, -0.99f, 0.99f));

    // Place target clearly unobstructed in front of camera to deterministically verify hit & ally flip.
    w.targets[0].base_pos    = w.fps.eye_position() + w.fps.camera_rotation().forward() * 6.0f;
    w.targets[0].pos         = w.targets[0].base_pos;
    w.targets[0].patrol_amp  = 0.0f;

    UnifiedInput fire{};
    fire.fire_pulse = true;
    for (int i = 0; i < 45; ++i) {
        w.step(fire, cfg);
    }
    CHECK(w.targets[0].is_ally);
    CHECK(w.allies_count() == 1);

    // Converted allies must stop shooting and their in-flight hostile shots must clear cleanly.
    {
        GameWorld aw{};
        aw.load_level_index(1u, 20261225ULL);
        aw.targets.resize(2u);
        aw.targets[0].kind            = CastKind::GigglyElf;
        aw.targets[0].is_ally         = true;
        aw.targets[0].ai_state        = EnemyAiState::AllyFollow;
        aw.targets[0].patrol_amp      = 4.0f;
        aw.targets[0].attack_cooldown = 0.0f;
        aw.targets[0].pos             = aw.fps.pos + Vec3{2.0f, 0.0f, -6.0f};
        aw.targets[0].base_pos        = aw.targets[0].pos;
        aw.targets[1].kind            = CastKind::CandyCane;
        aw.targets[1].is_ally         = false;
        aw.targets[1].patrol_amp      = 0.0f;  // Stationary unconverted foe within 10m of the ally.
        aw.targets[1].joy             = 0.0f;
        aw.targets[1].pos             = aw.targets[0].pos + Vec3{0.0f, 0.0f, -10.0f};
        aw.targets[1].base_pos        = aw.targets[1].pos;
        aw.projectiles.clear();
        // Inject a hostile shot still in flight from the newly converted ally aimed straight at the player.
        aw.projectiles.push_back({ProjectileKind::Snowball, aw.fps.eye_position() + Vec3{0.0f, 0.0f, -0.4f},
                                  {0.0f, 0.0f, 18.0f}, 0.30f, 15.0f, 2.0f, 0, CastKind::GigglyElf, false});
        const f32 crumbs_before = aw.crumb_meter;
        UnifiedInput idle{};
        for (int i = 0; i < 300; ++i) aw.step(idle, cfg);
        CHECK(aw.projectiles.empty());
        CHECK(aw.crumb_meter == crumbs_before);
        CHECK(aw.targets[1].joy == 0.0f && !aw.targets[1].is_ally);
    }

    // Verify rare discreet "F—(BLEEEP!)" triggers once on double-nibble in same spot, never spammed!
    CHECK(!w.record_nibble(7, 15.0f));  // First nibble: polite!
    CHECK(w.record_nibble(7, 15.0f));   // Second nibble <2s from same attacker -> "F—(BLEEEP!)"!
    CHECK(!w.record_nibble(7, 15.0f));  // Rate-limited: max once per level!
    CHECK(w.bleep_trigger_count == 1);

    // M1.20 checks: L1 starts with Flute ONLY, progressive unlock gates locked slots, and all 5 weapons work once unlocked!
    CHECK(w.has_weapon(WeaponSlot::ChristmasFlute));
    CHECK(!w.has_weapon(WeaponSlot::WhippedCreamLauncher));
    UnifiedInput sel{};
    sel.select_weapon = 4;  // Locked on L1!
    w.step(sel, cfg);
    CHECK(w.active_weapon == WeaponSlot::ChristmasFlute);
    w.weapons_owned_mask = 0x1Fu;  // Unlock full 5-weapon arsenal
    w.step(sel, cfg);
    CHECK(w.active_weapon == WeaponSlot::WhippedCreamLauncher);

    std::vector<PbrVertex> dv;
    std::vector<u32> di;
    w.build_dynamic_mesh(w.curr_cam_pos, w.curr_cam_rot, dv, di);
    CHECK(dv.size() > 500 && di.size() > 1000);  // Sculpted Toy-Story cast + weapon viewmodel!

    SceneUniforms u{};
    w.fill_scene_uniforms(cfg, w.curr_cam_pos, w.curr_cam_rot, 16.0f / 9.0f, false, 2, u);
    CHECK(u.counts[0] >= 8);   // Live warm fairy lights + golden ally lights populated!
    CHECK(u.counts[1] >= 4);   // SDF RT occluder boxes populated!
}

void test_multithreaded_procedural_atlas() {
    using namespace cd;

    ProceduralAtlas a1{}, a2{};
    bake_christmas_texture_atlas(a1);
    bake_christmas_texture_atlas(a2);

    const std::size_t expected = static_cast<std::size_t>(ProceduralAtlas::kWidth) * ProceduralAtlas::kHeight * 4u;
    CHECK(a1.albedo_sparkle.size() == expected);
    CHECK(a1.normal_rough.size() == expected);
    // Multi-threaded baking must be 100% bit-exact deterministic across runs!
    CHECK(std::memcmp(a1.albedo_sparkle.data(), a2.albedo_sparkle.data(), expected) == 0);
    CHECK(std::memcmp(a1.normal_rough.data(), a2.normal_rough.data(), expected) == 0);
}

void test_dashboard_config_menu_and_treat_jar() {
    using namespace cd;

    // 1. Verify Skill-Level Variable Ultimate Christmas Treat Jar Invincibility durations!
    CHECK(std::fabs(treat_jar_invincibility_sec(DifficultyLevel::CozyCocoa) - 20.0f) < 0.01f);
    CHECK(std::fabs(treat_jar_invincibility_sec(DifficultyLevel::FestiveBaker) - 15.0f) < 0.01f);
    CHECK(std::fabs(treat_jar_invincibility_sec(DifficultyLevel::BlizzardBlitz) - 10.0f) < 0.01f);
    CHECK(std::fabs(treat_jar_invincibility_sec(DifficultyLevel::SantasOven) - 6.0f) < 0.01f);

    // 2. Verify Treat Jar stashes into the Duke-3D Utility Belt, then activates on-demand for skill-scaled Invincibility!
    GameWorld w{};
    Config cfg{};
    cfg.difficulty = DifficultyLevel::BlizzardBlitz;  // Hard -> 10.0s Treat Jar!
    w.load_level(LevelMode::OnFootFPS, 20261225ULL);
    CHECK(w.pickups.size() >= 7);
    CHECK(w.pickups[0].kind == PickupKind::UltimateTreatJar);
    w.fps.pos = w.pickups[0].base_pos;
    UnifiedInput idle{};
    w.step(idle, cfg);
    CHECK(!w.pickups[0].active);
    CHECK(w.belt_treat_jar == 1u && w.belt_selected == BeltSlot::TreatJar && w.invincible_timer <= 0.01f);
    // Activate stashed Treat Jar on demand ('F' / Gamepad D-Pad Down)!
    UnifiedInput use_belt{};
    use_belt.belt_use = true;
    w.step(use_belt, cfg);
    CHECK(w.belt_treat_jar == 0u);
    CHECK(w.invincible_timer >= 9.9f && w.invincible_timer <= 10.01f);
    // While invincible, nibbles deal 0 crumb loss!
    CHECK(!w.record_nibble(1, 50.0f));
    CHECK(w.crumb_meter > 99.5f);

    // 3. Verify Interactive Config Menu: Difficulty, Controls, Sound (Mono/Stereo/Spherical/HRTF), Video (5120x1440), Quality!
    UiState ui{};
    MenuEvents open_ev{}; open_ev.toggle_menu = true;
    ui.handle_menu(open_ev, cfg, 0.016f);
    CHECK(ui.menu_open);

    // Navigate to Advanced Options -> test Resolution Preset 5120x1440 + Graphics Quality!
    cfg.res_preset = ResolutionPreset::Ultrawide21x9;
    resolution_preset_dims(cfg.res_preset, cfg.window_width, cfg.window_height);
    CHECK(cfg.window_width == 5120u && cfg.window_height == 1440u);

    std::vector<UiVertex> ui_verts;
    build_hud_and_menu_ui(w, cfg, ui, 16.0f / 9.0f, 120.0f, "HDR-EDR", ui_verts);
    CHECK(ui_verts.size() > 2000 && (ui_verts.size() % 3 == 0));

    // 4. Verify all 10 distinct 5-10 min procedural mega-maps (L1..L10), 3 Secrets each & bit-exact determinism!
    u32 prev_checksums[10] = {};
    for (u32 lv = 1u; lv <= 10u; ++lv) {
        LevelData a{}, b{};
        generate_level_by_index(lv, 20261225ULL, a);
        generate_level_by_index(lv, 20261225ULL, b);
        CHECK(a.level_checksum == b.level_checksum);
        CHECK(a.level_index == lv);
        CHECK(a.secrets.size() >= 5u);
        CHECK(a.special_props.size() == (a.mode == LevelMode::Flight6DoF ? 5u : 6u));  // M4/M10: 1 hidden Elf DJ Club + 3 rotating Mode Props + Pinata Star Switch(es)!
        CHECK(a.targets.size() >= 36u);
        CHECK(a.vertices.size() > 2000u);
        prev_checksums[lv - 1u] = a.level_checksum;
        for (u32 p = 0; p + 1u < lv; ++p) {
            CHECK(prev_checksums[p] != a.level_checksum);  // Every single level L1-L10 is distinct!
        }
    }

    // 5. Verify M4 Rebalanced Interactive World Situations (8-Bit 11s, Low-Crumb CRT TV, Short Trip 8.5s, Earned Club Disco 14s, Blizzard Snow 12s!)
    GameWorld fxw{};
    fxw.load_level_index(1u, 20261225ULL);
    CHECK(fxw.level.special_props.size() == 6u);
    auto find_sp = [&](SpecialPropKind k) -> Vec3 {
        for (const auto& sp : fxw.level.special_props) if (sp.kind == k) return sp.pos;
        return {};
    };
    // Touch #1: Retro 8-Bit Gift -> "8-BIT MODE ACTIVATED! (11S)"
    fxw.fps.pos = find_sp(SpecialPropKind::Retro8BitGift) + Vec3{0.0f, 1.0f, 0.0f};
    fxw.step(idle, cfg);
    CHECK(fxw.fx_8bit_timer > 10.0f && fxw.fx_8bit_timer <= 11.1f);
    // Touch #2: Blizzard Snow Crystal -> "BLIZZARD WHITEOUT SNOWSTORM! (12S)"
    fxw.fps.pos = find_sp(SpecialPropKind::BlizzardCrystal) + Vec3{0.0f, 1.0f, 0.0f};
    fxw.step(idle, cfg);
    CHECK(fxw.fx_snow_timer > 11.0f && fxw.fx_snow_timer <= 12.1f);
    // Touch #3: Hidden Elf DJ Club -> Lowers 3D Mirror Disco Ball smoothly (14s)!
    fxw.fps.pos = find_sp(SpecialPropKind::ElfDjBooth) + Vec3{0.0f, 1.0f, 0.0f};
    f32 top_y = fxw.disco_anchor_pos.y;
    for (int i = 0; i < 60; ++i) fxw.step(idle, cfg);
    CHECK(fxw.fx_disco_timer > 12.5f && fxw.fx_disco_timer <= 14.1f);
    CHECK(fxw.disco_drop_t > 0.5f);
    CHECK(fxw.disco_ball_pos.y < top_y - 3.5f);
    // Situation #2: Low Crumb Energy (<= 25%) automatically enables Old-School CRT Television!
    fxw.crumb_meter = 18.0f;
    fxw.toggle_special_fx(3u);  // Also test punchy 8.5s Hallucination Sugar Rush!
    fxw.step(idle, cfg);
    CHECK(fxw.fx_halluc_timer > 7.5f && fxw.fx_halluc_timer <= 8.6f);
    CHECK(fxw.current_crt_intensity() > 0.5f);
    SceneUniforms fxu{};
    fxw.fill_scene_uniforms(cfg, fxw.curr_cam_pos, fxw.curr_cam_rot, 16.0f / 9.0f, false, 2, fxu);
    CHECK(fxu.fx_weights.x > 0.9f && fxu.fx_weights.y > 0.5f && fxu.fx_weights.z > 0.9f && fxu.fx_weights.w > 0.5f);

    // 6. Verify M1.11 Fixes: Solid Prop Colliders, Smooth Gouraud Characters, Locked Key Doors & Doom Automap!
    CHECK(fxw.level.colliders.size() >= 100u);  // Houses, igloos, trees, presents, lamps & maze walls are ALL solid!
    // Sprint straight into the L1 SW Gingerbread House at (-20.5, 0, 15.0) -> MUST stop outside the house!
    fxw.fps.reset({-12.0f, 1.2f, 15.0f}, 0.0f);
    UnifiedInput push_house{};
    push_house.move_right   = -1.0f;
    push_house.sprint_boost = true;
    for (int i = 0; i < 120; ++i) fxw.step(push_house, cfg);
    CHECK(fxw.fps.pos.x > -18.5f);  // Physically blocked by solid gingerbread house collider!

    // Smooth Toy-Story Gouraud characters emit rough_hint < -0.5f (zero texture swimming on faces!).
    std::vector<PbrVertex> cv;
    std::vector<u32> ci;
    sculpt_character(cv, ci, CastKind::GigglyElf, {0, 1, 0}, 0.0f, 0.0f, 0.0f, false);
    bool has_gouraud_v = false;
    for (const auto& vert : cv) if (vert.rough_hint < -0.5f) has_gouraud_v = true;
    CHECK(has_gouraud_v);

    // Verify 2-3 Locked Holiday Key Doors + Sealed Exit Sanctum Door & physical unlock + Automap rendering!
    GameWorld kw{};
    kw.load_level_index(6u, 20261225ULL);
    CHECK(kw.level.keys.size() == 3u && kw.level.locked_doors.size() >= 3u);
    std::size_t col_before = kw.active_colliders.size();
    // Approach Red Door WITHOUT Red Key -> stays locked!
    kw.fps.reset({42.0f, 1.2f, 0.0f}, 0.0f);
    kw.step(idle, cfg);
    CHECK(!kw.door_unlocked[0]);
    // Grab Peppermint Red Key in the -3.6m sunken cellar -> approach Red Door -> slides open & clears collider!
    kw.fps.reset(kw.level.keys[0].pos, 0.0f);
    kw.step(idle, cfg);
    CHECK(kw.has_key(KeyColor::PeppermintRed));
    kw.fps.reset({42.0f, 1.2f, 0.0f}, 0.0f);
    for (int i = 0; i < 90; ++i) kw.step(idle, cfg);
    CHECK(kw.door_unlocked[0] && kw.door_open_t[0] >= 0.95f);
    CHECK(kw.active_colliders.size() == col_before - 1u);
    UiState ui_closed{};
    std::vector<UiVertex> hud_verts, am_verts;
    kw.automap_open = false;
    build_hud_and_menu_ui(kw, cfg, ui_closed, 16.0f / 9.0f, 120.0f, "HDR-EDR", hud_verts);
    kw.automap_open = true;
    build_hud_and_menu_ui(kw, cfg, ui_closed, 16.0f / 9.0f, 120.0f, "HDR-EDR", am_verts);
    CHECK(am_verts.size() > hud_verts.size() + 100u);

    // 7. Verify M1.12 Enemy Gameplay AI, Overhead 3D Life Meters, Reindeer, L2 Pterodactyl & L10 3-Phase Santa Boss!
    GameWorld l2w{}, l10w{};
    l2w.load_level_index(2u, 20261225ULL);
    CHECK(l2w.active_boss() != nullptr && l2w.active_boss()->kind == CastKind::Pterodactyl);

    l10w.load_level_index(10u, 20261225ULL);
    CHECK(l10w.active_boss() != nullptr && l10w.active_boss()->kind == CastKind::SantaBoss);
    // Find Santa & verify 3-Phase Boss progression + Top-Screen Boss Bar!
    std::size_t santa_i = l10w.targets.size() - 1u;
    CHECK(l10w.targets[santa_i].kind == CastKind::SantaBoss && l10w.targets[santa_i].boss_phase == 1u);
    l10w.targets[santa_i].pos = l10w.fps.eye_position() + l10w.fps.camera_rotation().forward() * 8.0f;
    l10w.targets[santa_i].patrol_amp = 0.0f;
    UnifiedInput bfg{};
    bfg.select_weapon = 4;  // Slot 5: Whipped Cream Launcher (BFG!)
    bfg.fire_pulse    = true;
    l10w.ammo_cream   = 12;
    for (int i = 0; i < 240; ++i) l10w.step(bfg, cfg);
    CHECK(l10w.targets[santa_i].boss_phase == 3u && l10w.targets[santa_i].is_ally);
    CHECK(l10w.active_boss() == nullptr);  // Santa befriended -> Christmas is saved!

    // Verify Reindeer & Overhead 3D Life Meter geometry!
    std::vector<PbrVertex> rv;
    std::vector<u32> ri;
    sculpt_character(rv, ri, CastKind::Reindeer, {0, 1, 0}, 0.0f, 1.0f, 0.35f, false, EnemyAiState::Charge, 0.5f);
    CHECK(rv.size() > 200u);
    // Verify Giggly Elf fires dodgeable Snowball projectile when in sight!
    GameWorld aiw{};
    aiw.load_level_index(1u, 20261225ULL);
    aiw.targets.clear();
    TargetEntity elf{};
    elf.kind = CastKind::GigglyElf;
    elf.base_pos = {0.0f, 1.05f, 12.0f};
    elf.pos = elf.base_pos;
    elf.patrol_amp = 2.0f;
    elf.attack_cooldown = 0.1f;
    elf.max_joy = 60.0f;
    aiw.targets.push_back(elf);
    aiw.fps.reset({0.0f, 1.3f, 22.0f}, 0.0f);
    bool saw_proj = false;
    for (int i = 0; i < 160; ++i) {
        aiw.step(idle, cfg);
        if (!aiw.projectiles.empty()) saw_proj = true;
    }
    CHECK(saw_proj);

    // 8. Verify M1.13 Demoscene Turbo Optimizations: Frustum Cull, Distance LOD, .kkrieger Contact AO & LZ4 Unpacker!
    {
        // 8A: Distance LOD cuts distant dynamic character triangle count dramatically!
        std::vector<PbrVertex> hi_v, lo_v;
        std::vector<u32> hi_i, lo_i;
        sculpt_character(hi_v, hi_i, CastKind::PolarBear, {0, 1, 0}, 0.0f, 0.0f, 0.2f, false);
        {
            ScopedMeshLod coarse(true);
            sculpt_character(lo_v, lo_i, CastKind::PolarBear, {0, 1, 0}, 0.0f, 0.0f, 0.2f, false);
        }
        CHECK(lo_i.size() > 0 && lo_i.size() * 2u < hi_i.size());  // >2x fewer distant triangles!

        // 8B: Camera-Cone Frustum Culling skips targets behind the camera!
        GameWorld cw{};
        cw.load_level_index(1u, 20261225ULL);
        cw.targets.clear();
        cw.pickups.clear();
        cw.level.special_props.clear();
        TargetEntity bear{};
        bear.kind = CastKind::PolarBear;
        bear.base_pos = {0.0f, 1.0f, -18.0f};
        bear.pos = bear.base_pos;
        bear.radius = 1.1f;
        bear.max_joy = 100.0f;
        cw.targets.push_back(bear);
        std::vector<PbrVertex> front_v, back_v;
        std::vector<u32> front_i, back_i;
        cw.build_dynamic_mesh({0.0f, 1.5f, 0.0f}, Quat::identity(), front_v, front_i);                         // Looking -Z (at bear)
        cw.build_dynamic_mesh({0.0f, 1.5f, 0.0f}, Quat::from_yaw_pitch(kPi, 0.0f), back_v, back_i);            // Looking +Z (away)
        CHECK(front_i.size() > back_i.size() + 300u);  // Bear drawn in front, culled behind!

        // 8C: .kkrieger Baked Vertex Contact AO creates subtle darkening at wall/ground contact (0.00 ms GPU cost!).
        bool saw_ao_dark = false, saw_ao_lit = false;
        for (const auto& vert : cw.level.vertices) {
            if (vert.emissive > 0.25f) continue;
            if (vert.mat_id == static_cast<f32>(MAT_POWDER_SNOW) && std::fabs(vert.ny) > 0.8f) {
                if (vert.r < 0.84f) saw_ao_dark = true;
                if (vert.r > 0.89f) saw_ao_lit  = true;
            }
        }
        CHECK(saw_ao_dark && saw_ao_lit);

        // 8D: Zero-dep LZ4 block unpacker handles literals, back-references, overlapping RLE & corrupt input checks!
        // Hand-encoded LZ4 stream: "ABCD" + match(off=4, len=8 -> "ABCDABCD") + literal("!") = "ABCDABCDABCD!" (13 bytes)
        const u8 packed_demo[] = {0x44u, 'A', 'B', 'C', 'D', 0x04u, 0x00u, 0x10u, '!'};
        u8 unpacked[16] = {};
        CHECK(lz4_unpack(packed_demo, sizeof(packed_demo), unpacked, 13u));
        CHECK(std::memcmp(unpacked, "ABCDABCDABCD!", 13u) == 0);
        // Bounds safety: truncated or bad-offset stream MUST fail cleanly without crash!
        const u8 bad_off[] = {0x10u, 'X', 0x05u, 0x00u};
        CHECK(!lz4_unpack(bad_off, sizeof(bad_off), unpacked, 10u));
    }

    // 9. Verify M1.14 FPS Crouch (Ctrl/C) behind 1.2m Snowball Forts + Lush 6DoF Wonderland & Pterodactyl Wings!
    {
        GameWorld crw{};
        crw.load_level_index(1u, 20261225ULL);
        for (int i = 0; i < 40; ++i) crw.step(idle, cfg);
        f32 stand_eye_y = crw.fps.eye_position().y;
        CHECK(stand_eye_y > 1.45f);  // Standing eye ~1.53m sees cleanly OVER 1.20m Snowball Forts!

        UnifiedInput crouch_in{};
        crouch_in.crouch = true;
        for (int i = 0; i < 40; ++i) crw.step(crouch_in, cfg);
        f32 crouch_eye_y = crw.fps.eye_position().y;
        CHECK(crw.fps.crouching && crw.fps.crouch_t > 0.90f);
        CHECK(crouch_eye_y < 0.95f && (stand_eye_y - crouch_eye_y) > 0.55f);  // Tucked safely behind 1.20m cover!

        // Release crouch in open air -> smoothly stands back up!
        for (int i = 0; i < 40; ++i) crw.step(idle, cfg);
        CHECK(!crw.fps.crouching && crw.fps.eye_position().y > 1.45f);

        // Verify Lush *Descent* 3D Voxel Tunnel 6DoF Caverns (Wreath Portals, Shaft Rings, Icicle Chandeliers & Pterodactyl Wings!)
        GameWorld fw{};
        fw.load_level_index(3u, 20261225ULL);
        CHECK(fw.level.vertices.size() > 15000u);
        std::vector<PbrVertex> fv;
        std::vector<u32> fi;
        fw.targets.clear();
        fw.pickups.clear();
        fw.level.special_props.clear();
        fw.build_dynamic_mesh(fw.curr_cam_pos, fw.curr_cam_rot, fv, fi);
        CHECK(fv.size() > 400u);  // Weapon viewmodel + flapping Pterodactyl Mount cockpit wings!

        // 10. Verify M1.15 Instant 'V' 1st <-> 3rd Person Camera Toggle (FPS Gingerbread Hero, 6DoF Pterodactyl Rider, Spring-Arm Wall Clamp & Aim Convergence!)
        GameWorld tpw{};
        tpw.load_level_index(1u, 20261225ULL);
        tpw.set_third_person(true, true);
        for (int i = 0; i < 45; ++i) tpw.step(idle, cfg);
        Vec3 vp_open = tpw.interpolated_view_pos(1.0f);
        CHECK(length(vp_open - tpw.curr_cam_pos) > 2.5f);  // Smoothly trailed behind right shoulder!

        // Spring-Arm Wall Collision: back up right against South wall -> camera clamps forward & NEVER clips behind wall!
        tpw.fps.reset({0.0f, 0.55f, 30.8f}, 0.0f);  // Wall at z=32.0 directly behind camera (+Z)!
        tpw.step(idle, cfg);
        Vec3 vp_wall = tpw.interpolated_view_pos(1.0f);
        CHECK(vp_wall.z < 31.85f);  // Clamped safely inside the room!

        // 3rd-Person FPS renders the playable sculpted Gingerbread Man hero!
        std::vector<PbrVertex> hero_v;
        std::vector<u32> hero_i;
        tpw.targets.clear();
        tpw.pickups.clear();
        tpw.level.special_props.clear();
        tpw.build_dynamic_mesh(vp_wall, tpw.curr_cam_rot, hero_v, hero_i, 1.0f);
        CHECK(hero_v.size() > 500u);  // Sculpted Gingerbread Man + held weapon + crosshair!

        // 3rd-Person 6DoF Chase Camera pulls behind full Pterodactyl Rider!
        fw.set_third_person(true, true);
        for (int i = 0; i < 45; ++i) fw.step(idle, cfg);
        Vec3 vp_6dof = fw.interpolated_view_pos(1.0f);
        CHECK(length(vp_6dof - fw.curr_cam_pos) > 6.5f);
        std::vector<PbrVertex> rider_v;
        std::vector<u32> rider_i;
        fw.build_dynamic_mesh(vp_6dof, fw.curr_cam_rot, rider_v, rider_i, 1.0f);
        CHECK(rider_v.size() > 500u);  // Full 6m Pterodactyl + Gingerbread Rider!
    }

    // 11. Verify M1.16 Enterable Sniper Houses, Hollow Igloos, Connecting Tunnels & Findable Bubble-Blower Jetpack!
    {
        GameWorld jw{};
        jw.load_level_index(1u, 20261225ULL);
        jw.targets.clear();

        // 11A: Jetpack is OPTIONAL FINDABLE EQUIPMENT — holding J before finding it MUST NOT lift off!
        CHECK(!jw.has_jetpack);
        jw.fps.reset({0.0f, 0.6f, 22.0f}, 0.0f);
        UnifiedInput try_jet{};
        try_jet.jetpack = true;
        for (int i = 0; i < 45; ++i) jw.step(try_jet, cfg);
        CHECK(!jw.fps.jetpack_active && jw.fps.pos.y < 1.2f && jw.bubbles.empty());

        // 11B: Walk straight INSIDE the Enterable NW Sniper House (-21.5, -18.0) via its open East doorway & find the Jetpack!
        jw.fps.reset({-15.5f, 0.6f, -18.0f}, 0.0f);
        UnifiedInput walk_west{};
        walk_west.move_right = -1.0f;
        for (int i = 0; i < 70; ++i) jw.step(walk_west, cfg);
        CHECK(jw.fps.pos.x < -19.5f);  // Walked smoothly inside the hollow Gingerbread House!
        CHECK(jw.has_jetpack && jw.fps.jetpack_fuel >= 0.95f);  // Found optional Bubble-Blower Jetpack indoors!

        // 11C: Walk South through the Double-Decker Connecting Tunnel straight into the West Hollow Igloo Den (-21.5, -1.5)!
        jw.fps.reset({-21.5f, 0.6f, -16.0f}, 0.0f);
        UnifiedInput walk_south{};
        walk_south.move_fwd = -1.0f;
        for (int i = 0; i < 120; ++i) jw.step(walk_south, cfg);
        CHECK(jw.fps.pos.z > -4.0f);  // Passed cleanly through the glowing connecting tunnel into the Igloo!

        // 11D: Sniper Rooftop (+4.80m) is solid & walkable!
        jw.fps.reset({-21.5f, 5.8f, -18.0f}, 0.0f);
        for (int i = 0; i < 45; ++i) jw.step(idle, cfg);
        CHECK(jw.fps.grounded && jw.fps.pos.y > 5.0f && jw.fps.pos.y < 5.7f);

        // 11E: Fire the Bubble-Blower Jetpack in open courtyard sky outside the NW Sniper House! Soars above +4.8m rooftops!
        jw.fps.reset({-10.0f, 0.6f, -18.0f}, 0.0f);
        f32 peak_jet_y = 0.0f;
        std::size_t max_bubbles = 0;
        for (int i = 0; i < 75; ++i) {
            jw.step(try_jet, cfg);
            if (jw.fps.pos.y > peak_jet_y) peak_jet_y = jw.fps.pos.y;
            if (jw.bubbles.size() > max_bubbles) max_bubbles = jw.bubbles.size();
        }
        CHECK(peak_jet_y > 5.0f);          // Clears +4.8m Sniper Rooftops cleanly!
        CHECK(jw.fps.jetpack_fuel < 0.85f);
        CHECK(max_bubbles >= 10u);         // Cascading stream of 3D colorful bubbles!

        // Wait for bubbles to float & pop -> triggers M3 Audio bubble_pop_events hook & recharges fuel on snow!
        f32 fuel_low = jw.fps.jetpack_fuel;
        for (int i = 0; i < 140; ++i) jw.step(idle, cfg);
        CHECK(jw.bubble_pop_events > 0u);
        CHECK(jw.fps.grounded && jw.fps.jetpack_fuel > fuel_low + 0.15f);

        // 11F: 3rd-Person Hero mesh straps the sculpted Bubble-Blower Jetpack visibly onto his back ONLY when found!
        std::vector<PbrVertex> v_nojet, v_jet;
        std::vector<u32> i_nojet, i_jet;
        sculpt_gingerbread_hero(v_nojet, i_nojet, {0, 0, 0}, 0, 0, 0, 0, 0, WeaponSlot::CandyThrower, 0, 1.0f, false, false, false);
        sculpt_gingerbread_hero(v_jet,   i_jet,   {0, 0, 0}, 0, 0, 0, 0, 0, WeaponSlot::CandyThrower, 0, 1.0f, false, true,  true);
        CHECK(v_jet.size() > v_nojet.size() + 100u);
    }

    // 12. Verify M1.17 Anti-Horde Squad Cap, Rich 6DoF Canyon Floor/Walls, Briefing, Cartoon Ending & 8-Bit Chiptune Audio!
    {
        // 12A: Anti-Horde Squad Aggro Cap keeps open courtyards fair (at most 3 simultaneous attackers on FestiveBaker!)
        GameWorld sqw{};
        Config sqcfg{};
        sqcfg.difficulty = DifficultyLevel::FestiveBaker;
        sqw.load_level_index(1u, 20261225ULL);
        sqw.targets.clear();
        sqw.fps.reset({0.0f, 1.0f, 22.0f}, 0.0f);
        for (int k = 0; k < 8; ++k) {
            TargetEntity c{};
            c.kind = CastKind::CandyCane;
            c.base_pos = {-7.0f + static_cast<f32>(k) * 2.0f, 1.0f, 10.0f};
            c.pos = c.base_pos;
            c.patrol_axis = {1.0f, 0.0f, 0.0f};
            c.patrol_amp  = 2.0f;
            c.max_joy     = 55.0f;
            sqw.targets.push_back(c);
        }
        for (int i = 0; i < 80; ++i) sqw.step(idle, sqcfg);  // >1.1s so squad aggro engages!
        u32 chasing = 0;
        for (const auto& t : sqw.targets) if (t.ai_state == EnemyAiState::Chase) ++chasing;
        CHECK(chasing >= 1u && chasing <= 5u);  // Capped cleanly at 5 attackers on FestiveBaker (never an 8-enemy dogpile)!

        // 12B: Befriending Santa Claus in L10 triggers campaign_victory -> auto-plays Cartoon Ending!
        CHECK(l10w.campaign_victory);

        // 12C: Rich *Descent* 3D Tunnel Network Caverns (Vertical Elevator Shafts, Wreath Portals, Orientation Rails & Chandeliers!)
        LevelData l3_rich{};
        generate_level_by_index(3u, 20261225ULL, l3_rich);
        CHECK(l3_rich.vertices.size() > 15000u && l3_rich.colliders.size() >= 35u);

        // 12D: Old-School Pre-Level Gingerbread Briefing & 5-Scene Limited-Motion Cartoon Ending UI!
        UiState cut_ui{};
        cut_ui.start_level_briefing(1u);
        CHECK(cut_ui.cutscene == CutsceneMode::LevelBriefing);
        MenuEvents noop{};
        CHECK(cut_ui.step_cutscene(noop, 1.5f));
        std::vector<UiVertex> bv, ev_s[5];
        build_hud_and_menu_ui(sqw, sqcfg, cut_ui, 16.0f / 9.0f, 120.0f, "HDR-EDR", bv);
        CHECK(bv.size() > 3000u && (bv.size() % 3 == 0));
        MenuEvents click{}; click.mouse_click = true;
        CHECK(!cut_ui.step_cutscene(click, 0.016f));
        CHECK(cut_ui.cutscene == CutsceneMode::None);

        // Step through ALL 5 scenes of the Limited-Motion Cartoon Ending!
        cut_ui.start_cartoon_ending();
        const f32 scene_ts[5] = {1.0f, 7.0f, 14.0f, 20.0f, 26.0f};
        for (int s = 0; s < 5; ++s) {
            cut_ui.cutscene_time = scene_ts[s];
            build_hud_and_menu_ui(sqw, sqcfg, cut_ui, 16.0f / 9.0f, 120.0f, "HDR-EDR", ev_s[s]);
            CHECK(ev_s[s].size() > 1500u && (ev_s[s].size() % 3 == 0));
        }
        MenuEvents esc{}; esc.toggle_menu = true;
        CHECK(!cut_ui.step_cutscene(esc, 0.016f));

        // 12E: 48 kHz 8-Bit Chiptune Synth (Briefing, Ending, 8-Bit Disco) + Crisp Bubble *bloop-POP!* SFX!
        SoundEngine synth{};
        synth.set_volumes(0.9f, 0.8f, 0.9f);
        std::vector<i16> pcm(2048 * 2);
        auto peak_abs = [&]() -> i32 {
            i32 pk = 0;
            for (i16 s : pcm) {
                i32 a = s < 0 ? -static_cast<i32>(s) : static_cast<i32>(s);
                if (a > pk) pk = a;
            }
            return pk;
        };
        synth.set_track(MusicTrack::Briefing8Bit);
        synth.render_stereo_i16(pcm.data(), 2048);
        CHECK(peak_abs() > 1200);
        synth.set_track(MusicTrack::Ending8Bit);
        synth.render_stereo_i16(pcm.data(), 2048);
        CHECK(peak_abs() > 1200);
        synth.set_track(MusicTrack::Disco8Bit);
        synth.render_stereo_i16(pcm.data(), 2048);
        CHECK(peak_abs() > 1200);
        synth.set_track(MusicTrack::Silent);
        synth.play_2d(SfxKind::BubblePop);
        synth.render_stereo_i16(pcm.data(), 2048);
        CHECK(peak_abs() > 800);  // Crisp audible Bubble *bloop-POP!* chirp!
    }

    // 13. Verify M1.18 Watertight Outward Box Winding (Zero Hollow/Open Boxes!) & Zero-Overflow UI Word-Wrapping!
    {
        // 13A: Every single triangle on Wrapped Presents, Snowball Forts, Gift Barricades & 8-Bit Gifts MUST face outward CCW!
        std::vector<PbrVertex> bv;
        std::vector<u32> bi;
        prop_add_wrapped_present(bv, bi, {0, 0, 0}, {2.0f, 2.0f, 2.0f}, {0.9f, 0.1f, 0.2f}, {1.0f, 0.8f, 0.2f}, 0.4f);
        prop_add_snowball_fort  (bv, bi, {5, 0, 0}, 3.6f, 0.7f);
        prop_add_gift_barricade (bv, bi, {10, 0, 0}, 1.1f);
        sculpt_special_prop     (bv, bi, SpecialPropKind::Retro8BitGift, {15, 0, 0}, 1.2f, false);
        CHECK(bi.size() >= 300u);
        for (std::size_t k = 0; k + 2 < bi.size(); k += 3) {
            const PbrVertex& a = bv[bi[k + 0]];
            const PbrVertex& b = bv[bi[k + 1]];
            const PbrVertex& c = bv[bi[k + 2]];
            Vec3 p0{a.px, a.py, a.pz}, p1{b.px, b.py, b.pz}, p2{c.px, c.py, c.pz};
            Vec3 gnorm = cross(p1 - p0, p2 - p0);
            Vec3 vnorm{a.nx, a.ny, a.nz};
            if (length_sq(gnorm) > 1e-8f) {
                CHECK(dot(gnorm, vnorm) > 0.0f);  // Strictly outward CCW — front faces NEVER back-face culled!
            }
        }

        // 13B: Briefing & Cartoon Ending text word-wraps cleanly inside its boxes at 4:3, 16:10 (MacBook) & 16:9!
        UiState b_ui{};
        const f32 aspects[3] = {1.333f, 1.54f, 1.778f};
        for (f32 asp : aspects) {
            for (u32 lv = 1u; lv <= 10u; ++lv) {
                b_ui.start_level_briefing(lv);
                b_ui.cutscene_time = 10.0f;  // Fully revealed text!
                std::vector<UiVertex> uiv;
                build_hud_and_menu_ui(w, cfg, b_ui, asp, 120.0f, "HDR-EDR", uiv);
                CHECK(uiv.size() > 2500u);
                for (const auto& v : uiv) {
                    CHECK(v.x >= -0.005f && v.x <= 1.005f && v.y >= -0.005f && v.y <= 1.005f);
                }
            }
        }
    }

    // 14. Verify M1.19 Expanded Mega-Maps, Watertight Boundary Seal (2D BFS Flood-Fill over ALL 10 MAPS!) & 3D Falling Snow!
    {
        // 14A: BFS Flood-Fill over a 1m x 1m grid from spawn on EVERY FPS MEGA-MAP (L1, L2, L4, L6, L7, L9, L10)!
        // Proves ZERO open corners, ZERO missing perimeter walls, SOLID FLOOR beneath EVERY reachable tile & huge Mega-Map scale!
        constexpr int kMinX = -180, kMaxX = 180, kW = kMaxX - kMinX + 1;
        constexpr int kMinZ = -360, kMaxZ = 140, kH = kMaxZ - kMinZ + 1;
        std::vector<u8> visited(static_cast<std::size_t>(kW * kH), 0u);
        std::vector<int> qx, qz;
        qx.reserve(65536);
        qz.reserve(65536);

        for (u32 lv = 1u; lv <= 10u; ++lv) {
            LevelData ld{};
            generate_level_by_index(lv, 20261225ULL, ld);

            if (ld.mode == LevelMode::Flight6DoF) {
                // True 3D BFS Flood-Fill on EVERY *Descent* 3D Voxel Tunnel Map (L3, L5, L8)!
                // Verifies: (1) Watertight 6-face shell (ZERO leaks), (2) Spawn->MapPiece straight line BLOCKED by solid rock,
                // (3) Key-gated 3D navigability: Spawn -> Red Key -> Blue Key -> (Gold Key on L5/L8) -> Map Piece Reactor Sanctum!
                constexpr int kGX = 7, kGY = 4, kGZ = 11;
                constexpr f32 kCell = 24.0f, kHalf = 12.0f;
                constexpr f32 kHx = kGX * kHalf, kHy = kGY * kHalf, kHz = kGZ * kHalf;
                auto cc = [&](int x, int y, int z) -> Vec3 {
                    return {-kHx + (static_cast<f32>(x) + 0.5f) * kCell,
                            -kHy + (static_cast<f32>(y) + 0.5f) * kCell,
                            -kHz + (static_cast<f32>(z) + 0.5f) * kCell};
                };
                auto cell_of = [&](const Vec3& p, int& ox, int& oy, int& oz) {
                    ox = clamp_val(static_cast<int>(std::floor((p.x + kHx) / kCell)), 0, kGX - 1);
                    oy = clamp_val(static_cast<int>(std::floor((p.y + kHy) / kCell)), 0, kGY - 1);
                    oz = clamp_val(static_cast<int>(std::floor((p.z + kHz) / kCell)), 0, kGZ - 1);
                };
                auto blocked_3d = [&](const Vec3& p, u8 owned_keys_mask) -> bool {
                    for (const auto& b : ld.colliders) {
                        if (p.x >= b.min.x - 1.5f && p.x <= b.max.x + 1.5f &&
                            p.y >= b.min.y - 1.5f && p.y <= b.max.y + 1.5f &&
                            p.z >= b.min.z - 1.5f && p.z <= b.max.z + 1.5f) {
                            return true;
                        }
                    }
                    for (const auto& dr : ld.locked_doors) {
                        if ((owned_keys_mask & (1u << static_cast<u8>(dr.color))) != 0u) continue;
                        const auto& b = dr.closed_box;
                        if (p.x >= b.min.x - 1.5f && p.x <= b.max.x + 1.5f &&
                            p.y >= b.min.y - 1.5f && p.y <= b.max.y + 1.5f &&
                            p.z >= b.min.z - 1.5f && p.z <= b.max.z + 1.5f) {
                            return true;
                        }
                    }
                    return false;
                };
                auto bfs_3d = [&](u8 owned_mask, bool vis_out[kGX][kGY][kGZ]) -> u32 {
                    for (int x = 0; x < kGX; ++x)
                        for (int y = 0; y < kGY; ++y)
                            for (int z = 0; z < kGZ; ++z) vis_out[x][y][z] = false;
                    int sx, sy, sz;
                    cell_of(ld.spawn_pos, sx, sy, sz);
                    struct C3 { int x, y, z; };
                    std::vector<C3> q;
                    q.push_back({sx, sy, sz});
                    vis_out[sx][sy][sz] = true;
                    static constexpr int dx6[6] = {1, -1, 0, 0, 0, 0};
                    static constexpr int dy6[6] = {0, 0, 1, -1, 0, 0};
                    static constexpr int dz6[6] = {0, 0, 0, 0, 1, -1};
                    for (std::size_t h = 0; h < q.size(); ++h) {
                        C3 c = q[h];
                        Vec3 pc = cc(c.x, c.y, c.z);
                        for (int d = 0; d < 6; ++d) {
                            int nx = c.x + dx6[d], ny = c.y + dy6[d], nz = c.z + dz6[d];
                            if (nx < 0 || nx >= kGX || ny < 0 || ny >= kGY || nz < 0 || nz >= kGZ) continue;
                            if (vis_out[nx][ny][nz]) continue;
                            Vec3 pn = cc(nx, ny, nz);
                            if (blocked_3d(pn, owned_mask) || blocked_3d((pc + pn) * 0.5f, owned_mask)) continue;
                            vis_out[nx][ny][nz] = true;
                            q.push_back({nx, ny, nz});
                        }
                    }
                    return static_cast<u32>(q.size());
                };
                CHECK(ld.colliders.size() >= 35u);
                CHECK(ld.keys.size() >= 2u && ld.locked_doors.size() >= 2u);
                // Verify Spawn -> Map Piece straight line is SOLIDLY BLOCKED by Descent rock tunnels!
                Vec3 seg = ld.map_piece_pos - ld.spawn_pos;
                f32  seg_d = length(seg);
                Vec3 sdir  = seg * (1.0f / max_val(seg_d, 0.001f));
                bool los_blocked = false;
                for (const auto& b : ld.colliders) {
                    f32 ht = 0.0f;
                    if (ray_vs_aabb(ld.spawn_pos, sdir, seg_d, b, ht)) { los_blocked = true; break; }
                }
                CHECK(los_blocked);

                // Stage 0 (0 keys): Red Key reachable, Map Piece SEALED behind locked iris bulkheads!
                bool v3[kGX][kGY][kGZ];
                u32 c0 = bfs_3d(0u, v3);
                CHECK(c0 >= 15u);
                int rkx, rky, rkz, bkx, bky, bkz, mpx, mpy, mpz;
                cell_of(ld.keys[0].pos, rkx, rky, rkz);
                cell_of(ld.keys[1].pos, bkx, bky, bkz);
                cell_of(ld.map_piece_pos, mpx, mpy, mpz);
                CHECK(v3[rkx][rky][rkz]);       // Red Key reachable in Band 0!
                CHECK(!v3[bkx][bky][bkz]);      // Blue Key sealed behind Red Iris Bulkhead!
                CHECK(!v3[mpx][mpy][mpz]);      // Map Piece sealed behind final Iris Bulkhead!

                // Stage 1 (Red Key): Blue Key now reachable, Map Piece still sealed!
                u32 c1 = bfs_3d(1u << static_cast<u8>(KeyColor::PeppermintRed), v3);
                CHECK(c1 > c0 && v3[bkx][bky][bkz]);
                CHECK(!v3[mpx][mpy][mpz]);

                // Stage 2 (All Keys): Map Piece Reactor Sanctum 100% 3D navigable across all 4 vertical floors!
                u8 all_k = (1u << 0u) | (1u << 1u) | (1u << 2u);
                u32 c2 = bfs_3d(all_k, v3);
                CHECK(c2 > c1 && v3[mpx][mpy][mpz]);
                if (ld.keys.size() >= 3u) {
                    int gkx, gky, gkz;
                    cell_of(ld.keys[2].pos, gkx, gky, gkz);
                    bool v_rb[kGX][kGY][kGZ];
                    bfs_3d((1u << 0u) | (1u << 1u), v_rb);
                    CHECK(v_rb[gkx][gky][gkz] && !v_rb[mpx][mpy][mpz]);  // Gold Key unlocked by Blue Door!
                }
                continue;
            }

            std::fill(visited.begin(), visited.end(), 0u);
            qx.clear();
            qz.clear();

            auto is_blocked = [&](f32 wx, f32 wz) -> bool {
                for (const auto& b : ld.colliders) {
                    if (b.max.y > 0.70f && b.min.y < 1.25f &&
                        wx >= b.min.x - 0.35f && wx <= b.max.x + 0.35f &&
                        wz >= b.min.z - 0.35f && wz <= b.max.z + 0.35f) {
                        return true;
                    }
                }
                return false;
            };
            auto has_floor = [&](f32 wx, f32 wz) -> bool {
                for (const auto& b : ld.colliders) {
                    if (b.max.y >= -3.8f && b.min.y <= 0.1f &&
                        wx >= b.min.x - 0.1f && wx <= b.max.x + 0.1f &&
                        wz >= b.min.z - 0.1f && wz <= b.max.z + 0.1f) {
                        return true;
                    }
                }
                return false;
            };

            int sx = static_cast<int>(std::round(ld.spawn_pos.x));
            int sz = static_cast<int>(std::round(ld.spawn_pos.z));
            visited[static_cast<std::size_t>((sz - kMinZ) * kW + (sx - kMinX))] = 1u;
            qx.push_back(sx);
            qz.push_back(sz);

            bool leaked_edge = false;
            bool missing_floor = false;
            const int dx4[4] = {1, -1, 0, 0};
            const int dz4[4] = {0, 0, 1, -1};
            for (std::size_t head = 0; head < qx.size(); ++head) {
                int cx = qx[head], cz = qz[head];
                if (cx <= kMinX + 1 || cx >= kMaxX - 1 || cz <= kMinZ + 1 || cz >= kMaxZ - 1) {
                    leaked_edge = true;
                    std::printf("LEAK on L%u at (%d, %d)\n", lv, cx, cz);
                    break;
                }
                if (!has_floor(static_cast<f32>(cx), static_cast<f32>(cz))) {
                    missing_floor = true;
                    std::printf("MISSING FLOOR on L%u at (%d, %d)\n", lv, cx, cz);
                    break;
                }
                for (int d = 0; d < 4; ++d) {
                    int nx = cx + dx4[d], nz = cz + dz4[d];
                    if (nx < kMinX || nx > kMaxX || nz < kMinZ || nz > kMaxZ) continue;
                    std::size_t idx = static_cast<std::size_t>((nz - kMinZ) * kW + (nx - kMinX));
                    if (visited[idx]) continue;
                    if (is_blocked(static_cast<f32>(nx), static_cast<f32>(nz))) continue;
                    visited[idx] = 1u;
                    qx.push_back(nx);
                    qz.push_back(nz);
                }
            }
            CHECK(!leaked_edge);
            CHECK(!missing_floor);
            CHECK(qx.size() > 20000u);  // Verified MASSIVE watertight multi-district Mega-Map (>20,000 m^2 walkable)!
        }

        // 14B: Verify 3D Falling Snow renders on snowy outdoor levels (L1 & L3) & stays dry on indoor levels (L4)!
        GameWorld snow_w{}, dry_w{};
        snow_w.load_level_index(1u, 20261225ULL);
        dry_w.load_level_index(4u, 20261225ULL);
        snow_w.targets.clear(); snow_w.pickups.clear(); snow_w.level.special_props.clear();
        snow_w.level.keys.clear(); snow_w.level.locked_doors.clear();
        snow_w.level.jump_pads.clear(); snow_w.level.elevators.clear(); snow_w.level.crack_walls.clear();
        snow_w.barrels.clear(); snow_w.level.teleporters.clear();
        dry_w.targets.clear();  dry_w.pickups.clear();  dry_w.level.special_props.clear();
        dry_w.level.keys.clear();  dry_w.level.locked_doors.clear();
        dry_w.level.jump_pads.clear();  dry_w.level.elevators.clear();  dry_w.level.crack_walls.clear();
        dry_w.barrels.clear(); dry_w.level.teleporters.clear();
        std::vector<PbrVertex> sv, dv2;
        std::vector<u32> si, di2;
        snow_w.build_dynamic_mesh(snow_w.curr_cam_pos, snow_w.curr_cam_rot, sv, si);
        dry_w.build_dynamic_mesh(dry_w.curr_cam_pos,   dry_w.curr_cam_rot,  dv2, di2);
        CHECK(sv.size() > dv2.size() + 100u);  // Live 3D snowflakes emitting on outdoor L1, dry indoor L4!
    }

    // 15. Verify M1.20: Progressive Weapon Unlocks, Confetti Grenade Launcher, 5-Tier Damage, Multi-Disco/Trip & Config HDR/Apply Fix!
    {
        // 15A: Strict Level-Gated weapon unlock ladder across campaign levels!
        GameWorld p1{}, p2{}, p3{}, p5{}, p7{}, p8{};
        p1.load_level_index(1u, 20261225ULL);
        p2.load_level_index(2u, 20261225ULL);
        p3.load_level_index(3u, 20261225ULL);
        p5.load_level_index(5u, 20261225ULL);
        p7.load_level_index(7u, 20261225ULL);
        p8.load_level_index(8u, 20261225ULL);
        CHECK(p1.has_weapon(WeaponSlot::ChristmasFlute) && !p1.has_weapon(WeaponSlot::CandyThrower) && !p1.has_weapon(WeaponSlot::PartyPopper));
        CHECK(p2.has_weapon(WeaponSlot::CandyThrower) && !p2.has_weapon(WeaponSlot::PartyPopper));
        CHECK(p3.has_weapon(WeaponSlot::PartyPopper) && !p3.has_weapon(WeaponSlot::ConfettiGrenadeLauncher));
        CHECK(p5.has_weapon(WeaponSlot::ConfettiGrenadeLauncher) && !p5.has_weapon(WeaponSlot::WhippedCreamLauncher));
        CHECK(p7.has_weapon(WeaponSlot::ConfettiGrenadeLauncher) && !p7.has_weapon(WeaponSlot::WhippedCreamLauncher));  // BFG debuts inside L7 Gold Vault!
        CHECK(p8.has_weapon(WeaponSlot::WhippedCreamLauncher));

        // Finding a PeppermintCandyJar on L1 unlocks CandyThrower and auto-equips it!
        bool found_candy_pk = false;
        for (const auto& pk : p1.pickups) {
            if (pk.kind == PickupKind::PeppermintCandyJar) {
                p1.fps.reset(pk.base_pos, 0.0f);
                p1.step(idle, cfg);
                found_candy_pk = true;
                break;
            }
        }
        CHECK(found_candy_pk && p1.has_weapon(WeaponSlot::CandyThrower) && p1.active_weapon == WeaponSlot::CandyThrower);

        // 15B: Bouncing Confetti Grenade Launcher (Slot 4) + Steep 5-Tier Damage Scaling (against Flute-vulnerable CandyCane)!
        GameWorld gw{};
        gw.load_level_index(9u, 20261225ULL);  // Full 5-weapon FPS arsenal unlocked
        gw.targets.clear();
        TargetEntity cane{};
        cane.kind       = CastKind::CandyCane;
        cane.max_joy    = 1000.0f;
        cane.base_pos   = gw.fps.eye_position() + gw.fps.camera_rotation().forward() * 9.0f;
        cane.pos        = cane.base_pos;
        cane.patrol_amp = 0.0f;
        gw.targets.push_back(cane);

        // Fire 1 Flute shot (Tier 1)
        gw.active_weapon = WeaponSlot::ChristmasFlute;
        UnifiedInput shot{}; shot.fire_pulse = true;
        gw.step(shot, cfg);
        f32 dmg_flute = gw.targets[0].joy;
        CHECK(dmg_flute >= 15.0f && dmg_flute <= 22.0f);

        // Fire 1 Confetti Grenade (Slot 4 = index 3): launches arcing 3D grenade, detonates with confetti_bursts & massive Joy!
        gw.targets[0].joy = 0.0f;
        gw.fire_cooldown  = 0.0f;
        UnifiedInput gshot{}; gshot.select_weapon = 3; gshot.fire_pulse = true;
        gw.step(gshot, cfg);
        CHECK(gw.active_weapon == WeaponSlot::ConfettiGrenadeLauncher);
        bool saw_grenade = false;
        for (const auto& pr : gw.projectiles) if (pr.kind == ProjectileKind::ConfettiGrenade) saw_grenade = true;
        CHECK(saw_grenade);
        bool saw_burst = false;
        for (int i = 0; i < 120; ++i) {
            gw.step(idle, cfg);
            if (!gw.confetti_bursts.empty()) saw_burst = true;
        }
        f32 dmg_grenade = gw.targets[0].joy;
        CHECK(saw_burst);
        CHECK(dmg_grenade >= dmg_flute * 7.0f);  // Confetti Grenade hits ~10x harder than Flute!

        // Fire 1 Whipped Cream BFG (Slot 5 = index 4): even stronger than Confetti Grenade!
        gw.targets[0].joy = 0.0f;
        gw.fire_cooldown  = 0.0f;
        UnifiedInput cshot{}; cshot.select_weapon = 4; cshot.fire_pulse = true;
        gw.step(cshot, cfg);
        CHECK(gw.active_weapon == WeaponSlot::WhippedCreamLauncher);
        CHECK(gw.targets[0].joy >= dmg_grenade * 1.5f);

        // 15C: Config Menu Zero-Truncation Regression Test (HDR row + Apply button NEVER truncated out of ui_vb!)
        UiState mui{};
        mui.menu_open = true;
        const MenuPage pages[4] = {MenuPage::Main, MenuPage::Controls, MenuPage::PartyMatch, MenuPage::Advanced};
        for (MenuPage pg : pages) {
            mui.page   = pg;
            mui.cursor = 0;
            std::vector<UiVertex> mv;
            build_hud_and_menu_ui(gw, cfg, mui, 16.0f / 9.0f, 120.0f, "HDR-EDR", mv);
            CHECK(mv.size() > 1000u);
            CHECK(mv.size() * sizeof(UiVertex) < 1500000u);  // < 1.5 MB inside 6 MB ui_vb -> 4x safety margin!
        }
        // Pressing Enter on Advanced Row 18 triggers live apply_video_res & save_config_now!
        mui.page   = MenuPage::Advanced;
        mui.cursor = 18;
        MenuEvents apply_ev{}; apply_ev.nav_enter = true;
        MenuActions mact = mui.handle_menu(apply_ev, cfg, 0.016f);
        CHECK(mact.apply_video_res && mact.save_config_now);

        // 15D: M4/M10 Balanced FX — Every Mega-Map L1..L10 has STRICTLY 1 Hidden Elf DJ Club + Rotating Mode Props + Pinata Star Switch(es)!
        for (u32 lv = 1u; lv <= 10u; ++lv) {
            LevelData ld{};
            generate_level_by_index(lv, 20261225ULL, ld);
            u32 dj_cnt = 0, pin_cnt = 0;
            for (const auto& sp : ld.special_props) {
                if (sp.kind == SpecialPropKind::ElfDjBooth)       ++dj_cnt;
                if (sp.kind == SpecialPropKind::PinataStarSwitch) ++pin_cnt;
            }
            const u32 want_sz = (ld.mode == LevelMode::Flight6DoF) ? 5u : 6u;
            CHECK(dj_cnt == 1u && pin_cnt >= 1u && ld.special_props.size() == want_sz);
        }
    }

    // 16. Verify M1.21: 2-Step Sniper Zoom, Option C Eaten+BURP Sequence, Ultra-Secret Pac-Man Maze + Tickle & Arcade Score!
    {
        // 16A: 2-Step Rooftop Sniper Scope Zoom (RMB hold -> 2.5x, 'Z' cycle -> 2.5x -> 5.0x -> 1.0x), narrowed FOV & live target lock-on!
        GameWorld zw{};
        zw.load_level_index(1u, 20261225ULL);
        zw.targets.clear();
        // Stand up on the clear NW Sniper Rooftop looking East (+X) across the open town square (35m clear sightline!)
        zw.fps.reset({-21.5f, 5.8f, -18.0f}, -kPi * 0.5f);
        for (int i = 0; i < 20; ++i) zw.step(idle, cfg);
        TargetEntity far_elf{};
        far_elf.kind       = CastKind::GigglyElf;
        far_elf.base_pos   = zw.fps.eye_position() + zw.fps.camera_rotation().forward() * 35.0f;
        far_elf.pos        = far_elf.base_pos;
        far_elf.radius     = 1.0f;
        far_elf.max_joy    = 60.0f;
        far_elf.patrol_amp = 0.0f;
        zw.targets.push_back(far_elf);

        SceneUniforms u_norm{}, u_zoom{};
        zw.fill_scene_uniforms(cfg, zw.curr_cam_pos, zw.curr_cam_rot, 16.0f / 9.0f, false, 2, u_norm);

        UnifiedInput ztap{}; ztap.zoom_cycle = true;
        zw.step(ztap, cfg);  // 1x -> 2.5x
        for (int i = 0; i < 30; ++i) zw.step(idle, cfg);
        CHECK(zw.zoom_toggle_level == 1u && zw.zoom_mag > 2.35f && zw.zoom_mag < 2.65f);
        CHECK(zw.scope_has_target && zw.scope_dist > 32.0f && zw.scope_dist < 38.0f);
        zw.step(ztap, cfg);  // 2.5x -> 5.0x
        for (int i = 0; i < 30; ++i) zw.step(idle, cfg);
        CHECK(zw.zoom_toggle_level == 2u && zw.zoom_mag > 4.80f);
        zw.fill_scene_uniforms(cfg, zw.curr_cam_pos, zw.curr_cam_rot, 16.0f / 9.0f, false, 2, u_zoom);
        CHECK(std::fabs(u_zoom.view_proj.m[5]) > std::fabs(u_norm.view_proj.m[5]) * 4.0f);  // True optical FOV zoom magnification!

        UiState zui{};
        std::vector<UiVertex> zv;
        build_hud_and_menu_ui(zw, cfg, zui, 16.0f / 9.0f, 120.0f, "HDR-EDR", zv);
        CHECK(zv.size() > 1500u);  // Peppermint & Brass Sniper Scope overlay rendered!
        zw.step(ztap, cfg);        // 5.0x -> Off
        CHECK(zw.zoom_toggle_level == 0u);

        // 16B: Option C Eaten Sequence (Beat 1 3D Chomp-Cam + Crumbs -> Beat 2 Bite Cartoon + BURP! -> In-Place Oven DING Respawn & 0-Lives Game Over!)
        GameWorld ew{};
        ew.load_level_index(1u, 20261225ULL);
        CHECK(ew.lives == 3 && !ew.is_eaten());
        Vec3 death_pos = ew.level.spawn_pos + Vec3{9.0f, 0.0f, -6.0f};
        ew.fps.reset(death_pos, 1.25f);
        ew.start_eaten_sequence(0);
        CHECK(ew.eaten_phase == EatenPhase::ChompCam3D);
        CHECK(ew.eaten_crumbs.size() == 28u && ew.crunch_events == 1u);
        CHECK(ew.lives == 2 && ew.lives_lost_in_level == 1u);

        bool saw_cartoon = false, saw_burp = false;
        std::vector<UiVertex> euv;
        for (int i = 0; i < 240; ++i) {
            ew.step(idle, cfg);
            if (ew.eaten_phase == EatenPhase::BiteCartoon) {
                saw_cartoon = true;
                if (ew.burp_events > 0u) {
                    saw_burp = true;
                    build_hud_and_menu_ui(ew, cfg, zui, 16.0f / 9.0f, 120.0f, "HDR-EDR", euv);
                }
            }
            if (!ew.is_eaten()) break;
        }
        CHECK(saw_cartoon && saw_burp && !euv.empty());
        CHECK(!ew.is_eaten() && ew.oven_ding_events == 1u && ew.invincible_timer > 3.0f && ew.crumb_meter > 99.0f);
        // Must respawn RIGHT WHERE IT DIED (not reset back to level.spawn_pos)!
        CHECK(length(ew.fps.pos - death_pos) < 0.05f && std::fabs(ew.fps.yaw - 1.25f) < 0.05f);

        // Verify 6DoF flight level also respawns right where it died!
        GameWorld ew6{};
        ew6.load_level_index(3u, 20261225ULL);
        Vec3 death_pos6 = ew6.level.spawn_pos + Vec3{4.0f, 2.5f, -8.0f};
        ew6.dof6.reset(death_pos6, ew6.level.spawn_rot);
        ew6.start_eaten_sequence(0);
        for (int i = 0; i < 240; ++i) {
            ew6.step(idle, cfg);
            if (!ew6.is_eaten()) break;
        }
        CHECK(!ew6.is_eaten() && ew6.lives == 2 && length(ew6.dof6.pos - death_pos6) < 0.05f);

        // Drain remaining lives -> 0 lives enters Cartoon Oven Game Over screen; Space/Enter sets rebake_requested!
        ew.lives = 1;
        ew.start_eaten_sequence(0);
        for (int i = 0; i < 260; ++i) ew.step(idle, cfg);
        CHECK(ew.eaten_phase == EatenPhase::GameOver && ew.lives == 0);
        UnifiedInput rebake_in{}; rebake_in.respawn_press = true;
        ew.step(rebake_in, cfg);
        CHECK(ew.rebake_requested);

        // Verify 48 kHz procedural CRUNCH, BURP & Oven DING SFX all synthesize audible non-silent PCM!
        SoundEngine sfx{};
        sfx.set_volumes(0.95f, 0.0f, 1.0f);
        sfx.set_track(MusicTrack::Silent);
        std::vector<i16> spcm(4096 * 2);
        auto sfx_peak = [&]() -> i32 {
            i32 pk = 0;
            for (i16 s : spcm) { i32 a = s < 0 ? -static_cast<i32>(s) : static_cast<i32>(s); if (a > pk) pk = a; }
            return pk;
        };
        sfx.play_2d(SfxKind::CookieCrunch);
        sfx.render_stereo_i16(spcm.data(), 4096);
        CHECK(sfx_peak() > 1500);
        sfx.play_2d(SfxKind::CartoonBurp);
        sfx.render_stereo_i16(spcm.data(), 4096);
        CHECK(sfx_peak() > 1500);
        sfx.play_2d(SfxKind::OvenDing);
        sfx.render_stereo_i16(spcm.data(), 4096);
        CHECK(sfx_peak() > 1500);

        // 16C: Ultra-Secret Psychedelic 3D Pac-Man Candy Maze (Hidden Portal on EVERY Level L1..L10, 8-Bit Dance Splash & Tickle Struggle!)
        for (u32 lv = 1u; lv <= 10u; ++lv) {
            LevelData ld{};
            generate_level_by_index(lv, 20261225ULL, ld);
            CHECK(ld.has_ultra_secret_portal);
            // Neither the 3.4 m portal nor its 8.5 m flight equivalent may overlap a pickup.
            const bool flying = ld.mode == LevelMode::Flight6DoF;
            for (const auto& key : ld.keys) {
                CHECK(length(key.pos - ld.ultra_secret_portal_pos) > (flying ? 8.5f + 6.0f : 3.4f + 2.6f));
            }
        }
        GameWorld pw{};
        pw.load_level_index(1u, 20261225ULL);
        pw.fps.reset({-140.0f, 1.35f, -142.0f}, 0.0f);
        pw.step(idle, cfg);
        CHECK(pw.has_key(KeyColor::PeppermintRed));
        pw.fps.reset(pw.level.ultra_secret_portal_pos, 0.0f);
        pw.step(idle, cfg);
        CHECK(pw.ultra_secret_triggered && pw.score >= 1500u);

        // Verify 8-Bit Dancing Gingerbread Man Ultra-Secret Splash screen renders cleanly & auto-advances!
        UiState splash_ui{};
        splash_ui.start_ultra_secret_splash(1u);
        CHECK(splash_ui.cutscene == CutsceneMode::UltraSecretSplash);
        MenuEvents noop_ev{};
        CHECK(splash_ui.step_cutscene(noop_ev, 1.2f));
        std::vector<UiVertex> spv;
        build_hud_and_menu_ui(pw, cfg, splash_ui, 16.0f / 9.0f, 120.0f, "HDR-EDR", spv);
        CHECK(spv.size() > 3000u && (spv.size() % 3 == 0));
        CHECK(!splash_ui.step_cutscene(noop_ev, 3.0f));  // Auto-warps into Pac-Man maze at 3.8s!

        // Load Ultra-Secret Pac-Land Maze -> verify 4 iconic chasers, compact ~31 candies, NO disorienting hallucination warp,
        // Wake-up on catch (keeps lives & returns from Trip to Pac-Land!), Power-Candy ghost chomp & All-Candies Victory!
        pw.load_pacman_secret_level(1u, 20261225ULL);
        CHECK(pw.level.is_pacman_secret && pw.level.level_index == 11u);
        CHECK(pw.targets.size() == 4u && pw.pac_candies.size() >= 24u && pw.pac_candies.size() <= 45u);
        CHECK(pw.fx_halluc_timer <= 0.01f && pw.automap_open);  // Crisp arcade view + radar map always open!
        u32 init_rem = pw.pac_candies_remaining();
        u32 score_before_candy = pw.score;
        pw.fps.reset(pw.pac_candies[0].pos, 0.0f);
        pw.step(idle, cfg);
        CHECK(pw.pac_candies_remaining() == init_rem - 1u && pw.score > score_before_candy && pw.fx_halluc_timer <= 0.01f);

        // Caught by one of the 4 chasers (without Power-Candy) -> wakes right up from Trip to Pac-Land (no life lost!)
        GameWorld pw_wake{};
        pw_wake.load_level_index(9u, 20261225ULL);
        pw_wake.fps.reset({-38.0f, 4.951f, -21.0f}, 0.0f);
        pw_wake.step(idle, cfg);
        CHECK(pw_wake.has_key(KeyColor::GoldenStar) && !pw_wake.ultra_secret_triggered);
        pw_wake.fps.reset(pw_wake.level.ultra_secret_portal_pos, 0.0f);
        pw_wake.step(idle, cfg);
        CHECK(pw_wake.ultra_secret_triggered);
        pw_wake.load_pacman_secret_level(9u, 20261225ULL);
        i32 lives_before_wake = pw_wake.lives;
        pw_wake.invincible_timer  = 0.0f;
        pw_wake.super_cocoa_timer = 0.0f;
        pw_wake.targets[0].pos    = pw_wake.fps.pos;
        pw_wake.step(idle, cfg);
        CHECK(pw_wake.pac_woke_up && pw_wake.lives == lives_before_wake && pw_wake.tickle_chaser_idx == -1);
        for (int i = 0; i < 120; ++i) pw_wake.step(idle, cfg);
        CHECK(pw_wake.pac_return_requested);
        pw_wake.load_level_index(pw_wake.pac_return_level, 20261225ULL);
        CHECK(pw_wake.keys_owned_mask == 4u && pw_wake.key_collected.size() == 3u &&
              !pw_wake.key_collected[0] && !pw_wake.key_collected[1] && pw_wake.key_collected[2]);
        pw_wake.load_level_index(9u, 20261225ULL);  // A fresh restart must clear the key.
        CHECK(pw_wake.keys_owned_mask == 0u && pw_wake.key_collected.size() == 3u && !pw_wake.key_collected[2]);

        // Eat final remaining candy -> Victory (+5000 pts, +2 lives, pac_return_requested)!
        for (std::size_t k = 0; k + 1u < pw.pac_candies.size(); ++k) pw.pac_candies[k].active = false;
        i32 lives_before_win = pw.lives;
        u32 score_before_win = pw.score;
        pw.fps.reset(pw.pac_candies.back().pos, 0.0f);
        pw.step(idle, cfg);
        CHECK(pw.pac_victory && pw.lives == min_val(9, lives_before_win + 2) && pw.score >= score_before_win + 5000u);
        for (int i = 0; i < 170; ++i) pw.step(idle, cfg);
        CHECK(pw.pac_return_requested);
        pw.load_level_index(pw.pac_return_level, 20261225ULL);
        CHECK(pw.keys_owned_mask == 1u && !pw.key_collected.empty() && pw.key_collected.front());
        CHECK(!pw.automap_open);  // Leaving Pac-Land restores the prior automap state (was closed on L1).

        // Entering Pac-Land during any Pinata phase (Party/Loot/Recover), Earthquake, or active FX must keep all
        // 57 maze walls intact & solid, clear residual FX/collapse/boss state, and restore automap/pinata_used on return.
        for (int entry = 0; entry < 5; ++entry) {
            GameWorld mp{};
            mp.load_level_index(1u, 20261225ULL);
            mp.invincible_timer = 30.0f;
            mp.automap_open = (entry == 4);
            if (entry == 0) {
                mp.start_pinata_party(mp.fps.pos, 14.5f);
                for (int i = 0; i < 60; ++i) mp.step(idle, cfg);
            } else if (entry == 1) {
                mp.start_pinata_party(mp.fps.pos, 14.5f);
                mp.pinata_hp = 1.0f;
                mp.whack_pinata(50.0f, mp.fps.pos, true);
                for (int i = 0; i < 30; ++i) mp.step(idle, cfg);
            } else if (entry == 2) {
                mp.start_pinata_party(mp.fps.pos, 14.5f);
                mp.pinata_hp = 1.0f;
                mp.whack_pinata(50.0f, mp.fps.pos, true);
                for (int i = 0; i < 600 && mp.pinata_phase == PinataPhase::Loot; ++i) mp.step(idle, cfg);
                CHECK(mp.pinata_phase == PinataPhase::Recover && mp.world_collapse_t() > 0.5f);
            } else if (entry == 3) {
                mp.start_earthquake(mp.fps.pos);
                for (int i = 0; i < 60; ++i) mp.step(idle, cfg);
            } else {
                mp.fx_8bit_timer = mp.fx_crt_test_timer = mp.fx_halluc_timer = mp.fx_disco_timer = 10.0f;
                mp.fx_snow_timer = mp.fx_noir_timer = mp.fx_2d_timer = 10.0f;
            }
            const bool used_pinata = mp.pinata_used_in_level;
            const bool prev_map = mp.automap_open;
            mp.load_pacman_secret_level(1u, 20261225ULL);
            mp.start_pinata_party(mp.fps.pos, 14.5f);  // Must be a no-op inside Pac-Land.
            mp.start_earthquake(mp.fps.pos);           // Must be a no-op inside Pac-Land.
            std::size_t wall_cols = 0u;
            for (const auto& b : mp.active_colliders) {
                if (b.max.y > 0.25f && b.min.y < 10.0f) ++wall_cols;
            }
            CHECK(wall_cols == 57u && mp.pinata_phase == PinataPhase::Idle && mp.pinata_colliders_restored);
            CHECK(mp.world_collapse_t() == 0.0f && mp.active_boss() == nullptr);
            CHECK(mp.compute_audio_atmosphere(true, false).boss == 0.0f);
            CHECK(mp.fx_8bit_timer == 0.0f && mp.fx_crt_test_timer == 0.0f && mp.fx_snow_timer == 0.0f &&
                  mp.fx_noir_timer == 0.0f && mp.fx_2d_timer == 0.0f);
            UnifiedInput back_in{};
            back_in.move_fwd = -1.0f;
            for (int i = 0; i < 120 && !mp.pac_woke_up; ++i) mp.step(back_in, cfg);
            CHECK(mp.fps.pos.z < 10.5f);  // South maze wall physically stops player at ~9.91m.
            mp.pac_return_requested = true;
            mp.load_level_index(1u, 20261225ULL);
            CHECK(mp.pinata_used_in_level == used_pinata && mp.automap_open == prev_map);
            mp.load_level_index(1u, 20261225ULL);  // Fresh reload resets one-per-level pinata flag.
            CHECK(!mp.pinata_used_in_level);
        }

        // 16D: Arcade Score System (Enemy Combo Multiplier, Party Stations +500, Secrets +1000, Speed + No-Death Clear Bonus!)
        GameWorld scw{};
        scw.load_level_index(1u, 20261225ULL);
        CHECK(scw.score == 0u && scw.combo_mult == 1u);
        // Touch a secret alcove -> +1000!
        scw.fps.reset(scw.level.secrets[1].center, 0.0f);
        scw.step(idle, cfg);
        CHECK(scw.score >= 1000u);
        // Reach Exit Gate WITHOUT keys/befriending sanctum guardians -> MUST stay sealed!
        u32 pre_exit = scw.score;
        scw.fps.reset(scw.level.exit_pos, 0.0f);
        scw.step(idle, cfg);
        CHECK(!scw.exit_gate_reached);  // No open-air speedrun allowed!

        // Collect all 3 L1 keys (Red -> Blue -> Gold) & befriend the Exit Sanctum Guardians -> Clear succeeds (+4000+)!
        CHECK(scw.level.keys.size() == 3u && scw.level.locked_doors.size() >= 4u);
        for (const auto& ks : scw.level.keys) scw.keys_owned_mask |= static_cast<u8>(1u << static_cast<u8>(ks.color));
        for (auto& g : scw.targets) if (length(g.pos - scw.level.exit_pos) <= 13.0f) g.is_ally = true;
        scw.fps.reset(scw.level.exit_pos, 0.0f);
        scw.step(idle, cfg);
        CHECK(scw.exit_gate_reached && scw.level_clear_scored && scw.score >= pre_exit + 4000u);
    }

    // 17. Verify M3 Glorious Spherical Dolby Atmos, Open-HRTF, 7.1.4+LFE, 10 Level Soundtracks & Pure Descent Zero-Auto-Level 6DoF!
    {
        // 17A: Pure Descent Zero-Auto-Level 6DoF — default HorizonAssist::Off NEVER auto-levels an upside-down Pterodactyl!
        Config def_cfg{};
        CHECK(def_cfg.dof6_horizon_assist == HorizonAssist::Off);
        CHECK(def_cfg.spatial_mode == SpatialAudioMode::Spherical);
        GameWorld dw{};
        dw.load_level_index(3u, 20261225ULL);
        // Flip the Pterodactyl 180 degrees completely upside-down!
        dw.dof6.rot = Quat::from_axis_angle({0.0f, 0.0f, 1.0f}, kPi);
        UnifiedInput fly_fwd{}; fly_fwd.move_fwd = 1.0f;
        for (int i = 0; i < 180; ++i) dw.step(fly_fwd, def_cfg);  // Full 3 seconds flying forward!
        CHECK(dw.dof6.rot.up().y < -0.95f);  // Stays 100% upside-down — pure Descent disorientation!

        // 17B: All 13 Procedural Soundtracks (L1..L10 distinct songs + L6 Clockwork Madness + Briefing/Ending/Disco) @ 48 kHz 32f!
        SoundEngine se{};
        se.set_volumes(0.90f, 0.85f, 0.90f);
        std::vector<f32> buf12(1024u * 12u, 0.0f);
        for (u32 trk = 1u; trk <= 13u; ++trk) {
            se.set_track(static_cast<MusicTrack>(trk));
            se.render_interleaved_f32(buf12.data(), 1024u, 12u, SpatialAudioMode::Spherical);
            f32 pk = 0.0f;
            bool finite_ok = true;
            for (f32 v : buf12) {
                if (!std::isfinite(v)) finite_ok = false;
                f32 a = std::fabs(v);
                if (a > pk) pk = a;
            }
            CHECK(finite_ok && pk > 0.04f && pk <= 0.985f);  // Loud Hi-Fi audio + true-peak brickwall limiter!
        }

        // 17C: True 7.1.4 Dolby Atmos Overhead Ceiling Speakers + Discrete 3D Objects + Dedicated .1 LFE Sub-Bass!
        se.set_track(MusicTrack::Silent);
        ListenerPose lp{};
        lp.pos   = {0.0f, 0.0f, 0.0f};
        lp.rot   = Quat::identity();
        lp.biome = AcousticBiome::MoonlitIceCavern;
        se.set_listener(lp);

        // Emit diving Nasty Bird straight ABOVE listener (0, +8, 0) + Whipped Cream BFG -> hits Ceiling & LFE!
        se.play_3d(SfxKind::VoiceBirdSwoop, {0.0f, 8.0f, 0.0f}, {0.0f, -15.0f, 0.0f}, 1.2f);
        se.play_2d(SfxKind::WeaponWhippedCreamBfg, 1.2f);
        se.render_interleaved_f32(buf12.data(), 1024u, 12u, SpatialAudioMode::Spherical);
        f32 lfe_e = 0.0f, top_e = 0.0f;
        for (u32 f = 0; f < 1024u; ++f) {
            lfe_e += buf12[f * 12u + 3u] * buf12[f * 12u + 3u];
            top_e += buf12[f * 12u + 8u] * buf12[f * 12u + 8u] + buf12[f * 12u + 9u] * buf12[f * 12u + 9u];
        }
        CHECK(lfe_e > 0.5f);   // Dedicated .1 Home Theater LFE subwoofer kicks!
        CHECK(top_e > 0.05f);  // Overhead Atmos ceiling height speakers (TFL/TFR) active!

        // Verify Object-First Atmos Planar API emits discrete 3D object positioned ABOVE listener (+Y)!
        SoundEngine atm{};
        atm.set_volumes(0.95f, 0.0f, 1.0f);
        atm.set_listener(lp);
        atm.play_3d(SfxKind::VoiceElfGiggle, {0.0f, 10.0f, 0.0f}, {}, 1.0f);
        std::vector<f32> bed_flat(12u * 512u, 0.0f);
        f32* bed_ptrs[12];
        for (int k = 0; k < 12; ++k) bed_ptrs[k] = bed_flat.data() + k * 512u;
        std::vector<f32> obj_bufs(8u * 512u, 0.0f);
        SoundEngine::AtmosObjectOut obj_meta[8]{};
        u32 nobj = atm.render_atmos_planar(bed_ptrs, obj_bufs.data(), obj_meta, 8u, 512u);
        CHECK(nobj == 1u && obj_meta[0].active && obj_meta[0].y > 1.5f);

        // When the object budget disappears mid-voice, the same overhead sound
        // must continue on the height speakers rather than being dropped.
        CHECK(atm.render_atmos_planar(bed_ptrs, nullptr, nullptr, 0u, 512u) == 0u);
        f32 height_energy = 0;
        for (int ch = 8; ch < 12; ++ch) {
            for (int f = 0; f < 512; ++f) height_energy += bed_ptrs[ch][f] * bed_ptrs[ch][f];
        }
        CHECK(std::isfinite(height_energy) && height_energy > 0.001f);

        // 17D: True 6DoF Quaternion Open-HRTF Binaural Ear Localization (Right Ear -> flips to Left Ear when Inverted!)
        auto measure_hrtf_lr = [&](const Quat& listener_rot, f32& out_l, f32& out_r) {
            SoundEngine he{};
            he.set_volumes(1.0f, 0.0f, 1.0f);
            ListenerPose hp{}; hp.pos = {0, 0, 0}; hp.rot = listener_rot;
            he.set_listener(hp);
            he.play_3d(SfxKind::VoiceElfGiggle, {8.0f, 0.0f, 0.0f}, {}, 1.2f);
            std::vector<f32> st(2048u * 2u, 0.0f);
            he.render_interleaved_f32(st.data(), 2048u, 2u, SpatialAudioMode::HrtfHeadphones);
            out_l = out_r = 0.0f;
            for (u32 f = 0; f < 2048u; ++f) {
                out_l += st[f * 2u + 0u] * st[f * 2u + 0u];
                out_r += st[f * 2u + 1u] * st[f * 2u + 1u];
            }
        };
        f32 el_up = 0.0f, er_up = 0.0f, el_inv = 0.0f, er_inv = 0.0f;
        measure_hrtf_lr(Quat::identity(), el_up, er_up);
        measure_hrtf_lr(Quat::from_axis_angle({0.0f, 0.0f, 1.0f}, kPi), el_inv, er_inv);
        CHECK(er_up > el_up * 1.4f);     // Upright: world +X sounds strongly in Right Ear!
        CHECK(el_inv > er_inv * 1.4f);   // Upside-down (Pure Descent!): world +X swaps cleanly to Left Ear!

        // 17E: Verify All Cast Voices, Rare F-(BLEEEP!) (Classic 1 kHz & Sleigh Bell), and GameWorld SFX Event Emission!
        const SfxKind voice_kinds[] = {
            SfxKind::WeaponFlute, SfxKind::WeaponCandy, SfxKind::WeaponPartyPopper,
            SfxKind::WeaponConfettiGrenadeBoom, SfxKind::VoicePolarBearGrumble,
            SfxKind::VoiceSantaHoHoHo, SfxKind::VoicePterodactylWing, SfxKind::VoiceBleep,
        };
        std::vector<f32> st2(2048u * 2u, 0.0f);
        for (SfxKind sk : voice_kinds) {
            SoundEngine vs{};
            vs.set_volumes(1.0f, 0.0f, 1.0f);
            vs.play_2d(sk, 1.0f, 1.0f, (sk == SfxKind::VoiceBleep) ? 1u : 0u);
            vs.render_interleaved_f32(st2.data(), 2048u, 2u, SpatialAudioMode::Stereo);
            f32 pk = 0.0f;
            for (f32 v : st2) if (std::fabs(v) > pk) pk = std::fabs(v);
            CHECK(pk > 0.02f);
        }
        // GameWorld emits 3D pending_sfx when shooting & picking up items!
        GameWorld sw{};
        sw.load_level_index(1u, 20261225ULL);
        sw.pending_sfx.clear();
        UnifiedInput fire_s{}; fire_s.fire_pulse = true;
        sw.step(fire_s, def_cfg);
        CHECK(!sw.pending_sfx.empty() && sw.pending_sfx[0].kind == SfxKind::WeaponFlute);
    }

    // 18. Verify M4.0 "The Fun Overhaul": RoomGuard Stealth/Ambush, Strict Weapon Immunities, Scarce Arsenal, 7 FX Modes & 40-60 Hz Adaptive Atmos!
    {
        // 18A: ZERO Instant Spawn Rushes across ALL 10 Levels (Sheltered Vestibule & 6DoF Airlock keep enemies in RoomGuard!)
        for (u32 lv = 1u; lv <= 10u; ++lv) {
            GameWorld rw{};
            rw.load_level_index(lv, 20261225ULL);
            for (int i = 0; i < 120; ++i) rw.step(idle, cfg);  // Stand still at spawn for 2 full seconds!
            u32 alerted_reg = 0;
            for (const auto& t : rw.targets) {
                if (t.alerted && t.kind != CastKind::Pterodactyl && t.kind != CastKind::SantaBoss) ++alerted_reg;
            }
            CHECK(alerted_reg == 0u);  // ZERO enemies rush spawn!
        }

        // Quiet Flute vs Loud Weapon Doom P_NoiseAlert + Doom Key-Pickup Ambush Closet!
        GameWorld stw{};
        stw.load_level_index(9u, 20261225ULL);
        stw.targets.clear();
        // Place a hidden guard tucked behind a wall 14m to the East (blocked from direct spawn LOS)
        TargetEntity hidden_guard{};
        hidden_guard.kind       = CastKind::CandyCane;
        hidden_guard.base_pos   = stw.fps.pos + Vec3{14.0f, 0.0f, 0.0f};
        hidden_guard.pos        = hidden_guard.base_pos;
        hidden_guard.patrol_amp = 2.0f;
        hidden_guard.max_joy    = 80.0f;
        hidden_guard.alerted    = false;
        stw.targets.push_back(hidden_guard);
        for (int i = 0; i < 45; ++i) stw.step(idle, cfg);
        CHECK(!stw.targets[0].alerted);  // Still hidden in RoomGuard!

        // Fire QUIET Christmas Flute [1] -> guard remains UNALERTED!
        stw.active_weapon = WeaponSlot::ChristmasFlute;
        UnifiedInput fire_q{}; fire_q.fire_pulse = true;
        stw.step(fire_q, cfg);
        CHECK(!stw.targets[0].alerted);

        // Fire LOUD Party Popper [3] -> Doom P_NoiseAlert wakes the hidden guard!
        stw.fire_cooldown = 0.0f;
        UnifiedInput fire_l{}; fire_l.select_weapon = 2; fire_l.fire_pulse = true;
        stw.step(fire_l, cfg);
        CHECK(stw.targets[0].alerted);

        // Doom Key-Pickup Ambush Closet: grabbing a Holiday Key wakes nearby hidden guards & spikes 40 Hz tension!
        GameWorld kaw{};
        kaw.load_level_index(2u, 20261225ULL);
        kaw.targets.clear();
        TargetEntity closet_g{};
        closet_g.kind       = CastKind::GigglyElf;
        closet_g.base_pos   = kaw.level.keys[0].pos + Vec3{12.0f, 0.0f, 0.0f};
        closet_g.pos        = closet_g.base_pos;
        closet_g.patrol_amp = 2.0f;
        closet_g.max_joy    = 80.0f;
        closet_g.alerted    = false;
        kaw.targets.push_back(closet_g);
        kaw.fps.reset(kaw.level.keys[0].pos, 0.0f);
        kaw.step(idle, cfg);
        CHECK(kaw.has_key(kaw.level.keys[0].color) && kaw.targets[0].alerted && kaw.ambush_spike_timer > 1.2f);

        // 18B: Strict Weapon-vs-Enemy Immunity Matrix + ArmorRicochet (*TINK-BOING!*)
        GameWorld imw{};
        imw.load_level_index(9u, 20261225ULL);
        auto test_immunity = [&](CastKind kind, WeaponSlot w, f32 dist, bool expect_damage) {
            imw.targets.clear();
            imw.pending_sfx.clear();
            imw.fire_cooldown = 0.0f;
            TargetEntity e{};
            e.kind       = kind;
            e.max_joy    = 500.0f;
            e.base_pos   = imw.fps.eye_position() + imw.fps.camera_rotation().forward() * dist;
            e.pos        = e.base_pos;
            e.patrol_amp = 0.0f;
            imw.targets.push_back(e);
            imw.active_weapon = w;
            UnifiedInput fs{}; fs.fire_pulse = true;
            imw.step(fs, cfg);
            bool ricochet = false;
            for (const auto& s : imw.pending_sfx) if (s.kind == SfxKind::ArmorRicochet) ricochet = true;
            if (expect_damage) {
                CHECK(imw.targets[0].joy > 1.0f && !ricochet);
            } else {
                CHECK(imw.targets[0].joy < 0.01f && ricochet);
            }
        };
        test_immunity(CastKind::CandyCane, WeaponSlot::ChristmasFlute, 8.0f, true);
        test_immunity(CastKind::GigglyElf, WeaponSlot::ChristmasFlute, 8.0f, false);  // Elf immune to Flute!
        test_immunity(CastKind::GigglyElf, WeaponSlot::CandyThrower,   8.0f, true);   // Candy beats Elf!
        test_immunity(CastKind::Penguin,   WeaponSlot::CandyThrower,   8.0f, false);  // Penguin immune to Candy!
        test_immunity(CastKind::Penguin,   WeaponSlot::PartyPopper,    8.0f, true);   // Popper beats Penguin!
        test_immunity(CastKind::PolarBear, WeaponSlot::ChristmasFlute, 8.0f, false);  // Bear immune to Flute!
        test_immunity(CastKind::PolarBear, WeaponSlot::CandyThrower,   8.0f, false);  // Bear immune to Candy!
        test_immunity(CastKind::PolarBear, WeaponSlot::PartyPopper,    8.0f, false);  // Bear immune to Popper!
        test_immunity(CastKind::PolarBear, WeaponSlot::WhippedCreamLauncher, 8.0f, true);  // Cream BFG crushes Bear!

        // 18C: Strict Level-Gated Arsenal (Zero Soft-Locks & Replay Strips Higher Weapons!)
        LevelData l1d{}, l2d{}, l7d{};
        generate_level_by_index(1u, 20261225ULL, l1d);
        generate_level_by_index(2u, 20261225ULL, l2d);
        generate_level_by_index(7u, 20261225ULL, l7d);
        for (const auto& pk : l1d.pickups) {
            CHECK(pk.kind != PickupKind::PartyConfettiBox && pk.kind != PickupKind::ConfettiGrenadeCrate && pk.kind != PickupKind::WhippedCreamTank);
        }
        for (const auto& t : l1d.targets) {
            CHECK(t.kind == CastKind::CandyCane || t.kind == CastKind::GigglyElf);  // L1 zero unwinnable foes!
        }
        for (const auto& pk : l2d.pickups) {
            CHECK(pk.kind != PickupKind::ConfettiGrenadeCrate && pk.kind != PickupKind::WhippedCreamTank);
        }
        bool l7_has_bfg_vault = false;
        for (const auto& pk : l7d.pickups) if (pk.kind == PickupKind::WhippedCreamTank) l7_has_bfg_vault = true;
        CHECK(l7_has_bfg_vault);
        GameWorld stripw{};
        stripw.load_level_index(8u, 20261225ULL);
        CHECK(stripw.has_weapon(WeaponSlot::WhippedCreamLauncher));
        stripw.load_level_index(1u, 20261225ULL);
        CHECK(stripw.has_weapon(WeaponSlot::ChristmasFlute) && !stripw.has_weapon(WeaponSlot::CandyThrower) && !stripw.has_weapon(WeaponSlot::WhippedCreamLauncher));

        // 18D: All 7 Reality-Bending FX Modes + F4 Cycle + flags_pad[1] Packing + Indoor Blizzard Snow!
        GameWorld m4fx{};
        m4fx.load_level_index(4u, 20261225ULL);  // Dry indoor factory!
        m4fx.targets.clear(); m4fx.pickups.clear(); m4fx.level.special_props.clear();
        m4fx.level.keys.clear(); m4fx.level.locked_doors.clear();
        std::vector<PbrVertex> dry_v, bliz_v;
        std::vector<u32> dry_i, bliz_i;
        m4fx.build_dynamic_mesh(m4fx.curr_cam_pos, m4fx.curr_cam_rot, dry_v, dry_i);

        // Activate Blizzard (5), Noir (6), Flat 2D (7) -> check flags_pad[1] byte packing & indoor blizzard snow!
        m4fx.toggle_special_fx(5u);
        m4fx.toggle_special_fx(6u);
        m4fx.toggle_special_fx(7u);
        m4fx.step(idle, cfg);
        SceneUniforms u4{};
        m4fx.fill_scene_uniforms(cfg, m4fx.curr_cam_pos, m4fx.curr_cam_rot, 16.0f / 9.0f, false, 2, u4);
        CHECK((u4.flags_pad[1] & 0xFFu) > 200u);          // Blizzard Snowstorm weight packed!
        CHECK(((u4.flags_pad[1] >> 8u) & 0xFFu) > 200u);  // 1940s Holiday Noir B&W packed!
        CHECK(((u4.flags_pad[1] >> 16u) & 0xFFu) > 200u); // Flat 2D Comic Mode packed!
        m4fx.build_dynamic_mesh(m4fx.curr_cam_pos, m4fx.curr_cam_rot, bliz_v, bliz_i);
        CHECK(bliz_v.size() > dry_v.size() + 180u);       // Dense Blizzard 3D Snowstorm active even indoors!
        // Cycle all 7 modes + All-Off (8 presses total) via F4 (slot 8) cleanly back to 0!
        for (int c = 0; c < 8; ++c) m4fx.toggle_special_fx(8u);
        CHECK(m4fx.fx_cycle_cursor == 0u);

        // 18E: Adaptive Home-Theater 40-60 Hz Low-Vitality Heartbeat, 40 Hz Danger Tension, Concert-Pitch Tempo & Visual-Matched FX Audio!
        GameWorld atw{};
        atw.load_level_index(10u, 20261225ULL);
        atw.crumb_meter = 15.0f;  // Critical low vitality -> strong 40-60 Hz LUB-DUB heartbeat + CRT RGB pink noise!
        atw.fx_halluc_timer = 6.0f;
        atw.fx_noir_timer   = 6.0f;
        // Move Santa close to trigger boss atmosphere telemetry
        atw.targets.back().pos = atw.fps.pos + Vec3{18.0f, 0.0f, 0.0f};
        AudioAtmosphere aa = atw.compute_audio_atmosphere(true);
        CHECK(aa.low_vitality > 0.80f);
        CHECK(aa.boss > 0.65f && aa.has_threat);
        CHECK(aa.fx_halluc > 0.90f && aa.fx_crt_rgb > 0.50f && aa.fx_noir > 0.90f);
        // Inactive during pause menu / cutscenes -> clean silence!
        AudioAtmosphere aa_menu = atw.compute_audio_atmosphere(false);
        CHECK(aa_menu.low_vitality == 0.0f && aa_menu.boss == 0.0f && aa_menu.fx_halluc == 0.0f);

        // 1) Dynamic Concert-Pitch Tempo Escalation: Danger+Boss advances music_position_samples() faster than Calm!
        SoundEngine se_calm{}, se_tense{};
        se_calm.set_volumes(0.95f, 0.85f, 0.0f);
        se_tense.set_volumes(0.95f, 0.85f, 0.0f);
        se_calm.set_track(MusicTrack::Level1_JingleBells);
        se_tense.set_track(MusicTrack::Level1_JingleBells);
        AudioAtmosphere calm_a{}, tense_a{};
        tense_a.tension = 0.95f;
        tense_a.boss    = 1.00f;
        se_calm.set_atmosphere(calm_a);
        se_tense.set_atmosphere(tense_a);
        std::vector<f32> abuf(24000u * 12u, 0.0f);  // 0.5s @ 48 kHz 7.1.4!
        se_calm.render_interleaved_f32(abuf.data(), 24000u, 12u, SpatialAudioMode::Spherical);
        se_tense.render_interleaved_f32(abuf.data(), 24000u, 12u, SpatialAudioMode::Spherical);
        CHECK(se_tense.music_position_samples() > se_calm.music_position_samples() * 1.14);  // Smooth tempo acceleration!

        // 2) Low-Vitality 40-60 Hz LFE Heartbeat & 40 Hz Danger Swell pump pure sub-bass straight into .1 LFE (ch[3])!
        SoundEngine se_hb{};
        se_hb.set_volumes(1.0f, 0.0f, 0.0f);  // Music & SFX muted -> isolate pure Atmosphere LFE!
        se_hb.set_track(MusicTrack::Silent);
        AudioAtmosphere hb_a{};
        hb_a.low_vitality = 1.0f;
        hb_a.tension      = 0.85f;
        hb_a.has_threat   = true;
        hb_a.threat_pos   = {8.0f, 0.0f, 0.0f};  // Hidden threat lurking to player's RIGHT (+X)!
        ListenerPose alp{}; alp.pos = {0, 0, 0}; alp.rot = Quat::identity();
        se_hb.set_listener(alp);
        se_hb.set_atmosphere(hb_a);
        se_hb.render_interleaved_f32(abuf.data(), 24000u, 12u, SpatialAudioMode::Spherical);
        f32 hb_lfe_e = 0.0f, drone_l_e = 0.0f, drone_r_e = 0.0f;
        for (u32 f = 0; f < 24000u; ++f) {
            f32 s = abuf[f * 12u + 3u];
            hb_lfe_e += s * s;
            drone_l_e += abuf[f * 12u + 6u] * abuf[f * 12u + 6u];  // Side-Left
            drone_r_e += abuf[f * 12u + 7u] * abuf[f * 12u + 7u];  // Side-Right
        }
        CHECK(hb_lfe_e > 18.0f);            // Visceral 40-60 Hz heartbeat + 40 Hz swell on Home Theater .1 LFE!
        CHECK(drone_r_e > drone_l_e * 2.5f); // Spherical foreboding drone localizes strongly to Right surround!

        // 3) Hallucination Mode: Dual 360-deg Circling Doppler Swooshes across Surrounds & Overhead Ceiling Atmos!
        SoundEngine se_hal{};
        se_hal.set_volumes(1.0f, 0.0f, 0.0f);
        se_hal.set_track(MusicTrack::Silent);
        AudioAtmosphere hal_a{}; hal_a.fx_halluc = 1.0f;
        se_hal.set_atmosphere(hal_a);
        se_hal.render_interleaved_f32(abuf.data(), 24000u, 12u, SpatialAudioMode::Spherical);
        f32 sur_e = 0.0f, ceil_e = 0.0f;
        for (u32 f = 0; f < 24000u; ++f) {
            for (u32 c = 4u; c <= 7u; ++c)  sur_e  += abuf[f * 12u + c] * abuf[f * 12u + c];
            for (u32 c = 8u; c <= 11u; ++c) ceil_e += abuf[f * 12u + c] * abuf[f * 12u + c];
        }
        CHECK(sur_e > 0.25f && ceil_e > 0.20f);  // Audible swirling swooshes orbiting surrounds & ceiling!

        // 4) Classic CRT / RGB Mode: Warm Voss Pink Noise (low-freq energy > high-freq diff energy) + 60 Hz Hum!
        SoundEngine se_crt{};
        se_crt.set_volumes(1.0f, 0.0f, 0.0f);
        se_crt.set_track(MusicTrack::Silent);
        AudioAtmosphere crt_a{}; crt_a.fx_crt_rgb = 1.0f;
        se_crt.set_atmosphere(crt_a);
        se_crt.render_interleaved_f32(abuf.data(), 24000u, 12u, SpatialAudioMode::Spherical);
        f32 sig_e = 0.0f, diff_e = 0.0f, prev_s = 0.0f;
        for (u32 f = 0; f < 24000u; ++f) {
            f32 s = abuf[f * 12u + 0u];
            sig_e  += s * s;
            diff_e += (s - prev_s) * (s - prev_s);
            prev_s = s;
        }
        CHECK(sig_e > 0.25f && sig_e > diff_e * 1.8f);  // True warm pink-noise spectral tilt (not harsh white static)!
    }

    // ==================== 19. M4.1 ZERO-JUMP STAIRS + GUARDRAILS, UPPER-LEVEL LOOT/SNIPERS, ARMOR TIERS, 4 POWER-UPS, WHEEL & BACKSTORY/CREDITS ====================
    {
        // 19A: Zero-Jump Exterior Stair Climb + Candy-Cane Top Backstop Guardrail Catch!
        GameWorld sw{};
        sw.load_level_index(1u, 20261225ULL);
        // Place player right at bottom of L1 SW Sniper House exterior staircase (cx=-21.5, cz=15.0, hw=4, hd=4, West stair sx=-26.67, climbs +Z->-Z)
        sw.fps.reset({-26.55f, 0.56f, 19.8f}, 0.0f);
        UnifiedInput climb{};
        climb.move_fwd     = 1.0f;
        climb.sprint_boost = true;
        climb.jump         = false;  // STRICTLY ZERO JUMPING!
        f32 max_y = 0.0f;
        for (int i = 0; i < 160; ++i) {
            sw.step(climb, cfg);
            if (sw.fps.pos.y > max_y) max_y = sw.fps.pos.y;
        }
        CHECK(max_y >= 5.20f);             // Climbs smoothly all the way to the 4.80m rooftop (+0.55m radius = 5.35m) with ZERO jumping!
        CHECK(sw.fps.pos.y >= 5.15f);      // Still standing safely on the top landing (caught by Candy-Cane backstop guardrail!)
        CHECK(sw.fps.pos.z >= 10.20f);     // Never overshot off the far end of the exterior stairs!

        // 19B: Upper Levels Populated Across ALL 7 FPS Maps (Snipers + High-Value Power-Ups on rooftops/2nd-3rd stories!)
        const u32 fps_lvls[7] = {1u, 2u, 4u, 6u, 7u, 9u, 10u};
        for (u32 lv : fps_lvls) {
            GameWorld uw{};
            uw.load_level_index(lv, 20261225ULL);
            u32 upper_snipers = 0u, upper_pickups = 0u;
            for (const auto& t : uw.targets)  if (t.pos.y >= 4.2f)      ++upper_snipers;
            for (const auto& p : uw.pickups)  if (p.base_pos.y >= 4.2f) ++upper_pickups;
            CHECK(upper_snipers >= 4u);
            CHECK(upper_pickups >= 4u);
        }

        // 19C: Progressive 3D Character Armor Tiers (L1-L2 unarmored -> L4 Tin -> L7 Glacial Ice -> L10 Royal Gold!)
        {
            GameWorld w1{}, w4{}, w7{}, w10{};
            w1.load_level_index(1u, 20261225ULL);
            w4.load_level_index(4u, 20261225ULL);
            w7.load_level_index(7u, 20261225ULL);
            w10.load_level_index(10u, 20261225ULL);
            u8 max_a1 = 0u, max_a4 = 0u, max_a7 = 0u, max_a10 = 0u;
            for (const auto& t : w1.targets)  if (t.armor_tier > max_a1)  max_a1  = t.armor_tier;
            for (const auto& t : w4.targets)  if (t.armor_tier > max_a4)  max_a4  = t.armor_tier;
            for (const auto& t : w7.targets)  if (t.armor_tier > max_a7)  max_a7  = t.armor_tier;
            for (const auto& t : w10.targets) if (t.armor_tier > max_a10) max_a10 = t.armor_tier;
            CHECK(max_a1 == 0u && max_a4 >= 1u && max_a7 >= 2u && max_a10 >= 3u);

            // Sculpted 3D armor plates/helms/pauldrons add visible 3D mesh geometry!
            std::vector<PbrVertex> v0, v3;
            std::vector<u32> i0, i3;
            sculpt_character(v0, i0, CastKind::GigglyElf, {0, 1, 0}, 0.0f, 0.0f, 0.0f, false, EnemyAiState::Patrol, 0.0f, 1u, 0u);
            sculpt_character(v3, i3, CastKind::GigglyElf, {0, 1, 0}, 0.0f, 0.0f, 0.0f, false, EnemyAiState::Patrol, 0.0f, 1u, 3u);
            CHECK(v3.size() > v0.size() + 60u);

            // Tin-Plate Armored CandyCane resists Christmas Flute (needs CandyThrower [2]+)
            CHECK(weapon_can_affect_cast(WeaponSlot::ChristmasFlute, CastKind::CandyCane, 1u, 10.0f, 0u));
            CHECK(!weapon_can_affect_cast(WeaponSlot::ChristmasFlute, CastKind::CandyCane, 1u, 10.0f, 1u));
            CHECK(weapon_can_affect_cast(WeaponSlot::CandyThrower, CastKind::CandyCane, 1u, 10.0f, 1u));
        }

        // 19D: 4 New Bonus Power-Ups (Frost Shield Bell, Rapid-Fire Candy Clock, Spring Boots Box, Magnet Star Charm!)
        {
            GameWorld pw{};
            pw.load_level_index(1u, 20261225ULL);
            pw.pickups.clear();
            Vec3 p0 = pw.fps.pos;
            // 1) Frost Shield Bell (+60 Cyan Overshield absorbs nibbles before Crumbs + No-Waste at 100%!)
            pw.pickups.push_back({PickupKind::FrostShieldBell, p0, p0, true, 0.0f});
            UnifiedInput idle{};
            pw.step(idle, cfg);
            CHECK(pw.shield_meter >= 59.0f);
            pw.shield_meter = 100.0f;
            pw.pickups.push_back({PickupKind::FrostShieldBell, p0, p0, true, 0.0f});
            pw.step(idle, cfg);
            CHECK(pw.pickups.back().active);  // Smart No-Waste: stays glowing on the floor when Shield == 100%!
            pw.pickups.pop_back();
            pw.shield_meter = 60.0f;
            pw.crumb_meter = 100.0f;
            pw.record_nibble(0, 20.0f);
            CHECK(pw.crumb_meter > 99.5f && pw.shield_meter < 50.0f);

            // 2) Rapid-Fire Candy Clock (stashes into Utility Belt -> pop on-demand with 'F' for 2.1x fire rate!)
            pw.pickups.push_back({PickupKind::RapidFireCandyClock, p0, p0, true, 0.0f});
            pw.step(idle, cfg);
            CHECK(pw.belt_clock == 1u && pw.rapid_fire_timer <= 0.01f);
            UnifiedInput use_clk{}; use_clk.belt_use = true;
            pw.step(use_clk, cfg);
            CHECK(pw.belt_clock == 0u && pw.rapid_fire_timer > 11.5f);
            UnifiedInput fire{};
            fire.fire_pulse = true;
            pw.step(fire, cfg);
            CHECK(pw.fire_cooldown > 0.0f && pw.fire_cooldown < 0.095f);

            // 3) Spring Boots Box (stashes in Utility Belt -> pop on demand right before a rooftop jump!)
            pw.fps.reset({0.0f, 0.56f, 10.0f}, 0.0f);
            pw.pickups.push_back({PickupKind::SpringBootsBox, {0.0f, 0.56f, 10.0f}, {0.0f, 0.56f, 10.0f}, true, 0.0f});
            for (int i = 0; i < 20; ++i) pw.step(idle, cfg);
            CHECK(pw.belt_boots == 1u && pw.spring_boots_timer <= 0.01f && pw.fps.grounded);
            UnifiedInput use_boots{}; use_boots.belt_use = true;
            pw.step(use_boots, cfg);
            CHECK(pw.belt_boots == 0u && pw.spring_boots_timer > 14.0f);
            UnifiedInput jmp{}; jmp.jump = true;
            f32 base_y = pw.fps.pos.y, jump_peak = base_y;
            pw.step(jmp, cfg);
            for (int i = 0; i < 45; ++i) {
                pw.step(idle, cfg);
                if (pw.fps.pos.y > jump_peak) jump_peak = pw.fps.pos.y;
            }
            CHECK(jump_peak - base_y > 3.8f);  // Normal jump is ~1.76m; Spring Boots launches ~4.5m!

            // 3B) Duke-3D Portable Warm Milk Flask (banks at 100% HP, leaves untouched at 100%+100%, sips ONLY what's needed!)
            pw.pickups.clear();
            pw.crumb_meter = 100.0f;
            pw.belt_milk_reserve = 0.0f;
            pw.pickups.push_back({PickupKind::WarmMilkMug, pw.fps.pos, pw.fps.pos, true, 0.0f});
            pw.step(idle, cfg);
            CHECK(!pw.pickups[0].active && pw.belt_milk_reserve >= 29.5f);
            pw.pickups.push_back({PickupKind::WarmMilkMug, pw.fps.pos, pw.fps.pos, true, 0.0f});
            pw.step(idle, cfg);
            CHECK(pw.belt_milk_reserve >= 59.5f);
            pw.crumb_meter = 75.0f;
            UnifiedInput sip{}; sip.belt_quick_milk = true;
            pw.step(sip, cfg);
            CHECK(pw.crumb_meter > 99.5f && pw.belt_milk_reserve >= 34.5f && pw.belt_milk_reserve <= 35.5f);
            // Belt cycling ('G') + cross-level persistence (L1 -> L2 keeps stashed items!)
            pw.belt_cocoa = 1u;
            pw.belt_selected = BeltSlot::MilkFlask;
            UnifiedInput cyc{}; cyc.belt_cycle = 1;
            pw.step(cyc, cfg);
            CHECK(pw.belt_selected == BeltSlot::SuperCocoa);
            pw.load_level_index(2u, 20261225ULL);
            CHECK(pw.belt_cocoa == 1u && pw.belt_milk_reserve >= 34.5f);
            pw.load_level_index(1u, 20261225ULL);
            pw.fps.reset({0.0f, 0.56f, 10.0f}, 0.0f);

            // 4) North Star Magnet Charm (13.5m pickup pull + 2x score!)
            pw.pickups.clear();
            u32 score_before = pw.score;
            pw.pickups.push_back({PickupKind::MagnetStarCharm, pw.fps.pos, pw.fps.pos, true, 0.0f});
            pw.pickups.push_back({PickupKind::GoldenStarCookie, pw.fps.pos + Vec3{9.0f, 0.0f, 0.0f}, pw.fps.pos + Vec3{9.0f, 0.0f, 0.0f}, true, 0.0f});
            for (int i = 0; i < 90; ++i) pw.step(idle, cfg);
            CHECK(pw.magnet_star_timer > 12.0f);
            CHECK(!pw.pickups[1].active);              // Magnet pulled the 9m-away cookie straight into Ginger!
            CHECK(pw.score >= score_before + 600u);    // 2x score multiplier active!
        }

        // 19E: Mouse Scroll Wheel / Gamepad Weapon Cycling (cycles strictly through unlocked weapons & wraps!)
        {
            GameWorld ww{};
            ww.load_level_index(2u, 20261225ULL);  // L2 starts with Flute + CandyThrower unlocked
            CHECK(ww.active_weapon == WeaponSlot::ChristmasFlute);
            UnifiedInput wh_up{}; wh_up.weapon_cycle = 1;
            ww.step(wh_up, cfg);
            CHECK(ww.active_weapon == WeaponSlot::CandyThrower);
            ww.step(wh_up, cfg);
            CHECK(ww.active_weapon == WeaponSlot::ChristmasFlute);  // Wraps cleanly skipping locked slots!

            GameWorld ww8{};
            ww8.load_level_index(8u, 20261225ULL);  // L8 has all 5 weapons unlocked
            UnifiedInput wh_dn{}; wh_dn.weapon_cycle = -1;
            ww8.step(wh_dn, cfg);
            CHECK(ww8.active_weapon == WeaponSlot::WhippedCreamLauncher);  // Reverse wrap Flute -> BFG!
        }

        // 19F: CDInteractive Opening Backstory + Hidden Secret Credits Hall of Fame ("CDI" / CDi crest / F12)!
        {
            GameWorld cw{};
            cw.load_level_index(1u, 20261225ULL);
            UiState cui{};
            std::vector<UiVertex> uiv;

            // Opening Backstory (3 animated chapters!)
            cui.start_opening_backstory();
            CHECK(cui.cutscene == CutsceneMode::OpeningBackstory);
            cui.cutscene_time = 0.5f;
            build_hud_and_menu_ui(cw, cfg, cui, 1.777f, 60.0f, "HDR", uiv);
            CHECK(uiv.size() > 600u);
            MenuEvents nxt{}; nxt.any_key = KeyCode::Space;
            CHECK(cui.step_cutscene(nxt, 0.5f));   // Page 1 -> Page 2
            CHECK(cui.cutscene_time >= 7.2f);
            CHECK(cui.step_cutscene(nxt, 0.5f));   // Page 2 -> Page 3
            CHECK(cui.cutscene_time >= 14.4f);
            CHECK(!cui.step_cutscene(nxt, 0.5f));  // Page 3 -> Done!
            CHECK(cui.cutscene == CutsceneMode::None);

            // Hidden Secret Credits unlocked via typing "C-D-I" inside Config Menu!
            cui.menu_open = true;
            cui.page      = MenuPage::Main;
            MenuEvents ec{}, ed{}, ei{};
            ec.any_key = KeyCode::C; ed.any_key = KeyCode::D; ei.any_key = KeyCode::I;
            CHECK(!cui.handle_menu(ec, cfg, 0.016f).open_secret_credits);
            CHECK(!cui.handle_menu(ed, cfg, 0.016f).open_secret_credits);
            CHECK(cui.handle_menu(ei, cfg, 0.016f).open_secret_credits);

            // Render Hidden CDInteractive Credits Hall of Fame (Javier Huerta + fjhuerta@gmail.com + Antigravity)!
            cui.start_secret_credits();
            CHECK(cui.cutscene == CutsceneMode::SecretCredits);
            cui.cutscene_time = 1.0f;
            build_hud_and_menu_ui(cw, cfg, cui, 1.777f, 60.0f, "HDR", uiv, "ATMOS 7.1.4", "XBOX/XINPUT P1");
            CHECK(uiv.size() > 1200u);
            MenuEvents esc{}; esc.toggle_menu = true;
            CHECK(!cui.step_cutscene(esc, 0.5f));
            CHECK(cui.cutscene == CutsceneMode::None);
        }
    }

    // ==================== 20. M4.2 TEXTURE2DARRAY TOKSVIG MIPMAPS, 16X ANISO, FXAA, RCAS & SSAA SUPERSAMPLING ====================
    {
        // 20A: Multi-threaded 8-layer x 8-mip Texture2DArray generation with Toksvig normal-to-roughness AA!
        ProceduralAtlas pa{};
        bake_christmas_texture_atlas(pa);
        PbrTextureArrayMips mips{};
        build_pbr_texture_array_mips(pa, mips);
        for (u32 layer = 0; layer < PbrTextureArrayMips::kLayers; ++layer) {
            for (u32 m = 0; m < PbrTextureArrayMips::kMipLevels; ++m) {
                u32 dim = max_val(1u, PbrTextureArrayMips::kBaseSize >> m);
                CHECK(mips.albedo_mips[layer][m].size() == static_cast<std::size_t>(dim) * dim * 4u);
                CHECK(mips.normal_mips[layer][m].size() == static_cast<std::size_t>(dim) * dim * 4u);
            }
            // Mip 7 (1x1) average roughness should be >= Mip 0 minimum roughness (Toksvig variance prevents specular shimmer!)
            u8 min_r0 = 255u;
            for (std::size_t k = 2; k < mips.normal_mips[layer][0].size(); k += 4) {
                if (mips.normal_mips[layer][0][k] < min_r0) min_r0 = mips.normal_mips[layer][0][k];
            }
            CHECK(mips.normal_mips[layer][7][2] >= min_r0);
        }

        // 20B: Config roundtrip for tex_filter, fxaa_enabled, rcas_sharpen & render_scale_pct + SceneUniforms bit packing!
        Config m42{};
        CHECK(m42.tex_filter == TexFilterMode::Aniso16x);
        CHECK(m42.fxaa_enabled && m42.rcas_sharpen && m42.render_scale_pct == 100u);
        CHECK(parse_config_text("tex_filter = trilinear\nfxaa_enabled = off\nrcas_sharpen = on\nrender_scale_pct = 150\n", m42));
        CHECK(m42.tex_filter == TexFilterMode::Trilinear && !m42.fxaa_enabled && m42.rcas_sharpen && m42.render_scale_pct == 150u);

        GameWorld sw{};
        sw.load_level_index(1u, 20261225ULL);
        SceneUniforms su{};
        sw.fill_scene_uniforms(m42, sw.curr_cam_pos, sw.curr_cam_rot, 1.777f, true, 0u, su);
        CHECK((su.flags_pad[0] & (1u << 21u)) == 0u);              // fxaa_enabled = off
        CHECK((su.flags_pad[0] & (1u << 22u)) != 0u);              // rcas_sharpen = on
        CHECK(((su.flags_pad[0] >> 23u) & 0x1FFu) == 150u);        // render_scale_pct = 150% SSAA!

        // 20C: Advanced Menu live cycling for Texture Filter (row 10), AA+Sharpen (row 11) & Supersampling (row 12)!
        UiState aui{};
        aui.menu_open = true;
        aui.page      = MenuPage::Advanced;
        MenuEvents right_ev{}; right_ev.nav_right = true;
        aui.cursor = 10; aui.handle_menu(right_ev, m42, 0.016f);
        CHECK(m42.tex_filter == TexFilterMode::Aniso16x);
        aui.cursor = 11; aui.handle_menu(right_ev, m42, 0.016f);  // RCAS only -> OFF
        CHECK(!m42.fxaa_enabled && !m42.rcas_sharpen);
        aui.cursor = 12; aui.handle_menu(right_ev, m42, 0.016f);  // 150% -> 200% SSAA!
        CHECK(m42.render_scale_pct == 200u);
        std::vector<UiVertex> av;
        build_hud_and_menu_ui(sw, m42, aui, 1.777f, 120.0f, "HDR10", av);
        CHECK(av.size() > 1000u);
    }
}

void test_m2_partymatch_and_campaign_locks() {
    using namespace cd;
    Config cfg{};
    UnifiedInput idle{};
    (void)cfg;

    // ==================== 21. M2 REAL 16P INTERNET/LAN UDP + STUN + SEALED EXITS + DEV MODE + REINDEER ENDING ====================
    {
        // 21A: BitStream Codec — 29-bit Smallest-Three Quaternion, 16-bit Octahedral Vec, Signed Delta & Seq Wrap!
        u8 pkt[64]{};
        BitWriter bw(pkt, sizeof(pkt));
        Quat q_orig = Quat::normalize(Quat::from_axis_angle(normalize_or(Vec3{0.3f, 0.8f, -0.5f}), 1.73f));
        Vec3 v_orig = normalize_or(Vec3{-0.42f, 0.77f, -0.48f});
        bw.write_quat_smallest3(q_orig);
        bw.write_unit_vec_oct16(v_orig);
        bw.write_signed(-137, 9u);
        bw.write_signed(245, 9u);
        CHECK(bw.ok() && bw.bytes_written() <= 9u);

        BitReader br(pkt, bw.bytes_written());
        Quat q_dec = br.read_quat_smallest3();
        Vec3 v_dec = br.read_unit_vec_oct16();
        i32  d1    = br.read_signed(9u);
        i32  d2    = br.read_signed(9u);
        f32  q_dot = std::fabs(q_orig.w * q_dec.w + q_orig.x * q_dec.x + q_orig.y * q_dec.y + q_orig.z * q_dec.z);
        CHECK(q_dot > 0.9998f);
        CHECK(dot(v_orig, v_dec) > 0.999f);
        CHECK(d1 == -137 && d2 == 245);
        CHECK(seq_more_recent(10, 5) && !seq_more_recent(5, 10));
        CHECK(seq_more_recent(2, 65534) && !seq_more_recent(65534, 2));

        // 21B: RFC-5389 Google STUN XOR-MAPPED-ADDRESS Public Internet IP:Port Decoding!
        u8 stun_resp[32]{};
        stun_resp[0] = 0x01; stun_resp[1] = 0x01;
        stun_resp[2] = 0x00; stun_resp[3] = 0x0C;
        stun_resp[4] = 0x21; stun_resp[5] = 0x12; stun_resp[6] = 0xA4; stun_resp[7] = 0x42;
        stun_resp[20] = 0x00; stun_resp[21] = 0x20;
        stun_resp[22] = 0x00; stun_resp[23] = 0x08;
        stun_resp[24] = 0x00; stun_resp[25] = 0x01;
        u16 xport = static_cast<u16>(27125u ^ 0x2112u);
        u32 xip   = ((203u << 24) | (0u << 16) | (113u << 8) | 42u) ^ 0x2112A442u;
        stun_resp[26] = static_cast<u8>((xport >> 8) & 0xFFu);
        stun_resp[27] = static_cast<u8>(xport & 0xFFu);
        stun_resp[28] = static_cast<u8>((xip >> 24) & 0xFFu);
        stun_resp[29] = static_cast<u8>((xip >> 16) & 0xFFu);
        stun_resp[30] = static_cast<u8>((xip >> 8) & 0xFFu);
        stun_resp[31] = static_cast<u8>(xip & 0xFFu);
        NetAddr pub{};
        CHECK(UdpSocket::try_parse_stun_response(stun_resp, sizeof(stun_resp), pub));
        CHECK(pub.ipv4 == ((203u << 24) | (0u << 16) | (113u << 8) | 42u) && pub.port == 27125u);

        // 21C: Full 16-Player PartyMatch Simulation over VirtualNetBus at 200ms Ping + 20ms Jitter + 5% Packet Loss!
        VirtualNetBus bus{};
        bus.impair.latency_sec = 0.100;
        bus.impair.jitter_sec  = 0.020;
        bus.impair.loss_rate   = 0.05f;

        Config pm_cfg{};
        pm_cfg.pm_arena_level = 1u;
        pm_cfg.dm_max_players = 16u;
        pm_cfg.pm_bot_count   = 14u;
        pm_cfg.net_profile    = NetProfile::Auto;

        GameWorld host_w{}, cli_w{};
        host_w.party.vbus  = &bus;
        host_w.party.vaddr = {(10u << 24) | 1u, 27125u};
        cli_w.party.vbus   = &bus;
        cli_w.party.vaddr  = {(10u << 24) | 2u, 45123u};

        CHECK(host_w.start_partymatch_host(pm_cfg, 0x20261225ULL, false));
        CHECK(host_w.party.active_player_count() == 15u);
        CHECK(cli_w.join_partymatch_client("10.0.0.1:27125", pm_cfg));

        UnifiedInput h_in{}, c_in{};
        h_in.move_fwd = 0.8f;
        c_in.move_fwd = 0.9f;
        c_in.move_right = 0.3f;
        c_in.fire_pulse = true;

        f64 t_sec = 1.0;
        for (int tick = 0; tick < 360; ++tick) {
            t_sec += static_cast<f64>(kSimDt);
            host_w.step(h_in, pm_cfg);
            host_w.step_partymatch_net(t_sec, h_in, pm_cfg);
            cli_w.step(c_in, pm_cfg);
            cli_w.step_partymatch_net(t_sec, c_in, pm_cfg);
        }
        CHECK(cli_w.party.connected);
        CHECK(cli_w.party.level_seed == 0x20261225ULL && cli_w.party.arena_level == 1u);
        CHECK(host_w.party.active_player_count() == 16u);
        CHECK(cli_w.party.active_player_count() == 16u);
        CHECK(cli_w.party.stats.rtt_ms >= 120.0f);
        CHECK(cli_w.party.stats.kbps_in > 0.2f);
        CHECK(cli_w.party.stats.kbps_in <= 20.0f);
        CHECK(host_w.party.stats.kbps_out <= 20.0f);

        std::vector<PbrVertex> pm_v;
        std::vector<u32> pm_i;
        cli_w.build_dynamic_mesh(cli_w.curr_cam_pos, cli_w.curr_cam_rot, pm_v, pm_i);
        CHECK(pm_v.size() > 2500u && !pm_i.empty());
        cli_w.scoreboard_open = true;
        UiState pm_ui{};
        std::vector<UiVertex> sb_v;
        build_hud_and_menu_ui(cli_w, pm_cfg, pm_ui, 1.777f, 120.0f, "HDR", sb_v);
        CHECK(sb_v.size() > 1500u);

        // 21D: Real OS Loopback UDP Socket (`127.0.0.1`) Host + Client Handshake in 6DoF Arena!
        Config lo_cfg{};
        lo_cfg.pm_arena_level = 3u;
        lo_cfg.dm_max_players = 8u;
        lo_cfg.pm_bot_count   = 3u;
        lo_cfg.udp_port       = 0u;

        GameWorld lo_host{}, lo_cli{};
        CHECK(lo_host.start_partymatch_host(lo_cfg, 0x99887766ULL, false));
        CHECK(lo_host.party.sock.is_open() && lo_host.party.sock.bound_port != 0u);
        char lo_addr[32];
        std::snprintf(lo_addr, sizeof(lo_addr), "127.0.0.1:%u", static_cast<unsigned>(lo_host.party.sock.bound_port));
        CHECK(lo_cli.join_partymatch_client(lo_addr, lo_cfg));
        f64 l_t = 10.0;
        for (int tick = 0; tick < 90 && !lo_cli.party.connected; ++tick) {
            l_t += static_cast<f64>(kSimDt);
            lo_host.step_partymatch_net(l_t, idle, lo_cfg);
            lo_cli.step_partymatch_net(l_t, idle, lo_cfg);
        }
        CHECK(lo_cli.party.connected);
        CHECK(lo_cli.party.arena_level == 3u && lo_cli.party.arena_mode == LevelMode::Flight6DoF);
        CHECK(lo_cli.party.level_seed == 0x99887766ULL);
        lo_cli.leave_partymatch();
        lo_host.leave_partymatch();

        // 21E: Dev Mode Password Gate (`feb0375j$`) + Locked Campaign Level Progression + 6-Scene Reindeer Ending!
        Config dev_cfg{};
        CHECK(!dev_cfg.dev_mode_unlocked && dev_cfg.max_unlocked_level == 1u);
        UiState dui{};
        dui.menu_open = true;
        dui.page      = MenuPage::Main;
        // Trying to skip past L1 while locked stays strictly at L1!
        dui.cursor = 2;
        MenuEvents mr{}; mr.nav_right = true;
        dui.handle_menu(mr, dev_cfg, 0.016f);
        CHECK(dev_cfg.active_level == 1u);
        // Trying to watch Cartoon Ending before beating L10 is blocked!
        dui.cursor = 7;
        MenuEvents me{}; me.nav_enter = true;
        CHECK(!dui.handle_menu(me, dev_cfg, 0.016f).play_ending_now);

        // Wrong password rejected!
        dui.cursor = 8;
        dui.handle_menu(me, dev_cfg, 0.016f);
        CHECK(dui.typing_field == 4);
        for (const char* cp = "wrongpass"; *cp; ++cp) {
            MenuEvents ch{}; ch.typed_net_char = *cp;
            dui.handle_menu(ch, dev_cfg, 0.016f);
        }
        dui.handle_menu(me, dev_cfg, 0.016f);
        CHECK(!dev_cfg.dev_mode_unlocked);

        // Exact password `feb0375j$` unlocks Dev Mode & ALL 10 levels!
        dui.cursor = 8;
        dui.handle_menu(me, dev_cfg, 0.016f);
        CHECK(dui.typing_field == 4);
        for (const char* cp = "feb0375j$"; *cp; ++cp) {
            MenuEvents ch{}; ch.typed_net_char = *cp;
            dui.handle_menu(ch, dev_cfg, 0.016f);
        }
        dui.handle_menu(me, dev_cfg, 0.016f);
        CHECK(dev_cfg.dev_mode_unlocked);
        dui.cursor = 2;
        dui.handle_menu(mr, dev_cfg, 0.016f);
        CHECK(dev_cfg.active_level == 2u);

        // Render Scene 4 (Gingerbread Man Flying on Santa's Reindeer!) & Scene 6 (Credits w/ Arturo Garza!)
        dui.start_cartoon_ending();
        dui.cutscene_time = 20.5f;  // Scene 4: Flying on Santa's Reindeer!
        std::vector<UiVertex> rein_v;
        build_hud_and_menu_ui(host_w, dev_cfg, dui, 1.777f, 60.0f, "HDR", rein_v);
        CHECK(rein_v.size() > 1500u);
        dui.cutscene_time = 32.0f;  // Scene 6: Scrolling Credits w/ Special Thanks to Arturo Garza!
        build_hud_and_menu_ui(host_w, dev_cfg, dui, 1.777f, 60.0f, "HDR", rein_v);
        CHECK(rein_v.size() > 1200u);
    }
}

// ==================== 22. M5 DUKE-3D WORLD TOYS, L5/L8 MID-BOSSES, RUMBLE, HIT-MARKERS & RANK TALLY ====================
void test_m5_toys_bosses_and_ranks() {
    using namespace cd;
    Config cfg{};
    GameWorld w{};
    w.load_level_index(1u, 50501ULL);

    // 22A: Level 1 spawns Gumdrop Jump-Pads, Moving Candy Elevators, Ice Skating Patches & Crackable Secret Walls!
    CHECK(w.level.jump_pads.size() >= 4u);
    CHECK(w.level.elevators.size() >= 2u);
    CHECK(w.level.ice_patches.size() >= 1u);
    CHECK(w.level.crack_walls.size() >= 2u);

    // 22B: Gumdrop Jump-Pad launches Gingerbread Man skyward + emits haptic rumble!
    const auto jp = w.level.jump_pads[0];
    w.fps.reset({jp.pos.x, jp.pos.y + w.fps.radius + 0.05f, jp.pos.z}, 0.0f);
    UnifiedInput idle{};
    w.step(idle, cfg);
    CHECK(w.fps.vel.y > 12.0f);
    CHECK(w.rumble_high > 0.1f);

    // 22C: Moving Candy-Cane Elevator oscillates & carries standing player vertically!
    const auto el = w.level.elevators[0];
    f32 y_start = w.elev_y[0];
    w.fps.reset({el.base_pos.x, y_start + el.half_ext.y + w.fps.radius + 0.02f, el.base_pos.z}, 0.0f);
    w.fps.vel = {};
    for (int k = 0; k < 60; ++k) w.step(idle, cfg);
    CHECK(std::fabs(w.elev_y[0] - y_start) > 0.35f);

    // 22D: Slippery Ice Skating Patch engages low-friction glide & boosts skating momentum!
    const auto ip = w.level.ice_patches[0];
    w.fps.reset({ip.center.x + 18.0f, ip.y_level + w.fps.radius + 0.02f, ip.center.z - 10.0f}, 0.0f);
    w.fps.vel = {};
    UnifiedInput fwd{}; fwd.move_fwd = 1.0f;
    for (int k = 0; k < 25; ++k) w.step(fwd, cfg);
    CHECK(w.on_ice_now);
    f32 speed_before_release = length(Vec3{w.fps.vel.x, 0.0f, w.fps.vel.z});
    for (int k = 0; k < 20; ++k) w.step(idle, cfg);
    f32 speed_gliding = length(Vec3{w.fps.vel.x, 0.0f, w.fps.vel.z});
    CHECK(speed_before_release > 5.0f && speed_gliding > speed_before_release * 0.50f);  // True low-friction ice glide!

    // 22E: Crackable Secret Wall shatters, removes solid collider, spawns reward pickup & awards +1000 PTS!
    std::size_t pickups_before = w.pickups.size();
    std::size_t cols_before    = w.active_colliders.size();
    u32 score_before           = w.score;
    bool broke = w.damage_crack_wall(0u, 150.0f, w.level.crack_walls[0].reward_pos);
    CHECK(broke);
    CHECK(w.crack_broken[0]);
    CHECK(w.pickups.size() == pickups_before + 1u);
    CHECK(w.active_colliders.size() == cols_before - 1u);
    CHECK(w.score >= score_before + 1000u);
    CHECK(w.hitmarker_timer > 0.0f);

    // 22F: Dedicated 6DoF Mid-Bosses on L5 (Clockwork Nutcracker Mech) & L8 (Queen Frost-Owl) lock the Map Piece!
    GameWorld w5{};
    w5.load_level_index(5u, 50505ULL);
    const TargetEntity* b5 = w5.active_boss();
    CHECK(b5 != nullptr && b5->kind == CastKind::NutcrackerMech);
    w5.dof6.reset(w5.level.map_piece_pos, Quat::identity());
    w5.step(idle, cfg);
    CHECK(!w5.map_piece_collected);  // Sealed while Nutcracker Mech is still grumpy!
    // Befriend Nutcracker Mech -> Map Piece unseals!
    for (auto& t : w5.targets) if (t.kind == CastKind::NutcrackerMech) t.is_ally = true;
    CHECK(w5.active_boss() == nullptr);
    w5.step(idle, cfg);
    CHECK(w5.map_piece_collected);

    GameWorld w8{};
    w8.load_level_index(8u, 50508ULL);
    const TargetEntity* b8 = w8.active_boss();
    CHECK(b8 != nullptr && b8->kind == CastKind::FrostOwlQueen);
    // Verify 3D sculpts for both Mid-Bosses & dynamic toys produce valid vertices!
    std::vector<PbrVertex> dv;
    std::vector<u32> di;
    w8.build_dynamic_mesh(b8->pos + Vec3{0.0f, 0.0f, 12.0f}, Quat::identity(), dv, di, 1.0f);
    CHECK(dv.size() > 600u && di.size() > 1000u);

    // 22G: End-of-Level Rank Tally (S/A/B/C) + config.ini level_ranks persistence roundtrip!
    for (auto& t : w.targets) t.is_ally = true;
    for (std::size_t s = 0; s < w.secret_found.size(); ++s) w.secret_found[s] = true;
    w.lives_lost_in_level = 0u;
    CHECK(w.compute_level_rank() == 'S');
    UiState tui{};
    tui.start_level_tally(w);
    CHECK(tui.cutscene == CutsceneMode::LevelTally);
    CHECK(tui.tally.rank == 'S');
    tui.cutscene_time = 2.0f;
    std::vector<UiVertex> tv;
    build_hud_and_menu_ui(w, cfg, tui, 1.777f, 60.0f, "HDR", tv);
    CHECK(tv.size() > 1000u);

    cfg.level_ranks[0] = 'S';
    cfg.level_ranks[4] = 'A';
    cfg.level_ranks[7] = 'B';
    CHECK(save_config("build/test_m5_ranks.ini", cfg));
    Config loaded{};
    CHECK(load_config("build/test_m5_ranks.ini", loaded));
    CHECK(loaded.level_ranks[0] == 'S' && loaded.level_ranks[4] == 'A' && loaded.level_ranks[7] == 'B');
}

// ==================== 23. M6 DYNAMIC 3D SPLAT DECALS, RING BUFFER & CONTACT AO UNIFORMS ====================
void test_m6_decals_and_visuals() {
    using namespace cd;
    Config cfg{};
    GameWorld w{};
    w.load_level_index(1u, 60601ULL);
    w.weapons_owned_mask = 0x1Fu;
    w.ammo_cream         = 8;
    w.active_weapon      = WeaponSlot::WhippedCreamLauncher;
    w.fps.reset({0.0f, 1.3f, 22.0f}, 0.0f);
    w.fps.pitch = -0.55f;  // Aim straight down at the snow floor!
    UnifiedInput fire{}; fire.fire_pulse = true;
    w.step(fire, cfg);
    CHECK(w.decals.size() >= 1u);
    CHECK(w.decals.back().kind == 3u);  // Whipped-Cream BFG splat decal!
    CHECK(w.decals.back().normal.y > 0.8f);

    // Verify ring-buffer hard cap at 64 decals & clean mesh emission!
    for (int i = 0; i < 80; ++i) {
        w.spawn_decal({static_cast<f32>(i % 8) - 4.0f, 0.0f, 18.0f}, {0.0f, 1.0f, 0.0f}, 0.65f, static_cast<u8>(i % 5));
    }
    CHECK(w.decals.size() == 64u);
    std::vector<PbrVertex> dv;
    std::vector<u32> di;
    w.build_dynamic_mesh(w.curr_cam_pos, w.curr_cam_rot, dv, di, 1.0f);
    CHECK(dv.size() > 500u && di.size() > 500u);

    // Verify quality flag bits for Analytic Contact AO + Volumetric Aurora/Moon God-Rays pack cleanly!
    SceneUniforms u{};
    cfg.graphics_quality = GraphicsQuality::High;
    w.fill_scene_uniforms(cfg, w.curr_cam_pos, w.curr_cam_rot, 1.777f, true, 0u, u);
    CHECK(((u.flags_pad[0] >> 19u) & 3u) == 2u);
    CHECK(u.counts[1] > 0u);  // Nearest 24 AABB occluders populated for analytic contact SSAO!
}

void test_m8_demoscene_and_atmos_masterpiece() {
    using namespace cd;
    // 1. Verify all 7 brand-new 48 kHz procedural Foley / Toy / Atmos Flyover SFX synthesize clean non-silent audio!
    SoundEngine eng{};
    eng.set_volumes(0.95f, 0.0f, 1.0f);
    eng.set_track(MusicTrack::Silent);
    std::vector<i16> pcm(4096 * 2);
    auto peak_of = [&]() -> i32 {
        i32 pk = 0;
        for (i16 s : pcm) { i32 a = s < 0 ? -static_cast<i32>(s) : static_cast<i32>(s); if (a > pk) pk = a; }
        return pk;
    };
    const SfxKind new_sfx[7] = {
        SfxKind::FootstepSnow, SfxKind::FootstepWood, SfxKind::IceSkateGlide,
        SfxKind::JumpPadBoing, SfxKind::WallCrumble,  SfxKind::HitMarkerTick,
        SfxKind::SleighFlyover,
    };
    for (int k = 0; k < 7; ++k) {
        eng.play_2d(new_sfx[k], 1.0f, 1.0f, static_cast<u8>(k));
        eng.render_stereo_i16(pcm.data(), 4096);
        CHECK(peak_of() > 600);
    }

    // 2. Verify live audio-reactive beat & treble meters + C64 SID 50 Hz PAL arpeggios + pause-menu low-pass muffle!
    eng.set_volumes(0.95f, 0.90f, 0.90f);
    eng.set_track(MusicTrack::Disco8Bit);
    eng.render_stereo_i16(pcm.data(), 4096);
    CHECK(eng.live_beat_energy() > 0.01f || eng.live_treble_energy() > 0.01f);
    AudioAtmosphere menu_atmo{};
    menu_atmo.menu_muffle = true;
    eng.set_atmosphere(menu_atmo);
    eng.render_stereo_i16(pcm.data(), 4096);
    CHECK(peak_of() > 200);

    // 3. Verify real-time 5-ray acoustic room probe (SnowPlaza outdoors vs GingerbreadHall indoors) & uniform packing!
    Config cfg{};
    GameWorld w{};
    w.load_level_index(1u, 20261225ULL);
    // Open snowy village square (outside the roofed Entry Foyer) -> SnowPlaza!
    w.curr_cam_pos = {0.0f, 1.6f, -16.0f};
    f32 ind_out = 0.0f;
    CHECK(w.compute_acoustic_biome(&ind_out) == AcousticBiome::SnowPlaza && ind_out < 0.45f);
    // Inside a roofed Gingerbread House (-21.5, 15.0) AND inside the roofed Exit Sanctum -> GingerbreadHall!
    w.curr_cam_pos = {-21.5f, 1.6f, 15.0f};
    f32 ind_house = 0.0f;
    CHECK(w.compute_acoustic_biome(&ind_house) == AcousticBiome::GingerbreadHall && ind_house >= 0.45f);
    w.curr_cam_pos = w.level.exit_pos + Vec3{0.0f, 1.4f, 0.0f};
    f32 ind_in = 0.0f;
    CHECK(w.compute_acoustic_biome(&ind_in) == AcousticBiome::GingerbreadHall && ind_in >= 0.45f);

    w.audio_beat = 0.75f; w.audio_treble = 0.50f; w.speed_warp = 0.80f;
    SceneUniforms u{};
    w.fill_scene_uniforms(cfg, w.curr_cam_pos, w.curr_cam_rot, 1.777f, true, 0u, u);
    CHECK((u.flags_pad[2] & 0xFFu) > 150u && ((u.flags_pad[2] >> 16u) & 0xFFu) > 180u);

    // 4. Verify interactive Snow Footprints (kind=5), Ice Skate Arcs (kind=6) & Thin-Film Bubble Iridescence (rough_hint == -3.0f)!
    std::vector<PbrVertex> bv;
    std::vector<u32> bi;
    sculpt_soap_bubble(bv, bi, {0.0f, 2.0f, 0.0f}, 0.18f, 0.35f, false, 0.0f);
    CHECK(!bv.empty() && bv[0].rough_hint < -2.5f);
    sculpt_splat_decal(bv, bi, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.22f, 5u, 1u, 1.0f);
    sculpt_splat_decal(bv, bi, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.28f, 6u, 2u, 1.0f);
    CHECK(bv.size() > 60u);

    // 5. Verify Rotozoomer + Per-Character Bouncing Sine-Wave Scroller in Secret Credits & Bold 2D Hi-DPI Crosshair!
    UiState cui{};
    cui.start_secret_credits();
    cui.cutscene_time = 2.5f;
    std::vector<UiVertex> cv;
    build_hud_and_menu_ui(w, cfg, cui, 16.0f / 9.0f, 120.0f, "HDR-EDR", cv);
    CHECK(cv.size() > 4000u && (cv.size() % 3 == 0));

    // Live gameplay HUD on 5120x1440 ultrawide includes bold centered 2D crosshair vertices around (0.50, 0.50)!
    UiState play_ui{};
    play_ui.cutscene  = CutsceneMode::None;
    play_ui.menu_open = false;
    std::vector<UiVertex> hv;
    build_hud_and_menu_ui(w, cfg, play_ui, 5120.0f / 1440.0f, 120.0f, "HDR10", hv);
    u32 center_verts = 0u;
    for (const auto& v : hv) {
        if (std::fabs(v.x - 0.50f) < 0.025f && std::fabs(v.y - 0.50f) < 0.045f) ++center_verts;
    }
    CHECK(center_verts >= 48u);
}

void test_m9_audio_visual_cinema_tricks() {
    using namespace cd;
    // 1. Verify new M9 tactile SFX (WeaponEmptyClick, HarpGlissando, ArmorRicochet) + live 3D Doppler + Distance Air Absorption!
    SoundEngine eng{};
    eng.set_volumes(0.95f, 0.0f, 1.0f);
    eng.set_track(MusicTrack::Silent);
    std::vector<i16> pcm(4096 * 2);
    auto peak_of = [&]() -> i32 {
        i32 pk = 0;
        for (i16 s : pcm) { i32 a = s < 0 ? -static_cast<i32>(s) : static_cast<i32>(s); if (a > pk) pk = a; }
        return pk;
    };
    eng.play_2d(SfxKind::WeaponEmptyClick, 1.0f, 1.0f);
    eng.render_stereo_i16(pcm.data(), 4096);
    CHECK(peak_of() > 600);

    eng.play_2d(SfxKind::HarpGlissando, 1.0f, 1.0f);
    eng.render_stereo_i16(pcm.data(), 4096);
    CHECK(peak_of() > 1000);

    // 2. Verify M9 Contextual Ambient Beds (Indoor Crackling Fireplace, Outdoor Arctic Breeze, 6DoF Crystal Cave)!
    ListenerPose lp{};
    lp.biome = AcousticBiome::GingerbreadHall;
    eng.set_listener(lp);
    AudioAtmosphere amb{};
    amb.ambient_active = true;
    amb.indoor_factor  = 1.0f;
    eng.set_atmosphere(amb);
    eng.render_stereo_i16(pcm.data(), 4096);
    CHECK(peak_of() > 80);  // Warm cozy crackling hearth active indoors!

    lp.biome = AcousticBiome::MoonlitIceCavern;
    eng.set_listener(lp);
    eng.render_stereo_i16(pcm.data(), 4096);
    CHECK(peak_of() > 120);  // Shimmering 6DoF crystal cavern resonance active!

    // 3. Verify M9 Swirling Plasma Portals (rough_hint == -4.0f), Chimney Woodsmoke (rough_hint == -5.0f) & flags_pad[3] GI/Prism packing!
    Config cfg{};
    GameWorld w{};
    w.load_level_index(1u, 20261225ULL);
    CHECK(!w.level.chimney_tops.empty());
    bool found_portal = false;
    for (const auto& v : w.level.vertices) {
        if (v.rough_hint < -3.5f && v.rough_hint > -4.5f) { found_portal = true; break; }
    }
    CHECK(found_portal);  // Exit Candy Gate arch carries a swirling plasma vortex membrane!

    std::vector<PbrVertex> sv;
    std::vector<u32> si;
    sculpt_chimney_smoke(sv, si, {0.0f, 8.0f, 0.0f}, 1.5f, 3u);
    CHECK(!sv.empty() && sv[0].rough_hint < -4.5f);

    w.cached_indoor = 0.85f;
    w.blast_kick    = 0.90f;
    SceneUniforms u{};
    w.fill_scene_uniforms(cfg, w.curr_cam_pos, w.curr_cam_rot, 1.777f, true, 0u, u);
    CHECK((u.flags_pad[3] & 0xFFu) > 200u && ((u.flags_pad[3] >> 8u) & 0xFFu) > 210u);

    // 4. Verify Empty-Ammo Toy Click fires when pulling trigger with 0 ammo on CandyThrower!
    w.weapons_owned_mask |= (1u << 1);
    w.active_weapon = WeaponSlot::CandyThrower;
    w.ammo_candy    = 0;
    w.pending_sfx.clear();
    UnifiedInput dry{}; dry.fire_pulse = true;
    w.step(dry, cfg);
    bool heard_click = false;
    for (const auto& ev : w.pending_sfx) if (ev.kind == SfxKind::WeaponEmptyClick) heard_click = true;
    CHECK(heard_click && w.active_weapon == WeaponSlot::ChristmasFlute);
}

void test_m10_pinata_party_elevators_and_ammo() {
    using namespace cd;
    Config cfg{};
    UnifiedInput idle{};

    // 1. Verify exact sheet-music Mexican Posada "¡Dale, Dale, Dale!" Track 14 + PinataWhack & PinataBurst SFX!
    CHECK(scores::kPinataLead[0] == 79u && scores::kPinataLead[3] == 76u && scores::kPinataLead[4] == 81u && scores::kPinataLead[6] == 81u);
    CHECK(scores::kPinataLead[8] == 83u && scores::kPinataLead[11] == 79u && scores::kPinataLead[12] == 84u && scores::kPinataLead[55] == 81u);
    CHECK(scores::kPinataChords[0][0] == 60u && scores::kPinataChords[1][0] == 65u && scores::kPinataChords[2][0] == 55u && scores::kPinataChords[3][0] == 60u);
    SoundEngine eng{};
    eng.set_volumes(0.95f, 0.90f, 1.0f);
    std::vector<i16> pcm(8192 * 2);
    auto peak_of = [&]() -> i32 {
        i32 pk = 0;
        for (i16 s : pcm) { i32 a = s < 0 ? -static_cast<i32>(s) : static_cast<i32>(s); if (a > pk) pk = a; }
        return pk;
    };
    eng.set_track(MusicTrack::PinataDaleDale);
    eng.render_stereo_i16(pcm.data(), 8192);
    CHECK(peak_of() > 1500);

    eng.set_track(MusicTrack::Silent);
    eng.play_2d(SfxKind::PinataWhack, 1.0f, 1.0f);
    eng.render_stereo_i16(pcm.data(), 4096);
    CHECK(peak_of() > 1000);

    eng.play_2d(SfxKind::PinataBurst, 1.0f, 1.0f);
    eng.render_stereo_i16(pcm.data(), 4096);
    CHECK(peak_of() > 1800);

    // 2. Verify Anti-Squish Moving Candy-Cane Elevators (standing directly underneath descending slab NEVER squishes under floor!)
    GameWorld ew{};
    ew.load_level_index(1u, 20261225ULL);
    CHECK(!ew.level.elevators.empty());
    const auto& el0 = ew.level.elevators[0];
    ew.fps.reset({el0.base_pos.x, 0.65f, el0.base_pos.z}, 0.0f);
    for (int i = 0; i < 360; ++i) {
        ew.step(idle, cfg);
        CHECK(ew.fps.pos.y >= 0.30f);  // Never squished through floor!
    }

    // 3. Verify Generous Ammo Economy & Converted-Enemy One-Shot Gift Ammo Drops!
    GameWorld aw{};
    aw.load_level_index(9u, 20261225ULL);
    CHECK(aw.ammo_candy >= 60 && aw.ammo_confetti >= 18 && aw.ammo_grenade >= 10 && aw.ammo_cream >= 5);
    aw.targets.clear();
    TargetEntity foe{};
    foe.kind       = CastKind::CandyCane;
    foe.max_joy    = 15.0f;
    foe.base_pos   = aw.fps.eye_position() + aw.fps.camera_rotation().forward() * 6.0f;
    foe.pos        = foe.base_pos;
    foe.patrol_amp = 0.0f;
    aw.targets.push_back(foe);
    std::size_t pk_before = aw.pickups.size();
    aw.active_weapon = WeaponSlot::ChristmasFlute;
    UnifiedInput fire_in{}; fire_in.fire_pulse = true;
    aw.step(fire_in, cfg);
    CHECK(aw.targets[0].is_ally && aw.pickups.size() > pk_before && aw.pickups.back().one_shot);

    // 4. Verify Whole-World In-Place Pinata Party (Zero Teleport, 1 Party Per Level, Whole-World Collapse, All Dance Around YOU, Kinetic Hits, Full Loot, 5s Invincible Return!)
    GameWorld pw{};
    pw.load_level_index(1u, 20261225ULL);
    const std::size_t col_before = pw.active_colliders.size();
    Vec3 sw_pos{};
    bool found_sw = false;
    for (const auto& sp : pw.level.special_props) {
        if (sp.kind == SpecialPropKind::PinataStarSwitch) { sw_pos = sp.pos; found_sw = true; break; }
    }
    CHECK(found_sw);

    // Record a far-away enemy's original position (140m+ away!) before triggering the Pinata!
    CHECK(!pw.targets.empty());
    std::size_t far_idx = 0;
    f32 far_d = 0.0f;
    for (std::size_t ti = 0; ti < pw.targets.size(); ++ti) {
        f32 d = length(Vec3{pw.targets[ti].pos.x - sw_pos.x, 0.0f, pw.targets[ti].pos.z - sw_pos.z});
        if (d > far_d) { far_d = d; far_idx = ti; }
    }
    const Vec3 far_orig_pos = pw.targets[far_idx].pos;
    CHECK(far_d > 50.0f);

    // Trigger the Pinata Star Switch by shooting it — player MUST NOT be teleported!
    const Vec3 start_player_pos{sw_pos.x, 0.65f, sw_pos.z + 5.0f};
    pw.fps.reset(start_player_pos, 0.0f);
    pw.fps.pitch = 0.0f;
    pw.step(idle, cfg);
    pw.active_weapon = WeaponSlot::ChristmasFlute;
    pw.step(fire_in, cfg);
    CHECK(pw.pinata_phase == PinataPhase::Party && pw.pinata_active() && pw.pinata_used_in_level);
    CHECK(pw.active_colliders.size() < 25u && pw.active_colliders.size() < col_before / 5u);  // Whole world collapsed!

    // Step 100 ticks (~1.67s) -> player stays right there (zero teleport!), Pinata lowers right there, & EVERY enemy dances around YOU!
    for (int i = 0; i < 100; ++i) pw.step(idle, cfg);
    CHECK(length(Vec3{pw.fps.pos.x - start_player_pos.x, 0.0f, pw.fps.pos.z - start_player_pos.z}) < 1.5f);
    CHECK(length(Vec3{pw.pinata_pos.x - sw_pos.x, 0.0f, pw.pinata_pos.z - sw_pos.z}) < 4.0f);
    f32 far_now_d = length(Vec3{pw.targets[far_idx].pos.x - sw_pos.x, 0.0f, pw.targets[far_idx].pos.z - sw_pos.z});
    CHECK(far_now_d < 22.0f);         // Even the farthest enemy in the world is now dancing right around you!
    CHECK(pw.crumb_meter > 99.5f);    // 100% Truce: zero damage!

    // Verify GPU whole-world collapse byte packed, ghost RT occluders cleared (counts[1]==0), dynamic keep-tag (+100) applied!
    SceneUniforms pu{};
    pw.fill_scene_uniforms(cfg, pw.curr_cam_pos, pw.curr_cam_rot, 1.777f, true, 0u, pu);
    CHECK(((pu.flags_pad[3] >> 24u) & 0xFFu) > 200u && pu.counts[1] == 0u);
    std::vector<PbrVertex> dv;
    std::vector<u32> di;
    pw.build_dynamic_mesh(pw.curr_cam_pos, pw.curr_cam_rot, dv, di, 1.0f);
    CHECK(dv.size() > 120u);
    bool tagged_dyn = false;
    for (const auto& v : dv) if (v.rough_hint > 50.0f) { tagged_dyn = true; break; }
    CHECK(tagged_dyn);

    // Each weapon hit dramatically whips, bounces & spins the Pinata!
    f32 hp_before = pw.pinata_hp;
    pw.whack_pinata(25.0f, pw.fps.pos, true);
    CHECK(pw.pinata_hp < hp_before);
    CHECK((std::fabs(pw.pinata_swing_vx) + std::fabs(pw.pinata_swing_vz)) > 4.0f);
    CHECK(pw.pinata_spin_vel > 10.0f && pw.pinata_jolt_y > 0.3f);

    // Breaking enters PinataPhase::Loot and drops ALL power-ups, candy, ammo, life, armor & jetpack right there!
    pw.whack_pinata(200.0f, pw.fps.pos, true);
    CHECK(pw.pinata_phase == PinataPhase::Loot && pw.pinata_active());
    UiState pui{};
    std::vector<UiVertex> huv;
    build_hud_and_menu_ui(pw, cfg, pui, 1.777f, 120.0f, "HDR10", huv);
    CHECK(huv.size() > 500u);
    bool dropped_life = false, dropped_ammo = false, dropped_milk = false, dropped_shield = false, dropped_belt = false, dropped_magnet = false, dropped_jet = false;
    for (const auto& pk : pw.pickups) {
        if (!pk.pinata_drop || !pk.active) continue;
        if (pk.kind == PickupKind::GoldenStarCookie)   dropped_life   = true;
        if (pk.kind == PickupKind::PeppermintCandyJar) dropped_ammo   = true;
        if (pk.kind == PickupKind::WarmMilkMug)        dropped_milk   = true;
        if (pk.kind == PickupKind::FrostShieldBell)    dropped_shield = true;
        if (pk.kind == PickupKind::SpringBootsBox || pk.kind == PickupKind::SuperHotCocoa || pk.kind == PickupKind::UltimateTreatJar) dropped_belt = true;
        if (pk.kind == PickupKind::MagnetStarCharm)    dropped_magnet = true;
        if (pk.kind == PickupKind::BubbleJetpack)      dropped_jet    = true;
    }
    CHECK(dropped_life && dropped_ammo && dropped_milk && dropped_shield && dropped_belt && dropped_magnet && dropped_jet);

    // Finish Loot phase -> enters PinataPhase::Recover with 5s Invincibility, returns ALL enemies & rises world walls!
    for (int i = 0; i < 600 && pw.pinata_phase == PinataPhase::Loot; ++i) pw.step(idle, cfg);
    CHECK(pw.pinata_phase == PinataPhase::Recover);
    CHECK(pw.invincible_timer >= 4.9f && pw.pinata_recover_timer >= 4.9f);

    // Step through 5s recovery -> walls fully restored & far enemy returned to its exact original map position!
    for (int i = 0; i < 340; ++i) pw.step(idle, cfg);
    CHECK(pw.pinata_phase == PinataPhase::Idle && pw.pinata_collapse_t < 0.01f);
    CHECK(pw.active_colliders.size() == col_before);
    CHECK(length(pw.targets[far_idx].pos - far_orig_pos) < 3.5f);

    // Strictly ONLY 1 Pinata Party per level — trying to re-trigger does nothing!
    pw.start_pinata_party(sw_pos, 14.5f);
    CHECK(pw.pinata_phase == PinataPhase::Idle);

    // 5. Steam Deck / Gamepad Menu Navigation Regression Test (parked mouse at 0.5, 0.5 MUST NOT hijack gamepad cursor!) + Gamepad Sensitivity slider & roundtrip!
    UiState gui{};
    gui.menu_open = true;
    gui.page      = MenuPage::Main;
    gui.cursor    = 0;
    MenuEvents parked{};
    parked.mouse_x_01 = 0.50f;
    parked.mouse_y_01 = 0.50f;
    gui.handle_menu(parked, cfg, 0.016f);  // First frame records initial parked mouse coords
    CHECK(gui.cursor == 0);
    MenuEvents ddown = parked; ddown.nav_down = true;
    gui.handle_menu(ddown, cfg, 0.016f); CHECK(gui.cursor == 1);
    gui.handle_menu(ddown, cfg, 0.016f); CHECK(gui.cursor == 2);
    gui.handle_menu(ddown, cfg, 0.016f); CHECK(gui.cursor == 3);
    // Enter Controls page (row 3), adjust MOVE STICK SENS (row 3) & AIM STICK SENS (row 4) independently!
    MenuEvents enter = parked; enter.nav_enter = true;
    gui.handle_menu(enter, cfg, 0.016f);
    CHECK(gui.page == MenuPage::Controls && gui.cursor == 0);
    gui.handle_menu(ddown, cfg, 0.016f);
    gui.handle_menu(ddown, cfg, 0.016f);
    gui.handle_menu(ddown, cfg, 0.016f);
    CHECK(gui.cursor == 3);
    MenuEvents dleft = parked; dleft.nav_left = true;
    MenuEvents dright = parked; dright.nav_right = true;
    gui.handle_menu(dleft, cfg, 0.016f);   // 1.00 -> 0.90x move stick
    gui.handle_menu(dleft, cfg, 0.016f);   // 0.90 -> 0.80x move stick
    CHECK(cfg.gamepad_move_sens > 0.78f && cfg.gamepad_move_sens < 0.82f);
    gui.handle_menu(ddown, cfg, 0.016f);   // Row 4: AIM STICK SENS (default 1.25x)
    CHECK(gui.cursor == 4);
    gui.handle_menu(dright, cfg, 0.016f);  // 1.25 -> 1.40x
    gui.handle_menu(dright, cfg, 0.016f);  // 1.40 -> 1.55x
    CHECK(cfg.gamepad_aim_sens > 1.53f && cfg.gamepad_aim_sens < 1.57f);
    // Changing aim stick must NEVER alter move stick!
    CHECK(cfg.gamepad_move_sens > 0.78f && cfg.gamepad_move_sens < 0.82f);
    Config rt_cfg{};
    CHECK(save_config("build/test_m10_pad.ini", cfg));
    CHECK(load_config("build/test_m10_pad.ini", rt_cfg));
    CHECK(std::fabs(rt_cfg.gamepad_move_sens - cfg.gamepad_move_sens) < 0.02f);
    CHECK(std::fabs(rt_cfg.gamepad_aim_sens  - cfg.gamepad_aim_sens)  < 0.02f);
    std::remove("build/test_m10_pad.ini");

    // Backwards-compatible legacy gamepad_sens key migrates into gamepad_aim_sens!
    Config leg_cfg{};
    CHECK(parse_config_text("[controls]\ngamepad_sens = 2.10\n", leg_cfg));
    CHECK(std::fabs(leg_cfg.gamepad_aim_sens - 2.10f) < 0.02f);

    // True analog Left-Stick movement speed scaling in FpsController (0.5 stick runs slower than 1.0 stick)!
    Aabb flat_floor{{-40.0f, -1.0f, -40.0f}, {40.0f, 0.0f, 40.0f}};
    FpsController fps_half{}, fps_full{};
    fps_half.reset({0.0f, 0.55f, 0.0f}, 0.0f);
    fps_full.reset({0.0f, 0.55f, 0.0f}, 0.0f);
    FpsInput in_half{}, in_full{};
    in_half.move_fwd = 0.50f;
    in_full.move_fwd = 1.00f;
    for (int i = 0; i < 60; ++i) {
        fps_half.step(in_half, &flat_floor, 1u, kSimDt);
        fps_full.step(in_full, &flat_floor, 1u, kSimDt);
    }
    f32 sp_half = std::hypot(fps_half.vel.x, fps_half.vel.z);
    f32 sp_full = std::hypot(fps_full.vel.x, fps_full.vel.z);
    CHECK(sp_half > 4.5f && sp_half < 6.5f);
    CHECK(sp_full > 10.5f && sp_full < 12.2f);
    CHECK(sp_full > sp_half * 1.75f);

    // 6. Staged Spawn -> Red -> Blue -> Gold Key Reachability Regression Test (including L1 Gold Key & Round Igloos!)
    {
        for (u32 lv : {1u, 2u, 4u, 6u, 7u, 9u, 10u}) {
            LevelData ld{};
            generate_level_by_index(lv, 20261225ULL, ld);
            u8 k_mask = 0u, d_mask = 0u;
            for (const auto& k : ld.keys) k_mask |= static_cast<u8>(1u << static_cast<u8>(k.color));
            for (const auto& d : ld.locked_doors) d_mask |= static_cast<u8>(1u << static_cast<u8>(d.color));
            CHECK((d_mask & ~k_mask) == 0u);

            const int x0 = -170, z0 = -355, nx = 341, nz = 495;
            auto can_reach = [&](u8 owned_mask, f32 tx_w, f32 tz_w, f32 ty_w) -> bool {
                if (ty_w > 3.5f) return true;  // Elevated skybridge Gold keys on L6/L7/L9/L10 checked below
                auto blocked = [&](f32 x, f32 z) -> bool {
                    for (const auto& b : ld.colliders) {
                        if (b.max.y <= 0.78f || b.min.y >= 1.75f) continue;
                        if (x > b.min.x - 0.36f && x < b.max.x + 0.36f &&
                            z > b.min.z - 0.36f && z < b.max.z + 0.36f) return true;
                    }
                    for (const auto& d : ld.locked_doors) {
                        if (owned_mask & (1u << static_cast<u8>(d.color))) continue;
                        const auto& b = d.closed_box;
                        if (b.max.y <= 0.78f || b.min.y >= 1.75f) continue;
                        if (x > b.min.x - 0.36f && x < b.max.x + 0.36f &&
                            z > b.min.z - 0.36f && z < b.max.z + 0.36f) return true;
                    }
                    return false;
                };
                int sx = static_cast<int>(std::round(ld.spawn_pos.x)) - x0;
                int sz = static_cast<int>(std::round(ld.spawn_pos.z)) - z0;
                int tx = static_cast<int>(std::round(tx_w)) - x0;
                int tz = static_cast<int>(std::round(tz_w)) - z0;
                std::vector<u8> vis(static_cast<std::size_t>(nx * nz), 0u);
                std::vector<int> q;
                q.reserve(16384);
                vis[static_cast<std::size_t>(sz * nx + sx)] = 1u;
                q.push_back(sz * nx + sx);
                std::size_t head = 0;
                while (head < q.size()) {
                    int cur = q[head++];
                    int cx = cur % nx, cz = cur / nx;
                    if (std::abs(cx - tx) <= 2 && std::abs(cz - tz) <= 2) return true;
                    static constexpr int dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
                    for (int i = 0; i < 4; ++i) {
                        int nx2 = cx + dx[i], nz2 = cz + dz[i];
                        if (nx2 < 0 || nx2 >= nx || nz2 < 0 || nz2 >= nz) continue;
                        int id = nz2 * nx + nx2;
                        if (vis[static_cast<std::size_t>(id)]) continue;
                        if (!blocked(static_cast<f32>(x0 + nx2), static_cast<f32>(z0 + nz2))) {
                            vis[static_cast<std::size_t>(id)] = 1u;
                            q.push_back(id);
                        }
                    }
                }
                return false;
            };
            for (const auto& k : ld.keys) {
                u8 req = (k.color == KeyColor::PeppermintRed) ? 0u : (k.color == KeyColor::GlacierBlue ? 1u : 3u);
                CHECK(can_reach(req, k.pos.x, k.pos.z, k.pos.y));
            }
        }
    }

    // 7. Explored-Only Classic Doom Fog-of-War Automap Test!
    {
        GameWorld fw{};
        fw.load_level_index(1u, 20261225ULL);
        CHECK(fw.is_automap_explored(fw.level.spawn_pos.x, fw.level.spawn_pos.z));
        CHECK(!fw.is_automap_explored(fw.level.exit_pos.x, fw.level.exit_pos.z));
        CHECK(!fw.is_automap_explored(37.0f, -246.0f));
        fw.automap_open = true;
        UiState f_ui{};
        std::vector<UiVertex> v_start, v_after;
        build_hud_and_menu_ui(fw, cfg, f_ui, 16.0f / 9.0f, 60.0f, "SDR", v_start, "ATMOS", nullptr);
        fw.reveal_automap_around(37.0f, -246.0f, 30.0f);
        fw.reveal_automap_around(-140.0f, -142.0f, 30.0f);
        CHECK(fw.is_automap_explored(37.0f, -246.0f));
        build_hud_and_menu_ui(fw, cfg, f_ui, 16.0f / 9.0f, 60.0f, "SDR", v_after, "ATMOS", nullptr);
        CHECK(v_after.size() > v_start.size());
    }
}

void test_m10_3_doom_combat_and_earthquake() {
    using namespace cd;
    Config cfg{};
    UnifiedInput idle{};

    // 1. Option 1B: Ultra-cool campaign specials stay permanently gone once collected, while basic ammo/milk still respawn!
    {
        GameWorld w{};
        w.load_level_index(1u, 20261225ULL);
        w.targets.clear();
        std::size_t treat_idx = w.pickups.size(), candy_idx = w.pickups.size(), milk_idx = w.pickups.size(), boots_idx = w.pickups.size();
        for (std::size_t i = 0; i < w.pickups.size(); ++i) {
            if (w.pickups[i].kind == PickupKind::UltimateTreatJar && treat_idx == w.pickups.size()) treat_idx = i;
            if (w.pickups[i].kind == PickupKind::SpringBootsBox   && boots_idx == w.pickups.size()) boots_idx = i;
            if (w.pickups[i].kind == PickupKind::PeppermintCandyJar && candy_idx == w.pickups.size()) candy_idx = i;
            if (w.pickups[i].kind == PickupKind::WarmMilkMug      && milk_idx  == w.pickups.size()) milk_idx  = i;
        }
        CHECK(treat_idx < w.pickups.size() && boots_idx < w.pickups.size() && candy_idx < w.pickups.size() && milk_idx < w.pickups.size());
        w.crumb_meter = 40.0f;
        w.fps.reset(w.pickups[treat_idx].base_pos, 0.0f); w.step(idle, cfg);
        w.fps.reset(w.pickups[boots_idx].base_pos, 0.0f); w.step(idle, cfg);
        w.fps.reset(w.pickups[candy_idx].base_pos, 0.0f); w.step(idle, cfg);
        w.fps.reset(w.pickups[milk_idx].base_pos,  0.0f); w.step(idle, cfg);
        CHECK(!w.pickups[treat_idx].active && w.pickups[treat_idx].respawn_timer == 0.0f);
        CHECK(!w.pickups[boots_idx].active && w.pickups[boots_idx].respawn_timer == 0.0f);
        CHECK(!w.pickups[candy_idx].active && w.pickups[candy_idx].respawn_timer > 0.0f);
        CHECK(!w.pickups[milk_idx].active  && w.pickups[milk_idx].respawn_timer  > 0.0f);
        // Advance 70 seconds: basic ammo & milk respawn, ultra-cool specials stay permanently gone!
        w.fps.reset({0.0f, 1.3f, 22.0f}, 0.0f);
        for (int s = 0; s < 4200; ++s) w.step(idle, cfg);
        CHECK(!w.pickups[treat_idx].active);
        CHECK(!w.pickups[boots_idx].active);
        CHECK(w.pickups[candy_idx].active);
        CHECK(w.pickups[milk_idx].active);
    }

    // 2. Doom Chain-Reaction Holiday Barrels + Armored Seismic TNT Keg (rejects light weapons; explodes on Grenade [4] OR BFG [5]!)
    {
        GameWorld w{};
        w.load_level_index(9u, 20261225ULL);
        CHECK(w.barrels.size() >= 10u);

        // Find first chain pair of regular barrels (distance < 9.5m)
        std::size_t b0 = 0u, b1 = 1u;
        CHECK(!w.barrels[b0].is_seismic && !w.barrels[b1].is_seismic);
        CHECK(length(w.barrels[b0].pos - w.barrels[b1].pos) < 9.5f);

        // Place a grumpy Penguin next to barrel b0 -> barrel explosion should convert & chain-ignite b1!
        w.targets.clear();
        TargetEntity peng{};
        peng.kind       = CastKind::Penguin;
        peng.base_pos   = w.barrels[b0].pos + Vec3{2.5f, 0.65f, 0.0f};
        peng.pos        = peng.base_pos;
        peng.max_joy    = 150.0f;
        peng.patrol_amp = 1.0f;
        w.targets.push_back(peng);

        CHECK(w.damage_barrel(b0, 40.0f, WeaponSlot::CandyThrower, w.barrels[b0].pos));
        CHECK(w.barrels[b0].exploded);
        CHECK(w.targets[0].is_ally);       // Converted by barrel AoE blast!
        CHECK(w.barrels[b1].igniting);     // Staggered Doom chain reaction queued!
        CHECK(!w.barrels[b1].exploded);
        for (int i = 0; i < 15; ++i) w.step(idle, cfg);
        CHECK(w.barrels[b1].exploded);     // Chain barrel exploded ~0.14s later!
        CHECK(w.barrels_exploded >= 2u);

        // Armored Seismic TNT Keg rejects Flute/Candy/Popper, then detonates on BFG [5] -> Magnitude 9.5 Earthquake!
        std::size_t keg_idx = w.barrels.size();
        for (std::size_t i = 0; i < w.barrels.size(); ++i) if (w.barrels[i].is_seismic) { keg_idx = i; break; }
        CHECK(keg_idx < w.barrels.size());
        CHECK(!w.damage_barrel(keg_idx, 100.0f, WeaponSlot::ChristmasFlute, w.barrels[keg_idx].pos));
        CHECK(!w.damage_barrel(keg_idx, 100.0f, WeaponSlot::CandyThrower,   w.barrels[keg_idx].pos));
        CHECK(!w.damage_barrel(keg_idx, 100.0f, WeaponSlot::PartyPopper,    w.barrels[keg_idx].pos));
        CHECK(!w.barrels[keg_idx].exploded && !w.quake_active());

        // Add an active non-ally enemy & verify BFG [5] detonates Seismic Keg, drops walls, shatters crack walls, stuns enemy & lets you grab keys!
        TargetEntity bear{};
        bear.kind       = CastKind::PolarBear;
        bear.base_pos   = {0.0f, 0.9f, 40.0f};
        bear.pos        = bear.base_pos;
        bear.max_joy    = 400.0f;
        bear.patrol_amp = 2.0f;
        w.targets.push_back(bear);

        std::size_t colliders_before = w.active_colliders.size();
        CHECK(w.damage_barrel(keg_idx, 360.0f, WeaponSlot::WhippedCreamLauncher, w.barrels[keg_idx].pos));
        CHECK(w.barrels[keg_idx].exploded);
        CHECK(w.quake_active());
        CHECK(w.active_colliders.size() < colliders_before);  // Every static wall collider dropped!
        for (bool brk : w.crack_broken) CHECK(brk);           // All Duke-3D crack walls auto-shattered!
        CHECK(w.targets.back().ai_state == EnemyAiState::Stunned);

        // Verify uncollected keys ARE pickable during the Earthquake!
        CHECK(!w.level.keys.empty());
        w.fps.reset(w.level.keys[0].pos, 0.0f);
        w.step(idle, cfg);
        CHECK(w.key_collected[0]);
        CHECK(w.has_key(w.level.keys[0].color));

        // Verify Earthquake ramps collapse_t to 1.0, then cleanly restores walls/colliders after 14s!
        for (int i = 0; i < 120; ++i) w.step(idle, cfg);
        CHECK(w.world_collapse_t() > 0.95f);
        for (int i = 0; i < 820; ++i) w.step(idle, cfg);
        CHECK(!w.quake_active());
        CHECK(w.world_collapse_t() == 0.0f);
        CHECK(w.quake_colliders_restored);
        CHECK(w.active_colliders.size() >= colliders_before - 6u);  // Walls cleanly restored!

        // Also verify Confetti Grenade Launcher [4] detonates the second Seismic Keg!
        std::size_t keg2 = w.barrels.size();
        for (std::size_t i = 0; i < w.barrels.size(); ++i) if (w.barrels[i].is_seismic && !w.barrels[i].exploded) { keg2 = i; break; }
        CHECK(keg2 < w.barrels.size());
        CHECK(w.damage_barrel(keg2, 185.0f, WeaponSlot::ConfettiGrenadeLauncher, w.barrels[keg2].pos));
        CHECK(w.barrels[keg2].exploded && w.quake_active());
    }

    // 3. Classic Doom Monster Infighting (different species aggro; same species ignores!)
    {
        GameWorld w{};
        w.load_level_index(1u, 20261225ULL);
        w.targets.clear();
        w.fps.reset({0.0f, 1.3f, 22.0f}, 0.0f);  // Player in open South Plaza
        TargetEntity bear{}, peng{}, peng2{};
        bear.kind  = CastKind::PolarBear; bear.base_pos  = bear.pos  = {-8.0f, 1.1f, 20.0f}; bear.max_joy  = 300.0f; bear.patrol_amp  = 2.0f;
        peng.kind  = CastKind::Penguin;   peng.base_pos  = peng.pos  = {-4.0f, 1.1f, 20.0f}; peng.max_joy  = 300.0f; peng.patrol_amp  = 2.0f;
        peng2.kind = CastKind::Penguin;   peng2.base_pos = peng2.pos = { 4.0f, 1.1f, 20.0f}; peng2.max_joy = 300.0f; peng2.patrol_amp = 2.0f;
        w.targets.push_back(bear);
        w.targets.push_back(peng);
        w.targets.push_back(peng2);

        // Bear snowball hits Penguin -> Penguin locks infight_target = 0 (Bear)!
        w.projectiles.push_back({ProjectileKind::SnowBoulder, {-4.4f, 1.1f, 20.0f}, {12.0f, 0.0f, 0.0f}, 0.5f, 14.0f, 2.0f, 0, CastKind::PolarBear, false});
        // Penguin dart hits fellow Penguin -> same species does NOT infight!
        w.projectiles.push_back({ProjectileKind::Snowball, {3.6f, 1.1f, 20.0f}, {12.0f, 0.0f, 0.0f}, 0.4f, 10.0f, 2.0f, 1, CastKind::Penguin, false});
        w.step(idle, cfg);
        CHECK(w.targets[1].infight_target == 0);
        CHECK(w.targets[1].joy > 0.0f);
        CHECK(w.targets[2].infight_target == -1);
        CHECK(w.infights_triggered >= 1u);
    }

    // 4. Classic Doom Pain-Chance Flinch interrupts Enemy Windup + Quake Confetti Rocket-Jump!
    {
        GameWorld w{};
        w.load_level_index(9u, 20261225ULL);
        w.targets.clear();
        w.fps.reset({0.0f, 0.55f, 110.0f}, 0.0f);
        TargetEntity elf{};
        elf.kind        = CastKind::GigglyElf;
        elf.base_pos    = w.fps.eye_position() + w.fps.camera_rotation().forward() * 8.0f;
        elf.pos         = elf.base_pos;
        elf.max_joy     = 800.0f;
        elf.patrol_amp  = 2.0f;
        elf.alerted     = true;
        elf.ai_state    = EnemyAiState::Windup;
        elf.state_timer = 0.45f;
        w.targets.push_back(elf);

        // Whipped Cream BFG [5] guarantees 100% pain flinch interrupting Windup -> Stunned!
        UnifiedInput bfg{}; bfg.select_weapon = 4; bfg.fire_pulse = true;
        w.step(bfg, cfg);
        CHECK(w.targets[0].ai_state == EnemyAiState::Stunned);

        // Confetti Grenade exploding right beneath player's feet launches player upward (Rocket-Jump)!
        w.fps.reset({0.0f, 0.55f, 110.0f}, 0.0f);
        w.projectiles.clear();
        w.projectiles.push_back({ProjectileKind::ConfettiGrenade, {0.0f, 0.25f, 110.0f}, {0.0f, -2.0f, 0.0f}, 0.34f, 185.0f, 0.01f, -1, CastKind::CandyCane, true});
        w.step(idle, cfg);
        CHECK(w.fps.vel.y >= 10.0f);
        CHECK(!w.fps.grounded);
    }

    // 5. Classic Doom Swirling Teleporter Pad + Instant Telefrag ("TELE-TICKLED! +500")!
    {
        GameWorld w{};
        w.load_level_index(1u, 20261225ULL);
        CHECK(w.level.teleporters.size() >= 2u);
        const auto& tp = w.level.teleporters[0];
        w.targets.clear();
        TargetEntity guard{};
        guard.kind       = CastKind::CandyCane;
        guard.base_pos   = tp.dst_pos + Vec3{0.0f, 0.70f, 0.0f};
        guard.pos        = guard.base_pos;
        guard.max_joy    = 200.0f;
        guard.patrol_amp = 0.0f;
        w.targets.push_back(guard);

        w.fps.reset(tp.src_pos + Vec3{0.0f, 0.60f, 0.0f}, 0.0f);
        w.step(idle, cfg);
        CHECK(length(Vec3{w.fps.pos.x - tp.dst_pos.x, 0.0f, w.fps.pos.z - tp.dst_pos.z}) < 0.8f);
        CHECK(w.fps.pos.y >= tp.dst_pos.y);
        CHECK(w.targets[0].is_ally);       // Telefragged on arrival!
        CHECK(w.telefrags_count == 1u);
    }

    // 6. Verify ALL 10 levels have Barrels & Seismic Kegs cleanly out of walls (zero clipping!)
    for (u32 lv = 1u; lv <= 10u; ++lv) {
        LevelData ld{};
        generate_level_by_index(lv, 20261225ULL, ld);
        u32 reg_cnt = 0u, seis_cnt = 0u;
        for (const auto& b : ld.barrels) {
            if (b.is_seismic) ++seis_cnt; else ++reg_cnt;
            Vec3 test_p = b.pos + Vec3{0.0f, (ld.mode == LevelMode::Flight6DoF) ? 0.0f : 0.85f, 0.0f};
            for (const auto& c : ld.colliders) {
                bool inside = (test_p.x > c.min.x + 0.1f && test_p.x < c.max.x - 0.1f &&
                               test_p.y > c.min.y + 0.1f && test_p.y < c.max.y - 0.1f &&
                               test_p.z > c.min.z + 0.1f && test_p.z < c.max.z - 0.1f);
                if (inside) {
                    std::printf("BARREL CLIP L%u at (%.1f, %.1f, %.1f) seismic=%d box=(%.1f..%.1f, %.1f..%.1f, %.1f..%.1f)\n",
                                lv, b.pos.x, b.pos.y, b.pos.z, b.is_seismic ? 1 : 0,
                                c.min.x, c.max.x, c.min.y, c.max.y, c.min.z, c.max.z);
                }
                CHECK(!inside);
            }
        }
        CHECK(reg_cnt >= 6u);
        CHECK(seis_cnt >= 2u);
        if (ld.mode == LevelMode::OnFootFPS) {
            CHECK(ld.teleporters.size() >= 2u);
            for (const auto& tp : ld.teleporters) {
                for (Vec3 pp : {tp.src_pos, tp.dst_pos}) {
                    Vec3 test_p = pp + Vec3{0.0f, 0.90f, 0.0f};
                    for (const auto& c : ld.colliders) {
                        bool inside = (test_p.x > c.min.x + 0.1f && test_p.x < c.max.x - 0.1f &&
                                       test_p.y > c.min.y + 0.1f && test_p.y < c.max.y - 0.1f &&
                                       test_p.z > c.min.z + 0.1f && test_p.z < c.max.z - 0.1f);
                        CHECK(!inside);
                    }
                }
            }
        }
    }

    // 7. Physical FpsController Climb to L1 Gold Key on North Keep 2nd Story + Unblocked Keep East Door + Key Sky-Beacon!
    {
        GameWorld w{};
        w.load_level_index(1u, 20261225ULL);
        w.targets.clear();
        // Verify Keep East Door at (28, 0.9, -232) is 100% unblocked (player can walk smoothly from x=26 -> x=31 at z=-232!)
        w.fps.reset({26.0f, 0.60f, -232.0f}, -kPi * 0.5f);  // Facing +X (East)
        UnifiedInput walk{}; walk.move_fwd = 1.0f;
        for (int i = 0; i < 45; ++i) w.step(walk, cfg);
        CHECK(w.fps.pos.x > 29.8f);  // Passed cleanly out of Keep's East Door!

        // Now climb the North Keep East Exterior Stairs from (29.65, -234.5) straight North up to 2nd Story (y>=4.80)!
        w.fps.reset({29.65f, 0.60f, -234.5f}, 0.0f);  // Facing -Z (North, straight up the stairs!)
        for (int i = 0; i < 210; ++i) w.step(walk, cfg);
        CHECK(w.fps.pos.y >= 4.95f);                  // Reached 2nd-story landing cleanly with ZERO jumping!
        CHECK(std::fabs(w.fps.pos.x - 29.65f) < 0.25f);  // ZERO sideways tree blockage on the stairs/landing!

        // Step straight West onto the NE 2nd-Story Keep Vault -> grabs Golden Star Key at (14.0, 6.15, -248.0)!
        f32 dx = 14.0f - w.fps.pos.x;
        f32 dz = -248.0f - w.fps.pos.z;
        w.fps.yaw = std::atan2(-dx, -dz);
        for (int i = 0; i < 160 && !w.has_key(KeyColor::GoldenStar); ++i) w.step(walk, cfg);
        CHECK(w.has_key(KeyColor::GoldenStar));

        // Even a neutral launch on the optional pad must carry the player over the roof edge.
        const auto& pad = w.level.jump_pads.back();
        w.fps.reset(pad.pos + Vec3{0.0f, w.fps.radius, 0.0f}, 0.0f);
        w.step({}, cfg);
        CHECK(w.jump_pad_cd > 0.0f);
        for (int i = 0; i < 130 && !w.fps.grounded; ++i) w.step({}, cfg);
        CHECK(w.fps.grounded && w.fps.pos.y > 5.3f && w.fps.pos.x < 28.0f);

        // Route B: Starting on SW 2nd-story quadrant (-14, 5.4, -216), walk straight East -> North through open interior doors to Gold Key!
        GameWorld w2{};
        w2.load_level_index(1u, 20261225ULL);
        w2.targets.clear();
        w2.fps.reset({-14.0f, 5.40f, -216.0f}, -kPi * 0.5f);  // Facing East (+X) through South 2nd-floor door
        for (int i = 0; i < 190 && w2.fps.pos.x < 13.5f; ++i) w2.step(walk, cfg);
        CHECK(w2.fps.pos.x >= 13.0f);
        w2.fps.yaw = 0.0f;  // Facing North (-Z) through East 2nd-floor door straight to Gold Key!
        for (int i = 0; i < 220 && !w2.has_key(KeyColor::GoldenStar); ++i) w2.step(walk, cfg);
        CHECK(w2.has_key(KeyColor::GoldenStar));

        // Verify ZERO blocked elevators across ALL 7 FPS campaign levels (L1, L2, L4, L6, L7, L9, L10)!
        for (u32 lv : {1u, 2u, 4u, 6u, 7u, 9u, 10u}) {
            LevelData ld{};
            generate_level_by_index(lv, 20261225ULL, ld);
            for (const auto& el : ld.elevators) {
                Vec3 p0 = el.base_pos - el.half_ext + Vec3{0.08f, 0.20f, 0.08f};
                Vec3 p1 = el.base_pos + el.half_ext + Vec3{-0.08f, el.travel_y + 1.6f, -0.08f};
                for (const auto& b : ld.colliders) {
                    if (b.max.y <= 0.15f) continue;
                    bool ov = (p0.x < b.max.x && p1.x > b.min.x &&
                               p0.y < b.max.y && p1.y > b.min.y &&
                               p0.z < b.max.z && p1.z > b.min.z);
                    CHECK(!ov);
                }
            }
        }

        // 8. Continuous Physical FpsController Climb + Skybridge Walk to Gold Key on ALL 3-key Balcony Levels (L6, L7, L9, L10)!
        //    Catches steep stairs, teleporter traps on the East Balcony, and clipping columns on the Skybridge!
        for (u32 lv : {6u, 7u, 9u, 10u}) {
            GameWorld gw{};
            gw.load_level_index(lv, 20261225ULL);
            gw.targets.clear();
            gw.keys_owned_mask = 3u;  // Red + Blue already collected
            for (std::size_t d = 0; d < gw.level.locked_doors.size(); ++d) {
                if (gw.level.locked_doors[d].color != KeyColor::GoldenStar) {
                    gw.door_unlocked[d] = true;
                    gw.door_open_t[d]   = 1.0f;
                }
            }
            gw.rebuild_active_colliders();
            // Step 1: Climb silky 12m East Balcony stairs (z=44 -> z=28) -> y >= 4.90, ZERO teleporter hijack!
            gw.fps.reset({38.0f, 0.60f, 44.0f}, 0.0f);
            for (int i = 0; i < 420 && gw.fps.pos.z > -20.5f; ++i) gw.step(walk, cfg);
            CHECK(gw.fps.pos.y >= 4.70f);
            CHECK(gw.fps.pos.x > 34.0f && gw.fps.pos.x < 42.0f);  // Never accidentally teleported away!
            CHECK(gw.fps.pos.z <= -20.0f);                        // Reached Skybridge entrance cleanly!
            // Step 2: Turn West (-X) and walk straight across Skybridge through unlocked Blue Door to Gold Key!
            gw.fps.yaw = kPi * 0.5f;
            for (int i = 0; i < 550 && !gw.has_key(KeyColor::GoldenStar); ++i) gw.step(walk, cfg);
            CHECK(gw.has_key(KeyColor::GoldenStar));
        }

        // 9. True 3D Voxel Flight Staged Key & Map-Piece Reachability Audit across ALL 3 6DoF Levels (L3, L5, L8)!
        for (u32 lv : {3u, 5u, 8u}) {
            LevelData ld{};
            generate_level_by_index(lv, 20261225ULL, ld);
            auto can_fly_to = [&](u8 owned_mask, const Vec3& goal) -> bool {
                const int step = 4, x0 = -84, y0 = -48, z0 = -132, nx = 43, ny = 25, nz = 67;
                std::vector<Aabb> boxes = ld.colliders;
                for (const auto& d : ld.locked_doors) {
                    if (owned_mask & (1u << static_cast<u8>(d.color))) continue;
                    boxes.push_back(d.closed_box);
                }
                auto blocked = [&](f32 wx, f32 wy, f32 wz) -> bool {
                    for (const auto& b : boxes) {
                        if (wx > b.min.x - 1.0f && wx < b.max.x + 1.0f &&
                            wy > b.min.y - 1.0f && wy < b.max.y + 1.0f &&
                            wz > b.min.z - 1.0f && wz < b.max.z + 1.0f) return true;
                    }
                    return false;
                };
                std::vector<u8> vis(static_cast<std::size_t>(nx * ny * nz), 0u);
                struct P3 { int ix, iy, iz; };
                std::vector<P3> q;
                int sx = clamp_val(static_cast<int>(std::round((ld.spawn_pos.x - x0) / step)), 0, nx - 1);
                int sy = clamp_val(static_cast<int>(std::round((ld.spawn_pos.y - y0) / step)), 0, ny - 1);
                int sz = clamp_val(static_cast<int>(std::round((ld.spawn_pos.z - z0) / step)), 0, nz - 1);
                vis[static_cast<std::size_t>((sz * ny + sy) * nx + sx)] = 1u;
                q.push_back({sx, sy, sz});
                static constexpr int d6[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
                for (std::size_t h = 0; h < q.size(); ++h) {
                    auto c = q[h];
                    f32 wx = static_cast<f32>(x0 + c.ix * step);
                    f32 wy = static_cast<f32>(y0 + c.iy * step);
                    f32 wz = static_cast<f32>(z0 + c.iz * step);
                    if (length(Vec3{wx - goal.x, wy - goal.y, wz - goal.z}) <= 5.5f) return true;
                    for (int k = 0; k < 6; ++k) {
                        int nix = c.ix + d6[k][0], niy = c.iy + d6[k][1], niz = c.iz + d6[k][2];
                        if (nix < 0 || nix >= nx || niy < 0 || niy >= ny || niz < 0 || niz >= nz) continue;
                        std::size_t id = static_cast<std::size_t>((niz * ny + niy) * nx + nix);
                        if (vis[id]) continue;
                        f32 nwx = static_cast<f32>(x0 + nix * step);
                        f32 nwy = static_cast<f32>(y0 + niy * step);
                        f32 nwz = static_cast<f32>(z0 + niz * step);
                        if (blocked(nwx, nwy, nwz) || blocked((wx + nwx) * 0.5f, (wy + nwy) * 0.5f, (wz + nwz) * 0.5f)) continue;
                        vis[id] = 1u;
                        q.push_back({nix, niy, niz});
                    }
                }
                return false;
            };
            u8 all_k = 0u;
            for (const auto& k : ld.keys) {
                u8 req = (k.color == KeyColor::PeppermintRed) ? 0u : (k.color == KeyColor::GlacierBlue ? 1u : 3u);
                CHECK(can_fly_to(req, k.pos));
                all_k |= static_cast<u8>(1u << static_cast<u8>(k.color));
            }
            if (ld.has_map_piece) CHECK(can_fly_to(all_k, ld.map_piece_pos));
        }

        // Verify towering FPS Sky-Beacon renders for uncollected keys & vanishes once collected!
        GameWorld bw{};
        bw.load_level_index(1u, 20261225ULL);
        bw.targets.clear(); bw.pickups.clear(); bw.barrels.clear();
        bw.level.special_props.clear(); bw.level.teleporters.clear();
        bw.fps.reset({0.0f, 1.5f, -225.0f}, 0.0f);  // Looking North at Keep 2nd Story
        bw.curr_cam_pos = bw.fps.eye_position();
        bw.curr_cam_rot = bw.fps.camera_rotation();
        std::vector<PbrVertex> kv_before, kv_after;
        std::vector<u32> ki_before, ki_after;
        bw.build_dynamic_mesh(bw.curr_cam_pos, bw.curr_cam_rot, kv_before, ki_before);
        for (std::size_t k = 0; k < bw.key_collected.size(); ++k) bw.key_collected[k] = true;
        bw.build_dynamic_mesh(bw.curr_cam_pos, bw.curr_cam_rot, kv_after, ki_after);
        CHECK(kv_before.size() > kv_after.size() + 120u);  // Sky-Beacon spire rendered tall & vanished cleanly on collect!
    }
}

void test_m10_4_dof6_nav_and_pad_diag() {
    using namespace cd;
    // 1. 6DoF voxel occupancy + benchmark mine_path cells stay open on L3/L5/L8.
    for (u32 lv : {3u, 5u, 8u}) {
        GameWorld w{};
        w.load_level_index(lv, 20261225ULL);
        int open_cnt = 0;
        for (u8 v : w.level.dof6_open) if (v) ++open_cnt;
        CHECK(open_cnt >= 35);
        CHECK(w.level.dof6_open[LevelData::dof6_idx(3, 1, 10)] == 1u);
        CHECK(w.level.dof6_open[LevelData::dof6_idx(3, 1, 9)]  == 1u);
        // Spawn is visited (2); adjacent same-deck open cell (3,1,9) is peeked (1); adjacent decks stay 0.
        CHECK(w.dof6_explored[LevelData::dof6_idx(3, 1, 10)] == 2u);
        CHECK(w.dof6_explored[LevelData::dof6_idx(3, 1, 9)]  == 1u);
        CHECK(w.dof6_explored[LevelData::dof6_idx(3, 0, 10)] == 0u);
        CHECK(w.dof6_explored[LevelData::dof6_idx(3, 2, 10)] == 0u);
        // Even inside a 4-deck open vertical shaft, revealing Deck 1 does NOT leak onto Deck 0 or Deck 2!
        int sx = (lv == 5u) ? 5 : 1;
        CHECK(w.level.dof6_open[LevelData::dof6_idx(sx, 0, 7)] == 1u);
        CHECK(w.level.dof6_open[LevelData::dof6_idx(sx, 1, 7)] == 1u);
        CHECK(w.level.dof6_open[LevelData::dof6_idx(sx, 2, 7)] == 1u);
        CHECK(w.reveal_dof6_around(LevelData::dof6_cell_center(sx, 1, 7)));
        CHECK(w.dof6_explored[LevelData::dof6_idx(sx, 1, 7)] == 2u);
        CHECK(w.dof6_explored[LevelData::dof6_idx(sx, 0, 7)] == 0u);
        CHECK(w.dof6_explored[LevelData::dof6_idx(sx, 2, 7)] == 0u);
        CHECK(!w.reveal_dof6_around(LevelData::dof6_cell_center(sx, 1, 7)));
    }
    {
        GameWorld w3{};
        w3.load_level_index(3u, 20261225ULL);
        const int mp[][3] = {{3,1,10},{3,1,9},{2,1,9},{1,1,9},{1,1,8},{1,1,7},{1,2,7},{1,3,7}};
        for (const auto& c : mp) CHECK(w3.level.dof6_open[LevelData::dof6_idx(c[0], c[1], c[2])] == 1u);

        // 2. Guide Pulse progression: RED KEY -> RED DOOR -> BLUE KEY -> BLUE DOOR -> MAP PIECE (L3).
        CHECK(w3.guide_has_goal);
        CHECK(std::strcmp(w3.guide_label, "RED KEY") == 0);
        CHECK(w3.guide_path.size() >= 2u);
        CHECK(w3.guide_goal_dist > 10.0f);
        CHECK(w3.guide_pulse_timer <= 0.0f);  // Not on by default!

        w3.trigger_dof6_guide_pulse();
        CHECK(w3.guide_pulse_timer > 6.5f);

        // Grant Red Key -> RED DOOR
        w3.keys_owned_mask |= static_cast<u8>(1u << static_cast<u8>(KeyColor::PeppermintRed));
        w3.update_dof6_guide(false, false);
        CHECK(std::strcmp(w3.guide_label, "RED DOOR") == 0);
        CHECK(w3.guide_path.size() >= 2u);

        // Unlock Red Door -> BLUE KEY
        w3.door_unlocked[0] = true;
        w3.update_dof6_guide(false, false);
        CHECK(std::strcmp(w3.guide_label, "BLUE KEY") == 0);

        // Grant Blue Key -> BLUE DOOR
        w3.keys_owned_mask |= static_cast<u8>(1u << static_cast<u8>(KeyColor::GlacierBlue));
        w3.update_dof6_guide(false, false);
        CHECK(std::strcmp(w3.guide_label, "BLUE DOOR") == 0);

        // Unlock Blue Door -> MAP PIECE
        w3.door_unlocked[1] = true;
        w3.update_dof6_guide(false, false);
        CHECK(std::strcmp(w3.guide_label, "MAP PIECE") == 0);
        CHECK(w3.guide_path.size() >= 2u);

        // 3. Guide Pulse emits 3D dynamic geometry & 2D HUD chevron.
        w3.targets.clear(); w3.pickups.clear(); w3.barrels.clear();
        w3.level.special_props.clear(); w3.level.keys.clear();
        w3.dof6.reset(LevelData::dof6_cell_center(3, 1, 10), Quat::identity());
        w3.curr_cam_pos = w3.dof6.eye_position();
        w3.curr_cam_rot = w3.dof6.camera_rotation();
        std::vector<PbrVertex> dv_off, dv_on;
        std::vector<u32> di_off, di_on;
        w3.guide_pulse_timer = 0.0f;
        w3.build_dynamic_mesh(w3.curr_cam_pos, w3.curr_cam_rot, dv_off, di_off);
        w3.guide_pulse_timer = 6.0f;
        w3.build_dynamic_mesh(w3.curr_cam_pos, w3.curr_cam_rot, dv_on, di_on);
        CHECK(dv_on.size() > dv_off.size() + 40u);
    }
    {
        // L5 3-key progression hits GOLD KEY -> GOLD DOOR -> MAP PIECE.
        GameWorld w5{};
        w5.load_level_index(5u, 20261225ULL);
        w5.keys_owned_mask |= (1u << 0u) | (1u << 1u);
        for (std::size_t d = 0; d < w5.level.locked_doors.size(); ++d) {
            if (w5.level.locked_doors[d].color != KeyColor::GoldenStar) w5.door_unlocked[d] = true;
        }
        w5.update_dof6_guide(false, false);
        CHECK(std::strcmp(w5.guide_label, "GOLD KEY") == 0);
        w5.keys_owned_mask |= (1u << 2u);
        w5.update_dof6_guide(false, false);
        CHECK(std::strcmp(w5.guide_label, "GOLD DOOR") == 0);
        for (std::size_t d = 0; d < w5.door_unlocked.size(); ++d) w5.door_unlocked[d] = true;
        w5.update_dof6_guide(false, false);
        CHECK(std::strcmp(w5.guide_label, "MAP PIECE") == 0);
    }
    {
        // 4. Auto-pulse triggers after 18s of idling without entering a new cell, and new cell resets lost timer.
        GameWorld wa{};
        wa.load_level_index(3u, 20261225ULL);
        wa.targets.clear();
        wa.invincible_timer = 60.0f;
        Config cfg{};
        UnifiedInput idle{};
        for (int t = 0; t < 600; ++t) wa.step(idle, cfg);  // 10s
        CHECK(wa.guide_pulse_timer <= 0.0f);
        CHECK(wa.guide_lost_timer > 9.0f);
        // Moving into a brand-new cell (3,1,9) resets guide_lost_timer!
        wa.dof6.pos = LevelData::dof6_cell_center(3, 1, 9);
        wa.step(idle, cfg);
        CHECK(wa.guide_lost_timer < 0.1f);
        CHECK(wa.dof6_explored[LevelData::dof6_idx(3, 1, 9)] == 2u);
        // Idling 18.2s inside (3,1,9) fires quiet auto-pulse!
        for (int t = 0; t < 1095; ++t) wa.step(idle, cfg);
        CHECK(wa.guide_pulse_timer > 5.0f);

        // 5. Controls menu diagnostic footer renders extra geometry cleanly without NaNs.
        UiState ui{};
        ui.menu_open = true;
        ui.page = MenuPage::Controls;
        std::vector<UiVertex> v0, v1;
        build_hud_and_menu_ui(wa, cfg, ui, 16.0f / 9.0f, 60.0f, "SDR", v0, "ATMOS", "XI14 P1", nullptr);
        build_hud_and_menu_ui(wa, cfg, ui, 16.0f / 9.0f, 60.0f, "SDR", v1, "ATMOS", "XI14 P1",
                              "XI:1 WGI:1(0000/1) RAW:1(42) MM:1 0B05:1B4C L+0.0,+0.0 R+0.0,+0.0 T0.0,0.0 B0000");
        CHECK(v1.size() > v0.size() + 100u);
        for (const auto& v : v1) CHECK(std::isfinite(v.x) && std::isfinite(v.y));

        // 6DoF per-deck slice map renders cleanly with deck stack.
        ui.menu_open = false;
        wa.automap_open = true;
        build_hud_and_menu_ui(wa, cfg, ui, 16.0f / 9.0f, 60.0f, "SDR", v1, "ATMOS", nullptr, nullptr);
        CHECK(v1.size() > 200u);
        for (const auto& v : v1) CHECK(std::isfinite(v.x) && std::isfinite(v.y));
    }
}

}  // namespace

int main() {
    test_math_and_quaternions();
    test_static_batch_visibility();
    test_benchmark();
    test_config_roundtrip();
    test_level_determinism_and_separation();
    test_fps_movement_and_collision();
    test_6dof_full_360_loop_no_gimbal_lock();
    test_friendship_conversion_and_rare_bleep();
    test_multithreaded_procedural_atlas();
    test_dashboard_config_menu_and_treat_jar();
    test_m2_partymatch_and_campaign_locks();
    test_m5_toys_bosses_and_ranks();
    test_m6_decals_and_visuals();
    test_m8_demoscene_and_atmos_masterpiece();
    test_m9_audio_visual_cinema_tricks();
    test_m10_pinata_party_elevators_and_ammo();
    test_m10_3_doom_combat_and_earthquake();
    test_m10_4_dof6_nav_and_pad_diag();

    // Continuous play from spawn, including the upper floors that a ground-only search skips.
    for (cd::u64 seed : {20261225ULL, 1225ULL, 42ULL, 999999ULL, 0xDEADBEEFULL}) {
        for (cd::u32 lv = 1; lv <= 10; ++lv) CHECK(campaign_test::replay(lv, seed));
    }

    if (g_failed == 0) {
        std::printf("ALL CHRISTMAS DREAMS M1 CORE TESTS PASSED!\n");
        return 0;
    }
    std::printf("FAILED: %d check(s)\n", g_failed);
    return 1;
}
