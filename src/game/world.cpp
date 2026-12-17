#include "game/world.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace cd {

void GameWorld::load_level(LevelMode mode, u64 seed) {
    load_level_index(mode == LevelMode::Flight6DoF ? 3u : 1u, seed, PickupRuleMode::All7Standard);
}

void GameWorld::load_level_index(u32 level_1_to_10, u64 seed, PickupRuleMode rules) {
    generate_level_by_index(level_1_to_10, seed, level, rules);

    fps.reset(level.spawn_pos, 0.0f);
    dof6.reset(level.spawn_pos, level.spawn_rot);

    targets.clear();
    targets.reserve(level.targets.size());
    for (const auto& sp : level.targets) {
        TargetEntity e{};
        e.kind         = sp.kind;
        e.base_pos     = sp.pos;
        e.pos          = sp.pos;
        e.patrol_axis  = sp.patrol_axis;
        e.patrol_amp   = sp.patrol_amp;
        e.patrol_speed = sp.patrol_speed;
        e.radius       = sp.radius;
        e.max_joy      = sp.max_joy;
        targets.push_back(e);
    }

    pickups.clear();
    pickups.reserve(level.pickups.size());
    for (const auto& pk : level.pickups) {
        PickupEntity p{};
        p.kind     = pk.kind;
        p.base_pos = pk.pos;
        p.active   = true;
        pickups.push_back(p);
    }
    secret_found.assign(level.secrets.size(), false);
    special_cooldown.assign(level.special_props.size(), 0.0f);
    keys_owned_mask = 0;
    key_collected.assign(level.keys.size(), false);
    door_unlocked.assign(level.locked_doors.size(), false);
    door_open_t.assign(level.locked_doors.size(), 0.0f);
    locked_hint_cooldown = 0.0f;
    rebuild_active_colliders();

    last_pulse          = {};
    lives               = 3;
    ammo_candy          = 60;
    ammo_confetti       = 16;
    ammo_cream          = 4;
    crumb_meter         = 100.0f;
    invincible_timer    = 0.0f;
    super_cocoa_timer   = 0.0f;
    fx_8bit_timer       = 0.0f;
    fx_crt_test_timer   = 0.0f;
    fx_halluc_timer     = 0.0f;
    fx_disco_timer      = 0.0f;
    disco_drop_t        = 0.0f;
    disco_anchor_pos    = {0.0f, 14.5f, 0.0f};
    disco_ball_pos      = disco_anchor_pos;
    for (const auto& sp : level.special_props) {
        if (sp.kind == SpecialPropKind::ElfDjBooth) {
            disco_anchor_pos = {sp.pos.x, sp.disco_anchor_y, sp.pos.z};
            disco_ball_pos   = disco_anchor_pos;
            break;
        }
    }
    low_crumb_tv_alert  = false;
    nibble_cooldown     = 0.0f;
    last_nibble_time    = -99.0f;
    last_nibble_source  = -1;
    bleep_used_in_level = false;
    face_happy_timer    = 1.2f;
    face_hurt_timer     = 0.0f;
    face_bleep_timer    = 0.0f;
    std::snprintf(pickup_banner, sizeof(pickup_banner), "%s", level_name_short(level.level_index));
    pickup_banner_timer = 2.8f;
    map_piece_collected = false;
    exit_gate_reached   = false;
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

const char* GameWorld::active_weapon_name() const {
    switch (active_weapon) {
        case WeaponSlot::ChristmasFlute:       return "1:Christmas Flute";
        case WeaponSlot::CandyThrower:         return "2:CandyThrower";
        case WeaponSlot::PartyPopper:          return "3:Party Popper";
        case WeaponSlot::WhippedCreamLauncher: return "4:Whipped Cream BFG";
    }
    return "CandyThrower";
}

void GameWorld::step(const UnifiedInput& in, const Config& cfg) {
    prev_cam_pos = curr_cam_pos;
    prev_cam_rot = curr_cam_rot;

    sim_time += kSimDt;
    ++tick_count;
    fire_cooldown       = max_val(0.0f, fire_cooldown - kSimDt);
    weapon_recoil       = max_val(0.0f, weapon_recoil - kSimDt * 6.0f);
    last_pulse.ttl      = max_val(0.0f, last_pulse.ttl - kSimDt);
    invincible_timer    = max_val(0.0f, invincible_timer - kSimDt);
    super_cocoa_timer   = max_val(0.0f, super_cocoa_timer - kSimDt);
    fx_8bit_timer       = max_val(0.0f, fx_8bit_timer - kSimDt);
    fx_crt_test_timer   = max_val(0.0f, fx_crt_test_timer - kSimDt);
    fx_halluc_timer     = max_val(0.0f, fx_halluc_timer - kSimDt);
    fx_disco_timer      = max_val(0.0f, fx_disco_timer - kSimDt);
    nibble_cooldown     = max_val(0.0f, nibble_cooldown - kSimDt);
    face_happy_timer    = max_val(0.0f, face_happy_timer - kSimDt);
    face_hurt_timer     = max_val(0.0f, face_hurt_timer - kSimDt);
    face_bleep_timer    = max_val(0.0f, face_bleep_timer - kSimDt);
    pickup_banner_timer  = max_val(0.0f, pickup_banner_timer - kSimDt);
    locked_hint_cooldown = max_val(0.0f, locked_hint_cooldown - kSimDt);
    for (f32& cd : special_cooldown) cd = max_val(0.0f, cd - kSimDt);

    if (in.select_weapon >= 0 && in.select_weapon <= 3) {
        active_weapon = static_cast<WeaponSlot>(in.select_weapon);
    }

    bool cocoa_boost = (super_cocoa_timer > 0.0f);
    if (level.mode == LevelMode::OnFootFPS) {
        FpsInput fi{};
        fi.move_right = in.move_right * (cocoa_boost ? 1.25f : 1.0f);
        fi.move_fwd   = in.move_fwd   * (cocoa_boost ? 1.25f : 1.0f);
        fi.look_dx    = in.look_dx;
        fi.look_dy    = cfg.invert_pitch_fps ? -in.look_dy : in.look_dy;
        fi.jump       = in.jump;
        fi.sprint     = in.sprint_boost || cocoa_boost;
        fps.step(fi, active_colliders.data(), active_colliders.size(), kSimDt);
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
        di.boost         = in.sprint_boost || cocoa_boost;
        di.level_horizon = in.level_horizon;
        dof6.step(di, cfg.dof6_horizon_assist, active_colliders.data(), active_colliders.size(), kSimDt);
        curr_cam_pos = dof6.eye_position();
        curr_cam_rot = dof6.camera_rotation();

        if (level.has_map_piece && !map_piece_collected) {
            if (length(dof6.pos - level.map_piece_pos) < 5.0f) {
                map_piece_collected = true;
                face_happy_timer    = 2.2f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "NORTH POLE MAP PIECE FOUND!");
                pickup_banner_timer = 3.2f;
            }
        }
    }

    Vec3 player_pos = (level.mode == LevelMode::OnFootFPS) ? fps.pos : dof6.pos;

    // Discover Hidden Secret Areas (3 per mega-map!)
    for (std::size_t s = 0; s < level.secrets.size() && s < secret_found.size(); ++s) {
        if (!secret_found[s] && length(player_pos - level.secrets[s].center) <= level.secrets[s].radius) {
            secret_found[s]     = true;
            face_happy_timer    = 2.2f;
            pickup_banner_timer = 3.4f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "SECRET (%u/%zu): %s",
                          secrets_found_count(), level.secrets.size(), level.secrets[s].label);
        }
    }

    // Detect reaching Exit Candy Gate in FPS mega-maps!
    if (level.has_exit && !exit_gate_reached && length(player_pos - level.exit_pos) <= 4.5f) {
        exit_gate_reached   = true;
        face_happy_timer    = 2.5f;
        pickup_banner_timer = 3.5f;
        std::snprintf(pickup_banner, sizeof(pickup_banner), "EXIT GATE REACHED! PRESS ] FOR NEXT LEVEL!");
    }

    // Classic Doom Holiday Key Collection (Peppermint Red, Glacier Blue, Golden Star)!
    const f32 key_r = (level.mode == LevelMode::OnFootFPS) ? 2.6f : 6.0f;
    for (std::size_t k = 0; k < level.keys.size() && k < key_collected.size(); ++k) {
        if (key_collected[k]) continue;
        if (length(player_pos - level.keys[k].pos) <= key_r) {
            key_collected[k]     = true;
            keys_owned_mask     |= static_cast<u8>(1u << static_cast<u8>(level.keys[k].color));
            face_happy_timer     = 2.2f;
            pickup_banner_timer  = 3.4f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "GOT THE %s!", key_color_name(level.keys[k].color));
        }
    }

    // Locked Holiday Key Doors: slide smoothly upward when player approaches with matching key!
    bool doors_changed = false;
    const f32 door_trigger = (level.mode == LevelMode::OnFootFPS) ? 6.5f : 18.0f;
    for (std::size_t d = 0; d < level.locked_doors.size() && d < door_unlocked.size(); ++d) {
        const auto& ld = level.locked_doors[d];
        if (!door_unlocked[d]) {
            Vec3 closest{
                clamp_val(player_pos.x, ld.closed_box.min.x, ld.closed_box.max.x),
                clamp_val(player_pos.y, ld.closed_box.min.y, ld.closed_box.max.y),
                clamp_val(player_pos.z, ld.closed_box.min.z, ld.closed_box.max.z)
            };
            if (length(player_pos - closest) <= door_trigger) {
                if (has_key(ld.color)) {
                    door_unlocked[d]    = true;
                    face_happy_timer    = 2.0f;
                    pickup_banner_timer = 3.2f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "%s DOOR UNLOCKED!", key_color_name(ld.color));
                } else if (locked_hint_cooldown <= 0.0f) {
                    locked_hint_cooldown = 2.4f;
                    pickup_banner_timer  = 2.6f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "LOCKED! FIND THE %s!", key_color_name(ld.color));
                }
            }
        } else if (door_open_t[d] < 1.0f) {
            f32 prev_t = door_open_t[d];
            door_open_t[d] = min_val(1.0f, door_open_t[d] + kSimDt * 0.90f);
            if (prev_t < 0.72f && door_open_t[d] >= 0.72f) doors_changed = true;
        }
    }
    if (doors_changed) rebuild_active_colliders();

    // Situation #1, #3, #4: Touch Sculpted Interactive World Situations (8-Bit Gift, Rainbow Plant, Elf DJ Booth)!
    for (std::size_t i = 0; i < level.special_props.size() && i < special_cooldown.size(); ++i) {
        if (special_cooldown[i] > 0.0f) continue;
        const auto& sp = level.special_props[i];
        Vec3 check_c = sp.pos + Vec3{0.0f, (level.mode == LevelMode::OnFootFPS) ? 1.0f : 0.0f, 0.0f};
        if (length(player_pos - check_c) <= sp.trigger_radius) {
            face_happy_timer    = 2.0f;
            pickup_banner_timer = 3.4f;
            if (sp.kind == SpecialPropKind::Retro8BitGift) {
                fx_8bit_timer       = 20.0f;
                special_cooldown[i] = 4.0f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "8-BIT MODE ACTIVATED!");
            } else if (sp.kind == SpecialPropKind::HallucinationPlant) {
                fx_halluc_timer     = 20.0f;
                special_cooldown[i] = 4.0f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "HALLUCINATION MODE! SUGAR RUSH TRIP!");
            } else {
                fx_disco_timer      = 24.0f;
                special_cooldown[i] = 5.0f;
                disco_anchor_pos    = {sp.pos.x, sp.disco_anchor_y, sp.pos.z};
                std::snprintf(pickup_banner, sizeof(pickup_banner), "ELF DJ PARTY! DISCO BALL DEPLOYED!");
            }
        }
    }

    // Smooth mechanical winch lowering & retracting of the 3D Mirror Disco Ball!
    if (fx_disco_timer > 0.0f) {
        disco_drop_t = min_val(1.0f, disco_drop_t + kSimDt * 0.72f);
    } else {
        disco_drop_t = max_val(0.0f, disco_drop_t - kSimDt * 0.60f);
    }
    disco_ball_pos = disco_anchor_pos - Vec3{0.0f, disco_drop_t * 7.8f, 0.0f};

    // Situation #2: Automatic Old-School CRT Television warning when Crumb Energy drops <= 25%!
    if (crumb_meter <= 25.0f && !low_crumb_tv_alert) {
        low_crumb_tv_alert  = true;
        pickup_banner_timer = 3.2f;
        std::snprintf(pickup_banner, sizeof(pickup_banner), "LOW CRUMBS! OLD TV SIGNAL WEAK - FIND MILK!");
    } else if (crumb_meter > 35.0f) {
        low_crumb_tv_alert = false;
    }

    // Collect & respawn floating procedural Bonus Pickups!
    const f32 collect_r = (level.mode == LevelMode::OnFootFPS) ? 1.75f : 3.2f;
    for (auto& pk : pickups) {
        if (!pk.active) {
            if (pk.respawn_timer > 0.0f) {
                pk.respawn_timer -= kSimDt;
                if (pk.respawn_timer <= 0.0f) pk.active = true;
            }
            continue;
        }
        if (length(player_pos - pk.base_pos) <= collect_r) {
            pk.active = false;
            face_happy_timer    = 1.2f;
            pickup_banner_timer = 2.6f;
            switch (pk.kind) {
                case PickupKind::PeppermintCandyJar:
                    ammo_candy = min_val(120, ammo_candy + 25);
                    pk.respawn_timer = 15.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "+25 PEPPERMINT CANDY AMMO!");
                    break;
                case PickupKind::PartyConfettiBox:
                    ammo_confetti = min_val(40, ammo_confetti + 8);
                    pk.respawn_timer = 20.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "+8 PARTY CONFETTI SHELLS!");
                    break;
                case PickupKind::WhippedCreamTank:
                    ammo_cream = min_val(12, ammo_cream + 2);
                    pk.respawn_timer = 35.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "+2 WHIPPED CREAM BFG TANKS!");
                    break;
                case PickupKind::WarmMilkMug:
                    crumb_meter = min_val(100.0f, crumb_meter + 30.0f);
                    pk.respawn_timer = 20.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "WARM MILK +30 CRUMB ENERGY!");
                    break;
                case PickupKind::GoldenStarCookie:
                    lives = min_val(9, lives + 1);
                    pk.respawn_timer = 0.0f;  // 1-UP stays collected in campaign
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "GOLDEN STAR COOKIE! +1 EXTRA LIFE!");
                    break;
                case PickupKind::SuperHotCocoa:
                    super_cocoa_timer = 10.0f;
                    pk.respawn_timer = 45.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "SUPER HOT COCOA! 10S TURBO + 2X JOY!");
                    break;
                case PickupKind::UltimateTreatJar: {
                    f32 dur = treat_jar_invincibility_sec(cfg.difficulty);
                    invincible_timer = max_val(invincible_timer, dur);
                    pk.respawn_timer = 60.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "TREAT JAR! INVINCIBLE FOR %.0FS!", dur);
                    break;
                }
            }
        }
    }

    for (std::size_t i = 0; i < targets.size(); ++i) {
        auto& t = targets[i];
        if (t.is_ally) {
            t.laugh_phase += kSimDt * 8.0f;
            t.pos = t.base_pos;
        } else {
            f32 phase = sim_time * t.patrol_speed + static_cast<f32>(i) * 1.1f;
            t.pos = t.base_pos + t.patrol_axis * (std::sin(phase) * t.patrol_amp);
            // Friendly nibble collision check (blocked completely by Treat Jar Invincibility!)
            if (length(player_pos - t.pos) < (t.radius + 0.85f) && nibble_cooldown <= 0.0f) {
                nibble_cooldown = 0.85f;
                if (invincible_timer > 0.0f) {
                    // Sugar-Shield aura tickles hungry foes into laughing allies on contact!
                    t.joy = min_val(t.max_joy, t.joy + 25.0f);
                    if (t.joy >= t.max_joy) {
                        t.is_ally = true;
                        t.base_pos = t.pos;
                        face_happy_timer = 1.4f;
                    }
                } else {
                    bool bleeped = record_nibble(static_cast<i32>(i), 14.0f * nibble_damage_scale(cfg.difficulty));
                    face_hurt_timer = 0.65f;
                    if (bleeped) {
                        face_bleep_timer = 1.6f;
                        std::snprintf(pickup_banner, sizeof(pickup_banner), "F-(BLEEEP!)");
                        pickup_banner_timer = 1.8f;
                    }
                    if (crumb_meter <= 0.0f) {
                        if (lives > 1) --lives;
                        crumb_meter = 100.0f;
                        fps.reset(level.spawn_pos, 0.0f);
                        dof6.reset(level.spawn_pos, level.spawn_rot);
                    }
                }
            }
        }
    }

    // Fire active Friendship Arsenal weapon (with real ammo & auto-fallback to infinite Christmas Flute!)
    if (in.fire_pulse && fire_cooldown <= 0.0f) {
        if (active_weapon == WeaponSlot::CandyThrower && ammo_candy <= 0) active_weapon = WeaponSlot::ChristmasFlute;
        if (active_weapon == WeaponSlot::PartyPopper && ammo_confetti <= 0) active_weapon = WeaponSlot::ChristmasFlute;
        if (active_weapon == WeaponSlot::WhippedCreamLauncher && ammo_cream <= 0) active_weapon = WeaponSlot::ChristmasFlute;

        f32 cd_sec = 0.16f;
        f32 joy_dmg = 40.0f;
        f32 splash_r = 0.0f;
        f32 fx_ttl = 0.24f;
        switch (active_weapon) {
            case WeaponSlot::ChristmasFlute:       cd_sec = 0.12f; joy_dmg = 24.0f; splash_r = 2.0f; fx_ttl = 0.20f; break;
            case WeaponSlot::CandyThrower:         cd_sec = 0.14f; joy_dmg = 38.0f; splash_r = 0.0f; fx_ttl = 0.22f; --ammo_candy; break;
            case WeaponSlot::PartyPopper:          cd_sec = 0.42f; joy_dmg = 65.0f; splash_r = 5.5f; fx_ttl = 0.34f; --ammo_confetti; break;
            case WeaponSlot::WhippedCreamLauncher: cd_sec = 0.55f; joy_dmg = 150.0f; splash_r = 8.5f; fx_ttl = 0.42f; --ammo_cream; break;
        }
        if (cocoa_boost) joy_dmg *= 2.0f;
        fire_cooldown = cd_sec;

        Vec3 origin = curr_cam_pos;
        Vec3 dir    = curr_cam_rot.forward();
        f32 best_t  = 150.0f;

        for (const auto& box : active_colliders) {
            f32 t = 0.0f;
            if (ray_vs_aabb(origin, dir, best_t, box, t)) best_t = t;
        }

        i32 hit_idx = -1;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (targets[i].is_ally) continue;
            f32 t = 0.0f;
            if (ray_vs_sphere(origin, dir, best_t, targets[i].pos, targets[i].radius * 1.25f, t)) {
                best_t  = t;
                hit_idx = static_cast<i32>(i);
            }
        }

        Vec3 impact = origin + dir * best_t;
        auto apply_joy = [&](TargetEntity& target, f32 amt) {
            if (target.is_ally) return;
            target.joy = min_val(target.max_joy, target.joy + amt);
            if (target.joy >= target.max_joy) {
                target.is_ally   = true;
                target.base_pos  = target.pos;
                face_happy_timer = 1.4f;
            }
        };

        bool any_hit = false;
        if (hit_idx >= 0) {
            apply_joy(targets[static_cast<std::size_t>(hit_idx)], joy_dmg);
            any_hit = true;
        }
        if (splash_r > 0.0f) {
            for (std::size_t i = 0; i < targets.size(); ++i) {
                if (static_cast<i32>(i) == hit_idx || targets[i].is_ally) continue;
                f32 dist = length(targets[i].pos - impact);
                if (dist <= splash_r) {
                    apply_joy(targets[i], joy_dmg * (1.0f - dist / (splash_r * 1.25f)));
                    any_hit = true;
                }
            }
        }

        Vec3 muzzle = origin + curr_cam_rot.right() * 0.30f - curr_cam_rot.up() * 0.21f + dir * 0.85f;
        last_pulse.start      = muzzle;
        last_pulse.end        = impact;
        last_pulse.weapon     = active_weapon;
        last_pulse.ttl        = fx_ttl;
        last_pulse.max_ttl    = fx_ttl;
        last_pulse.hit_target = any_hit;
        weapon_recoil         = 1.0f;
    }
}

