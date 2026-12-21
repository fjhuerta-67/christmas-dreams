#ifdef __ANDROID__

#include <android/input.h>
#include <android/keycodes.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "audio/sound_engine.h"
#include "core/config.h"
#include "core/rng.h"
#include "game/world.h"
#include "gfx/renderer_vk.h"
#include "platform/platform.h"
#include "platform/benchmark_frame.h"
#include "ui/hud_menu.h"

namespace cd {
namespace {

struct AndroidApp {
    ANativeActivity* activity = nullptr;
    std::mutex       mtx;
    ANativeWindow*   pending_win   = nullptr;
    AInputQueue*     pending_queue = nullptr;
    bool             win_changed   = false;
    bool             queue_changed = false;
    std::atomic<bool> quit{false};
    std::atomic<bool> paused{false};
    std::thread      worker;

    // Multi-touch virtual twin-stick & Fire/Jump state!
    i32  move_pid = -1, look_pid = -1;
    f32  move_org_x = 0.0f, move_org_y = 0.0f;
    f32  look_prev_x = 0.0f, look_prev_y = 0.0f;
    f32  touch_lx = 0.0f, touch_ly = 0.0f;
    bool touch_fire = false, touch_jump = false;
};

void process_android_input(AndroidApp* app, AInputQueue* q, const PlatformWindow& win, PlatformInputState& pin) {
    pin.raw_mouse_dx          = 0.0f;
    pin.raw_mouse_dy          = 0.0f;
    pin.req_weapon            = -1;
    pin.req_weapon_delta      = 0;
    pin.req_belt_cycle        = 0;
    pin.req_belt_use          = false;
    pin.req_belt_milk         = false;
    pin.req_belt_tap          = -1;
    pin.req_zoom_cycle        = false;
    pin.req_toggle_map        = false;
    pin.req_guide_ping        = false;
    pin.req_toggle_camera     = false;
    pin.req_secret_credits    = false;
    pin.menu_ev               = MenuEvents{};
    pin.pad_a_edge = pin.pad_lb_edge = pin.pad_rb_edge = false;

    if (!q) return;
    const f32 fw = static_cast<f32>(max_val(win.width,  1u));
    const f32 fh = static_cast<f32>(max_val(win.height, 1u));

    AInputEvent* ev = nullptr;
    while (AInputQueue_getEvent(q, &ev) >= 0) {
        if (AInputQueue_preDispatchEvent(q, ev)) continue;
        int handled = 0;
        int32_t etype = AInputEvent_getType(ev);
        int32_t esrc  = AInputEvent_getSource(ev);

        if (etype == AINPUT_EVENT_TYPE_MOTION) {
            if ((esrc & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
                pin.pad_connected = true;
                std::snprintf(pin.pad_label, sizeof(pin.pad_label), "ANDROID PAD");
                f32 lx = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_X, 0);
                f32 ly = -AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Y, 0);
                f32 rx = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Z, 0);
                f32 ry = -AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RZ, 0);
                pin.pad_lx = (std::fabs(lx) > 0.16f) ? lx : 0.0f;
                pin.pad_ly = (std::fabs(ly) > 0.16f) ? ly : 0.0f;
                pin.pad_rx = (std::fabs(rx) > 0.16f) ? rx : 0.0f;
                pin.pad_ry = (std::fabs(ry) > 0.16f) ? ry : 0.0f;
                pin.pad_lt = max_val(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_LTRIGGER, 0),
                                     AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_BRAKE, 0));
                pin.pad_rt = max_val(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RTRIGGER, 0),
                                     AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_GAS, 0));
                handled = 1;
            } else {
                int32_t act  = AMotionEvent_getAction(ev);
                int32_t code = act & AMOTION_EVENT_ACTION_MASK;
                int32_t pidx = (act & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
                if (code == AMOTION_EVENT_ACTION_DOWN || code == AMOTION_EVENT_ACTION_POINTER_DOWN) {
                    int32_t pid = AMotionEvent_getPointerId(ev, pidx);
                    f32 px = AMotionEvent_getX(ev, pidx);
                    f32 py = AMotionEvent_getY(ev, pidx);
                    f32 nx = clamp_val(px / fw, 0.0f, 1.0f);
                    f32 ny = clamp_val(py / fh, 0.0f, 1.0f);
                    pin.menu_ev.mouse_x_01  = nx;
                    pin.menu_ev.mouse_y_01  = ny;
                    pin.menu_ev.mouse_click = true;
                    if (nx > 0.88f && ny < 0.09f) {
                        pin.menu_ev.toggle_menu = true;
                    } else if (nx >= 0.82f && ny >= 0.58f && ny <= 0.73f) {
                        app->touch_fire = true;
                    } else if (nx >= 0.82f && ny > 0.73f && ny <= 0.86f) {
                        app->touch_jump = true;
                    } else if (nx >= 0.545f && nx <= 0.825f && ny >= 0.775f && ny <= 0.855f) {
                        i32 slot = static_cast<i32>((nx - 0.545f) / ((0.825f - 0.545f) / 5.0f));
                        pin.req_belt_tap = clamp_val(slot, 0, 4);
                    } else if (nx < 0.44f && app->move_pid < 0) {
                        app->move_pid   = pid;
                        app->move_org_x = px;
                        app->move_org_y = py;
                    } else if (nx >= 0.44f && app->look_pid < 0) {
                        app->look_pid    = pid;
                        app->look_prev_x = px;
                        app->look_prev_y = py;
                    }
                    handled = 1;
                } else if (code == AMOTION_EVENT_ACTION_MOVE) {
                    std::size_t cnt = AMotionEvent_getPointerCount(ev);
                    for (std::size_t i = 0; i < cnt; ++i) {
                        int32_t pid = AMotionEvent_getPointerId(ev, i);
                        f32 px = AMotionEvent_getX(ev, i);
                        f32 py = AMotionEvent_getY(ev, i);
                        if (pid == app->move_pid) {
                            f32 span = max_val(fh * 0.14f, 40.0f);
                            app->touch_lx = clamp_val((px - app->move_org_x) / span, -1.0f, 1.0f);
                            app->touch_ly = clamp_val((app->move_org_y - py) / span, -1.0f, 1.0f);
                        } else if (pid == app->look_pid) {
                            pin.raw_mouse_dx += (px - app->look_prev_x) * 1.4f;
                            pin.raw_mouse_dy += (py - app->look_prev_y) * 1.4f;
                            app->look_prev_x = px;
                            app->look_prev_y = py;
                        }
                    }
                    handled = 1;
                } else if (code == AMOTION_EVENT_ACTION_UP || code == AMOTION_EVENT_ACTION_POINTER_UP || code == AMOTION_EVENT_ACTION_CANCEL) {
                    int32_t pid = AMotionEvent_getPointerId(ev, pidx);
                    if (pid == app->move_pid || code == AMOTION_EVENT_ACTION_CANCEL) {
                        app->move_pid = -1;
                        app->touch_lx = 0.0f;
                        app->touch_ly = 0.0f;
                    }
                    if (pid == app->look_pid || code == AMOTION_EVENT_ACTION_CANCEL) {
                        app->look_pid = -1;
                    }
                    if (code == AMOTION_EVENT_ACTION_UP || code == AMOTION_EVENT_ACTION_CANCEL) {
                        app->touch_fire = false;
                        app->touch_jump = false;
                    }
                    handled = 1;
                }
            }
        } else if (etype == AINPUT_EVENT_TYPE_KEY) {
            int32_t kc   = AKeyEvent_getKeyCode(ev);
            bool    down = (AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_DOWN);
            if (kc == AKEYCODE_BACK && down)             { pin.menu_ev.toggle_menu = true; handled = 1; }
            else if (kc == AKEYCODE_BUTTON_START && down){ pin.menu_ev.toggle_menu = true; handled = 1; }
            else if (kc == AKEYCODE_BUTTON_A)            { pin.pad_a = down; if (down) { pin.pad_a_edge = true; pin.menu_ev.nav_enter = true; } handled = 1; }
            else if (kc == AKEYCODE_BUTTON_B)            { pin.pad_b = down; if (down) pin.menu_ev.nav_back = true; handled = 1; }
            else if (kc == AKEYCODE_BUTTON_X)            { pin.pad_x = down; if (down) pin.req_toggle_camera = true; handled = 1; }
            else if (kc == AKEYCODE_BUTTON_Y)            { pin.pad_y = down; if (down) pin.req_weapon_delta += 1; handled = 1; }
            else if (kc == AKEYCODE_BUTTON_L1)           { pin.pad_lb = down; if (down) pin.pad_lb_edge = true; handled = 1; }
            else if (kc == AKEYCODE_BUTTON_R1)           { pin.pad_rb = down; if (down) pin.pad_rb_edge = true; handled = 1; }
            else if (kc == AKEYCODE_DPAD_UP && down)     { pin.menu_ev.nav_up = true; pin.req_guide_ping = true; handled = 1; }
            else if (kc == AKEYCODE_DPAD_DOWN && down)   { pin.menu_ev.nav_down = true; pin.req_belt_use = true; handled = 1; }
            else if (kc == AKEYCODE_DPAD_LEFT && down)   { pin.menu_ev.nav_left = true; pin.req_belt_cycle -= 1; handled = 1; }
            else if (kc == AKEYCODE_DPAD_RIGHT && down)  { pin.menu_ev.nav_right = true; pin.req_belt_cycle += 1; handled = 1; }
        }
        AInputQueue_finishEvent(q, ev, handled);
    }
}

