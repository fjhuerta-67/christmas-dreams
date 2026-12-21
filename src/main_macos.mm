#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "audio/sound_engine.h"
#include "core/config.h"
#include "core/rng.h"
#include "game/world.h"
#include "gfx/renderer_metal.h"
#include "net/dedicated_server.h"
#include "platform/platform.h"
#include "platform/benchmark_frame.h"
#include "ui/hud_menu.h"

namespace {

void show_mac_alert(const char* title, const char* msg) {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleCritical;
    alert.messageText = [NSString stringWithUTF8String:title ? title : "Christmas Dreams"];
    alert.informativeText = [NSString stringWithUTF8String:msg ? msg : "Initialization failed."];
    [alert runModal];
}

void get_config_path(char* out, std::size_t out_sz) {
    const char* home = std::getenv("HOME");
    if (home && home[0]) {
        char dir[512];
        std::snprintf(dir, sizeof(dir), "%s/Library/Application Support/ChristmasDreams", home);
        mkdir(dir, 0755);
        std::snprintf(out, out_sz, "%s/config.ini", dir);
    } else {
        std::snprintf(out, out_sz, "config.ini");
    }
}

}  // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        using namespace cd;

        char cfg_path[640];
        get_config_path(cfg_path, sizeof(cfg_path));
        Config cfg{};
        if (!load_config(cfg_path, cfg)) {
            save_config(cfg_path, cfg);
        }
        if (!cfg.dev_mode_unlocked && cfg.active_level > cfg.max_unlocked_level) {
            cfg.active_level = clamp_val(cfg.max_unlocked_level, 1u, 10u);
        }
        if (!cfg.dev_mode_unlocked && cfg.pm_arena_level > cfg.max_unlocked_level) {
            cfg.pm_arena_level = clamp_val(cfg.max_unlocked_level, 1u, 10u);
        }

        // Built-in Headless Dedicated Server mode (`./ChristmasDreams --dedicated --level 1 --port 27125 --bots 7`)!
        if (maybe_run_dedicated_server(argc, argv, cfg, &platform_time_sec, [](u32 ms) { usleep(ms * 1000u); })) {
            return 0;
        }

        PlatformWindow win{};
        if (!platform_create_window(win, "CDInteractive - Christmas Dreams", cfg.window_width, cfg.window_height)) {
            show_mac_alert("Christmas Dreams", "Failed to create macOS window.");
            return 1;
        }

        RendererMetal renderer{};
        if (!renderer.init(win, cfg)) {
            show_mac_alert("Christmas Dreams — Metal Init Failed",
                           renderer.last_error[0] ? renderer.last_error : "Metal initialization failed.");
            platform_destroy_window(win);
            return 2;
        }
        if (cfg.fullscreen) {
            platform_set_fullscreen(win, true);
        }

        u64 current_seed = cfg.dm_seed ? cfg.dm_seed : 20261225ULL;
        Rng seed_rng(current_seed);

        PlatformInputState pin{};
        UiState ui_state{};
        Benchmark benchmark{};
        SoundEngine audio{};
        SpatialAudioMode active_audio_mode = cfg.spatial_mode;
        audio.set_volumes(cfg.vol_master, cfg.vol_music, cfg.vol_sfx);
        audio.start(active_audio_mode);

        f32 victory_timer     = 0.0f;
        f32 level_clear_timer = 0.0f;
        bool victory_shown    = false;
        bool tally_shown      = false;
        bool hi_score_dirty   = false;
        bool intro_briefing_pending = true;
        u32  pending_next_level     = 0u;
        u32  pending_keep_score     = 0u;
        i32  pending_keep_lives     = 3;

        auto rank_score_val = [](char r) -> int {
            return (r == 'S') ? 4 : (r == 'A' ? 3 : (r == 'B' ? 2 : (r == 'C' ? 1 : 0)));
        };
        auto record_best_rank = [&](u32 lv, char r) {
            if (lv < 1u || lv > 10u) return;
            if (rank_score_val(r) > rank_score_val(cfg.level_ranks[lv - 1u])) {
                cfg.level_ranks[lv - 1u] = r;
            }
        };

        GameWorld world{};
        world.third_person = cfg.third_person;
        auto load_current_level = [&](u32 lvl_idx, bool show_briefing = true) {
            cfg.active_level = clamp_val(lvl_idx, 1u, 10u);
            world.load_level_index(cfg.active_level, current_seed, cfg.pm_pickup_rules);
            renderer.upload_static_level(world.level.vertices, world.level.indices);
            victory_timer     = 0.0f;
            level_clear_timer = 0.0f;
            victory_shown     = false;
            tally_shown       = false;
            if (show_briefing) {
                ui_state.start_level_briefing(cfg.active_level);
                platform_set_mouse_lock(win, pin, false);
            }
        };
        load_current_level(cfg.active_level, false);
        ui_state.start_opening_backstory();
        platform_set_mouse_lock(win, pin, false);

        std::vector<PbrVertex> dyn_verts;
        std::vector<u32> dyn_indices;
        std::vector<UiVertex> ui_verts;
        dyn_verts.reserve(16384);
        dyn_indices.reserve(32768);
        ui_verts.reserve(24000);

        const u64 exe_kb = platform_exe_size_bytes() / 1024ULL;
        f64 prev_t       = platform_time_sec();
        f64 accum        = 0.0;
        PendingSimInput pend{};
        f64 hud_timer    = 0.0;
        u32 fps_frames   = 0;
        f32 display_fps  = 60.0f;

        while (!win.should_close) {
            platform_poll_events(win, pin);
            if (pin.req_quit) break;
            if (benchmark.active()) {
                benchmark_frame(benchmark, world, cfg, ui_state, pin.menu_ev, win, renderer, audio, dyn_verts, dyn_indices, ui_verts);
                prev_t = platform_time_sec();
                continue;
            }
            if (pin.req_toggle_fullscreen) {
                cfg.fullscreen = !win.fullscreen;
                platform_set_fullscreen(win, cfg.fullscreen);
                save_config(cfg_path, cfg);
            }

            f64 now = platform_time_sec();
            f64 dt  = clamp_val(now - prev_t, 0.0, 0.1);
            prev_t  = now;

            if (pin.req_secret_credits) {
                ui_state.start_secret_credits();
                platform_set_mouse_lock(win, pin, false);
                accum = 0.0;
            }

            // Handle Opening Backstory, Hidden CDInteractive Credits, Pre-Level Briefing, Ultra-Secret Splash & Cartoon Ending!
            bool in_cutscene = (ui_state.cutscene != CutsceneMode::None);
            if (in_cutscene) {
                pend.clear();
                CutsceneMode prev_cm = ui_state.cutscene;
                bool still_active = ui_state.step_cutscene(pin.menu_ev, static_cast<f32>(dt));
                if (!still_active) {
                    accum = 0.0;
                    if (prev_cm == CutsceneMode::OpeningBackstory && intro_briefing_pending) {
                        intro_briefing_pending = false;
                        ui_state.start_level_briefing(cfg.active_level);
                        platform_set_mouse_lock(win, pin, false);
                    } else if (prev_cm == CutsceneMode::UltraSecretSplash) {
                        world.load_pacman_secret_level(ui_state.cutscene_level, current_seed);
                        renderer.upload_static_level(world.level.vertices, world.level.indices);
                        platform_set_mouse_lock(win, pin, true);
                    } else if (prev_cm == CutsceneMode::LevelTally && pending_next_level >= 1u) {
                        u32 nxt = pending_next_level;
                        pending_next_level = 0u;
                        load_current_level(nxt, true);
                        world.score = pending_keep_score;
                        world.lives = pending_keep_lives;
                    } else if (prev_cm == CutsceneMode::LevelBriefing || prev_cm == CutsceneMode::OpeningBackstory) {
                        platform_set_mouse_lock(win, pin, true);
                    }
                }
            } else {
                // Handle Interactive Config Menu (Esc / F10)!
                bool was_open = ui_state.menu_open;
                MenuActions mact = ui_state.handle_menu(pin.menu_ev, cfg, static_cast<f32>(dt));
                if (mact.start_benchmark) {
                    launch_benchmark(benchmark, world, ui_state);
                    continue;
                }
                if (ui_state.menu_open && !was_open) {
                    platform_set_mouse_lock(win, pin, false);
                }
                if (mact.quit_game) break;
                if (world.third_person != cfg.third_person) {
                    world.set_third_person(cfg.third_person, false);
                }
                if (mact.save_config_now) save_config(cfg_path, cfg);
                if (mact.apply_video_res) {
                    platform_set_fullscreen(win, cfg.fullscreen);
                    if (!cfg.fullscreen) {
                        platform_resize_window(win, cfg.window_width, cfg.window_height);
                    }
                    win.resized = true;
                }
                if (mact.open_secret_credits) {
                    ui_state.start_secret_credits();
                    platform_set_mouse_lock(win, pin, false);
                    accum = 0.0;
                } else if (mact.play_backstory_now) {
                    intro_briefing_pending = false;
                    ui_state.start_opening_backstory();
                    platform_set_mouse_lock(win, pin, false);
                    accum = 0.0;
                } else if (mact.play_ending_now) {
                    ui_state.start_cartoon_ending();
                    platform_set_mouse_lock(win, pin, false);
                    accum = 0.0;
                } else if (mact.enter_partymatch_page || mact.refresh_partymatch) {
                    if (mact.join_lan_server_now && !world.party.lan_servers.empty()) {
                        char lan_ip[48];
                        format_net_addr(world.party.lan_servers[0].addr, lan_ip, sizeof(lan_ip));
                        std::snprintf(cfg.pm_join_addr, sizeof(cfg.pm_join_addr), "%s", lan_ip);
                        world.join_partymatch_client(cfg.pm_join_addr, cfg);
                        ui_state.menu_open = false;
                        platform_set_mouse_lock(win, pin, true);
                        accum = 0.0;
                    } else {
                        world.party.start_lobby_probe(cfg.udp_port);
                    }
                } else if (mact.host_partymatch_now) {
                    if (world.start_partymatch_host(cfg, current_seed, false)) {
                        renderer.upload_static_level(world.level.vertices, world.level.indices);
                        world.party_level_dirty = false;
                    }
                    platform_set_mouse_lock(win, pin, true);
                    accum = 0.0;
                } else if (mact.join_partymatch_now) {
                    world.join_partymatch_client(cfg.pm_join_addr, cfg);
                    platform_set_mouse_lock(win, pin, true);
                    accum = 0.0;
                } else if (mact.leave_partymatch_now) {
                    world.leave_partymatch();
                    load_current_level(cfg.active_level, false);
                    platform_set_mouse_lock(win, pin, true);
                    accum = 0.0;
                } else if (mact.load_level_now) {
                    world.leave_partymatch();
                    load_current_level(mact.target_level, true);
                    accum = 0.0;
                } else if (mact.toggle_mode) {
                    world.leave_partymatch();
                    u32 next_lv = (world.level.mode == LevelMode::OnFootFPS) ? 3u : 1u;
                    load_current_level(next_lv, true);
                    accum = 0.0;
                } else if (mact.resume_game) {
                    platform_set_mouse_lock(win, pin, true);
                    accum = 0.0;
                }

                // Clicking the game viewport when menu & cutscene are closed locks the mouse cleanly!
                if (!ui_state.menu_open && ui_state.cutscene == CutsceneMode::None &&
                    !pin.mouse_locked && pin.menu_ev.mouse_click) {
                    platform_set_mouse_lock(win, pin, true);
                }

                if (ui_state.menu_open || ui_state.cutscene != CutsceneMode::None) {
                    pend.clear();
                }

                if (!ui_state.menu_open && ui_state.cutscene == CutsceneMode::None) {
                    const bool in_pm = (world.party.role != PartyRole::Off);
                    world.scoreboard_open = in_pm && pin.is_bound_down(KeyCode::Tab);
                    if (pin.req_ending_video && !in_pm) {
                        if (cfg.dev_mode_unlocked || cfg.campaign_completed) {
                            ui_state.start_cartoon_ending();
                            platform_set_mouse_lock(win, pin, false);
                            accum = 0.0;
                        } else {
                            std::snprintf(world.pickup_banner, sizeof(world.pickup_banner), "BEAT LEVEL 10 SANTA (OR UNLOCK DEV MODE)!");
                            world.pickup_banner_timer = 2.4f;
                        }
                    }
                    if (pin.req_toggle_map) {
                        world.automap_open = !world.automap_open;
                    }
                    bool guide_fired = false;
                    if (pin.req_guide_ping && world.level.mode == LevelMode::Flight6DoF && !world.level.is_pacman_secret) {
                        world.trigger_dof6_guide_pulse();
                        guide_fired = true;
                    }
                    if (pin.req_toggle_camera) {
                        cfg.third_person = !cfg.third_person;
                        world.set_third_person(cfg.third_person, true);
                        save_config(cfg_path, cfg);
                    }
                    if (pin.req_fx_toggle != 0u && !(guide_fired && pin.req_fx_toggle == 8u)) {
                        if (cfg.dev_mode_unlocked) {
                            world.toggle_special_fx(pin.req_fx_toggle);
                        } else {
                            std::snprintf(world.pickup_banner, sizeof(world.pickup_banner), "FIND FX PROPS IN-WORLD (DEV KEYS LOCKED)!");
                            world.pickup_banner_timer = 2.2f;
                        }
                    }
                    if (!in_pm && (pin.req_level_step != 0 || pin.req_toggle_mode || pin.req_mode_fps || pin.req_mode_6dof || pin.req_new_seed)) {
                        if (!cfg.dev_mode_unlocked) {
                            std::snprintf(world.pickup_banner, sizeof(world.pickup_banner), "LEVEL SKIP LOCKED! BEAT LEVEL OR UNLOCK DEV MODE!");
                            world.pickup_banner_timer = 2.4f;
                        } else if (pin.req_level_step != 0) {
                            int lv = (static_cast<int>(cfg.active_level) - 1 + pin.req_level_step + 10) % 10 + 1;
                            load_current_level(static_cast<u32>(lv), true);
                            accum = 0.0;
                        } else if (pin.req_toggle_mode) {
                            u32 next_lv = (world.level.mode == LevelMode::OnFootFPS) ? 3u : 1u;
                            load_current_level(next_lv, true);
                            accum = 0.0;
                        } else if (pin.req_mode_fps) {
                            load_current_level(1u, true);
                            accum = 0.0;
                        } else if (pin.req_mode_6dof) {
                            load_current_level(3u, true);
                            accum = 0.0;
                        } else if (pin.req_new_seed) {
                            current_seed = seed_rng.next_u64();
                            load_current_level(cfg.active_level, false);
                            accum = 0.0;
                        }
                    }

                    if (ui_state.cutscene == CutsceneMode::None) {
                        accum += dt;
                        f32 sens = ((world.level.mode == LevelMode::OnFootFPS) ? cfg.mouse_sens_fps : cfg.mouse_sens_6dof) / max_val(world.zoom_mag, 1.0f);
                        f32 pad_yaw   = 4.20f * cfg.gamepad_aim_sens / max_val(world.zoom_mag, 1.0f);
                        f32 pad_pitch = 3.10f * cfg.gamepad_aim_sens / max_val(world.zoom_mag, 1.0f);
                        f32 kb_r    = (pin.is_bound_down(cfg.binds.strafe_right) ? 1.0f : 0.0f) - (pin.is_bound_down(cfg.binds.strafe_left) ? 1.0f : 0.0f);
                        f32 kb_f    = (pin.is_bound_down(cfg.binds.move_fwd)     ? 1.0f : 0.0f) - (pin.is_bound_down(cfg.binds.move_back)   ? 1.0f : 0.0f);
                        f32 kb_u    = (pin.is_bound_down(cfg.binds.jump_up)      ? 1.0f : 0.0f) - (pin.is_bound_down(cfg.binds.crouch_down) ? 1.0f : 0.0f);
                        f32 kb_roll = (pin.is_bound_down(cfg.binds.roll_right)   ? 1.0f : 0.0f) - (pin.is_bound_down(cfg.binds.roll_left)   ? 1.0f : 0.0f);
                        f32 pad_mx  = clamp_val(pin.pad_lx * cfg.gamepad_move_sens, -1.0f, 1.0f);
                        f32 pad_my  = clamp_val(pin.pad_ly * cfg.gamepad_move_sens, -1.0f, 1.0f);

                        pend.look_dx += pin.raw_mouse_dx * sens + pin.pad_rx * pad_yaw   * static_cast<f32>(dt);
                        pend.look_dy += pin.raw_mouse_dy * sens - pin.pad_ry * pad_pitch * static_cast<f32>(dt);
                        if (pin.req_weapon >= 0) pend.select_weapon = pin.req_weapon;
                        pend.weapon_cycle += pin.req_weapon_delta + ((world.level.mode == LevelMode::OnFootFPS) ? ((pin.pad_rb_edge ? 1 : 0) - (pin.pad_lb_edge ? 1 : 0)) : 0);
                        pend.belt_cycle   += pin.req_belt_cycle;
                        if (pin.req_belt_use)      pend.belt_use   = true;
                        if (pin.req_belt_milk)     pend.belt_milk  = true;
                        if (pin.req_belt_tap >= 0) pend.belt_tap   = pin.req_belt_tap;
                        if (pin.req_zoom_cycle)    pend.zoom_cycle = true;
                        if (pin.menu_ev.nav_enter || pin.menu_ev.mouse_click || (pin.menu_ev.any_key == KeyCode::Space) || pin.pad_a_edge) {
                            pend.respawn = true;
                        }

                        UnifiedInput uin{};
                        uin.move_right    = clamp_val(kb_r + pad_mx, -1.0f, 1.0f);
                        uin.move_fwd      = clamp_val(kb_f + pad_my, -1.0f, 1.0f);
                        uin.move_up       = clamp_val(kb_u + (pin.pad_a ? 1.0f : 0.0f) - (pin.pad_b ? 1.0f : 0.0f), -1.0f, 1.0f);
                        uin.roll_input    = clamp_val(kb_roll + (pin.pad_rb ? 1.0f : 0.0f) - (pin.pad_lb ? 1.0f : 0.0f), -1.0f, 1.0f);
                        uin.jump          = pin.is_bound_down(cfg.binds.jump_up) || pin.pad_a;
                        uin.crouch        = pin.is_bound_down(cfg.binds.crouch_down) || pin.is_bound_down(KeyCode::C) || pin.pad_b;
                        uin.jetpack       = pin.is_bound_down(KeyCode::J);
                        uin.sprint_boost  = pin.is_bound_down(cfg.binds.sprint_boost) || pin.pad_l3;
                        uin.level_horizon = pin.is_bound_down(cfg.binds.horizon_lvl) ||
                                            (world.level.mode == LevelMode::Flight6DoF && pin.pad_lb && pin.pad_rb);
                        uin.fire_pulse    = (pin.mouse_locked && pin.is_bound_down(cfg.binds.fire)) || (pin.pad_rt > 0.25f);
                        uin.zoom_hold     = (pin.mouse_locked && pin.is_bound_down(KeyCode::MouseRight)) || (pin.pad_lt > 0.25f);
                        uin.tickle_press  = (pin.mouse_locked && pin.is_bound_down(cfg.binds.fire)) || pin.is_bound_down(KeyCode::Space) || pin.is_bound_down(KeyCode::E) || (pin.pad_rt > 0.25f) || pin.pad_a || pin.pad_x;

                        while (accum >= static_cast<f64>(kSimDt)) {
                            UnifiedInput step_in = uin;
                            step_in.look_dx         = pend.look_dx;
                            step_in.look_dy         = pend.look_dy;
                            step_in.select_weapon   = pend.select_weapon;
                            step_in.weapon_cycle    = pend.weapon_cycle;
                            step_in.belt_cycle      = pend.belt_cycle;
                            step_in.belt_use        = pend.belt_use;
                            step_in.belt_quick_milk = pend.belt_milk;
                            step_in.belt_use_slot   = pend.belt_tap;
                            step_in.zoom_cycle      = pend.zoom_cycle;
                            step_in.respawn_press   = pend.respawn;
                            pend.clear();
                            world.step(step_in, cfg);
                            world.step_partymatch_net(now, step_in, cfg);
                            accum -= static_cast<f64>(kSimDt);
                        }

                        if (world.score > cfg.high_score) {
                            cfg.high_score = world.score;
                            hi_score_dirty = true;
                        }

                        if (world.ultra_secret_triggered) {
                            world.ultra_secret_triggered = false;
                            ui_state.start_ultra_secret_splash(cfg.active_level);
                            platform_set_mouse_lock(win, pin, false);
                            accum = 0.0;
                        } else if (world.pac_return_requested) {
                            bool s_woke  = world.pac_woke_up;
                            u32 s_score  = world.score;
                            i32 s_lives  = world.lives;
                            u8  s_wmask  = world.weapons_owned_mask;
                            i32 s_ac = world.ammo_candy, s_acf = world.ammo_confetti, s_ag = world.ammo_grenade, s_acr = world.ammo_cream;
                            BeltSlot s_bs = world.belt_selected;
                            f32 s_bm = world.belt_milk_reserve;
                            u8 s_bb = world.belt_boots, s_bj = world.belt_treat_jar, s_bc = world.belt_cocoa, s_bk = world.belt_clock;
                            u32 ret_lvl = world.pac_return_level;
                            load_current_level(ret_lvl, false);
                            world.score              = s_score;
                            world.lives              = s_lives;
                            world.weapons_owned_mask = s_wmask;
                            world.ammo_candy         = s_ac;
                            world.ammo_confetti      = s_acf;
                            world.ammo_grenade       = s_ag;
                            world.ammo_cream         = s_acr;
                            world.belt_selected      = s_bs;
                            world.belt_milk_reserve  = s_bm;
                            world.belt_boots         = s_bb;
                            world.belt_treat_jar     = s_bj;
                            world.belt_cocoa         = s_bc;
                            world.belt_clock         = s_bk;
                            world.ultra_secret_used  = true;
                            world.invincible_timer   = s_woke ? 4.0f : 10.0f;
                            std::snprintf(world.pickup_banner, sizeof(world.pickup_banner), "%s",
                                          s_woke ? "WOKE UP FROM PAC-LAND! BONUS SCORE SAVED!"
                                                 : "PAC-LAND CLEARED! +5000 PTS, +2 LIVES & FULL AMMO!");
                            world.pickup_banner_timer = 4.2f;
                            audio.play_2d(SfxKind::OvenDing);
                            platform_set_mouse_lock(win, pin, true);
                            accum = 0.0;
                        } else if (world.rebake_requested) {
                            if (hi_score_dirty) { save_config(cfg_path, cfg); hi_score_dirty = false; }
                            world.score = 0;
                            load_current_level(cfg.active_level, false);
                            audio.play_2d(SfxKind::OvenDing);
                            platform_set_mouse_lock(win, pin, true);
                            accum = 0.0;
                        }

                        // Campaign Progression Auto-Advance: clearing Exit Gate (FPS) or Map Piece (6DoF) opens Doom Rank Tally & unlocks next level!
                        if (world.party.role == PartyRole::Off && !world.level.is_pacman_secret &&
                            (world.exit_gate_reached || world.map_piece_collected) && cfg.active_level < 10u && !tally_shown) {
                            level_clear_timer += static_cast<f32>(dt);
                            if (level_clear_timer >= 1.6f) {
                                tally_shown = true;
                                record_best_rank(cfg.active_level, world.compute_level_rank());
                                u32 next_lv = clamp_val(cfg.active_level + 1u, 1u, 10u);
                                if (next_lv > cfg.max_unlocked_level) cfg.max_unlocked_level = next_lv;
                                save_config(cfg_path, cfg);
                                pending_next_level = next_lv;
                                pending_keep_score = world.score;
                                pending_keep_lives = world.lives;
                                ui_state.start_level_tally(world);
                                platform_set_mouse_lock(win, pin, false);
                                accum = 0.0;
                            }
                        }

                        // Auto-launch the 6-Scene Old-School Cartoon Ending 2.2s after befriending Santa Claus in L10!
                        if (world.campaign_victory && !victory_shown) {
                            victory_timer += static_cast<f32>(dt);
                            if (victory_timer >= 2.2f) {
                                victory_shown          = true;
                                record_best_rank(10u, world.compute_level_rank());
                                cfg.campaign_completed = true;
                                cfg.max_unlocked_level = 10u;
                                save_config(cfg_path, cfg);
                                ui_state.start_cartoon_ending();
                                platform_set_mouse_lock(win, pin, false);
                            }
                        }
                    }
                }
            }

            // Keep PartyMatch UDP / LAN Browser / STUN alive even while Esc menu is open, and upload newly synced Client arenas!
            if (ui_state.menu_open || ui_state.cutscene != CutsceneMode::None) {
                UnifiedInput idle_in{};
                world.step_partymatch_net(now, idle_in, cfg);
            }
            if (world.party_level_dirty) {
                renderer.upload_static_level(world.level.vertices, world.level.indices);
                world.party_level_dirty = false;
            }

            // Live M3 48 kHz 32-bit Float Spherical Audio (10 Orchestral Soundtracks + Auto-Harmonizing Weapons + 3D Voices!)
            if (cfg.spatial_mode != active_audio_mode) {
                active_audio_mode = cfg.spatial_mode;
                audio.reconfigure_mode(active_audio_mode);
            }
            audio.set_volumes(cfg.vol_master, cfg.vol_music, cfg.vol_sfx);
            if (ui_state.cutscene == CutsceneMode::LevelBriefing || ui_state.cutscene == CutsceneMode::OpeningBackstory) {
                audio.set_track(MusicTrack::Briefing8Bit);
            } else if (ui_state.cutscene == CutsceneMode::CartoonEnding || ui_state.cutscene == CutsceneMode::SecretCredits ||
                       ui_state.cutscene == CutsceneMode::LevelTally) {
                audio.set_track(MusicTrack::Ending8Bit);
            } else if (world.pinata_active()) {
                audio.set_track(MusicTrack::PinataDaleDale);
            } else if (ui_state.cutscene == CutsceneMode::UltraSecretSplash || world.level.is_pacman_secret || world.fx_disco_timer > 0.0f) {
                audio.set_track(MusicTrack::Disco8Bit);
            } else {
                audio.set_track_for_level(world.level.level_index);
            }

            f32 alpha    = (ui_state.menu_open || ui_state.cutscene != CutsceneMode::None) ? 1.0f : static_cast<f32>(accum / static_cast<f64>(kSimDt));
            Vec3 cam_pos = world.interpolated_view_pos(alpha);
            Quat cam_rot = world.interpolated_cam_rot(alpha);
            f32 aspect   = (win.height > 0) ? (static_cast<f32>(win.width) / static_cast<f32>(win.height)) : 1.777f;

            // Push full 6DoF Listener Orientation & Real-Time Ray-Probed Room Acoustics + flush 3D SFX/Voice events!
            ListenerPose lpose{};
            lpose.pos   = cam_pos;
            lpose.vel   = (world.level.mode == LevelMode::Flight6DoF) ? world.dof6.vel : world.fps.vel;
            lpose.rot   = cam_rot;
            lpose.biome = world.compute_acoustic_biome();
            audio.set_listener(lpose);
            const bool live_play = !ui_state.menu_open && ui_state.cutscene == CutsceneMode::None;
            platform_set_rumble(live_play ? world.rumble_low : 0.0f, live_play ? world.rumble_high : 0.0f);
            audio.set_atmosphere(world.compute_audio_atmosphere(live_play, ui_state.menu_open));
            for (const auto& ev : world.pending_sfx) {
                audio.push_event(ev);
            }
            world.pending_sfx.clear();
            world.audio_beat   = audio.live_beat_energy();
            world.audio_treble = audio.live_treble_energy();

            SceneUniforms uniforms{};
            world.fill_scene_uniforms(cfg, cam_pos, cam_rot, aspect, false, renderer.output_mode, uniforms);
            world.build_dynamic_mesh(cam_pos, cam_rot, dyn_verts, dyn_indices, alpha);
            build_hud_and_menu_ui(world, cfg, ui_state, aspect, display_fps, renderer.output_mode_label(), ui_verts, audio.output_mode_label(), pin.pad_connected ? pin.pad_label : nullptr);
            renderer.draw_frame(win, cfg, uniforms, dyn_verts, dyn_indices, ui_verts);
            win.resized = false;

            ++fps_frames;
            hud_timer += dt;
            if (hud_timer >= 0.25) {
                f64 fps = static_cast<f64>(fps_frames) / hud_timer;
                display_fps = static_cast<f32>(fps);
                char title[256];
                std::snprintf(
                    title, sizeof(title),
                    "CDInteractive - Christmas Dreams [%s] | Score %u | %.0f FPS | %s | %s%s%s | %llu KB | Esc: Config",
                    level_name_short(world.level.level_index),
                    world.score,
                    fps,
                    renderer.output_mode_label(),
                    audio.output_mode_label(),
                    pin.pad_connected ? " | " : "",
                    pin.pad_connected ? pin.pad_label : "",
                    static_cast<unsigned long long>(exe_kb));
                platform_set_title(win, title);
                if (hi_score_dirty) {
                    save_config(cfg_path, cfg);
                    hi_score_dirty = false;
                }
                fps_frames = 0;
                hud_timer  = 0.0;
            }
        }

        platform_set_rumble(0.0f, 0.0f);
        if (hi_score_dirty) save_config(cfg_path, cfg);
        world.leave_partymatch();
        audio.stop();
        renderer.shutdown();
        platform_destroy_window(win);
        return 0;
    }
}

#endif  // __APPLE__