bool GameWorld::record_nibble(i32 attacker_id, f32 crumb_loss) {
    if (invincible_timer > 0.0f) return false;  // Ultimate Christmas Treat Jar Sugar-Shield!
    crumb_meter = max_val(0.0f, crumb_meter - crumb_loss);

    bool double_nibble = (attacker_id == last_nibble_source) && ((sim_time - last_nibble_time) <= 2.0f);
    f32 clear_ratio = targets.empty() ? 0.0f : static_cast<f32>(allies_count()) / static_cast<f32>(targets.size());
    bool heartbreak_last_crumb = (crumb_meter <= 0.0f) && (clear_ratio >= 0.90f);

    last_nibble_time   = sim_time;
    last_nibble_source = attacker_id;

    if (!bleep_used_in_level && (double_nibble || heartbreak_last_crumb)) {
        bleep_used_in_level = true;
        ++bleep_trigger_count;
        return true;
    }
    return false;
}

f32 GameWorld::current_crt_intensity() const {
    if (fx_crt_test_timer > 0.0f) return min_val(1.0f, fx_crt_test_timer);
    if (crumb_meter <= 25.0f) {
        f32 t = clamp_val((25.0f - crumb_meter) / 20.0f, 0.0f, 1.0f);
        return 0.42f + 0.58f * t;
    }
    return 0.0f;
}