void android_game_thread(AndroidApp* app) {
    char cfg_path[512] = "config.ini";
    if (app->activity && app->activity->internalDataPath && app->activity->internalDataPath[0]) {
        std::snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", app->activity->internalDataPath);
    }
    Config cfg{};
    if (!load_config(cfg_path, cfg)) {
        cfg.control_device    = ControlDevice::TouchScreen;
        cfg.touch_hud_overlay = true;
        cfg.spatial_mode      = SpatialAudioMode::HrtfHeadphones;
        save_config(cfg_path, cfg);
    }
    if (!cfg.dev_mode_unlocked && cfg.active_level > cfg.max_unlocked_level) {
        cfg.active_level = clamp_val(cfg.max_unlocked_level, 1u, 10u);
    }

    u64 current_seed = cfg.dm_seed ? cfg.dm_seed : 20261225ULL;
    PlatformWindow win{};
    PlatformInputState pin{};
    UiState ui_state{};
    Benchmark benchmark{};
    SoundEngine audio{};
    audio.set_volumes(cfg.vol_master, cfg.vol_music, cfg.vol_sfx);
    audio.start(cfg.spatial_mode);

    GameWorld world{};
    world.third_person = cfg.third_person;
    world.load_level_index(cfg.active_level, current_seed, cfg.pm_pickup_rules);
    ui_state.start_opening_backstory();

    RendererVk renderer{};
    bool renderer_ready = false;
    AInputQueue* cur_queue = nullptr;
    ANativeWindow* cur_win = nullptr;
    bool intro_briefing_pending = true;
    bool tally_shown = false, victory_shown = false;
    f32 level_clear_timer = 0.0f, victory_timer = 0.0f;
    u32 pending_next_level = 0u, pending_keep_score = 0u;
    i32 pending_keep_lives = 3;

    std::vector<PbrVertex> dyn_verts;
    std::vector<u32> dyn_indices;
    std::vector<UiVertex> ui_verts;
    dyn_verts.reserve(16384);
    dyn_indices.reserve(32768);
    ui_verts.reserve(24000);

    f64 prev_t = platform_time_sec();
    f64 accum  = 0.0;
    f32 display_fps = 60.0f;
    f64 hud_timer = 0.0;
    u32 fps_frames = 0;
    PendingSimInput pend{};

    while (!app->quit.load(std::memory_order_relaxed)) {
        {
            std::lock_guard<std::mutex> lk(app->mtx);
            if (app->queue_changed) {
                cur_queue = app->pending_queue;
                app->queue_changed = false;
            }
            process_android_input(app, cur_queue, win, pin);
            if (app->win_changed) {
                if (benchmark.active()) benchmark.stop();  // New surfaces reload the campaign below.
                if (renderer_ready) {
                    renderer.shutdown();
                    renderer_ready = false;
                }
                cur_win = app->pending_win;
                app->win_changed = false;
                if (cur_win) {
                    win.native_handle = cur_win;
                    win.width         = static_cast<u32>(max_val(ANativeWindow_getWidth(cur_win),  640));
                    win.height        = static_cast<u32>(max_val(ANativeWindow_getHeight(cur_win), 360));
                    cfg.window_width  = win.width;
                    cfg.window_height = win.height;
                    win.fullscreen    = true;
                    if (renderer.init(win, cfg)) {
                        renderer.upload_static_level(world.level.vertices, world.level.indices);
                        renderer_ready = true;
                    }
                }
            }
        }

        if (!renderer_ready || app->paused.load(std::memory_order_relaxed)) {
            if (benchmark.active()) {
                benchmark.stop();
                world.party_level_dirty = true;  // Re-upload the paused campaign on resume.
            }
            usleep(16000u);
            prev_t = platform_time_sec();
            continue;
        }

        if (benchmark.active()) {
            benchmark_frame(benchmark, world, cfg, ui_state, pin.menu_ev, win, renderer, audio, dyn_verts, dyn_indices, ui_verts);
            prev_t = platform_time_sec();
            continue;
        }
        f64 now = platform_time_sec();
        f64 dt  = clamp_val(now - prev_t, 0.0, 0.1);
        prev_t  = now;

        auto load_lv = [&](u32 lv, bool show_brief) {
            cfg.active_level = clamp_val(lv, 1u, 10u);
            world.load_level_index(cfg.active_level, current_seed, cfg.pm_pickup_rules);
            renderer.upload_static_level(world.level.vertices, world.level.indices);
            tally_shown = false; victory_shown = false;
            level_clear_timer = 0.0f; victory_timer = 0.0f;
            if (show_brief) ui_state.start_level_briefing(cfg.active_level);
        };

        if (ui_state.cutscene != CutsceneMode::None) {
            pend.clear();
            CutsceneMode prev_cm = ui_state.cutscene;
            if (!ui_state.step_cutscene(pin.menu_ev, static_cast<f32>(dt))) {
                accum = 0.0;
                if (prev_cm == CutsceneMode::OpeningBackstory && intro_briefing_pending) {
                    intro_briefing_pending = false;
                    ui_state.start_level_briefing(cfg.active_level);
                } else if (prev_cm == CutsceneMode::UltraSecretSplash) {
                    world.load_pacman_secret_level(ui_state.cutscene_level, current_seed);
                    renderer.upload_static_level(world.level.vertices, world.level.indices);
                } else if (prev_cm == CutsceneMode::LevelTally && pending_next_level >= 1u) {
                    u32 nxt = pending_next_level; pending_next_level = 0u;
                    load_lv(nxt, true);
                    world.score = pending_keep_score;
                    world.lives = pending_keep_lives;
                }
            }
        } else {
            MenuActions mact = ui_state.handle_menu(pin.menu_ev, cfg, static_cast<f32>(dt));
            if (mact.start_benchmark) {
                launch_benchmark(benchmark, world, ui_state);
                continue;
            }
            if (mact.quit_game) { app->quit.store(true); break; }
            if (mact.save_config_now) save_config(cfg_path, cfg);
            if (mact.open_secret_credits) ui_state.start_secret_credits();
            else if (mact.play_backstory_now) { intro_briefing_pending = false; ui_state.start_opening_backstory(); }
            else if (mact.play_ending_now) ui_state.start_cartoon_ending();
            else if (mact.host_partymatch_now) {
                if (world.start_partymatch_host(cfg, current_seed, false)) {
                    renderer.upload_static_level(world.level.vertices, world.level.indices);
                    world.party_level_dirty = false;
                }
            } else if (mact.join_partymatch_now) {
                world.join_partymatch_client(cfg.pm_join_addr, cfg);
            } else if (mact.leave_partymatch_now) {
                world.leave_partymatch();
                load_lv(cfg.active_level, false);
            } else if (mact.load_level_now) {
                world.leave_partymatch();
                load_lv(mact.target_level, true);
            }

            if (ui_state.menu_open || ui_state.cutscene != CutsceneMode::None) {
                pend.clear();
            }

            if (!ui_state.menu_open && ui_state.cutscene == CutsceneMode::None) {
                if (pin.req_guide_ping && world.level.mode == LevelMode::Flight6DoF && !world.level.is_pacman_secret) {
                    world.trigger_dof6_guide_pulse();
                }
                if (pin.req_toggle_camera) {
                    cfg.third_person = !cfg.third_person;
                    world.set_third_person(cfg.third_person, true);
                    save_config(cfg_path, cfg);
                }
                accum += dt;
                f32 sens = ((world.level.mode == LevelMode::OnFootFPS) ? cfg.mouse_sens_fps : cfg.mouse_sens_6dof) / max_val(world.zoom_mag, 1.0f);
                f32 pad_yaw   = 4.20f * cfg.gamepad_aim_sens / max_val(world.zoom_mag, 1.0f);
                f32 pad_pitch = 3.10f * cfg.gamepad_aim_sens / max_val(world.zoom_mag, 1.0f);
                f32 pad_mx    = clamp_val(pin.pad_lx * cfg.gamepad_move_sens, -1.0f, 1.0f);
                f32 pad_my    = clamp_val(pin.pad_ly * cfg.gamepad_move_sens, -1.0f, 1.0f);

                pend.look_dx += pin.raw_mouse_dx * sens + pin.pad_rx * pad_yaw   * static_cast<f32>(dt);
                pend.look_dy += pin.raw_mouse_dy * sens - pin.pad_ry * pad_pitch * static_cast<f32>(dt);
                pend.weapon_cycle += pin.req_weapon_delta + ((world.level.mode == LevelMode::OnFootFPS) ? ((pin.pad_rb_edge ? 1 : 0) - (pin.pad_lb_edge ? 1 : 0)) : 0);
                pend.belt_cycle   += pin.req_belt_cycle;
                if (pin.req_belt_use)      pend.belt_use  = true;
                if (pin.req_belt_milk)     pend.belt_milk = true;
                if (pin.req_belt_tap >= 0) pend.belt_tap  = pin.req_belt_tap;
                if (pin.menu_ev.mouse_click || pin.pad_a_edge) pend.respawn = true;

                UnifiedInput uin{};
                uin.move_right    = clamp_val(app->touch_lx + pad_mx, -1.0f, 1.0f);
                uin.move_fwd      = clamp_val(app->touch_ly + pad_my, -1.0f, 1.0f);
                uin.move_up       = (app->touch_jump || pin.pad_a) ? 1.0f : (pin.pad_b ? -1.0f : 0.0f);
                uin.roll_input    = (pin.pad_rb ? 1.0f : 0.0f) - (pin.pad_lb ? 1.0f : 0.0f);
                uin.jump          = app->touch_jump || pin.pad_a;
                uin.crouch        = pin.pad_b;
                uin.sprint_boost  = (std::fabs(uin.move_fwd) > 0.85f) || pin.pad_l3;
                uin.level_horizon = (world.level.mode == LevelMode::Flight6DoF && pin.pad_lb && pin.pad_rb);
                uin.fire_pulse    = app->touch_fire || (pin.pad_rt > 0.25f);
                uin.zoom_hold     = (pin.pad_lt > 0.25f);
                uin.tickle_press  = app->touch_fire || app->touch_jump || pin.pad_a;

                while (accum >= static_cast<f64>(kSimDt)) {
                    UnifiedInput s = uin;
                    s.look_dx         = pend.look_dx;
                    s.look_dy         = pend.look_dy;
                    s.weapon_cycle    = pend.weapon_cycle;
                    s.belt_cycle      = pend.belt_cycle;
                    s.belt_use        = pend.belt_use;
                    s.belt_quick_milk = pend.belt_milk;
                    s.belt_use_slot   = pend.belt_tap;
                    s.respawn_press   = pend.respawn;
                    pend.clear();
                    world.step(s, cfg);
                    world.step_partymatch_net(now, s, cfg);
                    accum -= static_cast<f64>(kSimDt);
                }
                if (world.score > cfg.high_score) cfg.high_score = world.score;
                if (world.ultra_secret_triggered) {
                    world.ultra_secret_triggered = false;
                    ui_state.start_ultra_secret_splash(cfg.active_level);
                } else if (world.pac_return_requested) {
                    bool s_woke = world.pac_woke_up;
                    u32 s_score = world.score; i32 s_lives = world.lives; u8 s_wmask = world.weapons_owned_mask;
                    i32 s_ac = world.ammo_candy, s_acf = world.ammo_confetti, s_ag = world.ammo_grenade, s_acr = world.ammo_cream;
                    BeltSlot s_bs = world.belt_selected; f32 s_bm = world.belt_milk_reserve;
                    u8 s_bb = world.belt_boots, s_bj = world.belt_treat_jar, s_bc = world.belt_cocoa, s_bk = world.belt_clock;
                    u32 ret_lvl = world.pac_return_level;
                    load_lv(ret_lvl, false);
                    world.score = s_score; world.lives = s_lives; world.weapons_owned_mask = s_wmask;
                    world.belt_selected = s_bs; world.belt_milk_reserve = s_bm;
                    world.belt_boots = s_bb; world.belt_treat_jar = s_bj; world.belt_cocoa = s_bc; world.belt_clock = s_bk;
                    (void)s_woke;
                    world.ammo_candy = s_ac; world.ammo_confetti = s_acf; world.ammo_grenade = s_ag; world.ammo_cream = s_acr;
                    world.ultra_secret_used = true; world.invincible_timer = 10.0f;
                    audio.play_2d(SfxKind::OvenDing);
                } else if (world.rebake_requested) {
                    world.score = 0;
                    load_lv(cfg.active_level, false);
                }
                auto rval = [](char ch) -> int {
                    return (ch == 'S') ? 4 : (ch == 'A' ? 3 : (ch == 'B' ? 2 : (ch == 'C' ? 1 : 0)));
                };
                if (world.party.role == PartyRole::Off && !world.level.is_pacman_secret &&
                    (world.exit_gate_reached || world.map_piece_collected) && cfg.active_level < 10u && !tally_shown) {
                    level_clear_timer += static_cast<f32>(dt);
                    if (level_clear_timer >= 1.6f) {
                        tally_shown = true;
                        u32 next_lv = clamp_val(cfg.active_level + 1u, 1u, 10u);
                        if (next_lv > cfg.max_unlocked_level) cfg.max_unlocked_level = next_lv;
                        char r = world.compute_level_rank();
                        if (rval(r) > rval(cfg.level_ranks[cfg.active_level - 1u])) {
                            cfg.level_ranks[cfg.active_level - 1u] = r;
                        }
                        save_config(cfg_path, cfg);
                        pending_next_level = next_lv;
                        pending_keep_score = world.score;
                        pending_keep_lives = world.lives;
                        ui_state.start_level_tally(world);
                    }
                }
                if (world.campaign_victory && !victory_shown) {
                    victory_timer += static_cast<f32>(dt);
                    if (victory_timer >= 2.2f) {
                        victory_shown = true;
                        char r = world.compute_level_rank();
                        if (rval(r) > rval(cfg.level_ranks[9])) cfg.level_ranks[9] = r;
                        cfg.campaign_completed = true;
                        cfg.max_unlocked_level = 10u;
                        save_config(cfg_path, cfg);
                        ui_state.start_cartoon_ending();
                    }
                }
            }
        }

        if (world.party_level_dirty) {
            renderer.upload_static_level(world.level.vertices, world.level.indices);
            world.party_level_dirty = false;
        }
        if (ui_state.cutscene == CutsceneMode::LevelBriefing || ui_state.cutscene == CutsceneMode::OpeningBackstory) audio.set_track(MusicTrack::Briefing8Bit);
        else if (ui_state.cutscene == CutsceneMode::CartoonEnding || ui_state.cutscene == CutsceneMode::SecretCredits || ui_state.cutscene == CutsceneMode::LevelTally) audio.set_track(MusicTrack::Ending8Bit);
        else if (world.pinata_active()) audio.set_track(MusicTrack::PinataDaleDale);
        else if (ui_state.cutscene == CutsceneMode::UltraSecretSplash || world.level.is_pacman_secret || world.fx_disco_timer > 0.0f) audio.set_track(MusicTrack::Disco8Bit);
        else audio.set_track_for_level(world.level.level_index);

        f32 alpha    = (ui_state.menu_open || ui_state.cutscene != CutsceneMode::None) ? 1.0f : static_cast<f32>(accum / static_cast<f64>(kSimDt));
        Vec3 cam_pos = world.interpolated_view_pos(alpha);
        Quat cam_rot = world.interpolated_cam_rot(alpha);
        f32 aspect   = static_cast<f32>(win.width) / static_cast<f32>(max_val(win.height, 1u));

        ListenerPose lp{};
        lp.pos   = cam_pos;
        lp.vel   = (world.level.mode == LevelMode::Flight6DoF) ? world.dof6.vel : world.fps.vel;
        lp.rot   = cam_rot;
        lp.biome = world.compute_acoustic_biome();
        audio.set_listener(lp);
        audio.set_atmosphere(world.compute_audio_atmosphere(!ui_state.menu_open && ui_state.cutscene == CutsceneMode::None, ui_state.menu_open));
        for (const auto& ev : world.pending_sfx) audio.push_event(ev);
        world.pending_sfx.clear();
        world.audio_beat   = audio.live_beat_energy();
        world.audio_treble = audio.live_treble_energy();

        SceneUniforms uniforms{};
        world.fill_scene_uniforms(cfg, cam_pos, cam_rot, aspect, true, renderer.output_mode, uniforms);
        world.build_dynamic_mesh(cam_pos, cam_rot, dyn_verts, dyn_indices, alpha);
        build_hud_and_menu_ui(world, cfg, ui_state, aspect, display_fps, renderer.output_mode_label(), ui_verts, audio.output_mode_label(), pin.pad_connected ? pin.pad_label : "TOUCH");
        renderer.draw_frame(win, cfg, uniforms, dyn_verts, dyn_indices, ui_verts);
        win.resized = false;

        ++fps_frames;
        hud_timer += dt;
        if (hud_timer >= 0.5) {
            display_fps = static_cast<f32>(static_cast<f64>(fps_frames) / hud_timer);
            fps_frames = 0; hud_timer = 0.0;
        }
    }

    save_config(cfg_path, cfg);
    world.leave_partymatch();
    audio.stop();
    if (renderer_ready) renderer.shutdown();
}