void GameWorld::rebuild_active_colliders() {
    active_colliders = level.colliders;
    for (std::size_t d = 0; d < level.locked_doors.size() && d < door_open_t.size(); ++d) {
        if (door_open_t[d] < 0.72f) {
            active_colliders.push_back(level.locked_doors[d].closed_box);
        }
    }
}

void GameWorld::toggle_special_fx(u32 slot_1_to_4) {
    pickup_banner_timer = 3.0f;
    if (slot_1_to_4 == 1u) {
        if (fx_8bit_timer > 0.0f) {
            fx_8bit_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "8-BIT MODE OFF - BACK TO HDR!");
        } else {
            fx_8bit_timer = 20.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "8-BIT MODE ACTIVATED!");
        }
    } else if (slot_1_to_4 == 2u) {
        if (fx_crt_test_timer > 0.0f) {
            fx_crt_test_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "OLD TV MODE OFF!");
        } else {
            fx_crt_test_timer = 20.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "OLD-SCHOOL CRT TV MODE!");
        }
    } else if (slot_1_to_4 == 3u) {
        if (fx_halluc_timer > 0.0f) {
            fx_halluc_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "HALLUCINATION MODE OFF!");
        } else {
            fx_halluc_timer = 20.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "HALLUCINATION MODE! SUGAR RUSH TRIP!");
        }
    } else if (slot_1_to_4 == 4u) {
        if (fx_disco_timer > 0.0f) {
            fx_disco_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "DISCO BALL RETRACTING!");
        } else {
            fx_disco_timer = 24.0f;
            Vec3 p = (level.mode == LevelMode::OnFootFPS) ? fps.pos : dof6.pos;
            Vec3 fwd = curr_cam_rot.forward();
            disco_anchor_pos = {p.x + fwd.x * 7.0f, p.y + 13.0f, p.z + fwd.z * 7.0f};
            disco_ball_pos   = disco_anchor_pos;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "ELF DJ PARTY! DISCO BALL DEPLOYED!");
        }
    }
}

u32 GameWorld::allies_count() const {
    u32 n = 0;
    for (const auto& t : targets) {
        if (t.is_ally) ++n;
    }
    return n;
}

u32 GameWorld::secrets_found_count() const {
    u32 n = 0;
    for (bool f : secret_found) {
        if (f) ++n;
    }
    return n;
}

u16 GameWorld::pickup_active_bitmask() const {
    u16 mask = 0;
    for (std::size_t i = 0; i < pickups.size() && i < 16; ++i) {
        if (pickups[i].active) mask |= static_cast<u16>(1u << i);
    }
    return mask;
}

f32 GameWorld::current_speed() const {
    return level.mode == LevelMode::OnFootFPS ? length(fps.vel) : length(dof6.vel);
}

void GameWorld::build_dynamic_mesh(
    const Vec3& cam_pos,
    const Quat& cam_rot,
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices) const {
    verts.clear();
    indices.clear();

    // 1. Toy-Story Sculpted Cast (always facing the Gingerbread Man playfully — and dancing at 124 BPM under the Disco Ball!).
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto& t = targets[i];
        Vec3 to_cam = cam_pos - t.pos;
        f32 yaw = std::atan2(to_cam.x, to_cam.z);
        f32 anim = t.is_ally ? t.laugh_phase : (sim_time * 3.2f + static_cast<f32>(i));
        f32 joy_ratio = t.max_joy > 0.0f ? (t.joy / t.max_joy) : 0.0f;
        Vec3 draw_pos = t.pos;
        if (disco_drop_t > 0.05f) {
            draw_pos.y += std::fabs(std::sin(sim_time * 6.49f + static_cast<f32>(i) * 0.8f)) * 0.48f * disco_drop_t;
        }
        sculpt_character(verts, indices, t.kind, draw_pos, yaw, anim, joy_ratio, t.is_ally);
    }

    // 1B. Floating, Spinning Procedural Bonus Pickups (Candy, Confetti, Cream, Milk, 1-UP, Cocoa & Treat Jar!).
    for (std::size_t i = 0; i < pickups.size(); ++i) {
        const auto& pk = pickups[i];
        if (!pk.active) continue;
        f32 bob  = std::sin(sim_time * 3.0f + static_cast<f32>(i) * 0.9f) * 0.22f;
        f32 spin = sim_time * 2.1f + static_cast<f32>(i) * 0.7f;
        sculpt_pickup(verts, indices, pk.kind, pk.base_pos + Vec3{0.0f, bob, 0.0f}, spin);
    }

    // 1C. Interactive World Situations (8-Bit Retro Gift, Rainbow Hallucination Plant, Elf DJ Booth & Lowering 3D Disco Ball!)
    for (const auto& sp : level.special_props) {
        bool is_on = (sp.kind == SpecialPropKind::Retro8BitGift && fx_8bit_timer > 0.0f) ||
                     (sp.kind == SpecialPropKind::HallucinationPlant && fx_halluc_timer > 0.0f) ||
                     (sp.kind == SpecialPropKind::ElfDjBooth && fx_disco_timer > 0.0f);
        sculpt_special_prop(verts, indices, sp.kind, sp.pos, sim_time, is_on);
    }
    if (disco_drop_t > 0.02f) {
        f32 beat = 0.5f + 0.5f * std::sin(sim_time * 12.98f);
        sculpt_disco_ball(verts, indices, disco_anchor_pos, disco_ball_pos, sim_time * 1.95f, beat);
    }

    // 1D. Spinning Ornate 3D Holiday Keys & Physically Sliding Locked Holiday Doors!
    for (std::size_t k = 0; k < level.keys.size() && k < key_collected.size(); ++k) {
        if (key_collected[k]) continue;
        f32 bob = std::sin(sim_time * 3.2f + static_cast<f32>(k)) * 0.25f;
        sculpt_holiday_key(verts, indices, level.keys[k].color, level.keys[k].pos + Vec3{0.0f, bob, 0.0f}, sim_time * 2.2f);
    }
    for (std::size_t d = 0; d < level.locked_doors.size() && d < door_open_t.size(); ++d) {
        if (door_open_t[d] >= 0.99f) continue;
        const auto& ld = level.locked_doors[d];
        Vec3 lift{0.0f, door_open_t[d] * ld.open_height, 0.0f};
        sculpt_locked_door(verts, indices, ld.closed_box.min + lift, ld.closed_box.max + lift, ld.color, sim_time);
    }

    // 2. Signature High-Contrast Weapon FX (distinct per Friendship Arsenal slot!).
    if (last_pulse.ttl > 0.0f) {
        f32 fade = clamp_val(last_pulse.ttl / max_val(last_pulse.max_ttl, 0.01f), 0.0f, 1.0f);
        Vec3 d = last_pulse.end - last_pulse.start;
        f32 beam_len = length(d);
        if (beam_len > 0.05f) {
            Vec3 dir = d * (1.0f / beam_len);
            Vec3 up_ref = (std::fabs(dir.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
            Vec3 b_r = normalize_or(cross(dir, up_ref));
            Vec3 b_u = cross(b_r, dir);

            if (last_pulse.weapon == WeaponSlot::ChristmasFlute) {
                // Flowing golden musical wave ribbon + glowing musical note orbs!
                for (int s = 1; s <= 14; ++s) {
                    f32 u = static_cast<f32>(s) / 15.0f;
                    f32 wave = std::sin(u * 14.0f - sim_time * 24.0f) * 0.24f;
                    Vec3 p = last_pulse.start + d * u + b_u * wave;
                    Vec3 col = (s % 2 == 0) ? Vec3{1.0f, 0.78f, 0.14f} : Vec3{0.18f, 0.88f, 1.0f};
                    mesh_add_sphere(verts, indices, p, {0.13f * fade, 0.13f * fade, 0.13f * fade}, 7, 5, col, MAT_ORNAMENT_BRASS, 4.5f * fade);
                }
            } else if (last_pulse.weapon == WeaponSlot::CandyThrower) {
                // Vivid peppermint-crimson & golden candy beam + bouncing peppermint discs!
                Vec3 mid = (last_pulse.start + last_pulse.end) * 0.5f;
                mesh_add_oriented_box(verts, indices, mid, b_r, b_u, -dir, {0.045f * fade, 0.045f * fade, beam_len * 0.5f}, {0.98f, 0.04f, 0.26f}, MAT_CANDY_CANE, 2.8f * fade);
                for (int s = 1; s <= 8; ++s) {
                    f32 u = static_cast<f32>(s) / 9.0f;
                    Vec3 p = last_pulse.start + d * u;
                    mesh_add_sphere(verts, indices, p, {0.14f * fade, 0.14f * fade, 0.08f * fade}, 8, 5, {1.0f, 0.08f, 0.28f}, MAT_CANDY_CANE, 2.5f * fade);
                }
            } else if (last_pulse.weapon == WeaponSlot::PartyPopper) {
                // Explosive rainbow confetti shower & party starburst!
                const Vec3 rainbow[5] = {{1.0f, 0.08f, 0.28f}, {1.0f, 0.78f, 0.06f}, {0.14f, 0.92f, 0.36f}, {0.12f, 0.85f, 1.0f}, {0.95f, 0.16f, 0.88f}};
                for (int s = 0; s < 15; ++s) {
                    f32 ang = static_cast<f32>(s) * 2.399f;
                    f32 spread = (1.1f - fade) * 1.9f + 0.25f;
                    f32 u = 0.25f + (static_cast<f32>(s % 5) / 5.0f) * 0.75f;
                    Vec3 p = last_pulse.start + d * u + (b_r * std::cos(ang) + b_u * std::sin(ang)) * (spread * u);
                    mesh_add_oriented_box(verts, indices, p, b_r, b_u, -dir, {0.16f * fade, 0.09f * fade, 0.04f}, rainbow[s % 5], MAT_TOY_ENAMEL, 3.8f * fade);
                }
            } else {
                // Whipped Cream Launcher (BFG!): Thick swirling glossy cream mega-stream & giant cream splat!
                for (int s = 1; s <= 12; ++s) {
                    f32 u = static_cast<f32>(s) / 13.0f;
                    f32 r = (0.14f + 0.18f * u) * (0.4f + 0.6f * fade);
                    Vec3 p = last_pulse.start + d * u;
                    mesh_add_sphere(verts, indices, p, {r, r, r}, 8, 6, {1.0f, 0.94f, 0.82f}, MAT_ICING_CREAM, 2.2f * fade);
                }
                f32 splat = 0.95f * (1.2f - 0.4f * fade);
                mesh_add_sphere(verts, indices, last_pulse.end, {splat, splat * 0.72f, splat}, 10, 7, {1.0f, 0.95f, 0.85f}, MAT_ICING_CREAM, 3.2f * fade);
            }

            // Crisp golden-crimson impact burst on every hit!
            f32 burst = (last_pulse.hit_target ? 0.55f : 0.26f) * fade;
            Vec3 imp_col = last_pulse.hit_target ? Vec3{1.0f, 0.72f, 0.08f} : Vec3{0.98f, 0.08f, 0.30f};
            mesh_add_sphere(verts, indices, last_pulse.end, {burst, burst, burst}, 8, 6, imp_col, MAT_ORNAMENT_BRASS, 4.5f * fade);
        }
    }

    // 3. Sculpted First-Person Friendship Arsenal Viewmodel + High-Contrast Crosshair!
    sculpt_weapon_viewmodel(verts, indices, active_weapon, cam_pos, cam_rot, sim_time, weapon_recoil);
}

void GameWorld::fill_scene_uniforms(
    const Config& cfg,
    const Vec3& cam_pos,
    const Quat& cam_rot,
    f32 aspect,
    bool flip_y_for_vk,
    u32 output_mode,
    SceneUniforms& u) const {
    u = SceneUniforms{};
    f32 fov = (level.mode == LevelMode::OnFootFPS) ? cfg.fov_fps : cfg.fov_6dof;
    Mat4 proj = flip_y_for_vk
                    ? Mat4::perspective_vk_reverse_z(fov, aspect, 0.08f)
                    : Mat4::perspective_metal_reverse_z(fov, aspect, 0.08f);
    Mat4 view = Mat4::view_from_pos_quat(cam_pos, cam_rot);

    u.view_proj     = proj * view;
    u.inv_view_proj = Mat4::sky_ray_matrix(cam_rot, fov, aspect, flip_y_for_vk);
    u.cam_pos_time  = Vec4(cam_pos, sim_time);

    u32 peak10 = clamp_val(cfg.hdr_peak_nits / 10u, 20u, 400u);
    u32 qual   = static_cast<u32>(cfg.graphics_quality) & 3u;
    bool rt_enable     = (qual >= 1u);
    bool flares_enable = cfg.anamorphic_flares && (qual >= 2u);
    u.flags_pad[0] =
        (level.mode == LevelMode::Flight6DoF ? 1u : 0u) |
        ((output_mode & 3u) << 1u) |
        ((peak10 & 0x1FFFu) << 3u) |
        (flares_enable ? (1u << 16u) : 0u) |
        (rt_enable ? (1u << 17u) : 0u) |
        (flip_y_for_vk ? (1u << 18u) : 0u) |
        (qual << 19u);

    // Proximity Top-20 Light Selector (keeps 240x240m 6-district mega-maps locked at 120+ FPS!)
    constexpr u32 kMaxStatic = 20u;
    u32 best_l_idx[kMaxStatic];
    f32 best_l_d2[kMaxStatic];
    u32 best_l_cnt = 0;
    for (u32 i = 0; i < static_cast<u32>(level.lights.size()); ++i) {
        f32 d2 = length_sq(level.lights[i].pos - cam_pos);
        if (best_l_cnt < kMaxStatic) {
            best_l_idx[best_l_cnt] = i;
            best_l_d2[best_l_cnt]  = d2;
            ++best_l_cnt;
        } else {
            u32 worst = 0;
            for (u32 k = 1; k < kMaxStatic; ++k) if (best_l_d2[k] > best_l_d2[worst]) worst = k;
            if (d2 < best_l_d2[worst]) {
                best_l_idx[worst] = i;
                best_l_d2[worst]  = d2;
            }
        }
    }
    u32 lc = 0;
    for (u32 k = 0; k < best_l_cnt; ++k) {
        const auto& l = level.lights[best_l_idx[k]];
        u.light_pos_rad[lc] = Vec4(l.pos, l.radius);
        u.light_col_int[lc] = Vec4(l.color, l.intensity);
        ++lc;
    }
    u32 dyn_start = lc;
    // Dynamic warm glow on firing weapon impact + nearest golden Allies (per-pixel specular + Gouraud!)
    if (last_pulse.ttl > 0.0f && lc < 24u) {
        f32 f = clamp_val(last_pulse.ttl / max_val(last_pulse.max_ttl, 0.01f), 0.0f, 1.0f);
        Vec3 wc = (last_pulse.weapon == WeaponSlot::ChristmasFlute) ? Vec3{1.0f, 0.80f, 0.25f}
                : (last_pulse.weapon == WeaponSlot::CandyThrower)   ? Vec3{1.0f, 0.14f, 0.34f}
                : (last_pulse.weapon == WeaponSlot::PartyPopper)    ? Vec3{1.0f, 0.45f, 0.85f}
                                                                    : Vec3{1.0f, 0.94f, 0.80f};
        u.light_pos_rad[lc] = Vec4(last_pulse.end, 16.0f);
        u.light_col_int[lc] = Vec4(wc, 28.0f * f);
        ++lc;
    }
    // Live pulsing multicolored Disco Spotlights radiating from the lowering 3D Mirror Disco Ball!
    if (disco_drop_t > 0.08f && lc + 2u <= 24u) {
        f32 a = sim_time * 2.6f;
        f32 beat = 0.70f + 0.30f * std::sin(sim_time * 12.98f);
        Vec3 dc1{0.55f + 0.45f * std::cos(a), 0.55f + 0.45f * std::cos(a + 2.1f), 0.55f + 0.45f * std::cos(a + 4.2f)};
        Vec3 dc2{0.55f + 0.45f * std::cos(a + 3.1f), 0.55f + 0.45f * std::cos(a + 5.2f), 0.55f + 0.45f * std::cos(a + 1.0f)};
        u.light_pos_rad[lc] = Vec4(disco_ball_pos + Vec3{std::cos(a) * 3.0f, -1.5f, std::sin(a) * 3.0f}, 36.0f);
        u.light_col_int[lc] = Vec4(dc1, 34.0f * disco_drop_t * beat);
        ++lc;
        u.light_pos_rad[lc] = Vec4(disco_ball_pos + Vec3{-std::cos(a) * 3.0f, -1.5f, -std::sin(a) * 3.0f}, 36.0f);
        u.light_col_int[lc] = Vec4(dc2, 34.0f * disco_drop_t * beat);
        ++lc;
    }
    for (const auto& t : targets) {
        if (!t.is_ally || lc >= 24u) continue;
        if (length_sq(t.pos - cam_pos) > 45.0f * 45.0f) continue;
        u.light_pos_rad[lc] = Vec4(t.pos + Vec3{0.0f, 1.5f, 0.0f}, 14.0f);
        u.light_col_int[lc] = Vec4({1.0f, 0.82f, 0.25f}, 16.0f);
        ++lc;
    }

    // Proximity Top-24 RT Occluder Selector around the player!
    constexpr u32 kMaxRt = 24u;
    u32 best_s_idx[kMaxRt];
    f32 best_s_d2[kMaxRt];
    u32 sc = 0;
    for (u32 i = 0; i < static_cast<u32>(level.sdf_boxes.size()); ++i) {
        f32 d2 = length_sq(level.sdf_boxes[i].center - cam_pos);
        if (sc < kMaxRt) {
            best_s_idx[sc] = i;
            best_s_d2[sc]  = d2;
            ++sc;
        } else {
            u32 worst = 0;
            for (u32 k = 1; k < kMaxRt; ++k) if (best_s_d2[k] > best_s_d2[worst]) worst = k;
            if (d2 < best_s_d2[worst]) {
                best_s_idx[worst] = i;
                best_s_d2[worst]  = d2;
            }
        }
    }
    for (u32 k = 0; k < sc; ++k) {
        const auto& b = level.sdf_boxes[best_s_idx[k]];
        u.sdf_center_mat[k]  = Vec4(b.center, static_cast<f32>(b.mat));
        u.sdf_halfext_pad[k] = Vec4(b.half_ext, 0.0f);
    }
    u.counts[0] = lc;
    u.counts[1] = sc;
    u.counts[2] = dyn_start;
    u.counts[3] = (level.level_index & 0xFu) | ((static_cast<u32>(cfg.demoscene_fx) & 3u) << 4u);

    f32 w_8bit   = (fx_8bit_timer > 0.0f) ? 1.0f : 0.0f;
    f32 w_crt    = current_crt_intensity();
    f32 w_halluc = clamp_val(fx_halluc_timer * 0.85f, 0.0f, 1.0f);
    u.fx_weights      = Vec4(w_8bit, w_crt, w_halluc, disco_drop_t);
    u.disco_pos_phase = Vec4(disco_ball_pos, sim_time * 1.95f);
}

}  // namespace cd