void on_window_created(ANativeActivity* act, ANativeWindow* w) {
    auto* app = static_cast<AndroidApp*>(act->instance);
    std::lock_guard<std::mutex> lk(app->mtx);
    app->pending_win = w;
    app->win_changed = true;
}
void on_window_destroyed(ANativeActivity* act, ANativeWindow*) {
    auto* app = static_cast<AndroidApp*>(act->instance);
    std::lock_guard<std::mutex> lk(app->mtx);
    app->pending_win = nullptr;
    app->win_changed = true;
}
void on_input_created(ANativeActivity* act, AInputQueue* q) {
    auto* app = static_cast<AndroidApp*>(act->instance);
    std::lock_guard<std::mutex> lk(app->mtx);
    app->pending_queue = q;
    app->queue_changed = true;
}
void on_input_destroyed(ANativeActivity* act, AInputQueue*) {
    auto* app = static_cast<AndroidApp*>(act->instance);
    std::lock_guard<std::mutex> lk(app->mtx);
    app->pending_queue = nullptr;
    app->queue_changed = true;
}
void on_pause(ANativeActivity* act) {
    static_cast<AndroidApp*>(act->instance)->paused.store(true, std::memory_order_relaxed);
}
void on_resume(ANativeActivity* act) {
    static_cast<AndroidApp*>(act->instance)->paused.store(false, std::memory_order_relaxed);
}
void on_destroy(ANativeActivity* act) {
    auto* app = static_cast<AndroidApp*>(act->instance);
    app->quit.store(true, std::memory_order_relaxed);
    if (app->worker.joinable()) app->worker.join();
    delete app;
    act->instance = nullptr;
}

}  // namespace
}  // namespace cd

extern "C" __attribute__((visibility("default")))
void ANativeActivity_onCreate(ANativeActivity* activity, void*, size_t) {
    auto* app = new cd::AndroidApp{};
    app->activity = activity;
    activity->instance = app;
    activity->callbacks->onNativeWindowCreated   = cd::on_window_created;
    activity->callbacks->onNativeWindowDestroyed = cd::on_window_destroyed;
    activity->callbacks->onInputQueueCreated     = cd::on_input_created;
    activity->callbacks->onInputQueueDestroyed   = cd::on_input_destroyed;
    activity->callbacks->onPause                 = cd::on_pause;
    activity->callbacks->onResume                = cd::on_resume;
    activity->callbacks->onDestroy               = cd::on_destroy;
    app->worker = std::thread(cd::android_game_thread, app);
}

#endif  // __ANDROID__
