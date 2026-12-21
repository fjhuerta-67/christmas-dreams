#include "game/world.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cd {

namespace {

bool level_has_falling_snow(u32 lvl) {
    // Outdoor snowy villages, glacier citadels & moonlit canyons get live 3D falling snow;
    // cozy indoor bakeries, enclosed tunnels, toy carousels & Santa's Workshop stay warm and dry!
    return (lvl == 1u || lvl == 2u || lvl == 3u || lvl == 7u || lvl == 8u);
}

// Strict Level-Gated Doom-style Friendship Arsenal progression:
//   L1: Flute ONLY (unlock CandyThrower [2] inside House #2; weapons 3-5 DO NOT spawn!)
//   L2: Flute + Candy (unlock Party Popper [3] inside Red-Key Armory; weapons 4-5 DO NOT spawn!)
//   L3-L4: + Party Popper (unlock Confetti Grenade Launcher [4] in guarded vault; BFG locked!)
//   L5-L7: + Confetti Grenade Launcher (Whipped Cream BFG [5] debuts inside L7 Gold-Key Glacier Vault!)
//   L8-L10: Full 5-weapon Friendship Arsenal with scarce heavy ammo!
u8 baseline_weapons_for_level(u32 lvl) {
    if (lvl <= 1u) return 0x01u;
    if (lvl == 2u) return 0x03u;
    if (lvl <= 4u) return 0x07u;
    if (lvl <= 7u) return 0x0Fu;
    return 0x1Fu;
}

u8 max_weapons_for_level(u32 lvl) {
    if (lvl <= 1u) return 0x03u;  // L1: max Flute + Candy
    if (lvl == 2u) return 0x07u;  // L2: max Flute + Candy + Popper
    if (lvl <= 6u) return 0x0Fu;  // L3-L6: max up to Confetti Grenade Launcher
    return 0x1Fu;                 // L7-L10: BFG unlocked!
}

u32 count_wall_blocks(const Vec3& a, const Vec3& b, const std::vector<Aabb>& cols) {
    Vec3 d = b - a;
    f32 dist = length(d);
    if (dist < 0.25f) return 0u;
    Vec3 dir = d * (1.0f / dist);
    u32 hits = 0u;
    f32 t = 0.0f;
    for (const auto& box : cols) {
        if (box.max.y - box.min.y < 1.55f) continue;  // Low cover/stairs never muffle loud weapons!
        if (ray_vs_aabb(a, dir, dist - 0.4f, box, t)) {
            ++hits;
            if (hits >= 2u) return hits;
        }
    }
    return hits;
}

bool is_boss_cast(CastKind k) {
    return k == CastKind::Pterodactyl || k == CastKind::SantaBoss ||
           k == CastKind::NutcrackerMech || k == CastKind::FrostOwlQueen;
}

const char* immunity_hint_for_cast(CastKind k, u32 boss_phase, u8 armor_tier) {
    if (armor_tier >= 1u && !is_boss_cast(k)) {
        u8 need = min_weapon_tier_for_cast(k, boss_phase, armor_tier);
        if (need >= 4u) return "HEAVY ARMOR PLATE! USE [4] GRENADE OR [5] CREAM BFG!";
        if (need == 3u) return "ARMORED ELITE! USE [3] POPPER, [4] GRENADE OR [5] CREAM!";
        if (need == 2u) return "TIN-PLATED FOE! USE [2] CANDY OR STRONGER!";
    }
    switch (k) {
        case CastKind::GigglyElf:
        case CastKind::NastyBird:      return "ARMORED! FLUTE BOUNCED - USE [2] CANDY OR HIGHER!";
        case CastKind::Penguin:        return "TOUGH PENGUIN! USE [3] PARTY POPPER OR HIGHER!";
        case CastKind::Reindeer:       return "HEAVY ANTLERS! USE [4] GRENADE, [5] CREAM OR CLOSE [3]!";
        case CastKind::PolarBear:      return "POLAR BEAR ARMOR! USE [4] GRENADE OR [5] CREAM BFG!";
        case CastKind::Pterodactyl:    return "CRYSTAL SCALES! USE [3] POPPER OR HIGHER!";
        case CastKind::NutcrackerMech: return "CLOCKWORK BRASS! USE [3] POPPER, [4] GRENADE OR [5] CREAM!";
        case CastKind::FrostOwlQueen:  return "GLACIER FEATHERS! USE [4] CONFETTI GRENADE OR [5] CREAM BFG!";
        case CastKind::SantaBoss:      return (boss_phase >= 3u) ? "SANTA PHASE 3 SHIELD! USE [4] GRENADE OR [5] CREAM!"
                                                                 : "SANTA ARMOR! USE [3] POPPER, [4] GRENADE OR [5] CREAM!";
        case CastKind::CandyCane:      break;
    }
    return "SWITCH TO A STRONGER WEAPON!";
}

bool enemy_has_los(const Vec3& a, const Vec3& b, const std::vector<Aabb>& cols) {
    Vec3 d = b - a;
    f32 dist = length(d);
    if (dist < 0.25f) return true;
    Vec3 dir = d * (1.0f / dist);
    // Skip distant walls before the slab divisions. Include a small margin so
    // rays grazing a boundary still use the exact intersection test.
    const f32 x0 = min_val(a.x, b.x) - 0.001f, x1 = max_val(a.x, b.x) + 0.001f;
    const f32 z0 = min_val(a.z, b.z) - 0.001f, z1 = max_val(a.z, b.z) + 0.001f;
    f32 t = 0.0f;
    for (const auto& box : cols) {
        if (box.max.x < x0 || box.min.x > x1 || box.max.z < z0 || box.min.z > z1) continue;
        if (box.max.y - box.min.y < 1.35f) continue;  // Low steps/hills never block sightlines
        if (ray_vs_aabb(a, dir, dist - 0.4f, box, t)) return false;
    }
    return true;
}

bool move_enemy_solid(Vec3& pos, f32 radius, const Vec3& delta, const std::vector<Aabb>& cols, bool is_3d) {
    f32 keep_y = pos.y;
    pos += delta;
    bool hit_wall = false;
    for (const auto& box : cols) {
        // Use the current position, since a preceding contact may have moved it.
        if (pos.x + radius < box.min.x || pos.x - radius > box.max.x ||
            pos.z + radius < box.min.z || pos.z - radius > box.max.z) continue;
        if (!is_3d && (box.max.y <= pos.y - 0.15f || box.min.y >= pos.y + 1.45f)) continue;
        Vec3 n{};
        if (push_sphere_out_of_aabb(pos, radius, box, n)) {
            if (!is_3d) pos.y = keep_y;
            if (is_3d || std::fabs(n.x) > 0.4f || std::fabs(n.z) > 0.4f) hit_wall = true;
        }
    }
    return hit_wall;
}

}  // namespace

bool weapon_can_affect_cast(WeaponSlot weapon, CastKind kind, u32 boss_phase, f32 hit_dist, u8 armor_tier) {
    u8 w_tier = static_cast<u8>(weapon) + 1u;  // 1..5
    u8 min_t  = min_weapon_tier_for_cast(kind, boss_phase, armor_tier);
    if (w_tier < min_t) return false;
    // Unarmored Reindeer special tactical rule: Party Popper [3] works at point-blank <= 9.5m; [4]/[5] work at any range!
    if (kind == CastKind::Reindeer && armor_tier == 0u && weapon == WeaponSlot::PartyPopper && hit_dist > 9.5f) {
        return false;
    }
    return true;
}

void GameWorld::load_level(LevelMode mode, u64 seed) {
    load_level_index(mode == LevelMode::Flight6DoF ? 3u : 1u, seed, PickupRuleMode::All7Standard);
}

void GameWorld::reset_pinata_state() {
    pinata_phase              = PinataPhase::Idle;
    pinata_drop_t             = 0.0f;
    pinata_collapse_t         = 0.0f;
    pinata_hp                 = 100.0f;
    pinata_max_hp             = 100.0f;
    pinata_swing_x            = pinata_swing_z = pinata_swing_vx = pinata_swing_vz = 0.0f;
    pinata_spin_angle         = 0.0f;
    pinata_spin_vel           = 2.4f;
    pinata_jolt_y             = 0.0f;
    pinata_hit_flash          = 0.0f;
    pinata_loot_timer         = 0.0f;
    pinata_loot_elapsed       = 0.0f;
    pinata_recover_timer      = 0.0f;
    pinata_crowd_hit_cd       = 0.0f;
    pinata_bump_cd            = 0.0f;
    pinata_colliders_restored = true;
}

void GameWorld::load_level_index(u32 level_1_to_10, u64 seed, PickupRuleMode rules) {
    // The bonus maze keeps the key mask (and one-per-level pinata flag) but has
    // none of those entities itself. Only restore them on the trip back to the
    // same map, never on a restart.
    const bool was_pacman = level.is_pacman_secret;
    const bool returning = was_pacman && pac_return_requested &&
                           pac_return_level == level_1_to_10 && party.role == PartyRole::Off;
    const u64 previous_seed = level.seed;
    generate_level_by_index(level_1_to_10, seed, level, rules);
    const bool same_return = returning && previous_seed == level.seed;
    if (was_pacman) automap_open = same_return ? pac_prev_automap : false;

    fps.reset(level.spawn_pos, 0.0f);
    dof6.reset(level.spawn_pos, level.spawn_rot);

    targets.clear();
    targets.reserve(level.targets.size());
    for (const auto& sp : level.targets) {
        TargetEntity e{};
        e.kind            = sp.kind;
        e.ai_state        = EnemyAiState::RoomGuard;
        e.alerted         = false;
        e.los_lost_timer  = 0.0f;
        e.base_pos        = sp.pos;
        e.pos             = sp.pos;
        e.patrol_axis     = sp.patrol_axis;
        e.patrol_amp      = sp.patrol_amp;
        e.patrol_speed    = sp.patrol_speed;
        e.radius          = sp.radius;
        e.max_joy         = sp.max_joy;
        e.armor_tier      = sp.armor_tier;
        e.attack_cooldown = 1.1f + static_cast<f32>(targets.size() % 5) * 0.35f;
        targets.push_back(e);
    }
    projectiles.clear();
    bubbles.clear();
    confetti_bursts.clear();
    eaten_crumbs.clear();
    decals.clear();
    decal_write_idx = 0u;
    pending_sfx.clear();
    voice_chatter_cd   = 0.8f;
    prev_wing_phase    = 0.0f;
    pac_waka_parity    = 0u;
    has_jetpack        = false;
    bubble_spawn_accum = 0.0f;
    bubble_pop_events  = 0;
    crunch_events      = 0;
    burp_events        = 0;
    oven_ding_events   = 0;
    zoom_toggle_level    = 0;
    zoom_mag             = 1.0f;
    scope_dist           = 0.0f;
    scope_has_target     = false;
    eaten_phase          = EatenPhase::Alive;
    eaten_timer          = 0.0f;
    eaten_second_crunch  = false;
    eaten_burp_fired     = false;
    rebake_requested     = false;
    pac_candies.clear();
    ultra_secret_triggered = false;
    ultra_secret_used      = false;
    pac_victory            = false;
    pac_woke_up            = false;
    pac_victory_timer      = 0.0f;
    pac_return_requested   = false;
    tickle_chaser_idx      = -1;
    tickle_progress        = 0.0f;
    tickle_timer           = 0.0f;
    prev_tickle_down       = false;
    combo_mult             = 1;
    combo_timer            = 0.0f;
    lives_lost_in_level    = 0;
    level_clear_scored     = false;
    score_popup_timer      = 0.0f;
    score_popup[0]         = '\0';

    pickups.clear();
    pickups.reserve(level.pickups.size());
    for (const auto& pk : level.pickups) {
        PickupEntity p{};
        p.kind     = pk.kind;
        p.base_pos = pk.pos;
        p.cur_pos  = pk.pos;
        p.active   = true;
        pickups.push_back(p);
    }
    secret_found.assign(level.secrets.size(), false);
    special_cooldown.assign(level.special_props.size(), 0.0f);
    if (!same_return) keys_owned_mask = 0;
    key_collected.resize(level.keys.size());
    for (std::size_t k = 0; k < level.keys.size(); ++k) {
        key_collected[k] = has_key(level.keys[k].color);
    }
    door_unlocked.assign(level.locked_doors.size(), false);
    door_open_t.assign(level.locked_doors.size(), 0.0f);
    elev_y.clear();
    elev_prev_y.clear();
    for (const auto& el : level.elevators) {
        f32 s0 = 0.5f - 0.5f * std::cos(el.phase);
        f32 y0 = el.base_pos.y + s0 * el.travel_y;
        elev_y.push_back(y0);
        elev_prev_y.push_back(y0);
    }
    crack_hp.assign(level.crack_walls.size(), 100.0f);
    crack_broken.assign(level.crack_walls.size(), false);
    barrels.clear();
    barrels.reserve(level.barrels.size());
    for (const auto& bs : level.barrels) {
        BarrelEntity be{};
        be.pos        = bs.pos;
        be.hp         = bs.is_seismic ? 100.0f : 35.0f;
        be.is_seismic = bs.is_seismic;
        barrels.push_back(be);
    }
    quake_timer              = 0.0f;
    quake_collapse_t         = 0.0f;
    quake_shake              = 0.0f;
    quake_rumble_cd          = 0.0f;
    quake_colliders_restored = true;
    teleport_cd              = 0.0f;
    infight_banner_cd        = 0.0f;
    rjump_banner_cd          = 0.0f;
    barrels_exploded         = 0u;
    telefrags_count          = 0u;
    infights_triggered       = 0u;
    jump_pad_cd      = 0.0f;
    on_ice_now       = false;
    rumble_low       = 0.0f;
    rumble_high      = 0.0f;
    hitmarker_timer  = 0.0f;
    hitmarker_crit   = false;
    hitmarker_immune = false;
    streak_count     = 0u;
    streak_timer     = 0.0f;
    crack_broken_cnt = 0u;
    locked_hint_cooldown = 0.0f;
    rebuild_active_colliders();
    reset_automap_fog();
    reset_dof6_guide();

    // Strict Level-Gated Arsenal: replaying/jumping to an earlier level strips higher-tier weapons & resets belt!
    u8 base_w = baseline_weapons_for_level(level.level_index);
    u8 cap_w  = max_weapons_for_level(level.level_index);
    if (level.level_index <= 1u || level.level_index < loaded_level_index || loaded_level_index == 0u) {
        weapons_owned_mask = base_w;
        belt_selected      = BeltSlot::MilkFlask;
        belt_milk_reserve  = 0.0f;
        belt_boots         = 0u;
        belt_treat_jar     = 0u;
        belt_cocoa         = 0u;
        belt_clock         = 0u;
    } else {
        weapons_owned_mask = static_cast<u8>((weapons_owned_mask | base_w) & cap_w);
    }
    loaded_level_index = level.level_index;
    ricochet_hint_cd   = 0.0f;
    if (!has_weapon(active_weapon)) {
        active_weapon = WeaponSlot::ChristmasFlute;
    }

    last_pulse          = {};
    lives               = 3;
    ammo_candy          = has_weapon(WeaponSlot::CandyThrower)            ? clamp_val(max_val(ammo_candy, 60), 0, 180)   : 0;
    ammo_confetti       = has_weapon(WeaponSlot::PartyPopper)             ? clamp_val(max_val(ammo_confetti, 18), 0, 60) : 0;
    ammo_grenade        = has_weapon(WeaponSlot::ConfettiGrenadeLauncher) ? clamp_val(max_val(ammo_grenade, 10), 0, 32)  : 0;
    ammo_cream          = has_weapon(WeaponSlot::WhippedCreamLauncher)    ? clamp_val(max_val(ammo_cream, 5), 0, 18)     : 0;
    crumb_meter         = 100.0f;
    shield_meter        = 0.0f;
    invincible_timer    = 0.0f;
    super_cocoa_timer   = 0.0f;
    rapid_fire_timer    = 0.0f;
    spring_boots_timer  = 0.0f;
    magnet_star_timer   = 0.0f;
    fx_8bit_timer       = 0.0f;
    fx_crt_test_timer   = 0.0f;
    fx_halluc_timer     = 0.0f;
    fx_disco_timer      = 0.0f;
    fx_snow_timer       = 0.0f;
    fx_noir_timer       = 0.0f;
    fx_2d_timer         = 0.0f;
    blizzard_wind_cd    = 0.0f;
    fx_cycle_cursor     = 0u;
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
    ambush_spike_timer  = 0.0f;
    reset_pinata_state();
    if (!same_return) pinata_used_in_level = false;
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
    campaign_victory    = false;
    sim_time            = 0.0f;
    fire_cooldown       = 0.0f;
    weapon_recoil       = 0.0f;
    tick_count          = 0;

    if (level.mode == LevelMode::OnFootFPS) {
        curr_cam_pos  = fps.eye_position();
        curr_cam_rot  = fps.camera_rotation();
        curr_body_pos = fps.pos - Vec3{0.0f, fps.radius, 0.0f};
    } else {
        curr_cam_pos  = dof6.eye_position();
        curr_cam_rot  = dof6.camera_rotation();
        curr_body_pos = dof6.pos;
    }
    prev_cam_pos  = curr_cam_pos;
    prev_cam_rot  = curr_cam_rot;
    prev_body_pos = curr_body_pos;
    curr_tp_t     = third_person ? 1.0f : 0.0f;
    prev_tp_t     = curr_tp_t;
    if (level.mode == LevelMode::Flight6DoF) update_dof6_guide(false, false);
}

void GameWorld::load_pacman_secret_level(u32 from_level_1_to_10, u64 seed) {
    if (!level.is_pacman_secret) pac_prev_automap = automap_open;
    pac_return_level = clamp_val(from_level_1_to_10, 1u, 10u);
    generate_pacman_secret_level(pac_return_level, seed, level);

    fps.reset(level.spawn_pos, 0.0f);
    dof6.reset(level.spawn_pos, level.spawn_rot);

    targets.clear();
    for (const auto& sp : level.targets) {
        TargetEntity e{};
        e.kind            = sp.kind;
        e.base_pos        = sp.pos;
        e.pos             = sp.pos;
        e.patrol_axis     = sp.patrol_axis;
        e.patrol_amp      = sp.patrol_amp;
        e.patrol_speed    = sp.patrol_speed;
        e.radius          = sp.radius;
        e.max_joy         = sp.max_joy;
        e.attack_cooldown = 0.8f;
        targets.push_back(e);
    }
    pac_candies.clear();
    pac_candies.reserve(level.pac_candies.size());
    for (const auto& c : level.pac_candies) {
        pac_candies.push_back({c.pos, true, c.power});
    }
    pickups.clear();
    projectiles.clear();
    bubbles.clear();
    confetti_bursts.clear();
    eaten_crumbs.clear();
    decals.clear();
    decal_write_idx = 0u;
    pending_sfx.clear();
    voice_chatter_cd    = 0.8f;
    ambush_spike_timer  = 0.0f;
    secret_found.clear();
    special_cooldown.clear();
    key_collected.clear();
    door_unlocked.clear();
    door_open_t.clear();
    elev_y.clear();
    elev_prev_y.clear();
    crack_hp.clear();
    crack_broken.clear();
    barrels.clear();
    reset_pinata_state();  // Clear any active Pinata collapse BEFORE rebuilding maze colliders (step() skips Pinata timers in L11)!
    quake_timer              = 0.0f;
    quake_collapse_t         = 0.0f;
    quake_shake              = 0.0f;
    quake_rumble_cd          = 0.0f;
    quake_colliders_restored = true;
    teleport_cd              = 0.0f;
    infight_banner_cd        = 0.0f;
    rjump_banner_cd          = 0.0f;
    jump_pad_cd = 0.0f;
    on_ice_now  = false;
    rumble_low  = 0.0f;
    rumble_high = 0.0f;
    hitmarker_timer = 0.0f;
    streak_count    = 0u;
    streak_timer    = 0.0f;
    blast_kick      = 0.0f;
    speed_warp      = 0.0f;
    rebuild_active_colliders();
    reset_automap_fog();
    reset_dof6_guide();

    crumb_meter            = 100.0f;
    invincible_timer       = 2.2f;  // 2.2s head-start out of spawn!
    super_cocoa_timer      = 0.0f;
    rapid_fire_timer       = 0.0f;
    spring_boots_timer     = 0.0f;
    magnet_star_timer      = 0.0f;
    has_jetpack            = false;
    last_pulse             = {};
    scope_has_target       = false;
    nibble_cooldown        = 0.0f;
    last_nibble_source     = -1;
    low_crumb_tv_alert     = false;
    fx_8bit_timer          = 0.0f;
    fx_crt_test_timer      = 0.0f;
    fx_halluc_timer        = 0.0f;  // Clean neon Pac-Land arcade clarity (no residual warp/fog/FX!)
    fx_disco_timer         = 0.0f;
    fx_snow_timer          = 0.0f;
    fx_noir_timer          = 0.0f;
    fx_2d_timer            = 0.0f;
    blizzard_wind_cd       = 0.0f;
    disco_drop_t           = 0.0f;
    eaten_phase            = EatenPhase::Alive;
    eaten_timer            = 0.0f;
    rebake_requested       = false;
    map_piece_collected    = false;
    exit_gate_reached      = false;
    campaign_victory       = false;
    ultra_secret_triggered = false;
    pac_victory            = false;
    pac_woke_up            = false;
    pac_victory_timer      = 0.0f;
    pac_return_requested   = false;
    tickle_chaser_idx      = -1;
    tickle_progress        = 0.0f;
    tickle_timer           = 0.0f;
    prev_tickle_down       = false;
    zoom_toggle_level      = 0;
    zoom_mag               = 1.0f;
    automap_open           = true;  // Classic Pac-Land radar open in corner!
    sim_time               = 0.0f;
    fire_cooldown          = 0.0f;
    weapon_recoil          = 0.0f;
    std::snprintf(pickup_banner, sizeof(pickup_banner), "PAC-LAND! EAT ALL %zu CANDIES! DODGE 4 CHASERS!", pac_candies.size());
    pickup_banner_timer    = 3.2f;

    curr_cam_pos  = fps.eye_position();
    curr_cam_rot  = fps.camera_rotation();
    curr_body_pos = fps.pos - Vec3{0.0f, fps.radius, 0.0f};
    prev_cam_pos  = curr_cam_pos;
    prev_cam_rot  = curr_cam_rot;
    prev_body_pos = curr_body_pos;
    curr_tp_t     = third_person ? 1.0f : 0.0f;
    prev_tp_t     = curr_tp_t;
}

void GameWorld::reset_automap_fog() {
    f32 mnx = 1e6f, mxx = -1e6f, mnz = 1e6f, mxz = -1e6f;
    for (const auto& b : level.colliders) {
        mnx = min_val(mnx, b.min.x);
        mxx = max_val(mxx, b.max.x);
        mnz = min_val(mnz, b.min.z);
        mxz = max_val(mxz, b.max.z);
    }
    if (mnx >= mxx || mnz >= mxz) { mnx = -160.0f; mxx = 160.0f; mnz = -200.0f; mxz = 130.0f; }
    map_min_x = mnx - 6.0f;
    map_max_x = mxx + 6.0f;
    map_min_z = mnz - 6.0f;
    map_max_z = mxz + 6.0f;
    std::memset(map_explored, level.is_pacman_secret ? 1 : 0, sizeof(map_explored));
    std::memset(dof6_explored, 0, sizeof(dof6_explored));
    if (!level.is_pacman_secret) {
        reveal_automap_around(level.spawn_pos.x, level.spawn_pos.z, (level.mode == LevelMode::Flight6DoF) ? 44.0f : 26.0f);
        if (level.mode == LevelMode::Flight6DoF) reveal_dof6_around(level.spawn_pos);
    }
}

bool GameWorld::reveal_dof6_around(const Vec3& pos) {
    if (level.mode != LevelMode::Flight6DoF || level.is_pacman_secret) return false;
    int cx = 0, cy = 0, cz = 0;
    LevelData::dof6_cell_of(pos, cx, cy, cz);
    int cidx = LevelData::dof6_idx(cx, cy, cz);
    bool newly_visited = (dof6_explored[cidx] < 2u);
    if (level.dof6_open[cidx]) dof6_explored[cidx] = 2u;
    // Peek directly open orthogonal neighbors on the SAME deck only (never leak into decks above/below!).
    static constexpr int kDx[4] = {1, -1, 0, 0};
    static constexpr int kDz[4] = {0, 0, 1, -1};
    for (int d = 0; d < 4; ++d) {
        int nx = cx + kDx[d], nz = cz + kDz[d];
        if (!LevelData::dof6_in_bounds(nx, cy, nz)) continue;
        int nidx = LevelData::dof6_idx(nx, cy, nz);
        if (level.dof6_open[nidx] && dof6_explored[nidx] == 0u) dof6_explored[nidx] = 1u;
    }
    return newly_visited;
}

void GameWorld::reset_dof6_guide() {
    guide_pulse_timer = 0.0f;
    guide_lost_timer  = 0.0f;
    guide_last_cell   = -1;
    guide_last_keys   = keys_owned_mask;
    guide_last_doors  = 0u;
    guide_goal_deck   = -1;
    guide_has_goal    = false;
    guide_goal_dist   = 0.0f;
    guide_color       = {1.0f, 0.25f, 0.35f};
    guide_next_wp     = {};
    guide_label[0]    = '\0';
    guide_path.clear();
}

void GameWorld::update_dof6_guide(bool trigger_pulse, bool play_sfx) {
    if (level.mode != LevelMode::Flight6DoF || level.is_pacman_secret) {
        guide_has_goal = false;
        guide_path.clear();
        return;
    }
    const Vec3 cur_pos = dof6.pos;
    int sx = 0, sy = 0, sz = 0;
    LevelData::dof6_cell_of(cur_pos, sx, sy, sz);
    int start_idx = LevelData::dof6_idx(sx, sy, sz);

    // Track currently unlocked doors & closed door cells whose key is NOT owned yet.
    constexpr int kTotal = LevelData::kDof6X * LevelData::kDof6Y * LevelData::kDof6Z;
    bool blocked[kTotal] = {};
    u8 cur_doors = 0u;
    for (std::size_t d = 0; d < level.locked_doors.size() && d < door_unlocked.size(); ++d) {
        bool is_open = door_unlocked[d] || (d < door_open_t.size() && door_open_t[d] >= 0.72f);
        if (door_unlocked[d] && d < 8u) cur_doors |= static_cast<u8>(1u << d);
        if (!is_open && !has_key(level.locked_doors[d].color)) {
            Vec3 dc = (level.locked_doors[d].closed_box.min + level.locked_doors[d].closed_box.max) * 0.5f;
            int dx = 0, dy = 0, dz = 0;
            LevelData::dof6_cell_of(dc, dx, dy, dz);
            blocked[LevelData::dof6_idx(dx, dy, dz)] = true;
        }
    }
    guide_last_cell  = static_cast<i32>(start_idx);
    guide_last_keys  = keys_owned_mask;
    guide_last_doors = cur_doors;

    // Pick the next real objective in strict key/door progression order.
    bool found_goal = false;
    Vec3 goal_pos{};
    Vec3 goal_col{1.0f, 0.36f, 0.92f};
    const char* goal_lbl = "MAP PIECE";
    auto try_key_or_door = [&](KeyColor kc, const char* klbl, const char* dlbl) -> bool {
        if (!has_key(kc)) {
            for (std::size_t k = 0; k < level.keys.size() && k < key_collected.size(); ++k) {
                if (!key_collected[k] && level.keys[k].color == kc) {
                    goal_pos = level.keys[k].pos;
                    goal_col = key_color_rgb(kc);
                    goal_lbl = klbl;
                    return true;
                }
            }
        }
        for (std::size_t d = 0; d < level.locked_doors.size() && d < door_unlocked.size(); ++d) {
            bool is_open = door_unlocked[d] || (d < door_open_t.size() && door_open_t[d] >= 0.72f);
            if (!is_open && level.locked_doors[d].color == kc) {
                goal_pos = (level.locked_doors[d].closed_box.min + level.locked_doors[d].closed_box.max) * 0.5f;
                goal_col = key_color_rgb(kc);
                goal_lbl = dlbl;
                return true;
            }
        }
        return false;
    };
    found_goal = try_key_or_door(KeyColor::PeppermintRed, "RED KEY",  "RED DOOR") ||
                 try_key_or_door(KeyColor::GlacierBlue,   "BLUE KEY", "BLUE DOOR") ||
                 try_key_or_door(KeyColor::GoldenStar,    "GOLD KEY", "GOLD DOOR");
    if (!found_goal && level.has_map_piece && !map_piece_collected) {
        found_goal = true;
        goal_pos   = level.map_piece_pos;
        goal_col   = {1.0f, 0.36f, 0.92f};
        goal_lbl   = "MAP PIECE";
    }
    if (!found_goal) {
        guide_has_goal = false;
        guide_goal_deck = -1;
        guide_path.clear();
        return;
    }

    int gx = 0, gy = 0, gz = 0;
    LevelData::dof6_cell_of(goal_pos, gx, gy, gz);
    int goal_idx = LevelData::dof6_idx(gx, gy, gz);
    auto snap_open = [&](int idx) -> int {
        if (level.dof6_open[idx]) return idx;
        int bx = idx % LevelData::kDof6X;
        int by = (idx / LevelData::kDof6X) % LevelData::kDof6Y;
        int bz = idx / (LevelData::kDof6X * LevelData::kDof6Y);
        int best = idx, best_d = 999;
        for (int z = 0; z < LevelData::kDof6Z; ++z) {
            for (int y = 0; y < LevelData::kDof6Y; ++y) {
                for (int x = 0; x < LevelData::kDof6X; ++x) {
                    int ti = LevelData::dof6_idx(x, y, z);
                    if (!level.dof6_open[ti]) continue;
                    int md = std::abs(x - bx) + std::abs(y - by) + std::abs(z - bz);
                    if (md < best_d) { best_d = md; best = ti; }
                }
            }
        }
        return best;
    };
    start_idx = snap_open(start_idx);
    goal_idx  = snap_open(goal_idx);
    gx = goal_idx % LevelData::kDof6X;
    gy = (goal_idx / LevelData::kDof6X) % LevelData::kDof6Y;
    gz = goal_idx / (LevelData::kDof6X * LevelData::kDof6Y);

    int q[kTotal];
    int parent[kTotal];
    for (int i = 0; i < kTotal; ++i) parent[i] = -2;
    int qh = 0, qt = 0;
    q[qt++] = start_idx;
    parent[start_idx] = -1;
    static constexpr int kDx[6] = {1, -1, 0, 0, 0, 0};
    static constexpr int kDy[6] = {0, 0, 1, -1, 0, 0};
    static constexpr int kDz[6] = {0, 0, 0, 0, 1, -1};
    while (qh < qt) {
        int ci = q[qh++];
        if (ci == goal_idx) break;
        int cx = ci % LevelData::kDof6X;
        int cy = (ci / LevelData::kDof6X) % LevelData::kDof6Y;
        int cz = ci / (LevelData::kDof6X * LevelData::kDof6Y);
        for (int d = 0; d < 6; ++d) {
            int nx = cx + kDx[d], ny = cy + kDy[d], nz = cz + kDz[d];
            if (!LevelData::dof6_in_bounds(nx, ny, nz)) continue;
            int ni = LevelData::dof6_idx(nx, ny, nz);
            if (parent[ni] != -2 || !level.dof6_open[ni]) continue;
            if (blocked[ni] && ni != goal_idx) continue;
            parent[ni] = ci;
            q[qt++] = ni;
        }
    }

    guide_has_goal  = true;
    guide_goal_deck = gy;
    guide_color     = goal_col;
    std::snprintf(guide_label, sizeof(guide_label), "%s", goal_lbl);
    guide_path.clear();

    if (parent[goal_idx] != -2) {
        int rev[kTotal];
        int rlen = 0;
        for (int cur = goal_idx; cur != -1 && rlen < kTotal; cur = parent[cur]) rev[rlen++] = cur;
        f32 total_d = 0.0f;
        Vec3 prev_p = cur_pos;
        guide_path.push_back(cur_pos);
        for (int i = rlen - 2; i >= 0; --i) {
            int ci = rev[i];
            int cx = ci % LevelData::kDof6X;
            int cy = (ci / LevelData::kDof6X) % LevelData::kDof6Y;
            int cz = ci / (LevelData::kDof6X * LevelData::kDof6Y);
            Vec3 wp = (i == 0) ? goal_pos : LevelData::dof6_cell_center(cx, cy, cz);
            total_d += length(wp - prev_p);
            prev_p = wp;
            if (guide_path.size() < 10u) guide_path.push_back(wp);
        }
        if (rlen == 1) {
            total_d = length(goal_pos - cur_pos);
            guide_path.push_back(goal_pos);
        }
        guide_goal_dist = total_d;
        guide_next_wp   = (guide_path.size() >= 2u) ? guide_path[1] : goal_pos;
        if (guide_path.size() >= 3u && length(guide_next_wp - cur_pos) < 8.5f) {
            guide_next_wp = guide_path[2];
        }
    } else {
        guide_path.push_back(cur_pos);
        guide_path.push_back(goal_pos);
        guide_goal_dist = length(goal_pos - cur_pos);
        guide_next_wp   = goal_pos;
    }

    if (trigger_pulse) {
        guide_pulse_timer = 7.0f;
        if (play_sfx) emit_sfx(SfxKind::PickupChime, cur_pos + dof6.rot.forward() * 3.0f, {}, 0.65f, 1.32f, true);
    }
}

void GameWorld::trigger_dof6_guide_pulse() {
    if (level.mode != LevelMode::Flight6DoF || level.is_pacman_secret) return;
    guide_lost_timer = 0.0f;
    update_dof6_guide(true, true);
}

void GameWorld::reveal_automap_around(f32 wx, f32 wz, f32 radius) {
    f32 span_x = max_val(map_max_x - map_min_x, 1.0f);
    f32 span_z = max_val(map_max_z - map_min_z, 1.0f);
    int cx0 = clamp_val(static_cast<int>(((wx - radius - map_min_x) / span_x) * kMapFogDim), 0, kMapFogDim - 1);
    int cx1 = clamp_val(static_cast<int>(((wx + radius - map_min_x) / span_x) * kMapFogDim), 0, kMapFogDim - 1);
    int cz0 = clamp_val(static_cast<int>(((wz - radius - map_min_z) / span_z) * kMapFogDim), 0, kMapFogDim - 1);
    int cz1 = clamp_val(static_cast<int>(((wz + radius - map_min_z) / span_z) * kMapFogDim), 0, kMapFogDim - 1);
    f32 r2 = radius * radius;
    for (int gz = cz0; gz <= cz1; ++gz) {
        f32 cell_z = map_min_z + ((static_cast<f32>(gz) + 0.5f) / static_cast<f32>(kMapFogDim)) * span_z;
        f32 dz = cell_z - wz;
        for (int gx = cx0; gx <= cx1; ++gx) {
            f32 cell_x = map_min_x + ((static_cast<f32>(gx) + 0.5f) / static_cast<f32>(kMapFogDim)) * span_x;
            f32 dx = cell_x - wx;
            if (dx * dx + dz * dz <= r2) map_explored[gz * kMapFogDim + gx] = 1u;
        }
    }
    int px = clamp_val(static_cast<int>(((wx - map_min_x) / span_x) * kMapFogDim), 0, kMapFogDim - 1);
    int pz = clamp_val(static_cast<int>(((wz - map_min_z) / span_z) * kMapFogDim), 0, kMapFogDim - 1);
    map_explored[pz * kMapFogDim + px] = 1u;
}

bool GameWorld::is_automap_explored(f32 wx, f32 wz) const {
    if (level.is_pacman_secret) return true;
    f32 span_x = max_val(map_max_x - map_min_x, 1.0f);
    f32 span_z = max_val(map_max_z - map_min_z, 1.0f);
    int gx = clamp_val(static_cast<int>(((wx - map_min_x) / span_x) * kMapFogDim), 0, kMapFogDim - 1);
    int gz = clamp_val(static_cast<int>(((wz - map_min_z) / span_z) * kMapFogDim), 0, kMapFogDim - 1);
    return map_explored[gz * kMapFogDim + gx] != 0u;
}

bool GameWorld::is_automap_box_explored(f32 x0, f32 z0, f32 x1, f32 z1) const {
    if (level.is_pacman_secret) return true;
    f32 span_x = max_val(map_max_x - map_min_x, 1.0f);
    f32 span_z = max_val(map_max_z - map_min_z, 1.0f);
    int gx0 = clamp_val(static_cast<int>(((x0 - map_min_x) / span_x) * kMapFogDim), 0, kMapFogDim - 1);
    int gx1 = clamp_val(static_cast<int>(((x1 - map_min_x) / span_x) * kMapFogDim), 0, kMapFogDim - 1);
    int gz0 = clamp_val(static_cast<int>(((z0 - map_min_z) / span_z) * kMapFogDim), 0, kMapFogDim - 1);
    int gz1 = clamp_val(static_cast<int>(((z1 - map_min_z) / span_z) * kMapFogDim), 0, kMapFogDim - 1);
    for (int gz = gz0; gz <= gz1; ++gz) {
        for (int gx = gx0; gx <= gx1; ++gx) {
            if (map_explored[gz * kMapFogDim + gx] != 0u) return true;
        }
    }
    return false;
}

void GameWorld::add_score(u32 pts, const char* reason) {
    if (pts == 0u) return;
    if (magnet_star_timer > 0.0f) pts *= 2u;  // North Star Charm 2x Score Bonus!
    score += pts;
    score_popup_timer = 2.0f;
    if (reason && reason[0]) {
        std::snprintf(score_popup, sizeof(score_popup), "+%u %s", pts, reason);
    } else {
        std::snprintf(score_popup, sizeof(score_popup), "+%u PTS!", pts);
    }
}

void GameWorld::emit_sfx(SfxKind kind, const Vec3& pos, const Vec3& vel, f32 gain, f32 pitch, bool is_2d, u8 extra) {
    if (pending_sfx.size() >= 64u) return;
    SoundEvent ev{};
    ev.kind  = kind;
    ev.extra = extra;
    ev.is_2d = is_2d ? 1u : 0u;
    ev.pos   = pos;
    ev.vel   = vel;
    ev.gain  = gain;
    ev.pitch = pitch;
    // Live 3D Multi-Ray Acoustic Diffraction Occlusion: doorway edge diffraction (0.38) vs deep solid wall (0.82)!
    if (!is_2d) {
        f32 dist = length(pos - curr_cam_pos);
        if (dist > 1.5f && dist < 85.0f && !enemy_has_los(pos, curr_cam_pos, active_colliders)) {
            Vec3 side = normalize_or(cross(pos - curr_cam_pos, {0.0f, 1.0f, 0.0f}), {1.0f, 0.0f, 0.0f}) * 1.35f;
            bool diffracted = enemy_has_los(pos + side, curr_cam_pos, active_colliders) ||
                              enemy_has_los(pos - side, curr_cam_pos, active_colliders);
            ev.occlusion = diffracted ? 0.38f : 0.82f;
        }
    }
    pending_sfx.push_back(ev);
}

void GameWorld::award_level_clear_bonus() {
    if (level_clear_scored) return;
    level_clear_scored = true;
    u32 time_pts     = (sim_time < 300.0f) ? static_cast<u32>((300.0f - sim_time) * 20.0f) : 0u;
    u32 no_death_pts = (lives_lost_in_level == 0u) ? 3000u : 0u;
    u32 all_ally_pts = (!targets.empty() && allies_count() == targets.size()) ? 2500u : 0u;
    u32 total        = time_pts + no_death_pts + all_ally_pts + 1000u;
    add_score(total, no_death_pts ? "CLEAR + PERFECT COOKIE!" : "SPEED CLEAR BONUS!");
}

u32 GameWorld::pac_candies_remaining() const {
    u32 rem = 0u;
    for (const auto& c : pac_candies) if (c.active) ++rem;
    return rem;
}

const char* GameWorld::active_weapon_name() const {
    switch (active_weapon) {
        case WeaponSlot::ChristmasFlute:          return "1:Christmas Flute";
        case WeaponSlot::CandyThrower:            return "2:CandyThrower";
        case WeaponSlot::PartyPopper:             return "3:Party Popper";
        case WeaponSlot::ConfettiGrenadeLauncher: return "4:Confetti Grenade";
        case WeaponSlot::WhippedCreamLauncher:    return "5:Whipped Cream BFG";
    }
    return "1:Christmas Flute";
}

void GameWorld::step(const UnifiedInput& in, const Config& cfg) {
    prev_cam_pos  = curr_cam_pos;
    prev_cam_rot  = curr_cam_rot;
    prev_body_pos = curr_body_pos;
    prev_tp_t     = curr_tp_t;
    curr_tp_t     = lerp_val(curr_tp_t, third_person ? 1.0f : 0.0f, clamp_val(kSimDt * 11.0f, 0.0f, 1.0f));

    sim_time += kSimDt;
    ++tick_count;
    fire_cooldown       = max_val(0.0f, fire_cooldown - kSimDt);
    weapon_recoil       = max_val(0.0f, weapon_recoil - kSimDt * 6.0f);
    last_pulse.ttl      = max_val(0.0f, last_pulse.ttl - kSimDt);
    invincible_timer    = max_val(0.0f, invincible_timer - kSimDt);
    super_cocoa_timer   = max_val(0.0f, super_cocoa_timer - kSimDt);
    rapid_fire_timer    = max_val(0.0f, rapid_fire_timer - kSimDt);
    spring_boots_timer  = max_val(0.0f, spring_boots_timer - kSimDt);
    magnet_star_timer   = max_val(0.0f, magnet_star_timer - kSimDt);
    fx_8bit_timer       = max_val(0.0f, fx_8bit_timer - kSimDt);
    fx_crt_test_timer   = max_val(0.0f, fx_crt_test_timer - kSimDt);
    fx_halluc_timer     = max_val(0.0f, fx_halluc_timer - kSimDt);
    fx_disco_timer      = max_val(0.0f, fx_disco_timer - kSimDt);
    fx_snow_timer       = max_val(0.0f, fx_snow_timer - kSimDt);
    fx_noir_timer       = max_val(0.0f, fx_noir_timer - kSimDt);
    fx_2d_timer         = max_val(0.0f, fx_2d_timer - kSimDt);
    blizzard_wind_cd    = max_val(0.0f, blizzard_wind_cd - kSimDt);
    ambush_spike_timer  = max_val(0.0f, ambush_spike_timer - kSimDt);
    ricochet_hint_cd    = max_val(0.0f, ricochet_hint_cd - kSimDt);
    nibble_cooldown     = max_val(0.0f, nibble_cooldown - kSimDt);
    face_happy_timer    = max_val(0.0f, face_happy_timer - kSimDt);
    face_hurt_timer     = max_val(0.0f, face_hurt_timer - kSimDt);
    face_bleep_timer    = max_val(0.0f, face_bleep_timer - kSimDt);
    pickup_banner_timer  = max_val(0.0f, pickup_banner_timer - kSimDt);
    locked_hint_cooldown = max_val(0.0f, locked_hint_cooldown - kSimDt);
    score_popup_timer    = max_val(0.0f, score_popup_timer - kSimDt);
    jump_pad_cd          = max_val(0.0f, jump_pad_cd - kSimDt);
    rumble_low           = max_val(0.0f, rumble_low  - kSimDt * 3.8f);
    rumble_high          = max_val(0.0f, rumble_high - kSimDt * 5.2f);
    hitmarker_timer      = max_val(0.0f, hitmarker_timer - kSimDt);
    if (streak_timer > 0.0f) {
        streak_timer = max_val(0.0f, streak_timer - kSimDt);
        if (streak_timer <= 0.0f) streak_count = 0u;
    }
    if (combo_timer > 0.0f) {
        combo_timer = max_val(0.0f, combo_timer - kSimDt);
        if (combo_timer <= 0.0f) combo_mult = 1u;
    }
    for (f32& cd : special_cooldown) cd = max_val(0.0f, cd - kSimDt);

    if (in.select_weapon >= 0 && in.select_weapon <= 4) {
        WeaponSlot req = static_cast<WeaponSlot>(in.select_weapon);
        if (has_weapon(req)) {
            active_weapon = req;
        } else {
            static const char* kLockHint[5] = {
                "", "FIND CANDYTHROWER [2] INSIDE HOUSE #2 (L1)!", "FIND PARTY POPPER [3] IN RED-KEY ARMORY (L2)!",
                "FIND CONFETTI GRENADE [4] IN L3/L4 VAULT!", "FIND WHIPPED CREAM BFG [5] IN L7 GOLD VAULT!"
            };
            std::snprintf(pickup_banner, sizeof(pickup_banner), "LOCKED! %s", kLockHint[in.select_weapon]);
            pickup_banner_timer = 2.4f;
        }
    } else if (in.weapon_cycle != 0) {
        // Mouse Scroll Wheel / Gamepad LB-RB Weapon Cycling: smoothly steps ONLY through unlocked weapons!
        int dir = (in.weapon_cycle > 0) ? 1 : -1;
        int cur = static_cast<int>(active_weapon);
        for (int step = 1; step <= 5; ++step) {
            int cand = (cur + dir * step + 10) % 5;
            WeaponSlot ws = static_cast<WeaponSlot>(cand);
            if (has_weapon(ws)) {
                if (ws != active_weapon) {
                    active_weapon = ws;
                    emit_sfx(SfxKind::PickupChime, curr_cam_pos, {}, 0.45f, 0.90f + static_cast<f32>(cand) * 0.14f, true);
                }
                break;
            }
        }
    }

    // Duke Nukem 3D Portable Holiday Utility Belt Controls ('G' Cycle, 'F' Use, 'H' Quick Milk Sip, Touch Tap!)
    if (!is_eaten() && !level.is_pacman_secret) {
        if (in.belt_cycle != 0) {
            cycle_belt(in.belt_cycle);
        }
        if (in.belt_use_slot >= 0 && in.belt_use_slot < static_cast<i32>(BeltSlot::Count)) {
            belt_selected = static_cast<BeltSlot>(in.belt_use_slot);
            use_belt_slot(belt_selected, cfg);
        } else if (in.belt_use) {
            use_belt_slot(belt_selected, cfg);
        }
        if (in.belt_quick_milk) {
            use_belt_slot(BeltSlot::MilkFlask, cfg);
        }
    }

    // Step flying 3D Gingerbread Crumb / Gumdrop Explosion particles (visible during & after Chomp-Cam!)
    for (std::size_t ci = 0; ci < eaten_crumbs.size(); ) {
        auto& cp = eaten_crumbs[ci];
        cp.age += kSimDt;
        if (cp.age >= cp.max_age) {
            eaten_crumbs[ci] = eaten_crumbs.back();
            eaten_crumbs.pop_back();
            continue;
        }
        cp.vel.y -= 14.5f * kSimDt;
        cp.pos   += cp.vel * kSimDt;
        if (cp.pos.y < 0.12f) {
            cp.pos.y = 0.12f;
            cp.vel.y = std::fabs(cp.vel.y) * 0.35f;
            cp.vel.x *= 0.72f;
            cp.vel.z *= 0.72f;
        }
        ++ci;
    }

    // Option C "Eaten!" Sequence State Machine (Beat 1: 3D Chomp-Cam -> Beat 2: Bite Cartoon + *BUUUURP!* -> Oven Respawn / Game Over!)
    if (eaten_phase != EatenPhase::Alive) {
        zoom_toggle_level = 0;
        zoom_mag          = 1.0f;
        scope_has_target  = false;
        eaten_timer      += kSimDt;

        // Orbiting 3D slow-mo Chomp-Cam looking right down at the cookie crumb burst & hungry attacker!
        f32 ang  = eaten_timer * 1.15f + 0.6f;
        f32 dist = 4.6f + min_val(eaten_timer, 1.2f) * 1.4f;
        Vec3 focus = lerp(eaten_spot, eaten_attacker_pos, 0.32f) + Vec3{0.0f, 0.85f, 0.0f};
        Vec3 want  = focus + Vec3{std::cos(ang) * dist, 1.85f + min_val(eaten_timer, 1.2f) * 0.65f, std::sin(ang) * dist};
        // Wall-safe spring-arm pull-in so Chomp-Cam never clips behind a wall!
        Vec3 wd = want - focus;
        f32  wl = length(wd);
        if (wl > 0.1f) {
            Vec3 wdir = wd * (1.0f / wl);
            f32  bt   = wl;
            for (const auto& box : active_colliders) {
                f32 ht = 0.0f;
                if (ray_vs_aabb(focus, wdir, bt, box, ht)) bt = ht;
            }
            want = focus + wdir * max_val(bt - 0.40f, 1.1f);
        }
        curr_cam_pos = want;
        Vec3 look_d  = normalize_or(focus - curr_cam_pos, {0.0f, 0.0f, -1.0f});
        curr_cam_rot = Quat::from_yaw_pitch(std::atan2(-look_d.x, -look_d.z), std::asin(clamp_val(look_d.y, -0.85f, 0.85f)));

        if (eaten_phase == EatenPhase::ChompCam3D) {
            if (!eaten_second_crunch && eaten_timer >= 0.45f) {
                eaten_second_crunch = true;
                ++crunch_events;
                emit_sfx(SfxKind::CookieCrunch, eaten_spot, {}, 1.0f, 0.94f, true);
            }
            if (eaten_timer >= 1.05f) {
                eaten_phase = EatenPhase::BiteCartoon;
                ++crunch_events;
                emit_sfx(SfxKind::CookieCrunch, eaten_spot, {}, 1.05f, 1.06f, true);
            }
        } else if (eaten_phase == EatenPhase::BiteCartoon) {
            f32 ct = eaten_timer - 1.05f;
            // Fire the hilarious synthesized cartoon *BUUUURP!* right at Beat 3 (1.45s into the cartoon)!
            if (!eaten_burp_fired && ct >= 1.45f) {
                eaten_burp_fired = true;
                ++burp_events;
                emit_sfx(SfxKind::CartoonBurp, eaten_attacker_pos, {}, 1.15f, 1.0f, true);
            }
            bool allow_skip = (ct >= 1.75f) && in.respawn_press;
            if (ct >= 2.55f || allow_skip) {
                if (lives > 0) {
                    // Warm Golden Bakery Oven *DING!* Respawn RIGHT WHERE YOU DIED with 3.5s Fresh-Baked Spawn Protection!
                    eaten_phase         = EatenPhase::Alive;
                    eaten_timer         = 0.0f;
                    crumb_meter         = 100.0f;
                    invincible_timer    = max_val(invincible_timer, 3.5f);
                    nibble_cooldown     = 1.2f;
                    face_happy_timer    = 1.8f;
                    ++oven_ding_events;
                    bool spot_safe = std::isfinite(eaten_spot.x) && std::isfinite(eaten_spot.y) && std::isfinite(eaten_spot.z) &&
                                     (level.mode == LevelMode::Flight6DoF || eaten_spot.y >= -4.0f);
                    Vec3 respawn_pos = spot_safe ? eaten_spot : level.spawn_pos;
                    f32  respawn_yaw = spot_safe ? eaten_yaw  : 0.0f;
                    Quat respawn_rot = spot_safe ? eaten_rot  : level.spawn_rot;
                    emit_sfx(SfxKind::OvenDing, respawn_pos, {}, 1.0f, 1.0f, true);
                    fps.reset(respawn_pos, respawn_yaw);
                    if (has_jetpack) fps.jetpack_fuel = 1.0f;
                    dof6.reset(respawn_pos, respawn_rot);
                    curr_cam_pos  = (level.mode == LevelMode::OnFootFPS) ? fps.eye_position() : dof6.eye_position();
                    curr_cam_rot  = (level.mode == LevelMode::OnFootFPS) ? fps.camera_rotation() : dof6.camera_rotation();
                    curr_body_pos = (level.mode == LevelMode::OnFootFPS) ? (fps.pos - Vec3{0.0f, fps.radius, 0.0f}) : dof6.pos;
                    prev_cam_pos  = curr_cam_pos;
                    prev_cam_rot  = curr_cam_rot;
                    prev_body_pos = curr_body_pos;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "FRESH FROM THE OVEN! (%d LIVES LEFT)", lives);
                    pickup_banner_timer = 2.8f;
                } else {
                    eaten_phase = EatenPhase::GameOver;
                    eaten_timer = 0.0f;
                }
            }
        } else if (eaten_phase == EatenPhase::GameOver) {
            if (eaten_timer >= 0.45f && in.respawn_press) {
                rebake_requested = true;
            }
        }
        return;
    }

    // 2-Step Rooftop Sniper Scope Zoom (Hold RMB for 2.5x, tap 'Z' to cycle Off -> 2.5x -> 5.0x -> Off!)
    if (in.zoom_cycle) {
        if (in.zoom_hold) {
            zoom_toggle_level = (zoom_toggle_level == 2u) ? 1u : 2u;
        } else {
            zoom_toggle_level = static_cast<u8>((zoom_toggle_level + 1u) % 3u);
        }
    }
    u8 eff_zoom_lvl = zoom_toggle_level;
    if (in.zoom_hold && eff_zoom_lvl == 0u) eff_zoom_lvl = 1u;
    f32 target_mag = (eff_zoom_lvl == 2u) ? 5.0f : (eff_zoom_lvl == 1u ? 2.5f : 1.0f);
    zoom_mag = lerp_val(zoom_mag, target_mag, clamp_val(kSimDt * 14.0f, 0.0f, 1.0f));

    // ULTRA-SECRET CLASSIC ARCADE PAC-LAND MAZE (Crisp visuals, 31 candies, 4 chasers, wake-up on catch -> return to campaign!)
    if (level.is_pacman_secret) {
        fx_halluc_timer = 0.0f;  // Keep Pac-Land visually crisp & non-disorienting!

        // Victory celebration OR Caught Wake-Up -> smoothly return from your "Trip to Pac-Land"!
        if (pac_victory || pac_woke_up) {
            pac_victory_timer += kSimDt;
            for (std::size_t ci = 0; ci < confetti_bursts.size(); ) {
                confetti_bursts[ci].age += kSimDt;
                if (confetti_bursts[ci].age >= confetti_bursts[ci].max_age) {
                    confetti_bursts[ci] = confetti_bursts.back();
                    confetti_bursts.pop_back();
                } else ++ci;
            }
            const f32 auto_ret = pac_woke_up ? 1.55f : 2.40f;
            if (pac_victory_timer >= auto_ret || (pac_victory_timer >= 0.65f && in.respawn_press)) {
                pac_return_requested = true;
            }
            return;
        }

        // Brisk Pac-Man arcade FPS movement (+38% speed, +65% during Rainbow Power-Candy Sugar-Rush!)
        FpsInput fi{};
        f32 spd_m     = (invincible_timer > 0.0f && super_cocoa_timer > 0.0f) ? 1.65f : 1.38f;
        fi.move_right = in.move_right * spd_m;
        fi.move_fwd   = in.move_fwd   * spd_m;
        fi.look_dx    = in.look_dx;
        fi.look_dy    = cfg.invert_pitch_fps ? -in.look_dy : in.look_dy;
        fi.jump       = in.jump;
        fi.crouch     = in.crouch;
        fi.sprint     = true;
        fps.step(fi, active_colliders.data(), active_colliders.size(), kSimDt);
        curr_cam_pos  = fps.eye_position();
        curr_cam_rot  = fps.camera_rotation();
        curr_body_pos = fps.pos - Vec3{0.0f, fps.radius, 0.0f};

        // Gobble Pac-Land Candies on contact!
        for (auto& c : pac_candies) {
            if (!c.active) continue;
            if (length(fps.pos - c.pos) <= 2.35f) {
                c.active         = false;
                face_happy_timer = 0.55f;
                if (c.power) {
                    invincible_timer  = max_val(invincible_timer, 8.0f);
                    super_cocoa_timer = max_val(super_cocoa_timer, 8.0f);
                    ++oven_ding_events;
                    emit_sfx(SfxKind::PacPowerSurge, c.pos, {}, 1.05f, 1.0f, true);
                    add_score(500u, "POWER CANDY!");
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "RAINBOW POWER CANDY! CHASE THE 4 GHOSTS!");
                    pickup_banner_timer = 2.6f;
                } else {
                    ++bubble_pop_events;
                    emit_sfx(SfxKind::PacCandyWaka, c.pos, {}, 0.72f, 1.0f, true, static_cast<u8>(pac_waka_parity++));
                    add_score(100u, "CANDY!");
                }
            }
        }
        // Check Pac-Land Victory (ALL candies eaten!)
        if (pac_candies_remaining() == 0u) {
            pac_victory         = true;
            pac_victory_timer   = 0.0f;
            lives               = min_val(lives + 2, 8);
            ammo_candy          = has_weapon(WeaponSlot::CandyThrower)            ? 120 : ammo_candy;
            ammo_confetti       = has_weapon(WeaponSlot::PartyPopper)             ? 40  : ammo_confetti;
            ammo_grenade        = has_weapon(WeaponSlot::ConfettiGrenadeLauncher) ? 20  : ammo_grenade;
            ammo_cream          = has_weapon(WeaponSlot::WhippedCreamLauncher)    ? 12  : ammo_cream;
            ++oven_ding_events;
            emit_sfx(SfxKind::SecretFlourish, fps.pos, {}, 1.15f, 1.0f, true);
            add_score(5000u, "PAC-LAND CLEARED!");
            for (int k = 0; k < 3; ++k) {
                confetti_bursts.push_back({fps.pos + Vec3{(k - 1) * 3.0f, 2.2f, -2.5f}, 0.0f, 1.4f, static_cast<u32>(k + 11)});
            }
            std::snprintf(pickup_banner, sizeof(pickup_banner), "PAC-LAND CLEARED! +5000 PTS & +2 LIVES!");
            pickup_banner_timer = 3.5f;
            return;
        }

        // Classic 4 Pac-Land Chasers pursue through the neon corridors!
        for (std::size_t i = 0; i < targets.size(); ++i) {
            auto& t = targets[i];
            t.hit_flash   = max_val(0.0f, t.hit_flash - kSimDt * 4.0f);
            t.state_timer = max_val(0.0f, t.state_timer - kSimDt);
            if (t.ai_state == EnemyAiState::Stunned) {
                t.laugh_phase += kSimDt * 10.0f;
                if (t.state_timer <= 0.0f) t.ai_state = EnemyAiState::Chase;
                continue;
            }
            Vec3 to_p = fps.pos - t.pos;
            to_p.y = 0.0f;
            f32 d = length(to_p);
            f32 spd = 5.2f + static_cast<f32>(i % 4) * 0.50f;
            if (d > 0.1f) {
                Vec3 dir = to_p * (1.0f / d);
                if (move_enemy_solid(t.pos, t.radius, dir * (spd * kSimDt), active_colliders, false)) {
                    Vec3 alt = (std::fabs(dir.x) > std::fabs(dir.z))
                                   ? Vec3{0.0f, 0.0f, (to_p.z >= 0.0f ? 1.0f : -1.0f)}
                                   : Vec3{(to_p.x >= 0.0f ? 1.0f : -1.0f), 0.0f, 0.0f};
                    move_enemy_solid(t.pos, t.radius, alt * (spd * kSimDt), active_colliders, false);
                }
            }
            // Contact -> Auto-send back to pen if Power-Candy active; otherwise wake up cleanly from Trip to Pac-Land!
            if (d <= t.radius + 1.05f) {
                if (invincible_timer > 0.0f && super_cocoa_timer > 0.0f) {
                    t.ai_state    = EnemyAiState::Stunned;
                    t.state_timer = 7.0f;
                    t.pos         = t.base_pos;
                    ++oven_ding_events;
                    emit_sfx(SfxKind::VoiceAllyCheer, t.pos, {}, 1.0f, 1.0f, false);
                    add_score(400u, "GHOST CHOMP!");
                } else if (invincible_timer <= 0.0f) {
                    pac_woke_up       = true;
                    pac_victory_timer = 0.0f;
                    face_hurt_timer   = 0.8f;
                    ++oven_ding_events;
                    emit_sfx(SfxKind::OvenDing, fps.pos, {}, 1.05f, 0.90f, true);
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "TRIP TO PAC-LAND OVER! RETURNING WITH BONUS POINTS!");
                    pickup_banner_timer = 2.6f;
                    break;
                }
            }
        }
        return;
    }

    bool cocoa_boost = (super_cocoa_timer > 0.0f);
    if (level.mode == LevelMode::OnFootFPS) {
        // Step Moving Candy-Cane Elevators with Anti-Squish Safety Sensor (NEVER crushes player underneath or into a ceiling!)
        for (std::size_t ei = 0; ei < level.elevators.size() && ei < elev_y.size(); ++ei) {
            const auto& el = level.elevators[ei];
            elev_prev_y[ei] = elev_y[ei];
            f32 s = 0.5f - 0.5f * std::cos(sim_time * el.speed + el.phase);
            f32 next_y = el.base_pos.y + s * el.travel_y;
            f32 dy = next_y - elev_prev_y[ei];

            // Anti-Squish Underside Safety Check: if descending onto Gingerbread Man below, cushion descent & slide player clear!
            const f32 pad_x = el.half_ext.x + fps.radius + 0.08f;
            const f32 pad_z = el.half_ext.z + fps.radius + 0.08f;
            const f32 dx_e  = fps.pos.x - el.base_pos.x;
            const f32 dz_e  = fps.pos.z - el.base_pos.z;
            if (dy < 0.0f && std::fabs(dx_e) < pad_x && std::fabs(dz_e) < pad_z &&
                fps.pos.y < elev_prev_y[ei] - el.half_ext.y + 0.35f) {
                f32 min_safe_center_y = fps.pos.y + 0.96f + el.half_ext.y;
                if (next_y < min_safe_center_y) {
                    next_y = max_val(next_y, min_safe_center_y);
                    // Gently glide player outward toward the nearest clear side of the platform!
                    f32 ox = pad_x - std::fabs(dx_e);
                    f32 oz = pad_z - std::fabs(dz_e);
                    if (ox <= oz) fps.pos.x += (dx_e >= 0.0f ? 1.0f : -1.0f) * min_val(ox + 0.06f, 6.5f * kSimDt);
                    else          fps.pos.z += (dz_e >= 0.0f ? 1.0f : -1.0f) * min_val(oz + 0.06f, 6.5f * kSimDt);
                }
            }
            elev_y[ei] = next_y;
            dy = elev_y[ei] - elev_prev_y[ei];

            if (elev_collider_base + ei < active_colliders.size()) {
                Vec3 c{el.base_pos.x, elev_y[ei], el.base_pos.z};
                active_colliders[elev_collider_base + ei] = {c - el.half_ext, c + el.half_ext};
            }
            // Carry player smoothly if standing directly on top of the elevator deck (with ceiling-pinch protection!)
            f32 prev_top = elev_prev_y[ei] + el.half_ext.y;
            f32 feet_y   = fps.pos.y - fps.radius;
            if (std::fabs(dx_e) <= el.half_ext.x + 0.45f &&
                std::fabs(dz_e) <= el.half_ext.z + 0.45f &&
                feet_y >= prev_top - 0.35f && feet_y <= prev_top + 0.55f) {
                bool head_clear = true;
                if (dy > 0.0f) {
                    f32 t_c = 0.0f;
                    for (std::size_t ci = 0; ci < active_colliders.size(); ++ci) {
                        if (ci == elev_collider_base + ei) continue;
                        if (ray_vs_aabb(fps.pos, {0.0f, 1.0f, 0.0f}, 1.35f + dy, active_colliders[ci], t_c)) {
                            head_clear = false;
                            break;
                        }
                    }
                }
                if (head_clear) {
                    fps.pos.y += dy;
                } else {
                    // Gently nudge off edge if an ascending deck approaches a low ceiling!
                    fps.pos.x += (dx_e >= 0.0f ? 1.0f : -1.0f) * (5.5f * kSimDt);
                }
                if (dy < 0.0f && fps.vel.y <= 0.1f) fps.grounded = true;
            }
        }

        // Detect Slippery Glacial Ice Skating Patches underfoot!
        on_ice_now = false;
        f32 feet_now = fps.pos.y - fps.radius;
        for (const auto& ip : level.ice_patches) {
            if (std::fabs(fps.pos.x - ip.center.x) <= ip.half_x &&
                std::fabs(fps.pos.z - ip.center.z) <= ip.half_z &&
                std::fabs(feet_now - ip.y_level) <= 0.55f) {
                on_ice_now = true;
                break;
            }
        }

        FpsInput fi{};
        fi.move_right = in.move_right * (cocoa_boost ? 1.25f : 1.0f);
        fi.move_fwd   = in.move_fwd   * (cocoa_boost ? 1.25f : 1.0f);
        fi.look_dx    = in.look_dx;
        fi.look_dy    = cfg.invert_pitch_fps ? -in.look_dy : in.look_dy;
        fi.jump             = in.jump;
        fi.crouch           = in.crouch;
        fi.jetpack          = in.jetpack;
        fi.has_jetpack      = has_jetpack;
        fi.infinite_jetpack = (invincible_timer > 0.0f || super_cocoa_timer > 0.0f);
        fi.sprint           = in.sprint_boost || cocoa_boost || (spring_boots_timer > 0.0f);
        fi.on_ice           = on_ice_now;
        fi.jump_mul         = (spring_boots_timer > 0.0f) ? 1.62f : 1.0f;
        fps.step(fi, active_colliders.data(), active_colliders.size(), kSimDt);

        // Gumdrop Spring Jump-Pads: high-arc vertical launch onto rooftops & balconies!
        if (jump_pad_cd <= 0.0f) {
            f32 fy = fps.pos.y - fps.radius;
            for (const auto& jp : level.jump_pads) {
                f32 dx = fps.pos.x - jp.pos.x;
                f32 dz = fps.pos.z - jp.pos.z;
                if ((dx * dx + dz * dz) <= (jp.radius * jp.radius) && std::fabs(fy - jp.pos.y) <= 1.25f) {
                    fps.vel.y    = max_val(fps.vel.y, jp.launch_vy);
                    fps.vel.x   += jp.launch_hz.x;
                    fps.vel.z   += jp.launch_hz.z;
                    fps.grounded = false;
                    jump_pad_cd  = 0.38f;
                    speed_warp   = max_val(speed_warp, 0.88f);
                    blast_kick   = max_val(blast_kick, 0.72f);
                    add_rumble(0.45f, 0.72f);
                    emit_sfx(SfxKind::JumpPadBoing, jp.pos, {}, 1.05f, 1.0f, false);
                    emit_sfx(SfxKind::PickupChime, jp.pos, {}, 0.65f, 1.45f, true);
                    break;
                }
            }
        }

        // M8 Surface-Aware Procedural Foley (Snow Crunch / Wood Stairs / Ice Skate Scrape) + Interactive Snow Footprints & Skate Arcs!
        skate_sfx_cd = max_val(0.0f, skate_sfx_cd - kSimDt);
        f32 hspd = std::sqrt(fps.vel.x * fps.vel.x + fps.vel.z * fps.vel.z);
        if (fps.grounded && hspd > 2.2f) {
            if (on_ice_now) {
                if (skate_sfx_cd <= 0.0f) {
                    skate_sfx_cd = clamp_val(0.42f - hspd * 0.012f, 0.16f, 0.36f);
                    emit_sfx(SfxKind::IceSkateGlide, fps.pos - Vec3{0.0f, fps.radius, 0.0f}, fps.vel, clamp_val(hspd / 16.0f, 0.25f, 0.78f), 0.90f + clamp_val(hspd / 24.0f, 0.0f, 0.32f), true);
                    spawn_decal(Vec3{fps.pos.x, fps.pos.y - fps.radius + 0.01f, fps.pos.z}, {0.0f, 1.0f, 0.0f}, 0.26f, 6u);
                }
            } else {
                f32 step_idx = std::floor(fps.bob_phase / kPi);
                if (step_idx > prev_bob_step) {
                    f32 ind = 0.0f;
                    compute_acoustic_biome(&ind);
                    bool wood = (ind > 0.40f) || ((fps.pos.y - fps.radius) > 0.85f);
                    f32 fp_pitch = 0.92f + static_cast<f32>((footprint_side++ & 3u)) * 0.055f;
                    emit_sfx(wood ? SfxKind::FootstepWood : SfxKind::FootstepSnow,
                             fps.pos - Vec3{0.0f, fps.radius, 0.0f}, {}, 0.42f, fp_pitch, true);
                    if (!wood && (fps.pos.y - fps.radius) < 0.45f) {
                        Vec3 side_v{std::cos(fps.yaw), 0.0f, -std::sin(fps.yaw)};
                        f32 lat = (footprint_side & 1u) ? 0.18f : -0.18f;
                        spawn_decal(Vec3{fps.pos.x + side_v.x * lat, fps.pos.y - fps.radius + 0.01f, fps.pos.z + side_v.z * lat},
                                    {0.0f, 1.0f, 0.0f}, 0.19f, 5u);
                    }
                }
                prev_bob_step = step_idx;
            }
        } else {
            prev_bob_step = std::floor(fps.bob_phase / kPi);
        }
        f32 warp_tgt = (fps.vel.y > 9.0f) ? clamp_val((fps.vel.y - 8.0f) / 14.0f, 0.0f, 0.85f) : 0.0f;
        speed_warp += clamp_val(kSimDt * 5.0f, 0.0f, 1.0f) * (warp_tgt - speed_warp);

        // Belt-and-suspenders safety net: impossible to ever fall into the void!
        if (fps.pos.y < -12.0f) {
            fps.reset(level.spawn_pos, fps.yaw);
            if (has_jetpack) fps.jetpack_fuel = 1.0f;
        }
        curr_cam_pos  = fps.eye_position();
        curr_cam_rot  = fps.camera_rotation();
        curr_body_pos = fps.pos - Vec3{0.0f, fps.radius, 0.0f};

        // Colorful Bubble-Blower Jetpack: emit twin streams of iridescent 3D soap bubbles from his back!
        if (has_jetpack && fps.jetpack_active) {
            bubble_spawn_accum += kSimDt;
            Vec3 pfwd{-std::sin(fps.yaw), 0.0f, -std::cos(fps.yaw)};
            Vec3 prgt{ std::cos(fps.yaw), 0.0f, -std::sin(fps.yaw)};
            Vec3 pack_mid = curr_body_pos + Vec3{0.0f, 0.96f - fps.crouch_t * 0.36f, 0.0f} - pfwd * 0.34f;
            while (bubble_spawn_accum >= 0.042f) {
                bubble_spawn_accum -= 0.042f;
                for (int side = -1; side <= 1; side += 2) {
                    if (bubbles.size() >= 48u) break;
                    f32 fs = static_cast<f32>(side);
                    u32 hseed = static_cast<u32>(tick_count * 37u + static_cast<u64>(side + 2) * 19u + bubbles.size() * 13u);
                    f32 j1 = static_cast<f32>(hseed % 100u) / 100.0f;
                    f32 j2 = static_cast<f32>((hseed / 17u) % 100u) / 100.0f;
                    BubbleParticle bp{};
                    bp.pos     = pack_mid + prgt * (fs * 0.22f) + Vec3{0.0f, (j1 - 0.5f) * 0.12f, 0.0f};
                    bp.vel     = -pfwd * (0.95f + j1 * 0.85f) + prgt * (fs * (0.55f + j2 * 0.65f)) + Vec3{0.0f, -0.55f + j2 * 1.15f, 0.0f};
                    bp.radius  = 0.11f + j1 * 0.075f;
                    bp.age     = 0.0f;
                    bp.max_age = 0.55f + j2 * 0.58f;
                    bp.hue     = std::fmod(sim_time * 0.55f + j1 * 0.85f + (side > 0 ? 0.35f : 0.0f), 1.0f);
                    bp.popped  = false;
                    bubbles.push_back(bp);
                }
            }
        } else {
            bubble_spawn_accum = 0.0f;
        }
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
        curr_cam_pos  = dof6.eye_position();
        curr_cam_rot  = dof6.camera_rotation();
        curr_body_pos = dof6.pos;

        // Rhythmic tactile 40 Hz LFE Giant Pterodactyl wingbeats synced to your 6DoF flight!
        if (std::floor(dof6.wing_phase / kTwoPi) > std::floor(prev_wing_phase / kTwoPi)) {
            f32 spd_f = clamp_val(length(dof6.vel) / 28.0f, 0.25f, 1.0f);
            emit_sfx(SfxKind::VoicePterodactylWing, dof6.pos - dof6.rot.up() * 1.4f, dof6.vel, 0.42f * spd_f, 0.92f + spd_f * 0.20f, false);
        }
        prev_wing_phase = dof6.wing_phase;
        // 6DoF Boost Kinetic Speed-Lines Warp + subtle edge prism kick!
        f32 d6_spd = length(dof6.vel);
        f32 warp_tgt = clamp_val((d6_spd - 17.0f) / 18.0f, 0.0f, 1.0f) * (di.boost ? 1.0f : 0.45f);
        speed_warp += clamp_val(kSimDt * 5.0f, 0.0f, 1.0f) * (warp_tgt - speed_warp);
        if (di.boost && d6_spd > 20.0f) blast_kick = max_val(blast_kick, 0.38f);

        if (level.has_map_piece && !map_piece_collected) {
            if (length(dof6.pos - level.map_piece_pos) < 5.0f) {
                if (active_boss() != nullptr) {
                    if (locked_hint_cooldown <= 0.0f) {
                        locked_hint_cooldown = 1.8f;
                        pickup_banner_timer  = 2.6f;
                        std::snprintf(pickup_banner, sizeof(pickup_banner), "MAP PIECE SEALED! BEFRIEND THE SANCTUM BOSS FIRST!");
                        emit_sfx(SfxKind::ArmorRicochet, level.map_piece_pos, {}, 0.95f, 0.85f, true);
                    }
                } else {
                    map_piece_collected = true;
                    face_happy_timer    = 2.2f;
                    award_level_clear_bonus();
                    add_rumble(0.55f, 0.65f);
                    emit_sfx(SfxKind::SecretFlourish, level.map_piece_pos, {}, 1.15f, 1.0f, true);
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "NORTH POLE MAP PIECE FOUND!");
                    pickup_banner_timer = 3.2f;
                }
            }
        }
    }

    // Step live Colorful Soap Bubbles: float, wobble, swell & POP with tiny sparkle rings + M3 audio event!
    for (std::size_t bi = 0; bi < bubbles.size(); ) {
        auto& b = bubbles[bi];
        b.age += kSimDt;
        if (!b.popped) {
            b.vel.y += 2.65f * kSimDt;
            b.vel   *= (1.0f - min_val(kSimDt * 1.35f, 0.2f));
            b.pos   += b.vel * kSimDt;
            b.pos.x += std::sin(sim_time * 7.5f + b.hue * 18.0f) * 0.28f * kSimDt;
            b.pos.z += std::cos(sim_time * 6.8f + b.hue * 14.0f) * 0.28f * kSimDt;
            b.radius += 0.075f * kSimDt;
            if (b.age >= b.max_age) {
                b.popped  = true;
                b.age     = 0.0f;
                b.max_age = 0.11f;
                ++bubble_pop_events;  // Hook for crisp Bubble *bloop-POP!* sound in Milestone 3 Audio!
                emit_sfx(SfxKind::BubblePop, b.pos, b.vel, 0.65f, 1.0f, false);
            }
            ++bi;
        } else if (b.age >= b.max_age) {
            bubbles[bi] = bubbles.back();
            bubbles.pop_back();
        } else {
            ++bi;
        }
    }

    Vec3 player_pos     = (level.mode == LevelMode::OnFootFPS) ? fps.pos : dof6.pos;
    if (!level.is_pacman_secret) {
        reveal_automap_around(player_pos.x, player_pos.z, (level.mode == LevelMode::Flight6DoF) ? 44.0f : 26.0f);
    }
    // Cover-aware upper-body sightline point: standing (~1.37m) peeks over 1.2m cover, crouched (~0.67m) hides behind it!
    Vec3 player_aim_pos = (level.mode == LevelMode::OnFootFPS) ? (fps.eye_position() - Vec3{0.0f, 0.16f, 0.0f}) : dof6.pos;

    // Smooth M9 Indoor Hearth GI vs Outdoor Polar Snow Bounce + Edge Prism Blast Kick decay!
    {
        f32 ind_now = 0.0f;
        compute_acoustic_biome(&ind_now);
        cached_indoor += clamp_val(kSimDt * 4.5f, 0.0f, 1.0f) * (ind_now - cached_indoor);
        blast_kick     = max_val(0.0f, blast_kick - kSimDt * 2.4f);
    }

    // Discover Hidden Secret Areas (5 per mega-map -> +1,000 PTS each!)
    for (std::size_t s = 0; s < level.secrets.size() && s < secret_found.size(); ++s) {
        if (!secret_found[s] && length(player_pos - level.secrets[s].center) <= level.secrets[s].radius) {
            secret_found[s]     = true;
            face_happy_timer    = 2.2f;
            pickup_banner_timer = 3.4f;
            add_score(1000u, "SECRET FOUND!");
            emit_sfx(SfxKind::HarpGlissando, level.secrets[s].center, {}, 0.95f, 1.0f, true);
            emit_sfx(SfxKind::SecretFlourish, level.secrets[s].center, {}, 1.05f, 1.0f, true);
            std::snprintf(pickup_banner, sizeof(pickup_banner), "SECRET (%u/%zu): %s",
                          secrets_found_count(), level.secrets.size(), level.secrets[s].label);
        }
    }

    // Touch Hidden Ultra-Secret Pac-Man Portal Area -> triggers "You found the ultra secret level!" Dancing 8-Bit Splash!
    if (level.has_ultra_secret_portal && !ultra_secret_used && !ultra_secret_triggered) {
        f32 portal_r = (level.mode == LevelMode::OnFootFPS) ? 3.4f : 8.5f;
        if (length(player_pos - level.ultra_secret_portal_pos) <= portal_r) {
            ultra_secret_triggered = true;
            ultra_secret_used      = true;
            add_score(1500u, "ULTRA SECRET FOUND!");
            ++oven_ding_events;
            emit_sfx(SfxKind::SecretFlourish, level.ultra_secret_portal_pos, {}, 1.2f, 1.15f, true);
        }
    }

    // Detect reaching Exit Candy Gate in FPS mega-maps (REQUIRES all level keys + Boss + Exit Sanctum Guardians befriended; paused during Pinata Party!)
    if (level.has_exit && !exit_gate_reached && party.role == PartyRole::Off && pinata_phase == PinataPhase::Idle && length(player_pos - level.exit_pos) <= 4.5f) {
        u8 req_keys = 0u;
        for (const auto& ks : level.keys) req_keys |= static_cast<u8>(1u << static_cast<u8>(ks.color));
        bool missing_keys = ((keys_owned_mask & req_keys) != req_keys);
        bool boss_active  = (active_boss() != nullptr);
        u32  guards_left  = 0u;
        for (auto& g : targets) {
            if (g.is_ally) continue;
            if (length(g.pos - level.exit_pos) <= 12.0f) {
                ++guards_left;
                g.alerted  = true;
                g.ai_state = EnemyAiState::Chase;
            }
        }
        if (missing_keys) {
            if (locked_hint_cooldown <= 0.0f) {
                locked_hint_cooldown = 1.6f;
                pickup_banner_timer  = 2.6f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "EXIT SEALED! COLLECT ALL HOLIDAY KEYS FIRST!");
                emit_sfx(SfxKind::ArmorRicochet, level.exit_pos, {}, 0.9f, 0.85f, true);
            }
        } else if (boss_active) {
            if (locked_hint_cooldown <= 0.0f) {
                locked_hint_cooldown = 1.6f;
                pickup_banner_timer  = 2.6f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "EXIT SEALED! BEFRIEND THE LEVEL BOSS FIRST!");
                emit_sfx(SfxKind::ArmorRicochet, level.exit_pos, {}, 0.9f, 0.85f, true);
            }
        } else if (guards_left > 0u) {
            if (locked_hint_cooldown <= 0.0f) {
                locked_hint_cooldown = 1.6f;
                pickup_banner_timer  = 2.6f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "BEFRIEND %u EXIT SANCTUM GUARDIAN%s FIRST!",
                              guards_left, guards_left > 1u ? "S" : "");
                emit_sfx(SfxKind::ArmorRicochet, level.exit_pos, {}, 0.9f, 0.85f, true);
            }
        } else {
            exit_gate_reached   = true;
            face_happy_timer    = 2.5f;
            pickup_banner_timer = 3.5f;
            award_level_clear_bonus();
            emit_sfx(SfxKind::KeyFanfare, level.exit_pos, {}, 1.15f, 1.1f, true);
            std::snprintf(pickup_banner, sizeof(pickup_banner), "LEVEL CLEARED! ADVANCING TO NEXT LEVEL...");
        }
    }

    // Classic Doom Holiday Key Collection + Doom Key-Pickup Ambush Closet Wake-Up!
    const f32 key_r = (level.mode == LevelMode::OnFootFPS) ? 2.6f : 6.0f;
    for (std::size_t k = 0; k < level.keys.size() && k < key_collected.size(); ++k) {
        if (key_collected[k]) continue;
        if (length(player_pos - level.keys[k].pos) <= key_r) {
            key_collected[k]     = true;
            keys_owned_mask     |= static_cast<u8>(1u << static_cast<u8>(level.keys[k].color));
            face_happy_timer     = 2.2f;
            pickup_banner_timer  = 3.4f;
            emit_sfx(SfxKind::KeyFanfare, level.keys[k].pos, {}, 1.05f, 1.0f, true);
            // Classic Doom Key-Pickup Ambush Closet: wake nearby unalerted guards on the same floor/tunnel!
            u32 woke = 0u;
            const f32 amb_r  = (level.mode == LevelMode::OnFootFPS) ? 26.0f : 34.0f;
            const f32 amb_dy = (level.mode == LevelMode::OnFootFPS) ? 5.5f  : 26.0f;
            for (auto& g : targets) {
                if (g.is_ally || g.alerted || g.patrol_amp <= 0.01f || is_boss_cast(g.kind)) continue;
                Vec3 gd = g.pos - player_pos;
                if (length(gd) <= amb_r && std::fabs(gd.y) <= amb_dy) {
                    g.alerted        = true;
                    g.ai_state       = EnemyAiState::Chase;
                    g.los_lost_timer = 0.0f;
                    ++woke;
                }
            }
            if (woke > 0u) {
                ambush_spike_timer = max_val(ambush_spike_timer, 1.80f);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "GOT %s! AMBUSH AROUND THE BEND!", key_color_name(level.keys[k].color));
            } else {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "GOT THE %s!", key_color_name(level.keys[k].color));
            }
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
                    emit_sfx(SfxKind::DoorSlide, (ld.closed_box.min + ld.closed_box.max) * 0.5f, {}, 1.05f, 1.0f, false);
                    emit_sfx(SfxKind::HarpGlissando, (ld.closed_box.min + ld.closed_box.max) * 0.5f, {}, 0.85f, 1.08f, true);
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

    // 6DoF 3D per-cell fog-of-war + BFS Guide Pulse timer (auto-fires quietly after 18s without entering a new cell).
    if (guide_pulse_timer > 0.0f) guide_pulse_timer = max_val(0.0f, guide_pulse_timer - kSimDt);
    if (level.mode == LevelMode::Flight6DoF && !level.is_pacman_secret) {
        if (map_piece_collected) {
            guide_pulse_timer = 0.0f;
            guide_has_goal    = false;
            guide_path.clear();
        } else {
            bool new_cell = reveal_dof6_around(dof6.pos);
            int cx = 0, cy = 0, cz = 0;
            LevelData::dof6_cell_of(dof6.pos, cx, cy, cz);
            i32 cur_cell = static_cast<i32>(LevelData::dof6_idx(cx, cy, cz));
            u8 cur_doors = 0u;
            for (std::size_t d = 0; d < door_unlocked.size() && d < 8u; ++d) {
                if (door_unlocked[d]) cur_doors |= static_cast<u8>(1u << d);
            }
            bool progress = new_cell || (keys_owned_mask != guide_last_keys) || (cur_doors != guide_last_doors);
            if (progress) {
                guide_lost_timer = 0.0f;
            } else if (!is_eaten() && !pinata_active()) {
                guide_lost_timer += kSimDt;
            }
            if (progress || cur_cell != guide_last_cell || !guide_has_goal) {
                update_dof6_guide(false, false);
            }
            if (guide_lost_timer >= 18.0f && guide_pulse_timer <= 0.0f && guide_has_goal) {
                guide_lost_timer = 0.0f;
                update_dof6_guide(true, false);
            }
        }
    }

    // All 7 Interactive Reality-Bending World Situations (Rebalanced Punchy Durations & 1 Earned Elf DJ Club Room!)
    for (std::size_t i = 0; i < level.special_props.size() && i < special_cooldown.size(); ++i) {
        if (special_cooldown[i] > 0.0f) continue;
        const auto& sp = level.special_props[i];
        Vec3 check_c = sp.pos + Vec3{0.0f, (level.mode == LevelMode::OnFootFPS) ? 1.0f : 0.0f, 0.0f};
        if (length(player_pos - check_c) <= sp.trigger_radius) {
            face_happy_timer    = 2.0f;
            pickup_banner_timer = 3.2f;
            special_cooldown[i] = 5.0f;
            if (sp.kind == SpecialPropKind::Retro8BitGift) {
                fx_8bit_timer = 11.0f;
                add_score(500u, "8-BIT PARTY!");
                emit_sfx(SfxKind::PickupChime, sp.pos, {}, 1.0f, 1.35f, false);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "8-BIT MODE ACTIVATED! (11S)");
            } else if (sp.kind == SpecialPropKind::HallucinationPlant) {
                fx_halluc_timer = 8.5f;
                add_score(500u, "SUGAR TRIP!");
                emit_sfx(SfxKind::PacPowerSurge, sp.pos, {}, 1.0f, 0.9f, false);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "HALLUCINATION MODE! 8.5S SUGAR RUSH!");
            } else if (sp.kind == SpecialPropKind::ElfDjBooth) {
                Vec3 new_anchor = {sp.pos.x, sp.disco_anchor_y, sp.pos.z};
                if (length(disco_anchor_pos - new_anchor) > 2.5f) disco_drop_t = 0.0f;
                fx_disco_timer   = 14.0f;
                disco_anchor_pos = new_anchor;
                add_score(750u, "SECRET DJ CLUB!");
                emit_sfx(SfxKind::SecretFlourish, sp.pos, {}, 1.05f, 1.0f, false);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "HIDDEN ELF DJ CLUB! 14S DISCO BALL!");
            } else if (sp.kind == SpecialPropKind::BlizzardCrystal) {
                fx_snow_timer    = 12.0f;
                blizzard_wind_cd = 0.0f;
                add_score(500u, "BLIZZARD MODE!");
                emit_sfx(SfxKind::BlizzardWind, player_pos + Vec3{0.0f, 6.0f, 0.0f}, {}, 1.05f, 1.0f, false);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "BLIZZARD WHITEOUT SNOWSTORM! (12S)");
            } else if (sp.kind == SpecialPropKind::NoirFilmReel) {
                fx_noir_timer = 12.0f;
                add_score(500u, "HOLIDAY NOIR!");
                emit_sfx(SfxKind::PickupChime, sp.pos, {}, 0.95f, 0.78f, false);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "1940S HOLIDAY NOIR B&W MODE! (12S)");
            } else if (sp.kind == SpecialPropKind::RetroTvConsole) {
                fx_crt_test_timer = 12.0f;
                add_score(500u, "CLASSIC CRT TV!");
                emit_sfx(SfxKind::PickupChime, sp.pos, {}, 0.95f, 1.12f, false);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "CLASSIC VINTAGE CRT TV MODE! (12S)");
            } else if (sp.kind == SpecialPropKind::PinataStarSwitch) {
                if (pinata_phase == PinataPhase::Idle && !pinata_used_in_level) {
                    special_cooldown[i] = 999.0f;
                    start_pinata_party(sp.pos, sp.disco_anchor_y);
                } else {
                    special_cooldown[i] = 2.0f;
                }
            } else {
                fx_2d_timer = 12.0f;
                add_score(500u, "FLAT 2D COMIC!");
                emit_sfx(SfxKind::PickupChime, sp.pos, {}, 1.0f, 1.24f, false);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "FLAT 2D COMIC / PAPER MODE! (12S)");
            }
        }
    }

    // M10.1 WHOLE-WORLD MEXICAN POSADA PINATA PARTY ("¡Dale, Dale, Dale!"):
    //   Party   -> Entire world's walls collapse, Pinata drags to world center, EVERY enemy dances around it, hits whip/break it!
    //   Loot    -> Pinata bursts into ALL power-ups, candy, ammo & extra life; player picks them up!
    //   Recover -> 5 seconds of invincibility while ALL enemies return to their posts & whole world's walls rise back up!
    pinata_hit_flash    = max_val(0.0f, pinata_hit_flash - kSimDt * 3.8f);
    pinata_crowd_hit_cd = max_val(0.0f, pinata_crowd_hit_cd - kSimDt);
    pinata_bump_cd      = max_val(0.0f, pinata_bump_cd - kSimDt);
    pinata_jolt_y       = max_val(0.0f, pinata_jolt_y - kSimDt * 3.6f);
    pinata_spin_vel     = lerp_val(pinata_spin_vel, 2.5f, min_val(1.0f, kSimDt * 3.2f));
    pinata_spin_angle  += pinata_spin_vel * kSimDt;
    if (pinata_phase == PinataPhase::Party) {
        pinata_collapse_t = min_val(1.0f, pinata_collapse_t + kSimDt * 1.20f);
        pinata_drop_t     = min_val(1.0f, pinata_drop_t + kSimDt * 1.15f);
        // High-energy damped 2D rope-pendulum whip physics RIGHT WHERE THE PARTY WAS TRIGGERED (zero disorienting teleport!)
        pinata_swing_vx += (-15.0f * pinata_swing_x - 2.1f * pinata_swing_vx) * kSimDt;
        pinata_swing_vz += (-15.0f * pinata_swing_z - 2.1f * pinata_swing_vz) * kSimDt;
        pinata_swing_x   = clamp_val(pinata_swing_x + pinata_swing_vx * kSimDt, -2.4f, 2.4f);
        pinata_swing_z   = clamp_val(pinata_swing_z + pinata_swing_vz * kSimDt, -2.4f, 2.4f);
        f32 drop_s       = pinata_drop_t * pinata_drop_t * (3.0f - 2.0f * pinata_drop_t);
        f32 hang_y       = (level.mode == LevelMode::OnFootFPS) ? (pinata_anchor_pos.y - drop_s * 11.7f)
                                                                : (pinata_anchor_pos.y - drop_s * 7.5f);
        pinata_pos = {
            pinata_anchor_pos.x + pinata_swing_x * 1.45f,
            hang_y + std::sin(sim_time * 3.6f) * 0.24f + pinata_jolt_y,
            pinata_anchor_pos.z + pinata_swing_z * 1.45f
        };
        // Player can also whack the Pinata by jumping/running into it OR shooting it with ANY weapon!
        if (pinata_bump_cd <= 0.0f && pinata_drop_t > 0.50f && length(player_pos - pinata_pos) <= 3.3f) {
            pinata_bump_cd = 0.45f;
            whack_pinata(20.0f, player_pos, true);
        }
    } else if (pinata_phase == PinataPhase::Loot) {
        pinata_drop_t       = max_val(0.0f, pinata_drop_t - kSimDt * 3.2f);
        pinata_collapse_t   = 1.0f;
        pinata_loot_elapsed += kSimDt;
        pinata_loot_timer    = max_val(0.0f, pinata_loot_timer - kSimDt);
        invincible_timer     = max_val(invincible_timer, 1.5f);  // Safe while picking up the Pinata candy & power-ups!
    } else if (pinata_phase == PinataPhase::Recover) {
        pinata_drop_t        = 0.0f;
        pinata_recover_timer = max_val(0.0f, pinata_recover_timer - kSimDt);
        // Smoothly raise the whole world's walls & glide ALL enemies back to their original posts during the first 1.4s!
        if (pinata_recover_timer > 3.6f) {
            pinata_collapse_t = clamp_val((pinata_recover_timer - 3.6f) / 1.4f, 0.0f, 1.0f);
            f32 ret_a = clamp_val(kSimDt * 4.5f, 0.0f, 1.0f);
            for (auto& tg : targets) {
                if (tg.pinata_has_saved) {
                    tg.pos = lerp(tg.pos, tg.pinata_saved_pos, ret_a);
                }
            }
        } else if (!pinata_colliders_restored) {
            pinata_collapse_t         = 0.0f;
            pinata_colliders_restored = true;
            for (auto& tg : targets) {
                if (tg.pinata_has_saved) {
                    tg.pos             = tg.pinata_saved_pos;
                    tg.alerted         = false;
                    tg.ai_state        = EnemyAiState::RoomGuard;
                    tg.attack_cooldown = 2.0f;
                }
            }
            rebuild_active_colliders();
            // Safety push-out so neither Gingerbread Man nor any enemy can ever get trapped inside a rising wall!
            for (int pass = 0; pass < 3; ++pass) {
                for (const auto& box : active_colliders) {
                    Vec3 n{};
                    if (level.mode == LevelMode::OnFootFPS) push_sphere_out_of_aabb(fps.pos, fps.radius, box, n);
                    else                                    push_sphere_out_of_aabb(dof6.pos, dof6.radius, box, n);
                    for (auto& tg : targets) {
                        if (!tg.is_ally && tg.patrol_amp > 0.01f) push_sphere_out_of_aabb(tg.pos, tg.radius, box, n);
                    }
                }
            }
        }
        if (pinata_recover_timer <= 0.0f) {
            pinata_phase      = PinataPhase::Idle;
            pinata_collapse_t = 0.0f;
            for (auto& tg : targets) tg.pinata_has_saved = false;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "FIESTA OVER! ENEMIES ARE BACK IN ACTION!");
            pickup_banner_timer = 2.8f;
        }
    }

    // M10.3 MAGNITUDE 9.5 SEISMIC EARTHQUAKE EASTER EGG (Every wall drops flat -> open-map chaos + key grabs -> walls rumble back up!)
    teleport_cd       = max_val(0.0f, teleport_cd       - kSimDt);
    infight_banner_cd = max_val(0.0f, infight_banner_cd - kSimDt);
    rjump_banner_cd   = max_val(0.0f, rjump_banner_cd   - kSimDt);
    quake_rumble_cd   = max_val(0.0f, quake_rumble_cd   - kSimDt);
    quake_shake       = max_val(0.0f, quake_shake       - kSimDt * 0.72f);
    if (quake_timer > 0.0f) {
        quake_timer = max_val(0.0f, quake_timer - kSimDt);
        if (quake_timer > 1.6f) {
            quake_collapse_t = min_val(1.0f, quake_collapse_t + kSimDt * 1.30f);
            // Ongoing seismic tremor while walls are dropping, plus periodic LFE aftershocks!
            if (quake_collapse_t < 0.99f) quake_shake = max_val(quake_shake, 0.58f);
            if (quake_rumble_cd <= 0.0f) {
                quake_rumble_cd = 2.8f;
                quake_shake     = max_val(quake_shake, 0.34f);
                add_rumble(0.55f, 0.25f);
                emit_sfx(SfxKind::WallCrumble, player_pos, {}, 0.72f, 0.68f, true);
            }
        } else if (quake_timer > 0.0f) {
            // Final 1.6s: whole world's walls smoothly rumble back up!
            quake_collapse_t = clamp_val(quake_timer / 1.6f, 0.0f, 1.0f);
            quake_shake      = max_val(quake_shake, 0.42f);
            add_rumble(0.45f, 0.25f);
        } else if (!quake_colliders_restored) {
            quake_collapse_t         = 0.0f;
            quake_colliders_restored = true;
            rebuild_active_colliders();
            // 3-pass anti-crush safety push-out so neither player nor any enemy can get trapped inside a rising wall!
            for (int pass = 0; pass < 3; ++pass) {
                for (const auto& box : active_colliders) {
                    Vec3 n{};
                    if (level.mode == LevelMode::OnFootFPS) push_sphere_out_of_aabb(fps.pos, fps.radius, box, n);
                    else                                    push_sphere_out_of_aabb(dof6.pos, dof6.radius, box, n);
                    for (auto& tg : targets) {
                        if (!tg.is_ally && tg.patrol_amp > 0.01f) push_sphere_out_of_aabb(tg.pos, tg.radius, box, n);
                    }
                }
            }
            std::snprintf(pickup_banner, sizeof(pickup_banner), "AFTERSHOCK OVER! WALLS RESTORED!");
            pickup_banner_timer = 2.6f;
        }
    }

    // M10.3 Step Doom Chain-Reaction Holiday Barrels & Seismic TNT Keg Fuses!
    for (std::size_t bi = 0; bi < barrels.size(); ++bi) {
        auto& b = barrels[bi];
        if (b.exploded) continue;
        b.hit_flash = max_val(0.0f, b.hit_flash - kSimDt * 4.5f);
        if (b.igniting) {
            b.fuse_timer -= kSimDt;
            if (b.fuse_timer <= 0.0f) {
                detonate_barrel(bi);
            }
        }
    }
    // Howling swirling Polar Wind across Atmos surround & ceiling height channels during Blizzard Snowstorm!
    if (fx_snow_timer > 0.0f && blizzard_wind_cd <= 0.0f) {
        f32 ang = sim_time * 1.9f;
        Vec3 wind_p = player_pos + Vec3{std::cos(ang) * 9.0f, 5.5f, std::sin(ang) * 9.0f};
        emit_sfx(SfxKind::BlizzardWind, wind_p, {-std::sin(ang) * 14.0f, 0.0f, std::cos(ang) * 14.0f}, 0.82f, 0.92f + 0.16f * std::sin(ang), false);
        blizzard_wind_cd = 1.20f;
    }
    // M8 True Atmos Overhead Ceiling Storytelling: periodic 3D Santa Sleigh-Bells sweeping front-ceiling -> rear-ceiling!
    sleigh_flyover_cd = max_val(0.0f, sleigh_flyover_cd - kSimDt);
    if (sleigh_flyover_cd <= 0.0f && !level.is_pacman_secret) {
        f32 ind = 0.0f;
        compute_acoustic_biome(&ind);
        if (ind < 0.35f) {
            Vec3 fwd = curr_cam_rot.forward();
            Vec3 fly_start = player_pos + fwd * 14.0f + Vec3{0.0f, 8.5f, 0.0f};
            Vec3 fly_vel   = -fwd * 22.0f;
            emit_sfx(SfxKind::SleighFlyover, fly_start, fly_vel, 0.55f, 1.0f, false);
        }
        sleigh_flyover_cd = (level.level_index == 10u) ? 9.5f : 18.0f;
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

    // Collect, magnetically attract (North Star Charm!) & respawn floating procedural Bonus Pickups!
    // Smart "Don't Waste at 100%" protection + Duke Nukem 3D Portable Utility Belt stashing!
    auto can_collect_pickup = [&](PickupKind k) -> bool {
        switch (k) {
            case PickupKind::PeppermintCandyJar:   return !has_weapon(WeaponSlot::CandyThrower)            || ammo_candy    < 180;
            case PickupKind::PartyConfettiBox:     return !has_weapon(WeaponSlot::PartyPopper)             || ammo_confetti < 60;
            case PickupKind::ConfettiGrenadeCrate: return !has_weapon(WeaponSlot::ConfettiGrenadeLauncher) || ammo_grenade  < 32;
            case PickupKind::WhippedCreamTank:     return !has_weapon(WeaponSlot::WhippedCreamLauncher)    || ammo_cream    < 18;
            case PickupKind::WarmMilkMug:          return (crumb_meter < 99.9f) || (belt_milk_reserve < 99.9f);
            case PickupKind::GoldenStarCookie:     return lives < 9;
            case PickupKind::SuperHotCocoa:        return belt_cocoa < 2u;
            case PickupKind::UltimateTreatJar:     return belt_treat_jar < 2u;
            case PickupKind::BubbleJetpack:        return !has_jetpack || (fps.jetpack_fuel < 0.99f);
            case PickupKind::FrostShieldBell:      return shield_meter < 99.9f;
            case PickupKind::RapidFireCandyClock:  return belt_clock < 2u;
            case PickupKind::SpringBootsBox:       return belt_boots < 2u;
            case PickupKind::MagnetStarCharm:      return true;
        }
        return true;
    };
    auto auto_focus_belt = [&](BeltSlot slot) {
        if (belt_slot_amount(belt_selected) == 0u) {
            belt_selected = slot;
        }
    };

    const f32 collect_r = (level.mode == LevelMode::OnFootFPS) ? 1.85f : 3.4f;
    for (auto& pk : pickups) {
        if (!pk.active) {
            if (pk.respawn_timer > 0.0f) {
                pk.respawn_timer -= kSimDt;
                if (pk.respawn_timer <= 0.0f) {
                    pk.active  = true;
                    pk.cur_pos = pk.base_pos;
                }
            }
            continue;
        }
        const bool want_pk = can_collect_pickup(pk.kind);
        if (magnet_star_timer > 0.0f && want_pk) {
            Vec3 to_p = player_pos - pk.cur_pos;
            f32 d = length(to_p);
            if (d > 0.1f && d < 13.5f) {
                pk.cur_pos += (to_p * (1.0f / d)) * min_val(d, 15.0f * kSimDt);
            }
        } else {
            pk.cur_pos = lerp(pk.cur_pos, pk.base_pos, clamp_val(kSimDt * 4.0f, 0.0f, 1.0f));
        }
        if (want_pk && length(player_pos - pk.cur_pos) <= collect_r) {
            pk.active  = false;
            pk.cur_pos = pk.base_pos;
            face_happy_timer    = 1.2f;
            pickup_banner_timer = 2.8f;
            if (pk.kind == PickupKind::UltimateTreatJar || pk.kind == PickupKind::MagnetStarCharm) {
                emit_sfx(SfxKind::TreatJarShimmer, pk.base_pos, {}, 1.15f, 1.0f, true);
            } else {
                emit_sfx(SfxKind::PickupChime, pk.base_pos, {}, 0.90f, 1.0f, true);
            }
            switch (pk.kind) {
                case PickupKind::PeppermintCandyJar: {
                    bool unlock = !has_weapon(WeaponSlot::CandyThrower);
                    weapons_owned_mask |= (1u << 1);
                    if (unlock) active_weapon = WeaponSlot::CandyThrower;
                    ammo_candy = min_val(180, ammo_candy + (unlock ? 70 : 40));
                    pk.respawn_timer = pk.one_shot ? 0.0f : 10.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "%s",
                                  unlock ? "WEAPON UNLOCKED: CANDYTHROWER [2]!" : "+40 PEPPERMINT CANDY AMMO!");
                    break;
                }
                case PickupKind::PartyConfettiBox: {
                    bool unlock = !has_weapon(WeaponSlot::PartyPopper);
                    weapons_owned_mask |= (1u << 2);
                    if (unlock) active_weapon = WeaponSlot::PartyPopper;
                    ammo_confetti = min_val(60, ammo_confetti + (unlock ? 22 : 14));
                    pk.respawn_timer = pk.one_shot ? 0.0f : 14.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "%s",
                                  unlock ? "WEAPON UNLOCKED: PARTY POPPER [3]!" : "+14 PARTY CONFETTI SHELLS!");
                    break;
                }
                case PickupKind::ConfettiGrenadeCrate: {
                    bool unlock = !has_weapon(WeaponSlot::ConfettiGrenadeLauncher);
                    weapons_owned_mask |= (1u << 3);
                    if (unlock) active_weapon = WeaponSlot::ConfettiGrenadeLauncher;
                    ammo_grenade = min_val(32, ammo_grenade + (unlock ? 12 : 8));
                    pk.respawn_timer = pk.one_shot ? 0.0f : 16.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "%s",
                                  unlock ? "WEAPON UNLOCKED: CONFETTI GRENADE LAUNCHER [4]!" : "+8 CONFETTI GRENADES!");
                    break;
                }
                case PickupKind::WhippedCreamTank: {
                    bool unlock = !has_weapon(WeaponSlot::WhippedCreamLauncher);
                    weapons_owned_mask |= (1u << 4);
                    if (unlock) active_weapon = WeaponSlot::WhippedCreamLauncher;
                    ammo_cream = min_val(18, ammo_cream + (unlock ? 6 : 4));
                    pk.respawn_timer = pk.one_shot ? 0.0f : 22.0f;
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "%s",
                                  unlock ? "WEAPON UNLOCKED: WHIPPED CREAM BFG [5]!" : "+4 WHIPPED CREAM BFG TANKS!");
                    break;
                }
                case PickupKind::WarmMilkMug: {
                    f32 heal = 30.0f;
                    if (crumb_meter < 75.0f) {
                        f32 direct = min_val(heal, 100.0f - crumb_meter);
                        crumb_meter += direct;
                        f32 rem = heal - direct;
                        if (rem > 0.01f) {
                            belt_milk_reserve = min_val(100.0f, belt_milk_reserve + rem);
                            auto_focus_belt(BeltSlot::MilkFlask);
                        }
                        std::snprintf(pickup_banner, sizeof(pickup_banner), "WARM MILK +%.0f CRUMBS! (FLASK %.0f%%)", direct, belt_milk_reserve);
                    } else {
                        f32 bank = min_val(heal, 100.0f - belt_milk_reserve);
                        belt_milk_reserve += bank;
                        f32 rem = heal - bank;
                        if (rem > 0.01f) crumb_meter = min_val(100.0f, crumb_meter + rem);
                        auto_focus_belt(BeltSlot::MilkFlask);
                        std::snprintf(pickup_banner, sizeof(pickup_banner), "STASHED MILK FLASK (%.0f%%)! [F / H TO SIP]", belt_milk_reserve);
                    }
                    pk.respawn_timer = pk.one_shot ? 0.0f : 20.0f;
                    break;
                }
                case PickupKind::GoldenStarCookie:
                    lives = min_val(9, lives + 1);
                    pk.respawn_timer = 0.0f;  // Option 1B: Ultra-cool specials stay gone once collected!
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "GOLDEN STAR COOKIE! +1 EXTRA LIFE!");
                    break;
                case PickupKind::SuperHotCocoa:
                    ++belt_cocoa;
                    auto_focus_belt(BeltSlot::SuperCocoa);
                    pk.respawn_timer = 0.0f;  // Option 1B: One-shot campaign special!
                    add_score(150u, "STASHED COCOA!");
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "STASHED SUPER COCOA (X%u)! PRESS [F] TO USE!", belt_cocoa);
                    break;
                case PickupKind::UltimateTreatJar:
                    ++belt_treat_jar;
                    auto_focus_belt(BeltSlot::TreatJar);
                    pk.respawn_timer = 0.0f;  // Option 1B: One-shot campaign special!
                    add_score(250u, "STASHED TREAT JAR!");
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "STASHED TREAT JAR (X%u)! PRESS [F] FOR INVINCIBILITY!", belt_treat_jar);
                    break;
                case PickupKind::BubbleJetpack: {
                    bool first = !has_jetpack;
                    has_jetpack      = true;
                    fps.jetpack_fuel = 1.0f;
                    pk.respawn_timer = 0.0f;  // Option 1B: One-shot (jetpack soap auto-recharges on ground!)
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "%s",
                                  first ? "BUBBLE-BLOWER JETPACK FOUND! [J / AIR SPACE]"
                                        : "BUBBLE JETPACK SOAP REFILLED! 100%");
                    break;
                }
                case PickupKind::FrostShieldBell:
                    shield_meter = min_val(100.0f, shield_meter + 60.0f);
                    pk.respawn_timer = 0.0f;  // Option 1B: One-shot campaign special!
                    add_score(250u, "FROST SHIELD!");
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "FROST JINGLE SHIELD! +60 ARMOR!");
                    break;
                case PickupKind::RapidFireCandyClock:
                    ++belt_clock;
                    auto_focus_belt(BeltSlot::TurboClock);
                    pk.respawn_timer = 0.0f;  // Option 1B: One-shot campaign special!
                    add_score(250u, "STASHED CLOCK!");
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "STASHED TURBO CLOCK (X%u)! PRESS [F] FOR 2.1X FIRE!", belt_clock);
                    break;
                case PickupKind::SpringBootsBox:
                    ++belt_boots;
                    auto_focus_belt(BeltSlot::SpringBoots);
                    pk.respawn_timer = 0.0f;  // Option 1B: One-shot campaign special!
                    add_score(250u, "STASHED BOOTS!");
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "STASHED SPRING BOOTS (X%u)! PRESS [F] TO SUPER-JUMP!", belt_boots);
                    break;
                case PickupKind::MagnetStarCharm:
                    magnet_star_timer = max_val(magnet_star_timer, 15.0f);
                    pk.respawn_timer = 0.0f;  // Option 1B: One-shot campaign special!
                    add_score(300u, "MAGNET + 2X SCORE!");
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "NORTH STAR MAGNET! 15S LOOT PULL + 2X SCORE!");
                    break;
            }
        }
    }

    // M10.1 Finish Loot-Grab phase cleanly once player picks up all collectible Pinata drops (or timer expires) -> 5s Invincibility + Return All Enemies!
    if (pinata_phase == PinataPhase::Loot) {
        u32 collectible_left = 0u;
        for (const auto& pk : pickups) {
            if (pk.active && pk.pinata_drop && can_collect_pickup(pk.kind)) ++collectible_left;
        }
        if ((pinata_loot_elapsed >= 1.25f && collectible_left == 0u) || pinata_loot_timer <= 0.0f) {
            pinata_phase         = PinataPhase::Recover;
            pinata_recover_timer = 5.0f;
            invincible_timer     = max_val(invincible_timer, 5.0f);
            face_happy_timer     = 2.2f;
            pickup_banner_timer  = 3.4f;
            emit_sfx(SfxKind::TreatJarShimmer, player_pos, {}, 1.05f, 1.12f, true);
            std::snprintf(pickup_banner, sizeof(pickup_banner), "5S INVINCIBLE! WORLD & ENEMIES RETURNING!");
        }
    }

    // Helper applying Joy + Hit-Flash + Boss Phase Transitions + Celebratory Banners!
    auto apply_joy = [&](TargetEntity& target, f32 amt, const Vec3& push_from) {
        if (target.is_ally) return;
        target.alerted   = true;
        target.joy       = min_val(target.max_joy, target.joy + amt);
        target.hit_flash = 1.0f;
        if (target.patrol_amp > 0.01f && !is_boss_cast(target.kind)) {
            Vec3 away = target.pos - push_from;
            if (level.mode == LevelMode::OnFootFPS) away.y = 0.0f;
            away = normalize_or(away, {0.0f, 0.0f, 1.0f});
            move_enemy_solid(target.pos, target.radius, away * 0.35f, active_colliders, level.mode == LevelMode::Flight6DoF);
        }
        // Boss Phase Transitions & Mid-Fight Resupply Pinata Drops (keeps every boss duel well-supplied!)
        auto drop_boss_resupply = [&](const Vec3& bp) {
            f32 dy = (level.mode == LevelMode::Flight6DoF) ? bp.y : 0.90f;
            PickupKind k1 = has_weapon(WeaponSlot::ConfettiGrenadeLauncher) ? PickupKind::ConfettiGrenadeCrate
                          : (has_weapon(WeaponSlot::PartyPopper) ? PickupKind::PartyConfettiBox : PickupKind::PeppermintCandyJar);
            PickupKind k2 = has_weapon(WeaponSlot::WhippedCreamLauncher) ? PickupKind::WhippedCreamTank : PickupKind::PeppermintCandyJar;
            spawn_loot_drop(k1, {bp.x - 2.4f, dy, bp.z + 1.8f});
            spawn_loot_drop(k2, {bp.x + 2.4f, dy, bp.z + 1.8f});
            spawn_loot_drop(PickupKind::WarmMilkMug, {bp.x, dy, bp.z - 2.2f});
            emit_sfx(SfxKind::HarpGlissando, bp, {}, 0.90f, 1.08f, true);
        };
        if (target.kind == CastKind::SantaBoss) {
            f32 r = target.joy / max_val(target.max_joy, 1.0f);
            if (r >= 0.66f && target.boss_phase < 3u) {
                target.boss_phase   = 3u;
                pickup_banner_timer = 3.5f;
                drop_boss_resupply(target.pos);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "SANTA PHASE 3: GOLDEN SLEIGH FINALE! (+RESUPPLY!)");
            } else if (r >= 0.33f && target.boss_phase < 2u) {
                target.boss_phase   = 2u;
                pickup_banner_timer = 3.5f;
                drop_boss_resupply(target.pos);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "SANTA PHASE 2: PEPPERMINT WHIRLWIND! (+RESUPPLY!)");
            }
        } else if (is_boss_cast(target.kind)) {
            f32 r = target.joy / max_val(target.max_joy, 1.0f);
            if (r >= 0.50f && target.boss_phase < 2u) {
                target.boss_phase   = 2u;
                pickup_banner_timer = 3.2f;
                drop_boss_resupply(target.pos);
                std::snprintf(pickup_banner, sizeof(pickup_banner), "BOSS HALFWAY JOYFUL! AMMO & MILK DROPPED!");
            }
        }
        if (target.joy >= target.max_joy) {
            target.is_ally         = true;
            target.ai_state        = EnemyAiState::AllyFollow;
            target.base_pos        = target.pos;
            target.attack_cooldown = 1.4f;
            target.infight_target  = -1;
            target.infight_timer   = 0.0f;
            face_happy_timer       = 1.6f;

            // Generous Ammo Economy: converted enemies drop a festive one-shot Gift Ammo pack matching your arsenal!
            if (!is_boss_cast(target.kind)) {
                Vec3 drop_p = (level.mode == LevelMode::Flight6DoF)
                                  ? target.pos
                                  : Vec3{target.pos.x, max_val(0.85f, target.pos.y + 0.15f), target.pos.z};
                PickupKind dk = PickupKind::WarmMilkMug;
                if (target.kind == CastKind::PolarBear || target.kind == CastKind::Reindeer) {
                    dk = has_weapon(WeaponSlot::WhippedCreamLauncher)    ? PickupKind::WhippedCreamTank
                       : has_weapon(WeaponSlot::ConfettiGrenadeLauncher) ? PickupKind::ConfettiGrenadeCrate
                       : has_weapon(WeaponSlot::PartyPopper)             ? PickupKind::PartyConfettiBox
                       : has_weapon(WeaponSlot::CandyThrower)            ? PickupKind::PeppermintCandyJar
                                                                         : PickupKind::WarmMilkMug;
                } else if (target.kind == CastKind::Penguin || target.kind == CastKind::NastyBird) {
                    dk = has_weapon(WeaponSlot::ConfettiGrenadeLauncher) ? PickupKind::ConfettiGrenadeCrate
                       : has_weapon(WeaponSlot::PartyPopper)             ? PickupKind::PartyConfettiBox
                       : has_weapon(WeaponSlot::CandyThrower)            ? PickupKind::PeppermintCandyJar
                                                                         : PickupKind::WarmMilkMug;
                } else if (has_weapon(WeaponSlot::PartyPopper) && ((tick_count & 1u) != 0u)) {
                    dk = PickupKind::PartyConfettiBox;
                } else if (has_weapon(WeaponSlot::CandyThrower)) {
                    dk = PickupKind::PeppermintCandyJar;
                }
                spawn_loot_drop(dk, drop_p);
            }

            // Award Arcade Conversion Score * Live Friendship Streak Combo + Rooftop Sniper Longshot Bonus!
            u32 base_pts = 300u;
            switch (target.kind) {
                case CastKind::CandyCane:      base_pts = 250u;   break;
                case CastKind::GigglyElf:      base_pts = 300u;   break;
                case CastKind::Penguin:        base_pts = 350u;   break;
                case CastKind::Reindeer:       base_pts = 400u;   break;
                case CastKind::NastyBird:      base_pts = 450u;   break;
                case CastKind::PolarBear:      base_pts = 500u;   break;
                case CastKind::Pterodactyl:    base_pts = 2500u;  break;
                case CastKind::NutcrackerMech: base_pts = 4500u;  break;
                case CastKind::FrostOwlQueen:  base_pts = 5500u;  break;
                case CastKind::SantaBoss:      base_pts = 10000u; break;
            }
            bool snipe = (zoom_mag > 1.35f) && (length(target.pos - player_pos) >= 30.0f);
            u32 gained = base_pts * combo_mult + (snipe ? 200u : 0u);
            add_score(gained, snipe ? "SNIPER ALLY!" : (combo_mult >= 2u ? "COMBO ALLY!" : "NEW ALLY!"));
            combo_mult   = min_val(combo_mult + 1u, 5u);
            combo_timer  = 6.0f;
            streak_count = min_val(streak_count + 1u, 99u);
            streak_timer = 5.5f;
            trigger_hitmarker(true, false);
            add_rumble(0.42f, 0.78f);

            if (target.kind == CastKind::Pterodactyl) {
                emit_sfx(SfxKind::VoiceAllyCheer, target.pos, {}, 1.25f, 0.85f, false);
                pickup_banner_timer = 4.0f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "PTERODACTYL BEFRIENDED! READY FOR 6DOF SKIES!");
            } else if (target.kind == CastKind::NutcrackerMech) {
                emit_sfx(SfxKind::SecretFlourish, target.pos, {}, 1.20f, 1.05f, true);
                pickup_banner_timer = 4.2f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "NUTCRACKER MECH BEFRIENDED! GRAB THE MAP PIECE!");
            } else if (target.kind == CastKind::FrostOwlQueen) {
                emit_sfx(SfxKind::SecretFlourish, target.pos, {}, 1.20f, 1.12f, true);
                pickup_banner_timer = 4.2f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "QUEEN FROST-OWL BEFRIENDED! SANCTUM UNSEALED!");
            } else if (target.kind == CastKind::SantaBoss) {
                emit_sfx(SfxKind::VoiceSantaHoHoHo, target.pos, {}, 1.35f, 1.05f, false);
                emit_sfx(SfxKind::SecretFlourish, target.pos, {}, 1.20f, 1.0f, true);
                campaign_victory    = true;
                award_level_clear_bonus();
                pickup_banner_timer = 4.5f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "SANTA LOVES YOU! CHRISTMAS IS SAVED!");
            } else {
                emit_sfx(SfxKind::VoiceAllyCheer, target.pos, {}, 0.95f, 1.0f, false);
            }
        }
    };

    auto apply_weapon_joy = [&](TargetEntity& target, WeaponSlot w, f32 amt, const Vec3& push_from, f32 hit_dist) -> bool {
        if (target.is_ally) return false;
        target.alerted = true;
        if (!weapon_can_affect_cast(w, target.kind, target.boss_phase, hit_dist, target.armor_tier)) {
            target.hit_flash = 0.75f;
            trigger_hitmarker(false, true);
            add_rumble(0.18f, 0.35f);
            emit_sfx(SfxKind::ArmorRicochet, target.pos, {}, 1.05f, 1.0f, false);
            if (ricochet_hint_cd <= 0.0f) {
                ricochet_hint_cd    = 1.45f;
                pickup_banner_timer = 2.4f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "%s", immunity_hint_for_cast(target.kind, target.boss_phase, target.armor_tier));
            }
            return false;
        }
        trigger_hitmarker(false, false);
        add_rumble(0.20f, 0.42f);
        apply_joy(target, amt, push_from);
        // Classic Doom Pain-Chance Flinch: heavy hits interrupt Windup (and Charges on Grenade/BFG)!
        if (!target.is_ally && target.patrol_amp > 0.01f) {
            const bool is_heavy = (w == WeaponSlot::ConfettiGrenadeLauncher || w == WeaponSlot::WhippedCreamLauncher);
            const bool can_flinch_state = (target.ai_state == EnemyAiState::Windup) ||
                                          (is_heavy && target.ai_state == EnemyAiState::Charge);
            if (can_flinch_state) {
                const bool is_boss = is_boss_cast(target.kind);
                u32 chance = (w == WeaponSlot::ChristmasFlute) ? 15u
                           : (w == WeaponSlot::CandyThrower)   ? 30u
                           : (w == WeaponSlot::PartyPopper)    ? 65u : 100u;
                if (is_boss) chance = (target.boss_flinch_cd <= 0.0f) ? (is_heavy ? 50u : 20u) : 0u;
                u32 roll = static_cast<u32>((tick_count * 37u + static_cast<u64>(static_cast<u32>(hit_dist * 13.0f))) % 100u);
                if (roll < chance) {
                    target.ai_state        = EnemyAiState::Stunned;
                    target.state_timer     = is_boss ? 0.32f : 0.46f;
                    target.attack_cooldown = max_val(target.attack_cooldown, 0.72f);
                    if (is_boss) target.boss_flinch_cd = 2.4f;
                }
            }
        }
        return true;
    };

    // Classic Doom Swirling North-Pole Star Teleporter Pads + Instant Telefrag ("TELE-TICKLED! +500")!
    if (level.mode == LevelMode::OnFootFPS && !level.is_pacman_secret && teleport_cd <= 0.0f &&
        pinata_phase == PinataPhase::Idle && !level.teleporters.empty()) {
        auto try_teleport = [&](const Vec3& pad_p, const Vec3& dst_p, f32 dst_yaw, const char* lbl) -> bool {
            f32 dx = player_pos.x - pad_p.x;
            f32 dz = player_pos.z - pad_p.z;
            if ((dx * dx + dz * dz) > 1.48f * 1.48f) return false;
            if (std::fabs(player_pos.y - (pad_p.y + 0.90f)) > 1.65f) return false;

            fps.pos     = {dst_p.x, dst_p.y + fps.radius + 0.12f, dst_p.z};
            fps.vel     = {};
            fps.yaw     = dst_yaw;
            player_pos  = fps.pos;
            player_aim_pos = fps.eye_position() - Vec3{0.0f, 0.16f, 0.0f};
            prev_cam_pos  = curr_cam_pos  = fps.eye_position();
            prev_body_pos = curr_body_pos = fps.pos;
            teleport_cd   = 1.85f;
            speed_warp    = max_val(speed_warp, 0.90f);
            blast_kick    = max_val(blast_kick, 0.65f);
            reveal_automap_around(dst_p.x, dst_p.z, 26.0f);
            add_rumble(0.48f, 0.68f);
            emit_sfx(SfxKind::HarpGlissando, dst_p, {}, 1.05f, 1.18f, true);
            emit_sfx(SfxKind::SecretFlourish, dst_p, {}, 1.05f, 1.05f, true);
            if (confetti_bursts.size() < 12u) {
                confetti_bursts.push_back({dst_p + Vec3{0.0f, 1.2f, 0.0f}, 0.0f, 0.72f, static_cast<u32>(tick_count * 29u + 7u)});
            }

            // Instant Doom Telefrag on any hostile standing on the destination pad!
            u32 frags = 0u;
            for (auto& tg : targets) {
                if (tg.is_ally) continue;
                if (length(tg.pos - (dst_p + Vec3{0.0f, 0.85f, 0.0f})) <= 2.95f) {
                    apply_joy(tg, tg.max_joy + 10.0f, dst_p);
                    ++frags;
                    ++telefrags_count;
                    add_score(500u, "TELE-TICKLED!");
                }
            }
            face_happy_timer    = 1.8f;
            pickup_banner_timer = 2.8f;
            if (frags > 0u) {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "TELE-TICKLED! INSTANT TELEFRAG! (+%u)", frags * 500u);
            } else {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "TELEPORTED: %s!", lbl[0] ? lbl : "NORTH POLE WARP");
            }
            return true;
        };
        for (const auto& tp : level.teleporters) {
            if (try_teleport(tp.src_pos, tp.dst_pos, tp.dst_yaw, tp.label)) break;
            if (tp.two_way && try_teleport(tp.dst_pos, tp.src_pos, tp.dst_yaw + kPi, tp.label)) break;
        }
    }

    auto hurt_player = [&](i32 attacker_id, f32 base_loss) {
        if (invincible_timer > 0.0f || nibble_cooldown > 0.0f || pinata_phase != PinataPhase::Idle) return;
        nibble_cooldown = 0.95f;  // Fair anti-pileup nibble grace window!
        add_rumble(0.75f, 0.55f);
        bool bleeped = record_nibble(attacker_id, base_loss * nibble_damage_scale(cfg.difficulty));
        face_hurt_timer = 0.65f;
        if (bleeped) {
            face_bleep_timer = 1.6f;
            emit_sfx(SfxKind::VoiceBleep, curr_cam_pos, {}, 1.15f, 1.0f, true, static_cast<u8>(cfg.bleep_style));
            std::snprintf(pickup_banner, sizeof(pickup_banner), "F-(BLEEEP!)");
            pickup_banner_timer = 1.8f;
        } else {
            emit_sfx(SfxKind::PlayerNibble, curr_cam_pos, {}, 0.90f, 1.0f, true);
        }
        if (crumb_meter <= 0.0f) {
            start_eaten_sequence(attacker_id);
        }
    };

    auto spawn_proj = [&](ProjectileKind pk, const Vec3& p, const Vec3& v, f32 rad, f32 pow, i32 owner, bool ally) {
        if (projectiles.size() >= 64u) return;
        CastKind ok = (owner >= 0 && static_cast<std::size_t>(owner) < targets.size())
                          ? targets[static_cast<std::size_t>(owner)].kind
                          : CastKind::CandyCane;
        projectiles.push_back({pk, p, v, rad, pow, 3.6f, owner, ok, ally});
    };

    const bool is_6dof_lvl = (level.mode == LevelMode::Flight6DoF);
    const f32 diff_aggro = (cfg.difficulty == DifficultyLevel::CozyCocoa) ? 0.86f
                         : (cfg.difficulty == DifficultyLevel::BlizzardBlitz) ? 1.46f
                         : (cfg.difficulty == DifficultyLevel::SantasOven) ? 1.70f : 1.22f;

    // Classic Doom P_NoiseAlert: loud weapons wake room guards in the same wing (<= 1 interior wall); Flute [1] is QUIET!
    auto alert_nearby_guards = [&](const Vec3& noise_pos, f32 noise_radius) {
        for (auto& g : targets) {
            if (g.is_ally || g.alerted || g.patrol_amp <= 0.01f) continue;
            Vec3 dp = g.pos - noise_pos;
            if (length(dp) > noise_radius) continue;
            if (std::fabs(dp.y) > (is_6dof_lvl ? 28.0f : 4.2f)) continue;
            if (count_wall_blocks(noise_pos + Vec3{0.0f, 0.75f, 0.0f}, g.pos + Vec3{0.0f, 0.75f, 0.0f}, active_colliders) <= 1u) {
                g.alerted        = true;
                g.ai_state       = EnemyAiState::Chase;
                g.los_lost_timer = 0.0f;
            }
        }
    };

    // 0. Room-Guard Ambush Sight Check + Anti-Horde Attack-Token Squad Cap (ONLY alerted enemies engage!)
    // Enemies start tucked inside rooms/behind blind bends in RoomGuard state -> ZERO instant spawn rushes!
    const u32 max_squad_attackers = (cfg.difficulty == DifficultyLevel::CozyCocoa) ? 3u
                                  : (cfg.difficulty == DifficultyLevel::FestiveBaker) ? 5u
                                  : (cfg.difficulty == DifficultyLevel::BlizzardBlitz) ? 7u : 10u;
    f32 squad_d[10];
    i32 squad_i[10];
    for (u32 s = 0; s < 10u; ++s) { squad_d[s] = 1e9f; squad_i[s] = -1; }
    if (sim_time > 0.55f && pinata_phase == PinataPhase::Idle) {
        const bool player_sprinting = !is_6dof_lvl && (length(Vec3{fps.vel.x, 0.0f, fps.vel.z}) > 8.5f);
        const f32 sight_scale = clamp_val(0.84f + 0.14f * diff_aggro, 0.92f, 1.12f);
        for (std::size_t idx = 0; idx < targets.size(); ++idx) {
            auto& cand = targets[idx];
            if (cand.is_ally || cand.patrol_amp <= 0.01f || is_boss_cast(cand.kind)) continue;
            Vec3 dp = player_pos - cand.pos;
            f32 dist_c = length(dp);
            f32 base_sight = is_6dof_lvl ? (cand.alerted ? 56.0f : 42.0f) : (cand.alerted ? 44.0f : 34.0f);
            f32 sight_r = base_sight * sight_scale;
            f32 dy_lim  = is_6dof_lvl ? 36.0f : 11.5f;  // Lets 2nd-story/rooftop snipers & vertical-shaft birds engage!
            bool has_los = (dist_c < sight_r) && (std::fabs(dp.y) < dy_lim) &&
                           enemy_has_los(cand.pos + Vec3{0, 0.75f, 0}, player_aim_pos, active_colliders);
            bool heard_sprint = player_sprinting && (dist_c < 18.0f) && (std::fabs(dp.y) < 6.5f);
            if (!cand.alerted) {
                if (has_los || heard_sprint) {
                    cand.alerted         = true;
                    cand.ai_state        = EnemyAiState::Chase;
                    cand.los_lost_timer  = 0.0f;
                    cand.attack_cooldown = min_val(cand.attack_cooldown, 0.50f / diff_aggro);
                    ambush_spike_timer   = max_val(ambush_spike_timer, 1.35f);
                } else {
                    continue;  // Remains peacefully hidden in RoomGuard ambush!
                }
            }
            if (!has_los) {
                cand.los_lost_timer += kSimDt;
                if (cand.los_lost_timer > 13.0f && dist_c > 38.0f) {
                    cand.alerted  = false;
                    cand.ai_state = EnemyAiState::RoomGuard;
                    continue;
                }
                if (cand.los_lost_timer > 7.0f || dist_c > 38.0f) {
                    continue;
                }
                // Alerted guard actively pursues around blind bends for 7.0s so sprinting gets chased!
            } else {
                cand.los_lost_timer = 0.0f;
            }
            u32 worst = 0;
            for (u32 s = 1; s < max_squad_attackers; ++s) if (squad_d[s] > squad_d[worst]) worst = s;
            if (dist_c < squad_d[worst]) {
                squad_d[worst] = dist_c;
                squad_i[worst] = static_cast<i32>(idx);
            }
        }
    }

    // 1. DISTINCT PER-ENEMY GAMEPLAY AI + CHEERING ALLY COMPANIONS!
    for (std::size_t i = 0; i < targets.size(); ++i) {
        auto& t = targets[i];
        t.hit_flash       = max_val(0.0f, t.hit_flash - kSimDt * 4.5f);
        t.state_timer     = max_val(0.0f, t.state_timer - kSimDt);
        t.attack_cooldown = max_val(0.0f, t.attack_cooldown - kSimDt);
        t.boss_flinch_cd  = max_val(0.0f, t.boss_flinch_cd - kSimDt);
        if (t.infight_timer > 0.0f) {
            t.infight_timer = max_val(0.0f, t.infight_timer - kSimDt);
            if (t.infight_timer <= 0.0f) t.infight_target = -1;
        }
        if (t.infight_target >= 0) {
            std::size_t ri = static_cast<std::size_t>(t.infight_target);
            if (ri >= targets.size() || ri == i || targets[ri].is_ally) {
                t.infight_target = -1;
                t.infight_timer  = 0.0f;
            }
        }

        if (t.is_ally) {
            t.laugh_phase += kSimDt * 8.0f;
            // Befriended allies follow gently & celebrate without firing projectiles.
            if (t.patrol_amp > 0.01f && !is_boss_cast(t.kind)) {
                Vec3 to_p = player_pos - t.pos;
                if (!is_6dof_lvl) to_p.y = 0.0f;
                f32 dp = length(to_p);
                if (dp > 8.5f && dp < 38.0f) {
                    Vec3 step_v = (to_p * (1.0f / dp)) * (5.2f * kSimDt);
                    move_enemy_solid(t.pos, t.radius, step_v, active_colliders, is_6dof_lvl);
                }
            } else if (t.kind == CastKind::Pterodactyl) {
                f32 a = sim_time * 0.75f;
                t.pos = {std::cos(a) * 18.0f, 12.5f + std::sin(sim_time * 2.0f) * 1.6f, std::sin(a) * 18.0f};
            }
            continue;
        }

        // M10.1 WHOLE-WORLD PINATA PARTY: EVERY ENEMY IN THE LEVEL DANCES AROUND THE PINATA AT WORLD CENTER!
        if (pinata_phase == PinataPhase::Party || pinata_phase == PinataPhase::Loot) {
            bool flyer = is_6dof_lvl || t.kind == CastKind::Pterodactyl || t.kind == CastKind::NastyBird ||
                         t.kind == CastKind::NutcrackerMech || t.kind == CastKind::FrostOwlQueen;
            t.ai_state     = EnemyAiState::Patrol;
            t.laugh_phase += kSimDt * 11.0f;
            Vec3 fiesta_c  = pinata_anchor_pos;
            const u32 ring_id   = static_cast<u32>(i % 4u);
            const f32 base_ring = (pinata_phase == PinataPhase::Loot) ? 14.5f : 5.8f;
            const f32 ring_r    = is_boss_cast(t.kind) ? (base_ring + 3.2f) : (base_ring + static_cast<f32>(ring_id) * 3.6f);
            const f32 dir_sign  = ((ring_id & 1u) == 0u) ? 1.0f : -1.0f;
            const f32 orbit_ang = static_cast<f32>(i) * 1.17f + sim_time * (0.95f + 0.14f * static_cast<f32>(ring_id)) * dir_sign;
            f32 goal_y = flyer ? (pinata_pos.y + std::sin(sim_time * 2.6f + static_cast<f32>(i)) * 3.2f) : 0.65f;
            Vec3 goal{fiesta_c.x + std::cos(orbit_ang) * ring_r, goal_y, fiesta_c.z + std::sin(orbit_ang) * ring_r};
            Vec3 step_d = goal - t.pos;
            if (!flyer) step_d.y = 0.0f;
            f32 sd = length(step_d);
            if (sd > 0.25f) {
                f32 spd = (sd > 20.0f) ? 26.0f : (flyer ? 13.5f : 10.5f);
                Vec3 mv = step_d * (min_val(sd, spd * kSimDt) / sd);
                if (flyer || sd > 20.0f) t.pos += mv;
                else move_enemy_solid(t.pos, t.radius, mv, active_colliders, false);
                if (!flyer) t.pos.y = 0.65f;
            }
            // Inner-ring dancers periodically cheer & whack the Pinata (leaving >= 15 HP so YOU get the big final smash!)
            if (pinata_phase == PinataPhase::Party && ring_id == 0u && pinata_drop_t > 0.65f &&
                pinata_crowd_hit_cd <= 0.0f && pinata_hp > 18.0f) {
                Vec3 d_now = pinata_pos - t.pos;
                if (!flyer) d_now.y = 0.0f;
                if (length(d_now) <= (ring_r + 3.0f)) {
                    pinata_crowd_hit_cd = 0.95f;
                    whack_pinata(min_val(4.5f, pinata_hp - 15.0f), t.pos, false);
                }
            }
            continue;
        } else if (pinata_phase == PinataPhase::Recover) {
            // Returning to original posts during the 5s invincibility window -> zero hostility!
            t.ai_state     = EnemyAiState::RoomGuard;
            t.laugh_phase += kSimDt * 3.0f;
            continue;
        }

        // Keep stationary targets pinned for deterministic aiming tests (patrol_amp == 0.0f) or initial 0.7s spawn grace.
        if (t.patrol_amp <= 0.01f) continue;

        // Classic Doom Monster Infighting: when feuding with a rival species, lock onto THEM instead of the player!
        const bool is_infighting = (t.infight_target >= 0);
        const Vec3 ai_target_pos = is_infighting ? targets[static_cast<std::size_t>(t.infight_target)].pos : player_pos;
        const Vec3 ai_aim_pos    = is_infighting ? (targets[static_cast<std::size_t>(t.infight_target)].pos + Vec3{0.0f, 0.65f, 0.0f}) : player_aim_pos;

        Vec3 to_p = ai_target_pos - t.pos;
        Vec3 flat_to_p{to_p.x, 0.0f, to_p.z};
        f32 dist_p = length(to_p);
        f32 flat_d = length(flat_to_p);
        Vec3 dir_p = (dist_p > 0.05f) ? (to_p * (1.0f / dist_p)) : Vec3{0, 0, 1};
        Vec3 fdir  = (flat_d > 0.05f) ? (flat_to_p * (1.0f / flat_d)) : Vec3{0, 0, 1};
        Vec3 fside{-fdir.z, 0.0f, fdir.x};

        // BOSS 1: L2 GIANT PTERODACTYL (Sweeping elliptical flight over the Central Crystal Roost!)
        if (t.kind == CastKind::Pterodactyl) {
            f32 a = sim_time * 0.65f;
            Vec3 orbit{std::cos(a) * 20.0f, 10.5f + std::sin(sim_time * 1.4f) * 3.0f, std::sin(a) * 18.0f};
            t.pos = lerp(t.pos, orbit, min_val(1.0f, kSimDt * 2.2f));
            if (dist_p < 52.0f && sim_time > 1.2f) {
                if (t.ai_state == EnemyAiState::Windup) {
                    if (t.state_timer <= 0.0f) {
                        for (int k = -2; k <= 2; ++k) {
                            f32 ang = static_cast<f32>(k) * 0.16f;
                            Vec3 v = normalize_or(dir_p + fside * std::sin(ang), dir_p) * (17.0f * diff_aggro);
                            spawn_proj(ProjectileKind::IceDart, t.pos + dir_p * 2.2f, v, 0.42f, 10.0f, static_cast<i32>(i), false);
                        }
                        t.ai_state        = EnemyAiState::Patrol;
                        t.attack_cooldown = 2.8f / diff_aggro;
                    }
                } else if (t.attack_cooldown <= 0.0f && enemy_has_los(t.pos, player_aim_pos, active_colliders)) {
                    t.ai_state    = EnemyAiState::Windup;
                    t.state_timer = 0.55f;
                }
            }
            continue;
        }

        // BOSS 1B: L5 CLOCKWORK NUTCRACKER MECH MID-BOSS (Hovering 6DoF Toy-Soldier Sentinel!)
        if (t.kind == CastKind::NutcrackerMech) {
            f32 a = sim_time * 0.85f;
            Vec3 orbit = t.base_pos + Vec3{std::cos(a) * 9.5f, std::sin(sim_time * 1.6f) * 4.5f, std::sin(a) * 8.5f};
            t.pos = lerp(t.pos, orbit, min_val(1.0f, kSimDt * 2.4f));
            if (dist_p < 58.0f && sim_time > 1.2f) {
                if (t.ai_state == EnemyAiState::Windup) {
                    if (t.state_timer <= 0.0f) {
                        // 4-way spinning Peppermint Waves + Twin aimed Candy-Cannon Gift Bombs!
                        for (int k = -1; k <= 1; k += 2) {
                            Vec3 v = normalize_or(dir_p + fside * (static_cast<f32>(k) * 0.14f), dir_p) * (20.0f * diff_aggro);
                            spawn_proj(ProjectileKind::GiftBomb, t.pos + fside * (static_cast<f32>(k) * 1.25f), v, 0.45f, 12.0f, static_cast<i32>(i), false);
                        }
                        for (int k = 0; k < 4; ++k) {
                            f32 ang = static_cast<f32>(k) * (kPi * 0.5f) + sim_time;
                            Vec3 v{std::cos(ang) * 16.0f * diff_aggro, std::sin(ang * 2.0f) * 3.0f, std::sin(ang) * 16.0f * diff_aggro};
                            spawn_proj(ProjectileKind::PeppermintWave, t.pos, v, 0.46f, 10.0f, static_cast<i32>(i), false);
                        }
                        t.ai_state        = EnemyAiState::Patrol;
                        t.attack_cooldown = 2.4f / diff_aggro;
                    }
                } else if (t.attack_cooldown <= 0.0f && enemy_has_los(t.pos, player_aim_pos, active_colliders)) {
                    t.ai_state    = EnemyAiState::Windup;
                    t.state_timer = 0.50f;
                }
            }
            continue;
        }

        // BOSS 1C: L8 QUEEN FROST-OWL MID-BOSS (Sweeping 6DoF Crystalline Aviary Sovereign!)
        if (t.kind == CastKind::FrostOwlQueen) {
            f32 a = sim_time * 0.92f;
            Vec3 orbit = t.base_pos + Vec3{std::sin(a) * 12.0f, std::cos(a * 1.5f) * 5.8f, std::cos(a) * 9.0f};
            t.pos = lerp(t.pos, orbit, min_val(1.0f, kSimDt * 2.5f));
            if (dist_p < 64.0f && sim_time > 1.2f) {
                if (t.ai_state == EnemyAiState::Windup) {
                    if (t.state_timer <= 0.0f) {
                        // 5-fan Crystalline Ice-Dart Volley + Central Glacial SnowBoulder!
                        for (int k = -2; k <= 2; ++k) {
                            Vec3 v = normalize_or(dir_p + fside * (static_cast<f32>(k) * 0.14f) + Vec3{0.0f, (k & 1) ? 0.08f : -0.05f, 0.0f}, dir_p) * (22.0f * diff_aggro);
                            spawn_proj(ProjectileKind::IceDart, t.pos + dir_p * 1.8f, v, 0.42f, 11.0f, static_cast<i32>(i), false);
                        }
                        spawn_proj(ProjectileKind::SnowBoulder, t.pos + dir_p * 2.2f, dir_p * (17.5f * diff_aggro), 0.56f, 15.0f, static_cast<i32>(i), false);
                        t.ai_state        = EnemyAiState::Patrol;
                        t.attack_cooldown = 2.2f / diff_aggro;
                    }
                } else if (t.attack_cooldown <= 0.0f && enemy_has_los(t.pos, player_aim_pos, active_colliders)) {
                    t.ai_state    = EnemyAiState::Windup;
                    t.state_timer = 0.48f;
                }
            }
            continue;
        }

        // BOSS 2: L10 3-PHASE SANTA CLAUS FINAL BOSS!
        if (t.kind == CastKind::SantaBoss) {
            if (t.boss_phase >= 3u) {
                // Phase 3: Soars along the Golden Sleigh Rafter Ring raining Candy-Cane Meteors!
                f32 a = sim_time * 0.72f;
                Vec3 sleigh_target{std::cos(a) * 22.0f, 8.8f + std::sin(sim_time * 2.2f) * 1.2f, std::sin(a) * 22.0f};
                t.pos = lerp(t.pos, sleigh_target, min_val(1.0f, kSimDt * 2.4f));
            } else if (dist_p < 56.0f && sim_time > 1.0f) {
                f32 strafe_s = (t.boss_phase == 2u) ? 5.8f : 3.6f;
                Vec3 move = fside * (std::sin(sim_time * 1.4f) * strafe_s);
                if (flat_d > 18.0f) move += fdir * 3.8f;
                else if (flat_d < 10.0f) move -= fdir * 2.5f;
                move_enemy_solid(t.pos, t.radius, move * kSimDt, active_colliders, false);
            }
            if (dist_p < 56.0f && sim_time > 1.2f) {
                if (t.ai_state == EnemyAiState::Windup) {
                    if (t.state_timer <= 0.0f) {
                        if (t.boss_phase == 1u) {
                            // Phase 1: 3-spread Bouncing Gift Bombs!
                            for (int k = -1; k <= 1; ++k) {
                                Vec3 v = normalize_or(fdir + fside * (static_cast<f32>(k) * 0.24f), fdir) * (15.5f * diff_aggro);
                                spawn_proj(ProjectileKind::GiftBomb, t.pos + Vec3{0.0f, 1.4f, 0.0f}, v, 0.46f, 13.0f, static_cast<i32>(i), false);
                            }
                            t.attack_cooldown = 2.4f / diff_aggro;
                        } else if (t.boss_phase == 2u) {
                            // Phase 2: 8-way 360-deg JUMPABLE Peppermint Shockwave Ring at ankle height!
                            for (int k = 0; k < 8; ++k) {
                                f32 ang = static_cast<f32>(k) * (kTwoPi / 8.0f) + sim_time;
                                Vec3 v{std::cos(ang) * 14.0f * diff_aggro, 0.0f, std::sin(ang) * 14.0f * diff_aggro};
                                spawn_proj(ProjectileKind::PeppermintWave, {t.pos.x, 0.45f, t.pos.z}, v, 0.48f, 12.0f, static_cast<i32>(i), false);
                            }
                            t.attack_cooldown = 2.1f / diff_aggro;
                        } else {
                            // Phase 3: Golden Sleigh aimed Candy-Cane Meteor burst!
                            for (int k = -1; k <= 1; ++k) {
                                Vec3 v = normalize_or(dir_p + fside * (static_cast<f32>(k) * 0.14f), dir_p) * (20.0f * diff_aggro);
                                spawn_proj(ProjectileKind::GiftBomb, t.pos - Vec3{0.0f, 0.6f, 0.0f}, v, 0.46f, 14.0f, static_cast<i32>(i), false);
                            }
                            t.attack_cooldown = 1.9f / diff_aggro;
                        }
                        t.ai_state = EnemyAiState::Chase;
                    }
                } else if (t.attack_cooldown <= 0.0f && enemy_has_los(t.pos + Vec3{0, 1.5f, 0}, player_aim_pos, active_colliders)) {
                    t.ai_state    = EnemyAiState::Windup;
                    t.state_timer = 0.50f;
                }
            }
            continue;
        }

        // REGULAR CAST AI: Hidden RoomGuard Ambush -> Wakes on LOS or Loud Weapons (P_NoiseAlert)!
        if (!t.alerted) {
            t.ai_state = EnemyAiState::RoomGuard;
            // Subtle in-room sentinel sway (max 0.85m) so guards stay hidden inside their room/alcove!
            f32 phase = sim_time * t.patrol_speed * 0.55f + static_cast<f32>(i) * 1.1f;
            f32 r_amp = min_val(t.patrol_amp, 0.85f);
            Vec3 desired = t.base_pos + t.patrol_axis * (std::sin(phase) * r_amp);
            Vec3 step_v  = desired - t.pos;
            f32 slen = length(step_v);
            if (slen > 0.02f) {
                move_enemy_solid(t.pos, t.radius, step_v * (min_val(slen, 2.2f * kSimDt) / slen), active_colliders, is_6dof_lvl);
            }
            // Even an unalerted guard reacts if the player literally bumps right into them!
            if (length(player_pos - t.pos) < (t.radius + 1.4f)) {
                t.alerted = true;
                ambush_spike_timer = max_val(ambush_spike_timer, 1.35f);
            } else {
                continue;
            }
        }

        bool in_squad = is_infighting;
        for (u32 s = 0; !in_squad && s < max_squad_attackers; ++s) {
            if (squad_i[s] == static_cast<i32>(i)) { in_squad = true; break; }
        }
        bool sees_player = in_squad ||
                           ((sim_time > 0.55f) && (dist_p < 8.5f) &&
                            (std::fabs(to_p.y) < (is_6dof_lvl ? 36.0f : 5.5f)) &&
                            enemy_has_los(t.pos + Vec3{0, 0.75f, 0}, ai_aim_pos, active_colliders));
        const f32 windup_inv = 1.0f / clamp_val(diff_aggro, 0.85f, 1.50f);
        const f32 move_s     = clamp_val(diff_aggro, 0.90f, 1.40f);

        if (t.ai_state == EnemyAiState::Stunned) {
            if (t.state_timer <= 0.0f) t.ai_state = EnemyAiState::Patrol;
        } else if (t.ai_state == EnemyAiState::Windup) {
            if (t.state_timer <= 0.0f) {
                if (t.kind == CastKind::GigglyElf) {
                    Vec3 aim = normalize_or(ai_aim_pos - (t.pos + Vec3{0, 0.65f, 0}), fdir);
                    spawn_proj(ProjectileKind::Snowball, t.pos + Vec3{0, 0.65f, 0} + fdir * 0.5f, aim * (19.0f * diff_aggro), 0.30f, 9.0f, static_cast<i32>(i), false);
                    t.ai_state        = EnemyAiState::Chase;
                    t.attack_cooldown = 1.85f / diff_aggro;
                } else if (t.kind == CastKind::PolarBear) {
                    for (int k = -1; k <= 1; ++k) {
                        Vec3 v = normalize_or(fdir + fside * (static_cast<f32>(k) * 0.25f), fdir) * (15.0f * diff_aggro);
                        spawn_proj(ProjectileKind::SnowBoulder, t.pos + Vec3{0, 0.85f, 0} + fdir * 0.9f, v, 0.55f, 14.0f, static_cast<i32>(i), false);
                    }
                    t.ai_state        = EnemyAiState::Chase;
                    t.attack_cooldown = 2.25f / diff_aggro;
                } else if (t.kind == CastKind::Penguin || t.kind == CastKind::Reindeer) {
                    t.charge_dir  = fdir;
                    t.ai_state    = EnemyAiState::Charge;
                    t.state_timer = (t.kind == CastKind::Reindeer) ? 1.25f : 1.10f;
                } else if (t.kind == CastKind::NastyBird) {
                    spawn_proj(ProjectileKind::IceDart, t.pos + dir_p * 1.1f, dir_p * (25.0f * diff_aggro), 0.35f, 10.0f, static_cast<i32>(i), false);
                    t.charge_dir  = dir_p;
                    t.ai_state    = EnemyAiState::Charge;
                    t.state_timer = 0.95f;
                } else {
                    t.ai_state = EnemyAiState::Chase;
                }
            }
        } else if (t.ai_state == EnemyAiState::Charge) {
            f32 spd = (t.kind == CastKind::Reindeer) ? 16.5f : (t.kind == CastKind::NastyBird ? 18.5f : 13.8f);
            bool bonk = move_enemy_solid(t.pos, t.radius, t.charge_dir * (spd * diff_aggro * kSimDt), active_colliders, is_6dof_lvl);
            if (bonk) {
                t.ai_state        = EnemyAiState::Stunned;
                t.state_timer     = 0.85f;
                t.attack_cooldown = 1.55f;
            } else if (t.state_timer <= 0.0f) {
                t.ai_state        = EnemyAiState::Chase;
                t.attack_cooldown = 1.55f / diff_aggro;
            }
        } else if (sees_player) {
            t.ai_state = EnemyAiState::Chase;
            if (t.kind == CastKind::CandyCane) {
                // Fast bouncy zigzag hopper chasing you around maze corners!
                Vec3 zig = normalize_or(fdir + fside * (std::sin(sim_time * 4.8f + static_cast<f32>(i)) * 0.65f), fdir);
                move_enemy_solid(t.pos, t.radius, zig * (6.8f * move_s * kSimDt), active_colliders, false);
            } else if (t.kind == CastKind::GigglyElf) {
                // Nimble flanking strafer who pauses to toss Snowballs!
                f32 side_sign = (i % 2 == 0) ? 1.0f : -1.0f;
                Vec3 move = fside * (side_sign * 4.8f * std::cos(sim_time * 1.3f + static_cast<f32>(i)));
                if (flat_d > 16.0f) move += fdir * 5.0f;
                else if (flat_d < 8.5f) move -= fdir * 3.5f;
                move_enemy_solid(t.pos, t.radius, move * (move_s * kSimDt), active_colliders, false);
                if (t.attack_cooldown <= 0.0f && flat_d < 34.0f) {
                    t.ai_state = EnemyAiState::Windup; t.state_timer = 0.40f * windup_inv;
                }
            } else if (t.kind == CastKind::Penguin) {
                move_enemy_solid(t.pos, t.radius, fdir * (4.8f * move_s * kSimDt), active_colliders, false);
                if (t.attack_cooldown <= 0.0f && flat_d < 28.0f) {
                    t.ai_state = EnemyAiState::Windup; t.state_timer = 0.45f * windup_inv;
                }
            } else if (t.kind == CastKind::Reindeer) {
                move_enemy_solid(t.pos, t.radius, fdir * (5.8f * move_s * kSimDt), active_colliders, false);
                if (t.attack_cooldown <= 0.0f && flat_d < 34.0f) {
                    t.ai_state = EnemyAiState::Windup; t.state_timer = 0.52f * windup_inv;
                }
            } else if (t.kind == CastKind::PolarBear) {
                if (flat_d > 7.0f) move_enemy_solid(t.pos, t.radius, fdir * (4.4f * move_s * kSimDt), active_colliders, false);
                if (t.attack_cooldown <= 0.0f && flat_d < 32.0f) {
                    t.ai_state = EnemyAiState::Windup; t.state_timer = 0.52f * windup_inv;
                }
            } else if (t.kind == CastKind::NastyBird) {
                Vec3 orbit = normalize_or(cross(dir_p, {0, 1, 0}), {1, 0, 0}) * 7.8f + dir_p * (dist_p > 18.0f ? 6.8f : -3.0f);
                move_enemy_solid(t.pos, t.radius, orbit * (move_s * kSimDt), active_colliders, true);
                if (t.attack_cooldown <= 0.0f && dist_p < 50.0f) {
                    t.ai_state = EnemyAiState::Windup; t.state_timer = 0.46f * windup_inv;
                }
            }
        } else {
            // Calm wall-safe patrol when player is out of sight!
            t.ai_state = EnemyAiState::Patrol;
            f32 phase = sim_time * t.patrol_speed + static_cast<f32>(i) * 1.1f;
            Vec3 desired = t.base_pos + t.patrol_axis * (std::sin(phase) * t.patrol_amp);
            Vec3 step_v = desired - t.pos;
            f32 slen = length(step_v);
            if (slen > 0.02f) {
                f32 cap = min_val(slen, 4.5f * kSimDt);
                move_enemy_solid(t.pos, t.radius, step_v * (cap / slen), active_colliders, is_6dof_lvl);
            }
        }

        // Monster Infighting melee clash (charging Penguins / Reindeer / CandyCanes bonk their rival!)
        if (is_infighting && t.attack_cooldown <= 0.0f) {
            auto& rival = targets[static_cast<std::size_t>(t.infight_target)];
            if (!rival.is_ally && length(rival.pos - t.pos) < (t.radius + rival.radius + 0.65f)) {
                f32 mdmg = (t.ai_state == EnemyAiState::Charge) ? 28.0f : 14.0f;
                apply_joy(rival, mdmg, t.pos);
                if (!rival.is_ally && rival.kind != t.kind) {
                    rival.infight_target = static_cast<i32>(i);
                    rival.infight_timer  = 10.0f;
                    rival.alerted        = true;
                }
                t.attack_cooldown = 1.15f;
            }
        }

        // Direct contact nibble (blocked completely by Treat Jar Invincibility -> tickles foes into allies!)
        if (length(player_pos - t.pos) < (t.radius + 0.85f)) {
            if (invincible_timer > 0.0f && nibble_cooldown <= 0.0f) {
                nibble_cooldown = 0.55f;
                apply_joy(t, 30.0f, player_pos);
            } else {
                f32 dmg = (t.ai_state == EnemyAiState::Charge) ? 18.0f : 12.0f;
                hurt_player(static_cast<i32>(i), dmg);
            }
        }
    }

    // Periodic 3D Spherical Cast Voices (Giggly Elves, Polar Bear chest rumbles, Doppler Nasty Birds, Santa HO-HO-HO!)
    voice_chatter_cd = max_val(0.0f, voice_chatter_cd - kSimDt);
    if (voice_chatter_cd <= 0.0f && !targets.empty()) {
        i32 best_v = -1;
        f32 best_d = 38.0f;
        std::size_t off = static_cast<std::size_t>(tick_count % targets.size());
        for (std::size_t k = 0; k < targets.size(); ++k) {
            std::size_t idx = (off + k) % targets.size();
            const auto& cand = targets[idx];
            f32 d = length(cand.pos - player_pos);
            if (d < best_d && d > 1.5f) { best_d = d; best_v = static_cast<i32>(idx); break; }
        }
        if (best_v >= 0) {
            const auto& vc = targets[static_cast<std::size_t>(best_v)];
            SfxKind vk = SfxKind::VoiceGibberishChatter;
            switch (vc.kind) {
                case CastKind::GigglyElf:   vk = SfxKind::VoiceElfGiggle;        break;
                case CastKind::PolarBear:   vk = SfxKind::VoicePolarBearGrumble; break;
                case CastKind::SantaBoss:   vk = SfxKind::VoiceSantaHoHoHo;      break;
                case CastKind::NastyBird:   vk = SfxKind::VoiceBirdSwoop;        break;
                case CastKind::Pterodactyl: vk = SfxKind::VoicePterodactylWing;  break;
                default:                    vk = SfxKind::VoiceGibberishChatter; break;
            }
            emit_sfx(vk, vc.pos, vc.vel, vc.is_ally ? 0.55f : 0.88f, 0.92f + static_cast<f32>(tick_count % 5u) * 0.04f, false);
        }
        voice_chatter_cd = 1.9f + static_cast<f32>(tick_count % 4u) * 0.45f;
    }

    // Step 3D Surface Splat Decals (smoothly age & retire after 18s!)
    for (std::size_t di = 0; di < decals.size(); ) {
        decals[di].age += kSimDt;
        if (decals[di].age >= decals[di].max_age) {
            decals[di] = decals.back();
            decals.pop_back();
        } else {
            ++di;
        }
    }

    // Step 3D Confetti Grenade Burst Clouds!
    for (std::size_t ci = 0; ci < confetti_bursts.size(); ) {
        confetti_bursts[ci].age += kSimDt;
        if (confetti_bursts[ci].age >= confetti_bursts[ci].max_age) {
            confetti_bursts[ci] = confetti_bursts.back();
            confetti_bursts.pop_back();
        } else {
            ++ci;
        }
    }

    auto explode_confetti_grenade = [&](const Vec3& pos, f32 power, i32 direct_idx) {
        constexpr f32 kBlastR = 7.2f;
        alert_nearby_guards(pos, 38.0f);  // Loud confetti explosion alerts nearby wing guards!
        if (direct_idx >= 0 && static_cast<std::size_t>(direct_idx) < targets.size()) {
            apply_weapon_joy(targets[static_cast<std::size_t>(direct_idx)], WeaponSlot::ConfettiGrenadeLauncher, power, pos, 0.0f);
        }
        for (std::size_t ti = 0; ti < targets.size(); ++ti) {
            if (static_cast<i32>(ti) == direct_idx || targets[ti].is_ally) continue;
            f32 dist = length(targets[ti].pos - pos);
            if (dist <= kBlastR) {
                f32 fall = 1.0f - (dist / (kBlastR * 1.25f));
                apply_weapon_joy(targets[ti], WeaponSlot::ConfettiGrenadeLauncher, (power * 0.78f) * fall, pos, dist);
            }
        }
        if (party.role == PartyRole::Host) {
            for (u8 pi = 0; pi < kMaxPartyPlayers; ++pi) {
                if (pi == party.local_id || !party.players[pi].active || party.players[pi].state != PartyPlayerState::Competing) continue;
                f32 dist = length(party.players[pi].pos - pos);
                if (dist <= kBlastR) {
                    f32 fall = 1.0f - (dist / (kBlastR * 1.25f));
                    party.register_hit_on_player(party.local_id, pi, 85.0f * fall, pos);
                }
            }
        }
        if (confetti_bursts.size() < 10u) {
            confetti_bursts.push_back({pos, 0.0f, 0.72f, static_cast<u32>(tick_count * 73u + 17u)});
        }
        // Paint a vibrant Rainbow Confetti Splat Decal right onto the nearest floor/surface!
        spawn_decal(is_6dof_lvl ? pos : Vec3{pos.x, max_val(0.0f, pos.y - 0.35f), pos.z}, {0.0f, 1.0f, 0.0f}, 1.55f, 2u);
        // Confetti Grenade AoE also triggers Pinata Star Switches & whacks the lowered Glittering Pinata!
        for (std::size_t si = 0; si < level.special_props.size() && si < special_cooldown.size(); ++si) {
            const auto& sp = level.special_props[si];
            if (sp.kind == SpecialPropKind::PinataStarSwitch && pinata_phase == PinataPhase::Idle && !pinata_used_in_level && special_cooldown[si] <= 0.0f) {
                if (length(sp.pos + Vec3{0.0f, 1.3f, 0.0f} - pos) <= kBlastR + 2.5f) {
                    special_cooldown[si] = 999.0f;
                    start_pinata_party(sp.pos, sp.disco_anchor_y);
                    break;
                }
            }
        }
        if (pinata_phase == PinataPhase::Party && pinata_drop_t > 0.15f && length(pinata_pos - pos) <= kBlastR + 3.0f) {
            whack_pinata(55.0f, pos, true);
        }
        // Confetti Grenade AoE shatters nearby Duke-3D Crackable Secret Walls immediately!
        for (std::size_t cw = 0; world_collapse_t() < 0.10f && cw < level.crack_walls.size() && cw < crack_broken.size(); ++cw) {
            if (crack_broken[cw]) continue;
            Vec3 wc = (level.crack_walls[cw].box.min + level.crack_walls[cw].box.max) * 0.5f;
            if (length(wc - pos) <= kBlastR + 2.2f) {
                damage_crack_wall(cw, 150.0f, pos);
            }
        }
        // Confetti Grenade AoE detonates nearby Holiday Firecracker Barrels & Armored Seismic TNT Kegs!
        for (std::size_t bi = 0; bi < barrels.size(); ++bi) {
            if (barrels[bi].exploded) continue;
            Vec3 bc = barrels[bi].pos + Vec3{0.0f, is_6dof_lvl ? 0.0f : 0.72f, 0.0f};
            if (length(bc - pos) <= kBlastR + 2.0f) {
                damage_barrel(bi, 160.0f, WeaponSlot::ConfettiGrenadeLauncher, pos);
            }
        }
        // Classic Quake / Doom Confetti Rocket-Jumping! Blast at your feet to soar onto rooftops & sniper perches!
        {
            f32 pd = length(player_pos - pos);
            if (!is_6dof_lvl && pd < 6.8f) {
                f32 fall = clamp_val(1.0f - pd / 6.8f, 0.15f, 1.0f);
                Vec3 away = player_pos - pos;
                f32 hlen = std::sqrt(away.x * away.x + away.z * away.z);
                Vec3 hdir = (hlen > 0.08f) ? Vec3{away.x / hlen, 0.0f, away.z / hlen} : Vec3{0.0f, 0.0f, 0.0f};
                f32 boost_y = (11.8f + (fps.grounded ? 2.6f : 4.2f)) * fall;
                fps.vel.x += hdir.x * (9.5f * fall);
                fps.vel.z += hdir.z * (9.5f * fall);
                fps.vel.y  = max_val(fps.vel.y + boost_y * 0.45f, boost_y);
                fps.grounded = false;
                if (boost_y >= 8.0f && rjump_banner_cd <= 0.0f) {
                    rjump_banner_cd = 3.5f;
                    speed_warp      = max_val(speed_warp, 0.60f);
                    add_score(100u, "CONFETTI ROCKET JUMP!");
                    std::snprintf(pickup_banner, sizeof(pickup_banner), "CONFETTI ROCKET JUMP! (+100)");
                    pickup_banner_timer = 2.0f;
                }
            } else if (is_6dof_lvl && pd < 8.5f) {
                f32 fall = clamp_val(1.0f - pd / 8.5f, 0.15f, 1.0f);
                dof6.vel += normalize_or(player_pos - pos, {0.0f, 1.0f, 0.0f}) * (14.5f * fall);
            }
        }
        add_rumble(0.85f, 0.72f);
        blast_kick = max_val(blast_kick, 0.88f);
        bubble_pop_events += 2u;  // Crisp celebratory double-POP SFX on confetti blast!
        emit_sfx(SfxKind::WeaponConfettiGrenadeBoom, pos, {}, 1.25f, 1.0f, false);
    };

    // 2. STEP DODGEABLE 3D PROJECTILES & BOUNCING PLAYER CONFETTI GRENADES!
    for (std::size_t pi = 0; pi < projectiles.size(); ) {
        auto& pr = projectiles[pi];
        pr.ttl -= kSimDt;
        if (pr.kind == ProjectileKind::ConfettiGrenade && !is_6dof_lvl) {
            pr.vel.y -= 18.5f * kSimDt;  // Classic Doom/Quake parabolic grenade gravity arc!
        }
        pr.pos += pr.vel * kSimDt;
        bool remove = (pr.ttl <= 0.0f) ||
                      (!pr.from_ally && pr.owner_id >= 0 &&
                       static_cast<std::size_t>(pr.owner_id) < targets.size() &&
                       targets[static_cast<std::size_t>(pr.owner_id)].is_ally);
        i32 grenade_hit = -1;

        if (!remove) {
            for (const auto& box : active_colliders) {
                Vec3 n{};
                if (push_sphere_out_of_aabb(pr.pos, pr.radius, box, n)) {
                    if (pr.kind == ProjectileKind::ConfettiGrenade) {
                        pr.vel = (pr.vel - n * (1.62f * dot(pr.vel, n))) * 0.86f;  // Crisp wall/floor bounce!
                        emit_sfx(SfxKind::WeaponConfettiGrenadeBounce, pr.pos, pr.vel, 0.78f, 1.0f, false);
                    } else if (pr.kind == ProjectileKind::GiftBomb && pr.ttl > 1.2f) {
                        pr.vel = pr.vel - n * (2.0f * dot(pr.vel, n));
                    } else {
                        if (pr.kind == ProjectileKind::Snowball || pr.kind == ProjectileKind::SnowBoulder || pr.kind == ProjectileKind::IceDart) {
                            spawn_decal(pr.pos, n, pr.kind == ProjectileKind::SnowBoulder ? 0.92f : 0.52f, 4u);
                        }
                        remove = true;
                    }
                    break;
                }
            }
        }
        if (!remove && pr.from_ally) {
            if (pr.kind == ProjectileKind::ConfettiGrenade && pinata_phase == PinataPhase::Party &&
                pinata_drop_t > 0.35f && length(pr.pos - pinata_pos) <= (2.45f + pr.radius)) {
                remove = true;
            }
            for (std::size_t ti = 0; !remove && ti < targets.size(); ++ti) {
                auto& t = targets[ti];
                if (t.is_ally) continue;
                f32 hit_pad = (pr.kind == ProjectileKind::ConfettiGrenade) ? 0.65f : 0.35f;
                if (length(pr.pos - t.pos) <= (t.radius + pr.radius + hit_pad)) {
                    if (pr.kind == ProjectileKind::ConfettiGrenade) {
                        grenade_hit = static_cast<i32>(ti);
                    } else {
                        apply_joy(t, pr.power, pr.pos);
                    }
                    remove = true;
                    break;
                }
            }
            for (std::size_t bi = 0; !remove && bi < barrels.size(); ++bi) {
                if (barrels[bi].exploded) continue;
                Vec3 bc = barrels[bi].pos + Vec3{0.0f, is_6dof_lvl ? 0.0f : (barrels[bi].is_seismic ? 0.80f : 0.64f), 0.0f};
                f32 br  = barrels[bi].is_seismic ? 0.96f : 0.78f;
                if (length(pr.pos - bc) <= (br + pr.radius + 0.25f)) {
                    if (pr.kind != ProjectileKind::ConfettiGrenade) {
                        damage_barrel(bi, pr.power, WeaponSlot::ChristmasFlute, pr.pos);
                    }
                    remove = true;
                    break;
                }
            }
        } else if (!remove) {
            Vec3 hit_ref = (pr.kind == ProjectileKind::PeppermintWave) ? player_pos : player_aim_pos;
            f32 hit_r = (!is_6dof_lvl && fps.crouch_t > 0.5f && pr.kind != ProjectileKind::PeppermintWave) ? 0.56f : 0.72f;
            if (length(pr.pos - hit_ref) <= (pr.radius + hit_r)) {
                hurt_player(pr.owner_id, pr.power);
                remove = true;
            }
            // Classic Doom Monster Infighting: stray enemy projectiles hitting a DIFFERENT species spark instant rivalries!
            if (!remove && pinata_phase == PinataPhase::Idle) {
                for (std::size_t tj = 0; tj < targets.size(); ++tj) {
                    if (static_cast<i32>(tj) == pr.owner_id || targets[tj].is_ally) continue;
                    if (length(pr.pos - targets[tj].pos) <= (targets[tj].radius + pr.radius + 0.22f)) {
                        remove = true;
                        if (targets[tj].kind != pr.owner_kind) {
                            apply_joy(targets[tj], pr.power * 0.85f, pr.pos);
                            if (!targets[tj].is_ally && pr.owner_id >= 0 &&
                                static_cast<std::size_t>(pr.owner_id) < targets.size() &&
                                !targets[static_cast<std::size_t>(pr.owner_id)].is_ally) {
                                if (targets[tj].infight_target != pr.owner_id) {
                                    ++infights_triggered;
                                    if (infight_banner_cd <= 0.0f) {
                                        infight_banner_cd   = 8.0f;
                                        pickup_banner_timer = 2.4f;
                                        std::snprintf(pickup_banner, sizeof(pickup_banner), "MONSTER INFIGHTING! GRUMPY RIVALRY!");
                                    }
                                }
                                targets[tj].infight_target = pr.owner_id;
                                targets[tj].infight_timer  = 10.0f;
                                targets[tj].alerted        = true;
                            }
                        }
                        break;
                    }
                }
            }
        }
        if (remove) {
            if (pr.kind == ProjectileKind::ConfettiGrenade) {
                explode_confetti_grenade(pr.pos, pr.power, grenade_hit);
            }
            projectiles[pi] = projectiles.back();
            projectiles.pop_back();
        } else {
            ++pi;
        }
    }

    // Fire active Friendship Arsenal weapon (progressive unlocks + dramatically scaled 5-tier damage curve!)
    if (in.fire_pulse && fire_cooldown <= 0.0f) {
        if (!has_weapon(active_weapon) ||
            (active_weapon == WeaponSlot::CandyThrower            && ammo_candy    <= 0) ||
            (active_weapon == WeaponSlot::PartyPopper             && ammo_confetti <= 0) ||
            (active_weapon == WeaponSlot::ConfettiGrenadeLauncher && ammo_grenade  <= 0) ||
            (active_weapon == WeaponSlot::WhippedCreamLauncher    && ammo_cream    <= 0)) {
            if (active_weapon != WeaponSlot::ChristmasFlute) {
                emit_sfx(SfxKind::WeaponEmptyClick, curr_cam_pos, {}, 0.90f, 1.0f, true);
            }
            active_weapon = WeaponSlot::ChristmasFlute;
        }

        Vec3 dir    = curr_cam_rot.forward();
        Vec3 muzzle = (curr_tp_t > 0.18f)
                          ? (level.mode == LevelMode::OnFootFPS
                                 ? (curr_body_pos + Vec3{0.0f, 1.05f - fps.crouch_t * 0.36f, 0.0f} + curr_cam_rot.right() * 0.38f + dir * 0.85f)
                                 : (curr_body_pos + curr_cam_rot.up() * 0.95f + curr_cam_rot.right() * 0.30f + dir * 0.95f))
                          : (curr_cam_pos + curr_cam_rot.right() * 0.30f - curr_cam_rot.up() * 0.21f + dir * 0.85f);

        if (active_weapon == WeaponSlot::ConfettiGrenadeLauncher) {
            // SLOT 4: Arcing, Physically Bouncing 3D Confetti Grenade Launcher (185 Direct / 145 AoE Joy = 10.3x Flute!)
            --ammo_grenade;
            fire_cooldown = (rapid_fire_timer > 0.0f) ? 0.27f : 0.56f;
            weapon_recoil = 1.0f;
            ProjectileEntity gr{};
            gr.kind      = ProjectileKind::ConfettiGrenade;
            gr.pos       = muzzle + dir * 0.35f;
            gr.vel       = is_6dof_lvl ? (dir * 42.0f) : (dir * 24.0f + Vec3{0.0f, 5.8f, 0.0f});
            gr.radius    = 0.34f;
            gr.power     = cocoa_boost ? 370.0f : 185.0f;
            gr.ttl       = 1.65f;
            gr.owner_id  = -1;
            gr.from_ally = true;
            if (projectiles.size() < 48u) projectiles.push_back(gr);
            alert_nearby_guards(player_pos, 34.0f);  // Loud mortar thoomp!
            add_rumble(0.45f, 0.30f);
            emit_sfx(SfxKind::WeaponConfettiGrenadeLaunch, muzzle, dir * 18.0f, 1.05f, 1.0f, true);
            last_pulse.start      = muzzle;
            last_pulse.end        = muzzle + dir * 2.2f;
            last_pulse.weapon     = active_weapon;
            last_pulse.ttl        = 0.16f;
            last_pulse.max_ttl    = 0.16f;
            last_pulse.hit_target = false;
        } else {
            // 5-Tier Dramatically Scaled Joy Damage Curve + Quiet Flute vs Loud Weapon P_NoiseAlert:
            //   1 Flute = 18 (QUIET!)  |  2 Candy = 42 (24m)  |  3 Popper = 92 (32m)  |  4 Grenade = 185 (38m)  |  5 Cream BFG = 360 (44m)
            f32 cd_sec = 0.14f, joy_dmg = 18.0f, splash_r = 0.0f, fx_ttl = 0.20f, noise_r = 0.0f;
            switch (active_weapon) {
                case WeaponSlot::ChristmasFlute:       cd_sec = 0.14f; joy_dmg =  18.0f; splash_r = 1.5f; fx_ttl = 0.20f; noise_r =  0.0f; emit_sfx(SfxKind::WeaponFlute, muzzle, {}, 0.90f, 1.0f, true, static_cast<u8>(tick_count & 3u)); break;
                case WeaponSlot::CandyThrower:         cd_sec = 0.14f; joy_dmg =  42.0f; splash_r = 0.0f; fx_ttl = 0.22f; noise_r = 30.0f; --ammo_candy;    emit_sfx(SfxKind::WeaponCandy, muzzle, {}, 0.92f, 1.0f, true, static_cast<u8>(tick_count & 3u)); break;
                case WeaponSlot::PartyPopper:          cd_sec = 0.38f; joy_dmg =  92.0f; splash_r = 5.0f; fx_ttl = 0.34f; noise_r = 40.0f; --ammo_confetti; emit_sfx(SfxKind::WeaponPartyPopper, muzzle, {}, 1.15f, 1.0f, true); break;
                case WeaponSlot::WhippedCreamLauncher: cd_sec = 0.58f; joy_dmg = 360.0f; splash_r = 9.0f; fx_ttl = 0.44f; noise_r = 52.0f; --ammo_cream;    speed_warp = max_val(speed_warp, 0.72f); blast_kick = max_val(blast_kick, 1.00f); emit_sfx(SfxKind::WeaponWhippedCreamBfg, muzzle, {}, 1.25f, 1.0f, true); break;
                case WeaponSlot::ConfettiGrenadeLauncher: break;
            }
            if (noise_r > 0.0f) alert_nearby_guards(player_pos, noise_r);
            add_rumble(active_weapon == WeaponSlot::WhippedCreamLauncher ? 0.80f : (active_weapon == WeaponSlot::PartyPopper ? 0.36f : 0.14f),
                       active_weapon == WeaponSlot::WhippedCreamLauncher ? 0.65f : 0.22f);
            if (cocoa_boost) joy_dmg *= 2.0f;
            fire_cooldown = (rapid_fire_timer > 0.0f) ? (cd_sec * 0.48f) : cd_sec;

            Vec3 cam_eye = (curr_tp_t > 0.15f) ? interpolated_view_pos(1.0f) : curr_cam_pos;
            f32  skip_t  = (curr_tp_t > 0.15f) ? max_val(0.0f, dot(curr_cam_pos - cam_eye, dir) + 0.35f) : 0.0f;
            Vec3 origin  = cam_eye + dir * skip_t;
            f32 best_t   = (zoom_mag > 1.35f) ? 240.0f : 150.0f;

            i32 wall_box_idx = -1;
            for (std::size_t bi = 0; bi < active_colliders.size(); ++bi) {
                f32 t = 0.0f;
                if (ray_vs_aabb(origin, dir, best_t, active_colliders[bi], t)) {
                    best_t       = t;
                    wall_box_idx = static_cast<i32>(bi);
                }
            }

            i32 hit_idx = -1;
            for (std::size_t i = 0; i < targets.size(); ++i) {
                if (targets[i].is_ally) continue;
                f32 t = 0.0f;
                if (ray_vs_sphere(origin, dir, best_t, targets[i].pos, targets[i].radius * 1.25f, t)) {
                    best_t       = t;
                    hit_idx      = static_cast<i32>(i);
                    wall_box_idx = -1;
                }
            }
            // Classic Doom Shootable Holiday Firecracker Barrels & Armored Seismic TNT Kegs!
            i32 hit_barrel_idx = -1;
            for (std::size_t bi = 0; bi < barrels.size(); ++bi) {
                if (barrels[bi].exploded) continue;
                f32 t = 0.0f;
                Vec3 bc = barrels[bi].pos + Vec3{0.0f, is_6dof_lvl ? 0.0f : (barrels[bi].is_seismic ? 0.80f : 0.64f), 0.0f};
                f32  br = barrels[bi].is_seismic ? 0.96f : 0.78f;
                if (ray_vs_sphere(origin, dir, best_t, bc, br, t)) {
                    best_t         = t;
                    hit_barrel_idx = static_cast<i32>(bi);
                    hit_idx        = -1;
                    wall_box_idx   = -1;
                }
            }
            // M10 Shoot a glowing Pinata Star Switch to collapse the arena OR whack the hanging Pinata with ANY weapon!
            i32 hit_pinata_switch = -1;
            bool hit_pinata_body  = false;
            if (pinata_phase == PinataPhase::Idle && !pinata_used_in_level) {
                for (std::size_t si = 0; si < level.special_props.size() && si < special_cooldown.size(); ++si) {
                    const auto& sp = level.special_props[si];
                    if (sp.kind != SpecialPropKind::PinataStarSwitch || special_cooldown[si] > 0.0f) continue;
                    f32 t = 0.0f;
                    Vec3 sc = sp.pos + Vec3{0.0f, (level.mode == LevelMode::OnFootFPS) ? 1.35f : 0.0f, 0.0f};
                    if (ray_vs_sphere(origin, dir, best_t, sc, 1.75f, t)) {
                        best_t            = t;
                        hit_pinata_switch = static_cast<i32>(si);
                        hit_idx           = -1;
                        wall_box_idx      = -1;
                    }
                }
            } else if (pinata_phase == PinataPhase::Party && pinata_drop_t > 0.10f) {
                f32 t = 0.0f;
                if (ray_vs_sphere(origin, dir, best_t, pinata_pos, 2.75f, t)) {
                    best_t          = t;
                    hit_pinata_body = true;
                    hit_idx         = -1;
                    wall_box_idx    = -1;
                }
            }

            Vec3 impact = origin + dir * best_t;
            // Paint persistent 3D Holiday Surface Splat Decal whenever a weapon ray strikes a wall, house or snow floor!
            if (wall_box_idx >= 0 && static_cast<std::size_t>(wall_box_idx) < active_colliders.size()) {
                const Aabb& hb = active_colliders[static_cast<std::size_t>(wall_box_idx)];
                f32 dx0 = std::fabs(impact.x - hb.min.x), dx1 = std::fabs(impact.x - hb.max.x);
                f32 dy0 = std::fabs(impact.y - hb.min.y), dy1 = std::fabs(impact.y - hb.max.y);
                f32 dz0 = std::fabs(impact.z - hb.min.z), dz1 = std::fabs(impact.z - hb.max.z);
                f32 mn = dx0; Vec3 wn{-1.0f, 0.0f, 0.0f};
                if (dx1 < mn) { mn = dx1; wn = { 1.0f, 0.0f, 0.0f}; }
                if (dy0 < mn) { mn = dy0; wn = { 0.0f,-1.0f, 0.0f}; }
                if (dy1 < mn) { mn = dy1; wn = { 0.0f, 1.0f, 0.0f}; }
                if (dz0 < mn) { mn = dz0; wn = { 0.0f, 0.0f,-1.0f}; }
                if (dz1 < mn) { wn = { 0.0f, 0.0f, 1.0f}; }
                u8  dk = (active_weapon == WeaponSlot::ChristmasFlute)       ? 0u
                       : (active_weapon == WeaponSlot::CandyThrower)         ? 1u
                       : (active_weapon == WeaponSlot::PartyPopper)          ? 2u : 3u;
                f32 dr = (active_weapon == WeaponSlot::WhippedCreamLauncher) ? 1.35f
                       : (active_weapon == WeaponSlot::PartyPopper)          ? 0.88f
                       : (active_weapon == WeaponSlot::CandyThrower)         ? 0.44f : 0.34f;
                spawn_decal(impact, wn, dr, dk);
            }
            bool any_hit = false;
            if (hit_pinata_switch >= 0) {
                const auto& sp = level.special_props[static_cast<std::size_t>(hit_pinata_switch)];
                special_cooldown[static_cast<std::size_t>(hit_pinata_switch)] = 999.0f;
                trigger_hitmarker(true, false);
                start_pinata_party(sp.pos, sp.disco_anchor_y);
                any_hit = true;
            } else if (hit_pinata_body) {
                f32 pdmg = (active_weapon == WeaponSlot::WhippedCreamLauncher) ? 100.0f
                         : (active_weapon == WeaponSlot::PartyPopper)          ? 36.0f
                         : (active_weapon == WeaponSlot::CandyThrower)         ? 25.0f : 20.0f;
                whack_pinata(pdmg, origin, true);
                any_hit = true;
            }
            // Direct-hit & BFG/Popper blast damage on Duke-3D Crackable Secret Walls!
            for (std::size_t cw = 0; world_collapse_t() < 0.10f && cw < level.crack_walls.size() && cw < crack_broken.size(); ++cw) {
                if (crack_broken[cw]) continue;
                const Aabb& wb = level.crack_walls[cw].box;
                Vec3 cl{clamp_val(impact.x, wb.min.x, wb.max.x), clamp_val(impact.y, wb.min.y, wb.max.y), clamp_val(impact.z, wb.min.z, wb.max.z)};
                f32 wd = length(impact - cl);
                if (wd <= max_val(0.35f, splash_r * 0.85f)) {
                    f32 cdmg = (active_weapon == WeaponSlot::WhippedCreamLauncher) ? 150.0f
                             : (active_weapon == WeaponSlot::PartyPopper)          ? 55.0f : 26.0f;
                    damage_crack_wall(cw, cdmg, impact);
                    any_hit = true;
                }
            }
            // Direct-hit & Splash-blast on Doom Firecracker Barrels & Armored Seismic TNT Kegs!
            if (hit_barrel_idx >= 0) {
                if (damage_barrel(static_cast<std::size_t>(hit_barrel_idx), joy_dmg, active_weapon, impact)) {
                    any_hit = true;
                }
            }
            if (splash_r > 0.0f) {
                for (std::size_t bi = 0; bi < barrels.size(); ++bi) {
                    if (static_cast<i32>(bi) == hit_barrel_idx || barrels[bi].exploded) continue;
                    Vec3 bc = barrels[bi].pos + Vec3{0.0f, is_6dof_lvl ? 0.0f : 0.72f, 0.0f};
                    if (length(bc - impact) <= splash_r + 0.8f) {
                        if (damage_barrel(bi, joy_dmg * 0.80f, active_weapon, impact)) {
                            any_hit = true;
                        }
                    }
                }
            }
            if (hit_idx >= 0) {
                if (apply_weapon_joy(targets[static_cast<std::size_t>(hit_idx)], active_weapon, joy_dmg, origin, best_t)) {
                    any_hit = true;
                }
            }
            if (splash_r > 0.0f) {
                for (std::size_t i = 0; i < targets.size(); ++i) {
                    if (static_cast<i32>(i) == hit_idx || targets[i].is_ally) continue;
                    f32 dist = length(targets[i].pos - impact);
                    if (dist <= splash_r) {
                        if (apply_weapon_joy(targets[i], active_weapon, joy_dmg * (0.68f * (1.0f - dist / (splash_r * 1.25f))), impact, length(targets[i].pos - origin))) {
                            any_hit = true;
                        }
                    }
                }
            }

            // M2 Live 16-Player PartyMatch Rival Hit Detection (Host-Authoritative Joy-Tag / Last Serious Cookie!)
            if (party.role != PartyRole::Off) {
                i32 hit_p = -1;
                f32 pt    = best_t;
                for (u8 pi = 0; pi < kMaxPartyPlayers; ++pi) {
                    if (pi == party.local_id || !party.players[pi].active) continue;
                    if (party.players[pi].state != PartyPlayerState::Competing) continue;
                    f32 t = 0.0f;
                    Vec3 p_ctr = party.players[pi].pos + Vec3{0.0f, 0.72f, 0.0f};
                    if (ray_vs_sphere(origin, dir, pt, p_ctr, 1.15f, t)) {
                        pt    = t;
                        hit_p = static_cast<i32>(pi);
                    }
                }
                if (hit_p >= 0) {
                    best_t  = pt;
                    impact  = origin + dir * best_t;
                    any_hit = true;
                    f32 pjoy = (active_weapon == WeaponSlot::ChristmasFlute) ? 24.0f
                             : (active_weapon == WeaponSlot::CandyThrower)   ? 34.0f
                             : (active_weapon == WeaponSlot::PartyPopper)    ? 54.0f : 95.0f;
                    if (party.role == PartyRole::Host) {
                        party.register_hit_on_player(party.local_id, static_cast<u8>(hit_p), pjoy, impact);
                    }
                    emit_sfx(SfxKind::VoiceElfGiggle, impact, {}, 0.92f, 1.05f);
                }
            }

            last_pulse.start      = muzzle;
            last_pulse.end        = impact;
            last_pulse.weapon     = active_weapon;
            last_pulse.ttl        = fx_ttl;
            last_pulse.max_ttl    = fx_ttl;
            last_pulse.hit_target = any_hit;
            weapon_recoil         = 1.0f;
        }
    }

    // Live Crosshair & Sniper Scope Rangefinder / Enemy Lock-On Telemetry (1 lightweight ray per tick!)
    scope_has_target = false;
    scope_dist       = 0.0f;
    if (!level.is_pacman_secret) {
        Vec3 sdir = curr_cam_rot.forward();
        Vec3 sorg = (curr_tp_t > 0.15f) ? interpolated_view_pos(1.0f) : curr_cam_pos;
        f32  bt   = (zoom_mag > 1.35f) ? 240.0f : 140.0f;
        for (const auto& box : active_colliders) {
            f32 t = 0.0f;
            if (ray_vs_aabb(sorg, sdir, bt, box, t)) bt = t;
        }
        for (const auto& tg : targets) {
            if (tg.is_ally) continue;
            f32 t = 0.0f;
            if (ray_vs_sphere(sorg, sdir, bt, tg.pos, tg.radius * 1.30f, t)) {
                bt                   = t;
                scope_has_target     = true;
                scope_target_kind    = tg.kind;
                scope_target_armor   = tg.armor_tier;
                scope_target_rem_pct = clamp_val(1.0f - (tg.joy / max_val(tg.max_joy, 1.0f)), 0.0f, 1.0f) * 100.0f;
            }
        }
        scope_dist = bt;
    }
}

void GameWorld::start_eaten_sequence(i32 attacker_id) {
    if (eaten_phase != EatenPhase::Alive) return;
    if (lives > 0) --lives;
    ++lives_lost_in_level;
    combo_mult  = 1u;
    combo_timer = 0.0f;
    crumb_meter         = 0.0f;
    eaten_phase         = EatenPhase::ChompCam3D;
    eaten_timer         = 0.0f;
    eaten_second_crunch = false;
    eaten_burp_fired    = false;
    zoom_toggle_level   = 0;
    zoom_mag            = 1.0f;
    eaten_spot          = (level.mode == LevelMode::OnFootFPS) ? fps.pos : dof6.pos;
    eaten_yaw           = fps.yaw;
    eaten_rot           = dof6.rot;
    eaten_attacker_pos  = eaten_spot + curr_cam_rot.forward() * 1.4f;
    eaten_by_kind       = CastKind::GigglyElf;
    if (attacker_id >= 0 && static_cast<std::size_t>(attacker_id) < targets.size()) {
        const auto& att = targets[static_cast<std::size_t>(attacker_id)];
        eaten_by_kind      = att.kind;
        eaten_attacker_pos = att.pos;
    }
    ++crunch_events;
    emit_sfx(SfxKind::CookieCrunch, eaten_spot, {}, 1.10f, 1.0f, true);
    // Burst 28 3D baked cookie crumbs, frosted icing bits & colorful gumdrop buttons into the snow!
    static constexpr u32 kCrumbCols[5] = {0xB35C26u, 0x9E4B1Cu, 0xFFFDF8u, 0xF5192Eu, 0x26DE5Cu};
    eaten_crumbs.clear();
    for (int k = 0; k < 28; ++k) {
        f32 fk = static_cast<f32>(k);
        f32 az = fk * 2.39996f + sim_time * 3.1f;
        f32 sp = 2.4f + static_cast<f32>((k * 7) % 5) * 1.15f;
        f32 vy = 3.2f + static_cast<f32>((k * 5) % 4) * 1.45f;
        CrumbParticle cp{};
        cp.pos     = eaten_spot + Vec3{std::cos(az) * 0.25f, 0.35f + (k % 3) * 0.20f, std::sin(az) * 0.25f};
        cp.vel     = {std::cos(az) * sp, vy, std::sin(az) * sp};
        cp.radius  = 0.09f + static_cast<f32>(k % 4) * 0.042f;
        cp.age     = 0.0f;
        cp.max_age = 1.6f + static_cast<f32>(k % 3) * 0.35f;
        cp.rgb     = kCrumbCols[k % 5];
        eaten_crumbs.push_back(cp);
    }
}

bool GameWorld::record_nibble(i32 attacker_id, f32 crumb_loss) {
    if (invincible_timer > 0.0f) return false;  // Ultimate Christmas Treat Jar Sugar-Shield!
    // Cyan Frost Shield absorbs nibbles completely BEFORE touching Gingerbread Man's Crumb Energy!
    if (shield_meter > 0.0f) {
        f32 absorbed = min_val(shield_meter, crumb_loss);
        shield_meter = max_val(0.0f, shield_meter - absorbed);
        crumb_loss  -= absorbed;
        if (crumb_loss <= 0.01f) return false;
    }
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
    active_colliders.clear();
    active_colliders.reserve(level.colliders.size() + level.locked_doors.size() + level.crack_walls.size() + level.elevators.size() + 8u);
    const bool collapse_on = (pinata_phase != PinataPhase::Idle && !pinata_colliders_restored) ||
                             (quake_timer > 0.0f && !quake_colliders_restored);
    const bool is_6dof_c   = (level.mode == LevelMode::Flight6DoF);
    if (collapse_on) {
        if (!is_6dof_c) {
            // Whole-World Collapse: remove EVERY wall/house/hedge/tower collider across the ENTIRE map!
            // Keep floor slabs + add one continuous safety snowfloor & far outer horizon guards so nobody can fall into void!
            for (const auto& box : level.colliders) {
                if (box.max.y <= 0.25f) active_colliders.push_back(box);
            }
            active_colliders.push_back({{-180.0f, -1.2f, -370.0f}, {180.0f, 0.0f, 150.0f}});
            active_colliders.push_back({{-182.0f, -2.0f, -372.0f}, {-176.0f, 36.0f, 152.0f}});
            active_colliders.push_back({{ 176.0f, -2.0f, -372.0f}, { 182.0f, 36.0f, 152.0f}});
            active_colliders.push_back({{-182.0f, -2.0f, -372.0f}, { 182.0f, 36.0f, -366.0f}});
            active_colliders.push_back({{-182.0f, -2.0f,  146.0f}, { 182.0f, 36.0f,  152.0f}});
        } else {
            // 6DoF Whole-World Collapse: remove ALL interior rock bulkheads -> open giant starry sky dome!
            active_colliders.push_back({{-98.0f, -60.0f, -165.0f}, {-94.0f, 80.0f, 165.0f}});
            active_colliders.push_back({{ 94.0f, -60.0f, -165.0f}, { 98.0f, 80.0f, 165.0f}});
            active_colliders.push_back({{-98.0f, -60.0f, -165.0f}, { 98.0f, 80.0f,-161.0f}});
            active_colliders.push_back({{-98.0f, -60.0f,  161.0f}, { 98.0f, 80.0f, 165.0f}});
            active_colliders.push_back({{-98.0f, -62.0f, -165.0f}, { 98.0f,-56.0f, 165.0f}});
            active_colliders.push_back({{-98.0f,  76.0f, -165.0f}, { 98.0f, 82.0f, 165.0f}});
        }
        elev_collider_base = active_colliders.size();
        return;
    }
    for (const auto& box : level.colliders) {
        active_colliders.push_back(box);
    }
    for (std::size_t d = 0; world_collapse_t() < 0.10f && d < level.locked_doors.size() && d < door_open_t.size(); ++d) {
        if (door_open_t[d] < 0.72f) {
            active_colliders.push_back(level.locked_doors[d].closed_box);
        }
    }
    for (std::size_t cw = 0; world_collapse_t() < 0.10f && cw < level.crack_walls.size() && cw < crack_broken.size(); ++cw) {
        if (!crack_broken[cw]) {
            active_colliders.push_back(level.crack_walls[cw].box);
        }
    }
    elev_collider_base = active_colliders.size();
    for (std::size_t ei = 0; ei < level.elevators.size() && ei < elev_y.size(); ++ei) {
        const auto& el = level.elevators[ei];
        Vec3 c{el.base_pos.x, elev_y[ei], el.base_pos.z};
        active_colliders.push_back({c - el.half_ext, c + el.half_ext});
    }
}

void GameWorld::add_rumble(f32 low_freq, f32 high_freq) {
    rumble_low  = clamp_val(max_val(rumble_low,  low_freq),  0.0f, 1.0f);
    rumble_high = clamp_val(max_val(rumble_high, high_freq), 0.0f, 1.0f);
}

void GameWorld::trigger_hitmarker(bool crit, bool immune) {
    hitmarker_timer  = crit ? 0.28f : 0.16f;
    hitmarker_crit   = crit;
    hitmarker_immune = immune;
    if (!immune) {
        u8 stk = static_cast<u8>(min_val(crit ? max_val(streak_count, 2u) : streak_count, 5u));
        emit_sfx(SfxKind::HitMarkerTick, curr_cam_pos, {}, crit ? 0.88f : 0.62f, 1.0f, true, stk);
    }
}

void GameWorld::spawn_decal(const Vec3& pos, const Vec3& normal, f32 radius, u8 kind) {
    constexpr std::size_t kMaxDecals = 64u;
    SplatDecal d{};
    d.pos     = pos;
    d.normal  = normalize_or(normal, {0.0f, 1.0f, 0.0f});
    d.radius  = clamp_val(radius, 0.15f, 2.2f);
    d.age     = 0.0f;
    d.max_age = 18.0f;
    d.kind    = kind;
    d.seed    = static_cast<u32>(tick_count * 31u + decal_write_idx * 17u + 7u);
    if (decals.size() < kMaxDecals) {
        decals.push_back(d);
    } else {
        decals[decal_write_idx % kMaxDecals] = d;
    }
    ++decal_write_idx;
}

bool GameWorld::damage_crack_wall(std::size_t idx, f32 dmg, const Vec3& hit_pos) {
    if (idx >= level.crack_walls.size() || idx >= crack_broken.size() || crack_broken[idx]) return false;
    crack_hp[idx] = max_val(0.0f, crack_hp[idx] - dmg);
    trigger_hitmarker(crack_hp[idx] <= 0.0f, false);
    if (crack_hp[idx] > 0.0f) {
        emit_sfx(SfxKind::CookieCrunch, hit_pos, {}, 0.85f, 0.85f, false);
        add_rumble(0.30f, 0.35f);
        return false;
    }
    crack_broken[idx] = true;
    ++crack_broken_cnt;
    const auto& cw = level.crack_walls[idx];
    Vec3 ctr = (cw.box.min + cw.box.max) * 0.5f;
    // Burst 24 golden gingerbread rubble chunks & spawn the hidden reward pickup!
    static constexpr u32 kWallRgb[4] = {0x9E4B1Cu, 0xB35C26u, 0xFFD433u, 0xFFFDF8u};
    for (int k = 0; k < 24 && eaten_crumbs.size() < 64u; ++k) {
        f32 az = static_cast<f32>(k) * 2.39996f;
        f32 sp = 3.2f + static_cast<f32>((k * 5) % 5) * 1.4f;
        CrumbParticle cp{};
        cp.pos     = ctr + Vec3{std::cos(az) * 0.6f, static_cast<f32>(k % 4) * 0.65f - 0.6f, std::sin(az) * 0.6f};
        cp.vel     = {std::cos(az) * sp, 3.8f + static_cast<f32>(k % 3) * 1.6f, std::sin(az) * sp};
        cp.radius  = 0.16f + static_cast<f32>(k % 3) * 0.06f;
        cp.max_age = 1.45f;
        cp.rgb     = kWallRgb[k % 4];
        eaten_crumbs.push_back(cp);
    }
    PickupEntity reward{};
    reward.kind     = cw.reward_pickup;
    reward.base_pos = cw.reward_pos;
    reward.cur_pos  = cw.reward_pos;
    reward.active   = true;
    pickups.push_back(reward);
    rebuild_active_colliders();
    add_score(1000u, "CRACKED SECRET WALL!");
    add_rumble(0.95f, 0.85f);
    blast_kick = max_val(blast_kick, 0.92f);
    emit_sfx(SfxKind::WallCrumble, ctr, {}, 1.20f, 1.0f, false);
    emit_sfx(SfxKind::HarpGlissando, ctr, {}, 0.92f, 1.05f, true);
    emit_sfx(SfxKind::SecretFlourish, ctr, {}, 1.05f, 1.08f, true);
    std::snprintf(pickup_banner, sizeof(pickup_banner), "SMASHED! %s", cw.label[0] ? cw.label : "SECRET VAULT OPEN!");
    pickup_banner_timer = 3.4f;
    return true;
}

bool GameWorld::damage_barrel(std::size_t idx, f32 dmg, WeaponSlot weapon, const Vec3& hit_pos, bool from_chain) {
    if (idx >= barrels.size() || barrels[idx].exploded) return false;
    auto& b = barrels[idx];
    b.hit_flash = 1.0f;

    // Armored Seismic TNT Keg: ONLY Confetti Grenade Launcher [4] or Whipped Cream BFG [5] can detonate it!
    if (b.is_seismic) {
        const bool is_heavy_detonator = !from_chain &&
            (weapon == WeaponSlot::ConfettiGrenadeLauncher || weapon == WeaponSlot::WhippedCreamLauncher);
        if (!is_heavy_detonator) {
            trigger_hitmarker(false, true);
            add_rumble(0.18f, 0.36f);
            emit_sfx(SfxKind::ArmorRicochet, b.pos + Vec3{0.0f, 0.8f, 0.0f}, {}, 1.10f, 0.90f, false);
            if (ricochet_hint_cd <= 0.0f) {
                ricochet_hint_cd    = 1.6f;
                pickup_banner_timer = 2.8f;
                std::snprintf(pickup_banner, sizeof(pickup_banner), "ARMORED SEISMIC KEG! BLAST WITH GRENADE [4] OR BFG [5]!");
            }
            return false;
        }
        trigger_hitmarker(true, false);
        detonate_barrel(idx);
        return true;
    }

    b.hp = max_val(0.0f, b.hp - dmg);
    trigger_hitmarker(b.hp <= 0.0f, false);
    if (b.hp > 0.0f) {
        emit_sfx(SfxKind::CookieCrunch, hit_pos, {}, 0.78f, 1.15f, false);
        add_rumble(0.22f, 0.28f);
        return true;
    }
    if (from_chain) {
        if (!b.igniting) {
            b.igniting   = true;
            b.fuse_timer = 0.14f;  // Classic Doom staggered chain-reaction BOOM -> BOOM -> BOOM!
        }
    } else {
        detonate_barrel(idx);
    }
    return true;
}

void GameWorld::detonate_barrel(std::size_t idx) {
    if (idx >= barrels.size() || barrels[idx].exploded) return;
    auto& b = barrels[idx];
    b.exploded = true;
    b.igniting = false;
    ++barrels_exploded;

    const bool is_6dof = (level.mode == LevelMode::Flight6DoF);
    const Vec3 ctr     = b.pos + Vec3{0.0f, is_6dof ? 0.0f : 0.75f, 0.0f};
    const f32  blast_r = b.is_seismic ? 12.0f : 9.2f;
    const f32  joy_pow = b.is_seismic ? 260.0f : 220.0f;

    // Visual & Audio Firecracker Explosion + Crumb/Spark Fountain!
    if (confetti_bursts.size() < 12u) {
        confetti_bursts.push_back({ctr, 0.0f, 0.85f, static_cast<u32>(tick_count * 53u + idx * 19u + 7u)});
    }
    static constexpr u32 kBlastCols[4] = {0xFF2222u, 0xFFD422u, 0xFF7A18u, 0xFFFDF8u};
    for (int k = 0; k < 20 && eaten_crumbs.size() < 64u; ++k) {
        f32 az = static_cast<f32>(k) * 2.39996f;
        f32 sp = 4.2f + static_cast<f32>(k % 4) * 1.9f;
        CrumbParticle cp{};
        cp.pos     = ctr + Vec3{std::cos(az) * 0.4f, 0.2f, std::sin(az) * 0.4f};
        cp.vel     = {std::cos(az) * sp, 4.5f + static_cast<f32>(k % 3) * 1.8f, std::sin(az) * sp};
        cp.radius  = 0.14f + static_cast<f32>(k % 3) * 0.04f;
        cp.max_age = 1.35f;
        cp.rgb     = kBlastCols[k % 4];
        eaten_crumbs.push_back(cp);
    }
    spawn_decal(is_6dof ? ctr : Vec3{ctr.x, max_val(0.0f, b.pos.y + 0.02f), ctr.z}, {0.0f, 1.0f, 0.0f}, 1.85f, 2u);
    emit_sfx(SfxKind::WeaponConfettiGrenadeBoom, ctr, {}, 1.30f, b.is_seismic ? 0.72f : 0.96f, false);
    add_rumble(0.92f, 0.82f);
    blast_kick = max_val(blast_kick, 0.92f);

    // Huge AoE Joy Blast + Guaranteed Doom Pain Flinch & Knockback on nearby enemies!
    u32 converted_now = 0u;
    for (auto& tg : targets) {
        if (tg.is_ally) continue;
        f32 d = length(tg.pos - ctr);
        if (d <= blast_r) {
            f32 fall = clamp_val(1.0f - (d / (blast_r * 1.2f)), 0.25f, 1.0f);
            tg.alerted   = true;
            tg.hit_flash = 1.0f;
            tg.joy       = min_val(tg.max_joy, tg.joy + joy_pow * fall);
            if (tg.patrol_amp > 0.01f) {
                Vec3 away = tg.pos - ctr;
                if (!is_6dof) away.y = 0.0f;
                away = normalize_or(away, {0.0f, 0.0f, 1.0f});
                move_enemy_solid(tg.pos, tg.radius, away * (1.8f * fall), active_colliders, is_6dof);
                if (!is_boss_cast(tg.kind)) {
                    tg.ai_state    = EnemyAiState::Stunned;
                    tg.state_timer = max_val(tg.state_timer, 1.1f);
                }
            }
            if (tg.joy >= tg.max_joy) {
                tg.is_ally         = true;
                tg.ai_state        = EnemyAiState::AllyFollow;
                tg.base_pos        = tg.pos;
                tg.attack_cooldown = 1.4f;
                tg.infight_target  = -1;
                tg.infight_timer   = 0.0f;
                ++converted_now;
                emit_sfx(SfxKind::VoiceAllyCheer, tg.pos, {}, 0.95f, 1.0f, false);
            }
        }
    }
    if (converted_now > 0u) {
        add_score(converted_now * 350u, "BARREL MULTI-CONVERT!");
    } else {
        add_score(150u, "BARREL BLAST!");
    }

    // Playful non-lethal blast shove if player stands right beside the exploding barrel!
    {
        Vec3 ppos = is_6dof ? dof6.pos : fps.pos;
        f32 pd = length(ppos - ctr);
        if (!is_6dof && pd < 5.6f) {
            f32 fall = 1.0f - pd / 5.6f;
            Vec3 away = normalize_or(Vec3{ppos.x - ctr.x, 0.0f, ppos.z - ctr.z}, {0.0f, 0.0f, 1.0f});
            fps.vel.x += away.x * (8.5f * fall);
            fps.vel.z += away.z * (8.5f * fall);
            fps.vel.y  = max_val(fps.vel.y, 7.5f * fall);
            fps.grounded = false;
        }
    }

    // Shatter any nearby Duke-3D Crackable Secret Walls!
    for (std::size_t cw = 0; world_collapse_t() < 0.10f && cw < level.crack_walls.size() && cw < crack_broken.size(); ++cw) {
        if (crack_broken[cw]) continue;
        Vec3 wc = (level.crack_walls[cw].box.min + level.crack_walls[cw].box.max) * 0.5f;
        if (length(wc - ctr) <= blast_r + 1.5f) {
            damage_crack_wall(cw, 180.0f, ctr);
        }
    }

    // Classic Doom Staggered Chain-Reaction: ignite any neighboring Firecracker Barrels within 9.5m!
    for (std::size_t oj = 0; oj < barrels.size(); ++oj) {
        if (oj == idx || barrels[oj].exploded || barrels[oj].is_seismic) continue;
        if (length(barrels[oj].pos - b.pos) <= 9.5f) {
            damage_barrel(oj, 120.0f, WeaponSlot::ConfettiGrenadeLauncher, ctr, true);
        }
    }

    // SEISMIC TNT KEG EASTER EGG -> LAUNCH MAGNITUDE 9.5 WHOLE-WORLD EARTHQUAKE!
    if (b.is_seismic) {
        start_earthquake(ctr);
    }
}

void GameWorld::start_earthquake(const Vec3& epicenter) {
    if (level.is_pacman_secret || pinata_phase != PinataPhase::Idle) return;  // Never collapse Pac-Land or interrupt a Pinata Fiesta!
    quake_timer              = 14.0f;
    quake_collapse_t         = max_val(quake_collapse_t, 0.08f);
    quake_shake              = 1.0f;
    quake_rumble_cd          = 2.6f;
    quake_colliders_restored = false;

    // 1. Drop EVERY static wall, house, tower, locked door & bulkhead across the entire map!
    rebuild_active_colliders();

    // 2. Auto-shatter ALL remaining Duke-3D Crackable Secret Walls across the level!
    for (std::size_t cw = 0; cw < level.crack_walls.size() && cw < crack_broken.size(); ++cw) {
        if (!crack_broken[cw]) {
            Vec3 wc = (level.crack_walls[cw].box.min + level.crack_walls[cw].box.max) * 0.5f;
            damage_crack_wall(cw, 999.0f, wc);
        }
    }

    // 3. Stagger EVERY non-ally enemy across the entire level with orbiting dizzy stars before open-arena chaos!
    for (auto& tg : targets) {
        if (tg.is_ally || tg.patrol_amp <= 0.01f) continue;
        tg.alerted     = true;
        tg.hit_flash   = 1.0f;
        tg.ai_state    = EnemyAiState::Stunned;
        tg.state_timer = max_val(tg.state_timer, is_boss_cast(tg.kind) ? 1.6f : 2.6f);
    }

    add_score(750u, "SEISMIC EASTER EGG!");
    add_rumble(1.0f, 0.95f);
    blast_kick          = 1.0f;
    ambush_spike_timer  = max_val(ambush_spike_timer, 2.5f);
    pickup_banner_timer = 4.6f;
    emit_sfx(SfxKind::WallCrumble, epicenter, {}, 1.35f, 0.62f, true);
    emit_sfx(SfxKind::SecretFlourish, epicenter, {}, 1.15f, 0.92f, true);
    std::snprintf(pickup_banner, sizeof(pickup_banner), "MAGNITUDE 9.5 EARTHQUAKE! EVERY WALL DROPPED!");
}

void GameWorld::spawn_loot_drop(PickupKind kind, const Vec3& pos, bool is_pinata_drop) {
    // Reuse any already-collected one-shot slot so long runs stay cleanly bounded in memory!
    for (auto& pk : pickups) {
        if (pk.one_shot && !pk.active) {
            pk.kind          = kind;
            pk.base_pos      = pos;
            pk.cur_pos       = pos;
            pk.active        = true;
            pk.respawn_timer = 0.0f;
            pk.pinata_drop   = is_pinata_drop;
            return;
        }
    }
    if (pickups.size() < 112u) {
        PickupEntity drop{};
        drop.kind          = kind;
        drop.base_pos      = pos;
        drop.cur_pos       = pos;
        drop.active        = true;
        drop.respawn_timer = 0.0f;
        drop.one_shot      = true;
        drop.pinata_drop   = is_pinata_drop;
        pickups.push_back(drop);
    }
}

void GameWorld::start_pinata_party(const Vec3& center, f32 anchor_y) {
    if (level.is_pacman_secret || pinata_used_in_level) return;  // Never trigger inside Pac-Land; strictly 1 Pinata Party per level!
    pinata_used_in_level = true;
    // If a Seismic Earthquake was active, hand whole-world collapse cleanly over to the Pinata Fiesta!
    quake_timer              = 0.0f;
    quake_collapse_t         = 0.0f;
    quake_colliders_restored = true;
    const bool is_fps = (level.mode == LevelMode::OnFootFPS);
    const f32  ay     = is_fps ? max_val(anchor_y, center.y + 14.5f) : max_val(anchor_y, center.y + 10.0f);

    // Zero player teleporting! Let the whole world's walls collapse RIGHT AROUND YOU and throw the party right here!
    pinata_phase              = PinataPhase::Party;
    pinata_anchor_pos         = {center.x, ay, center.z};
    pinata_pos                = pinata_anchor_pos;
    pinata_drop_t             = 0.0f;
    pinata_collapse_t         = 0.06f;
    pinata_hp                 = 100.0f;
    pinata_max_hp             = 100.0f;
    pinata_swing_x            = 0.55f;
    pinata_swing_z            = -0.35f;
    pinata_swing_vx           = 0.0f;
    pinata_swing_vz           = 0.0f;
    pinata_spin_angle         = 0.0f;
    pinata_spin_vel           = 3.4f;
    pinata_jolt_y             = 0.0f;
    pinata_hit_flash          = 0.90f;
    pinata_loot_timer         = 0.0f;
    pinata_loot_elapsed       = 0.0f;
    pinata_recover_timer      = 0.0f;
    pinata_crowd_hit_cd       = 1.6f;
    pinata_bump_cd            = 0.55f;
    pinata_colliders_restored = false;

    // Save EVERY non-ally enemy's original position across the entire world & bring EVERYONE around YOU to dance!
    for (std::size_t i = 0; i < targets.size(); ++i) {
        auto& t = targets[i];
        if (t.is_ally) continue;
        t.infight_target   = -1;
        t.infight_timer    = 0.0f;
        t.pinata_saved_pos = t.pos;
        t.pinata_has_saved = true;
        t.ai_state         = EnemyAiState::Patrol;
        t.attack_cooldown  = 2.5f;
        f32 dist_c = length(Vec3{t.pos.x - center.x, 0.0f, t.pos.z - center.z});
        if (dist_c > 24.0f) {
            f32 ang  = static_cast<f32>(i) * 1.17f;
            f32 appr = 18.0f + static_cast<f32>(i % 4u) * 3.8f;
            t.pos = {center.x + std::cos(ang) * appr, is_fps ? 0.65f : (center.y + static_cast<f32>(static_cast<int>(i % 5u) - 2) * 2.5f), center.z + std::sin(ang) * appr};
        }
    }

    // Instant Total Truce: clear active hostile projectiles so nobody takes a stray hit!
    for (std::size_t pi = 0; pi < projectiles.size(); ) {
        if (!projectiles[pi].from_ally) {
            projectiles[pi] = projectiles.back();
            projectiles.pop_back();
        } else {
            ++pi;
        }
    }
    rebuild_active_colliders();

    if (confetti_bursts.size() < 12u) {
        confetti_bursts.push_back({center + Vec3{0.0f, 2.8f, 0.0f}, 0.0f, 1.05f, static_cast<u32>(tick_count * 41u + 13u)});
    }
    static constexpr u32 kFiestaCols[5] = {0xFF1C7Eu, 0xFFE024u, 0x1EE8FFu, 0x22EE66u, 0xFF8818u};
    for (int k = 0; k < 20 && eaten_crumbs.size() < 64u; ++k) {
        f32 az = static_cast<f32>(k) * 2.39996f;
        f32 sp = 4.5f + static_cast<f32>(k % 4) * 1.8f;
        CrumbParticle cp{};
        cp.pos     = center + Vec3{std::cos(az) * 1.6f, 1.6f, std::sin(az) * 1.6f};
        cp.vel     = {std::cos(az) * sp, 5.4f + static_cast<f32>(k % 3) * 1.6f, std::sin(az) * sp};
        cp.radius  = 0.14f;
        cp.max_age = 1.45f;
        cp.rgb     = kFiestaCols[k % 5];
        eaten_crumbs.push_back(cp);
    }

    add_score(500u, "PINATA PARTY!");
    add_rumble(1.0f, 0.90f);
    blast_kick          = max_val(blast_kick, 1.0f);
    face_happy_timer    = 2.8f;
    pickup_banner_timer = 4.4f;
    emit_sfx(SfxKind::WallCrumble, center, {}, 1.30f, 0.84f, true);
    emit_sfx(SfxKind::HarpGlissando, center, {}, 0.95f, 1.05f, true);
    emit_sfx(SfxKind::SecretFlourish, center, {}, 1.10f, 1.02f, true);
    std::snprintf(pickup_banner, sizeof(pickup_banner), "WHOLE WORLD COLLAPSED! DALE, DALE, DALE! SMASH THE PINATA!");
}

void GameWorld::whack_pinata(f32 dmg, const Vec3& from_pos, bool by_player) {
    if (pinata_phase != PinataPhase::Party) return;
    pinata_hp = max_val(0.0f, pinata_hp - dmg);
    Vec3 push = pinata_pos - from_pos;
    push.y = 0.0f;
    push = normalize_or(push, {1.0f, 0.0f, 0.0f});
    // Every weapon shot dramatically knocks, whips, bounces & spins the Pinata on its golden rope!
    f32 imp = clamp_val(dmg * 0.45f, 5.2f, 16.0f);
    pinata_swing_vx  = clamp_val(pinata_swing_vx + push.x * imp, -16.0f, 16.0f);
    pinata_swing_vz  = clamp_val(pinata_swing_vz + push.z * imp, -16.0f, 16.0f);
    pinata_spin_vel  = min_val(24.0f, pinata_spin_vel + (by_player ? 13.5f : 5.5f));
    pinata_jolt_y    = min_val(1.15f, pinata_jolt_y + (by_player ? 0.68f : 0.28f));
    pinata_hit_flash = 1.0f;

    f32 progress = 1.0f - (pinata_hp / max_val(pinata_max_hp, 1.0f));
    emit_sfx(SfxKind::PinataWhack, pinata_pos, {}, by_player ? 1.20f : 0.72f, 0.90f + progress * 0.36f, false);

    static constexpr u32 kPaperCols[6] = {0xFF1C7Eu, 0xFFE024u, 0x1EE8FFu, 0x22EE66u, 0xFF2828u, 0xB832FFu};
    const int shard_n = by_player ? 12 : 5;
    for (int k = 0; k < shard_n && eaten_crumbs.size() < 64u; ++k) {
        f32 az = static_cast<f32>(k) * (kTwoPi / static_cast<f32>(shard_n)) + sim_time * 7.0f;
        CrumbParticle cp{};
        cp.pos     = pinata_pos + Vec3{std::cos(az) * 0.85f, -0.15f, std::sin(az) * 0.85f};
        cp.vel     = {std::cos(az) * 5.2f, 4.0f + static_cast<f32>(k % 3) * 1.4f, std::sin(az) * 5.2f};
        cp.radius  = 0.12f;
        cp.max_age = 1.25f;
        cp.rgb     = kPaperCols[(k + static_cast<int>(tick_count)) % 6];
        eaten_crumbs.push_back(cp);
    }

    if (by_player) {
        trigger_hitmarker(pinata_hp <= 0.0f, false);
        add_rumble(0.55f, 0.78f);
        add_score(100u, "DALE! DALE!");
        face_happy_timer = 1.2f;
    }

    if (pinata_hp <= 0.0f) {
        // GLORIOUS PINATA BREAK -> Enter Loot Phase so player scoops up ALL dropped candy, ammo, extra life & power-ups!
        pinata_phase        = PinataPhase::Loot;
        pinata_loot_timer   = 9.0f;
        pinata_loot_elapsed = 0.0f;
        invincible_timer    = max_val(invincible_timer, 9.0f);
        blast_kick          = 1.0f;
        face_happy_timer    = 3.5f;
        add_rumble(1.0f, 1.0f);
        add_score(2500u, "PINATA BROKEN!");
        emit_sfx(SfxKind::PinataBurst, pinata_pos, {}, 1.40f, 1.0f, false);
        emit_sfx(SfxKind::HarpGlissando, pinata_pos, {}, 1.00f, 1.14f, true);
        emit_sfx(SfxKind::SecretFlourish, pinata_pos, {}, 1.18f, 1.05f, true);

        for (int b = 0; b < 4 && confetti_bursts.size() < 14u; ++b) {
            f32 ba = static_cast<f32>(b) * (kTwoPi * 0.25f);
            Vec3 off{std::cos(ba) * 2.0f, static_cast<f32>(b % 2) * 1.1f, std::sin(ba) * 2.0f};
            confetti_bursts.push_back({pinata_pos + off, 0.0f, 1.25f, static_cast<u32>(tick_count * 97u + b * 29u)});
        }
        for (int k = 0; k < 28 && eaten_crumbs.size() < 64u; ++k) {
            f32 az = static_cast<f32>(k) * 2.39996f;
            f32 sp = 4.0f + static_cast<f32>(k % 5) * 1.75f;
            CrumbParticle cp{};
            cp.pos     = pinata_pos + Vec3{std::cos(az) * 0.6f, 0.0f, std::sin(az) * 0.6f};
            cp.vel     = {std::cos(az) * sp, 5.2f + static_cast<f32>(k % 4) * 1.5f, std::sin(az) * sp};
            cp.radius  = 0.14f + static_cast<f32>(k % 3) * 0.03f;
            cp.max_age = 1.75f;
            cp.rgb     = kPaperCols[k % 6];
            eaten_crumbs.push_back(cp);
        }

        // Drop ALL power-ups, candy, ammo, extra life, armor, jetpack & Utility Belt treasures RIGHT HERE around the Pinata!
        const Vec3 wc{pinata_anchor_pos.x, (level.mode == LevelMode::Flight6DoF) ? pinata_pos.y : 0.0f, pinata_anchor_pos.z};
        const f32  ly = (level.mode == LevelMode::Flight6DoF) ? pinata_pos.y : 0.92f;
        const PickupKind loot[14] = {
            PickupKind::GoldenStarCookie,                                                                         // +1 Extra Life!
            PickupKind::PeppermintCandyJar,                                                                       // Candy #1!
            PickupKind::PeppermintCandyJar,                                                                       // Candy #2!
            has_weapon(WeaponSlot::PartyPopper) ? PickupKind::PartyConfettiBox : PickupKind::PeppermintCandyJar,  // Party Popper!
            has_weapon(WeaponSlot::ConfettiGrenadeLauncher) ? PickupKind::ConfettiGrenadeCrate
                : (has_weapon(WeaponSlot::PartyPopper) ? PickupKind::PartyConfettiBox : PickupKind::WarmMilkMug),
            has_weapon(WeaponSlot::WhippedCreamLauncher) ? PickupKind::WhippedCreamTank : PickupKind::WarmMilkMug,
            PickupKind::WarmMilkMug,                                                                              // Warm Milk #1!
            PickupKind::WarmMilkMug,                                                                              // Warm Milk #2!
            PickupKind::FrostShieldBell,                                                                          // +60 Frost Armor!
            PickupKind::SpringBootsBox,                                                                           // Belt: Spring Boots!
            PickupKind::SuperHotCocoa,                                                                            // Belt: Super Cocoa!
            PickupKind::RapidFireCandyClock,                                                                      // Belt: Turbo Clock!
            PickupKind::UltimateTreatJar,                                                                         // Belt: Treat Jar!
            PickupKind::MagnetStarCharm,                                                                          // North Star Magnet!
        };
        for (int li = 0; li < 14; ++li) {
            f32 a = static_cast<f32>(li) * (kTwoPi / 14.0f);
            f32 r = (li == 0) ? 0.0f : ((li % 2 == 0) ? 3.2f : 5.4f);
            spawn_loot_drop(loot[li], {wc.x + std::cos(a) * r, ly, wc.z + std::sin(a) * r}, true);
        }
        if (level.mode == LevelMode::OnFootFPS) {
            spawn_loot_drop(PickupKind::BubbleJetpack, {wc.x, ly, wc.z + 2.4f}, true);
        }

        std::snprintf(pickup_banner, sizeof(pickup_banner), "PINATA BROKE! GRAB ALL POWER-UPS & CANDY!");
        pickup_banner_timer = 4.4f;
    }
}

char GameWorld::compute_level_rank(f32* out_par_sec) const {
    const f32 par = (level.mode == LevelMode::Flight6DoF) ? 240.0f : 300.0f;
    if (out_par_sec) *out_par_sec = par;
    f32 ally_ratio   = targets.empty() ? 1.0f : (static_cast<f32>(allies_count()) / static_cast<f32>(targets.size()));
    f32 secret_ratio = level.secrets.empty() ? 1.0f : (static_cast<f32>(secrets_found_count()) / static_cast<f32>(level.secrets.size()));
    f32 pts = 0.0f;
    pts += ally_ratio * 40.0f;
    pts += secret_ratio * 25.0f;
    pts += (sim_time <= par) ? 20.0f : (sim_time <= par * 1.5f ? 12.0f : 5.0f);
    pts += (lives_lost_in_level == 0u) ? 15.0f : (lives_lost_in_level == 1u ? 7.0f : 0.0f);
    if (pts >= 85.0f && lives_lost_in_level == 0u) return 'S';
    if (pts >= 70.0f) return 'A';
    if (pts >= 50.0f) return 'B';
    return 'C';
}

const TargetEntity* GameWorld::active_boss() const {
    if (level.is_pacman_secret) return nullptr;  // Santa is one of the 4 Pac-Land chasers, not a boss encounter.
    for (const auto& t : targets) {
        if (is_boss_cast(t.kind) && !t.is_ally) {
            return &t;
        }
    }
    return nullptr;
}

void GameWorld::toggle_special_fx(u32 slot_1_to_8) {
    if (slot_1_to_8 == 8u) {
        // F4: Cycle cleanly through all 7 Reality-Bending Modes (Snowstorm -> Noir -> Flat 2D -> 8-Bit -> CRT -> Trip -> Disco -> Off!)
        static constexpr u32 kCycleOrder[7] = {5u, 6u, 7u, 1u, 2u, 3u, 4u};
        fx_8bit_timer = fx_crt_test_timer = fx_halluc_timer = fx_disco_timer = 0.0f;
        fx_snow_timer = fx_noir_timer = fx_2d_timer = 0.0f;
        if (fx_cycle_cursor < 7u) {
            u32 next_slot = kCycleOrder[fx_cycle_cursor++];
            toggle_special_fx(next_slot);
        } else {
            fx_cycle_cursor     = 0u;
            pickup_banner_timer = 2.4f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "ALL REALITY FX OFF - PURE HDR!");
        }
        return;
    }
    pickup_banner_timer = 3.0f;
    if (slot_1_to_8 == 1u) {
        if (fx_8bit_timer > 0.0f) {
            fx_8bit_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "8-BIT MODE OFF - BACK TO HDR!");
        } else {
            fx_8bit_timer = 11.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "8-BIT MODE ACTIVATED! (11S)");
        }
    } else if (slot_1_to_8 == 2u) {
        if (fx_crt_test_timer > 0.0f) {
            fx_crt_test_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "OLD TV MODE OFF!");
        } else {
            fx_crt_test_timer = 12.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "CLASSIC VINTAGE CRT TV MODE! (12S)");
        }
    } else if (slot_1_to_8 == 3u) {
        if (fx_halluc_timer > 0.0f) {
            fx_halluc_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "HALLUCINATION MODE OFF!");
        } else {
            fx_halluc_timer = 8.5f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "HALLUCINATION MODE! 8.5S SUGAR RUSH!");
        }
    } else if (slot_1_to_8 == 4u) {
        if (fx_disco_timer > 0.0f) {
            fx_disco_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "DISCO BALL RETRACTING!");
        } else {
            fx_disco_timer = 14.0f;
            Vec3 p = (level.mode == LevelMode::OnFootFPS) ? fps.pos : dof6.pos;
            Vec3 fwd = curr_cam_rot.forward();
            disco_anchor_pos = {p.x + fwd.x * 7.0f, p.y + 13.0f, p.z + fwd.z * 7.0f};
            disco_ball_pos   = disco_anchor_pos;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "ELF DJ PARTY! 14S DISCO BALL!");
        }
    } else if (slot_1_to_8 == 5u) {
        if (fx_snow_timer > 0.0f) {
            fx_snow_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "BLIZZARD SNOWSTORM CLEARING!");
        } else {
            fx_snow_timer    = 12.0f;
            blizzard_wind_cd = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "BLIZZARD WHITEOUT SNOWSTORM! (12S)");
        }
    } else if (slot_1_to_8 == 6u) {
        if (fx_noir_timer > 0.0f) {
            fx_noir_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "1940S NOIR B&W OFF!");
        } else {
            fx_noir_timer = 12.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "1940S HOLIDAY NOIR B&W MODE! (12S)");
        }
    } else if (slot_1_to_8 == 7u) {
        if (fx_2d_timer > 0.0f) {
            fx_2d_timer = 0.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "FLAT 2D COMIC MODE OFF!");
        } else {
            fx_2d_timer = 12.0f;
            std::snprintf(pickup_banner, sizeof(pickup_banner), "FLAT 2D COMIC / PAPER MODE! (12S)");
        }
    }
}

u32 GameWorld::belt_slot_amount(BeltSlot slot) const {
    switch (slot) {
        case BeltSlot::MilkFlask:   return static_cast<u32>(belt_milk_reserve + 0.5f);
        case BeltSlot::SpringBoots: return belt_boots;
        case BeltSlot::TreatJar:    return belt_treat_jar;
        case BeltSlot::SuperCocoa:  return belt_cocoa;
        case BeltSlot::TurboClock:  return belt_clock;
        case BeltSlot::Count:       break;
    }
    return 0u;
}

bool GameWorld::cycle_belt(i32 delta) {
    constexpr int kN = static_cast<int>(BeltSlot::Count);
    const int dir = (delta >= 0) ? 1 : -1;
    const int cur = static_cast<int>(belt_selected);
    // Smart Duke-3D skip: jump directly to the next populated slot if any item is stashed!
    for (int step = 1; step <= kN; ++step) {
        BeltSlot cand = static_cast<BeltSlot>((cur + dir * step + kN * 2) % kN);
        if (belt_slot_amount(cand) > 0u) {
            if (cand != belt_selected) {
                belt_selected = cand;
                emit_sfx(SfxKind::PickupChime, curr_cam_pos, {}, 0.36f, 1.15f + static_cast<f32>(static_cast<u8>(cand)) * 0.10f, true);
                return true;
            }
            return false;
        }
    }
    // All empty -> still step highlight cleanly so player can browse the 5 belt slots!
    belt_selected = static_cast<BeltSlot>((cur + dir + kN) % kN);
    emit_sfx(SfxKind::PickupChime, curr_cam_pos, {}, 0.25f, 0.95f, true);
    return true;
}

bool GameWorld::use_belt_slot(BeltSlot slot, const Config& cfg) {
    auto auto_advance = [&]() {
        if (belt_slot_amount(belt_selected) == 0u) {
            constexpr int kN = static_cast<int>(BeltSlot::Count);
            for (int step = 1; step < kN; ++step) {
                BeltSlot cand = static_cast<BeltSlot>((static_cast<int>(belt_selected) + step) % kN);
                if (belt_slot_amount(cand) > 0u) { belt_selected = cand; break; }
            }
        }
    };
    pickup_banner_timer = 2.6f;
    switch (slot) {
        case BeltSlot::MilkFlask: {
            if (belt_milk_reserve < 0.5f) {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "MILK FLASK EMPTY! COLLECT WARM MILK MUGS!");
                return false;
            }
            if (crumb_meter >= 99.5f) {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "CRUMB ENERGY ALREADY 100%%!");
                return false;
            }
            f32 sip = min_val(belt_milk_reserve, 100.0f - crumb_meter);
            crumb_meter       = min_val(100.0f, crumb_meter + sip);
            belt_milk_reserve = max_val(0.0f, belt_milk_reserve - sip);
            face_happy_timer  = 1.2f;
            emit_sfx(SfxKind::PickupChime, curr_cam_pos, {}, 0.92f, 1.12f, true);
            std::snprintf(pickup_banner, sizeof(pickup_banner), "SIPPED WARM MILK +%.0f%%! (FLASK %.0f%% LEFT)", sip, belt_milk_reserve);
            auto_advance();
            return true;
        }
        case BeltSlot::SpringBoots: {
            if (belt_boots == 0u) {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "NO SPRING BOOTS STASHED IN BELT!");
                return false;
            }
            --belt_boots;
            spring_boots_timer = max_val(spring_boots_timer, 15.0f);
            face_happy_timer   = 1.2f;
            emit_sfx(SfxKind::JumpPadBoing, curr_cam_pos, {}, 0.95f, 1.15f, true);
            std::snprintf(pickup_banner, sizeof(pickup_banner), "PEPPERMINT SPRING BOOTS ON! 15S SUPER-JUMP!");
            auto_advance();
            return true;
        }
        case BeltSlot::TreatJar: {
            if (belt_treat_jar == 0u) {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "NO TREAT JAR STASHED IN BELT!");
                return false;
            }
            --belt_treat_jar;
            f32 dur          = treat_jar_invincibility_sec(cfg.difficulty);
            invincible_timer = max_val(invincible_timer, dur);
            face_happy_timer = 1.5f;
            emit_sfx(SfxKind::TreatJarShimmer, curr_cam_pos, {}, 1.15f, 1.05f, true);
            std::snprintf(pickup_banner, sizeof(pickup_banner), "TREAT JAR POPPED! INVINCIBLE FOR %.0FS!", dur);
            auto_advance();
            return true;
        }
        case BeltSlot::SuperCocoa: {
            if (belt_cocoa == 0u) {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "NO SUPER HOT COCOA STASHED IN BELT!");
                return false;
            }
            --belt_cocoa;
            super_cocoa_timer = max_val(super_cocoa_timer, 10.0f);
            face_happy_timer  = 1.2f;
            emit_sfx(SfxKind::TreatJarShimmer, curr_cam_pos, {}, 0.95f, 1.20f, true);
            std::snprintf(pickup_banner, sizeof(pickup_banner), "SUPER HOT COCOA! 10S TURBO + 2X JOY!");
            auto_advance();
            return true;
        }
        case BeltSlot::TurboClock: {
            if (belt_clock == 0u) {
                std::snprintf(pickup_banner, sizeof(pickup_banner), "NO ELF TURBO CLOCK STASHED IN BELT!");
                return false;
            }
            --belt_clock;
            rapid_fire_timer = max_val(rapid_fire_timer, 12.0f);
            face_happy_timer = 1.2f;
            emit_sfx(SfxKind::PickupChime, curr_cam_pos, {}, 0.95f, 1.32f, true);
            std::snprintf(pickup_banner, sizeof(pickup_banner), "ELF TURBO CLOCK! 12S 2.1X RAPID FIRE!");
            auto_advance();
            return true;
        }
        case BeltSlot::Count:
            break;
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

void GameWorld::set_third_person(bool enable, bool show_banner) {
    third_person = enable;
    if (show_banner) {
        pickup_banner_timer = 2.2f;
        std::snprintf(pickup_banner, sizeof(pickup_banner), "%s",
                      enable ? (level.mode == LevelMode::Flight6DoF ? "3RD-PERSON CHASE CAM! [V]" : "3RD-PERSON GINGERBREAD CAM! [V]")
                             : "1ST-PERSON COCKPIT CAM! [V]");
    }
}

Vec3 GameWorld::interpolated_view_pos(f32 alpha) const {
    Vec3 eye = interpolated_cam_pos(alpha);
    if (eaten_phase != EatenPhase::Alive) return eye;  // Cinematic 3D Chomp-Cam already placed in curr_cam_pos!
    Vec3 shake_off{};
    if (quake_shake > 0.01f) {
        f32 amp = quake_shake * ((level.mode == LevelMode::Flight6DoF) ? 0.42f : 0.22f);
        shake_off = {
            std::sin(sim_time * 47.0f) * amp,
            std::cos(sim_time * 53.0f) * amp * 0.85f,
            std::sin(sim_time * 41.0f + 1.3f) * amp
        };
    }
    f32  tp  = lerp_val(prev_tp_t, curr_tp_t, alpha);
    if (tp < 0.005f || zoom_mag > 1.45f) return eye + shake_off;   // Auto-snap to crisp 1st-person scope glass while zooming!

    Quat rot = interpolated_cam_rot(alpha);
    Vec3 f   = rot.forward();
    Vec3 r   = rot.right();
    Vec3 u   = rot.up();

    // Over-the-shoulder FPS camera OR Panoramic Star-Fox 6DoF Chase Camera!
    Vec3 want = (level.mode == LevelMode::OnFootFPS)
                    ? (eye - f * (3.35f * tp) + r * (0.62f * tp) + u * (0.34f * tp))
                    : (eye - f * (8.20f * tp) + u * (2.25f * tp));

    // Spring-Arm Wall-Clipping Raycast: glides cleanly forward in tight maze corridors -> NEVER clips walls!
    Vec3 delta = want - eye;
    f32  dist  = length(delta);
    if (dist < 0.02f) return want + shake_off;
    Vec3 ray_dir = delta * (1.0f / dist);
    f32  best_t  = dist;
    for (const auto& box : active_colliders) {
        f32 t = 0.0f;
        if (ray_vs_aabb(eye, ray_dir, best_t, box, t)) {
            best_t = t;
        }
    }
    f32 pad = (level.mode == LevelMode::OnFootFPS) ? 0.30f : 0.55f;
    f32 clamped_t = (best_t < dist) ? max_val(best_t - pad, 0.15f) : dist;
    return eye + ray_dir * clamped_t + shake_off;
}

f32 GameWorld::current_speed() const {
    return level.mode == LevelMode::OnFootFPS ? length(fps.vel) : length(dof6.vel);
}

void GameWorld::build_dynamic_mesh(
    const Vec3& cam_pos,
    const Quat& cam_rot,
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    f32 interp_alpha) const {
    verts.clear();
    indices.clear();

    // Demoscene Turbo #2 & #3: Camera-Cone Frustum + Distance Culling + Automatic >=28m Distance LOD!
    // Generous wide cone (168 deg + bounding sphere margin) keeps even 5120x1440 ultrawide 100% pop-free!
    const Vec3 cam_f = cam_rot.forward();
    auto in_view = [&](const Vec3& p, f32 rad, f32 max_d, f32& out_d) -> bool {
        Vec3 d = p - cam_pos;
        f32 d2 = length_sq(d);
        f32 lim = max_d + rad;
        if (d2 > lim * lim) return false;
        out_d = std::sqrt(d2);
        if (out_d <= rad + 4.5f) return true;
        return dot(d, cam_f) > (out_d * 0.08f - rad * 1.45f);
    };

    // 1. Toy-Story Sculpted Cast (with Overhead 3D Life Meters, Telegraphs, Frustum Cull & Distance LOD!)
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto& t = targets[i];
        bool is_boss = is_boss_cast(t.kind);
        f32 dist = 0.0f;
        if (!in_view(t.pos, is_boss ? 5.2f : max_val(t.radius * 2.4f, 2.2f), is_boss ? 240.0f : 135.0f, dist)) {
            continue;
        }
        ScopedMeshLod lod(dist >= 28.0f);
        Vec3 to_cam = cam_pos - t.pos;
        f32 yaw = (t.ai_state == EnemyAiState::Charge && !t.is_ally && t.kind != CastKind::NastyBird)
                      ? std::atan2(t.charge_dir.x, t.charge_dir.z)
                      : std::atan2(to_cam.x, to_cam.z);
        f32 anim = t.is_ally ? t.laugh_phase : (sim_time * 3.2f + static_cast<f32>(i));
        f32 joy_ratio = t.max_joy > 0.0f ? (t.joy / t.max_joy) : 0.0f;
        Vec3 draw_pos = t.pos;
        if ((pinata_phase == PinataPhase::Party || pinata_phase == PinataPhase::Loot) && !t.is_ally) {
            // Festive Posada circle dance: face the Pinata, hop joyfully to the beat & twirl!
            Vec3 to_pin = pinata_anchor_pos - t.pos;
            yaw  = std::atan2(to_pin.x, to_pin.z) + std::sin(sim_time * 5.2f + static_cast<f32>(i)) * 0.55f;
            anim = t.laugh_phase;
            draw_pos.y += std::fabs(std::sin(sim_time * 10.5f + static_cast<f32>(i) * 0.85f)) * 0.62f;
        } else if (pinata_phase == PinataPhase::Recover && !t.is_ally) {
            yaw += std::sin(sim_time * 6.5f + static_cast<f32>(i)) * 0.65f;
        } else if (disco_drop_t > 0.05f) {
            draw_pos.y += std::fabs(std::sin(sim_time * 6.49f + static_cast<f32>(i) * 0.8f)) * 0.48f * disco_drop_t;
        }
        sculpt_character(verts, indices, t.kind, draw_pos, yaw, anim, joy_ratio, t.is_ally, t.ai_state, t.hit_flash, t.boss_phase, t.armor_tier);
    }

    // 1A-2. Live Dodgeable 3D Enemy Projectiles, Player Confetti Grenades & PartyMatch Tracers!
    for (const auto& pr : projectiles) {
        if (!pr.from_ally && pr.owner_id >= 0 &&
            static_cast<std::size_t>(pr.owner_id) < targets.size() &&
            targets[static_cast<std::size_t>(pr.owner_id)].is_ally) continue;
        f32 dist = 0.0f;
        if (!in_view(pr.pos, pr.radius + 0.6f, 120.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 28.0f);
        sculpt_projectile(verts, indices, pr.kind, pr.pos, sim_time);
    }

    // 1A-3. Colorful Shimmering 3D Soap Bubbles & Pop Sparkle Rings from the Bubble-Blower Jetpack!
    for (const auto& b : bubbles) {
        f32 dist = 0.0f;
        if (!in_view(b.pos, b.radius + 0.35f, 80.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 22.0f);
        f32 pop_t = b.popped ? clamp_val(b.age / max_val(b.max_age, 0.01f), 0.0f, 1.0f) : 0.0f;
        sculpt_soap_bubble(verts, indices, b.pos, b.radius, b.hue, b.popped, pop_t);
    }

    // 1A-4. Live Roof-Aware 3D Falling Snowflakes (Outdoor snowy levels OR magical Blizzard Whiteout FX Mode!)
    const bool fx_blizzard_on = (fx_snow_timer > 0.0f);
    if (level_has_falling_snow(level.level_index) || fx_blizzard_on) {
        const bool is_6dof_snow = (level.mode == LevelMode::Flight6DoF);
        const bool blizzard     = fx_blizzard_on || (level.level_index == 2u || level.level_index == 7u || level.level_index == 8u);
        const int  flake_count  = fx_blizzard_on ? 380 : (is_6dof_snow ? 240 : (blizzard ? 225 : 180));
        const f32  span_xz      = fx_blizzard_on ? 26.0f : (is_6dof_snow ? 48.0f : 34.0f);
        const f32  span_y       = fx_blizzard_on ? 15.0f : (is_6dof_snow ? 30.0f : 18.0f);
        const f32  fall_spd     = fx_blizzard_on ? 6.2f : (is_6dof_snow ? (blizzard ? 5.2f : 4.0f) : (blizzard ? 3.5f : 2.5f));
        const f32  wind_x       = fx_blizzard_on ? 4.85f : (blizzard ? 1.85f : 0.75f);
        const Vec3 cam_r        = cam_rot.right();
        const Vec3 cam_u        = cam_rot.up();
        const Vec3 nrm          = -cam_f;
        const f32  mat_snow     = static_cast<f32>(MAT_POWDER_SNOW);

        auto wrap_centered = [](f32 val, f32 center, f32 span) -> f32 {
            f32 d = std::fmod(val - center + span * 0.5f, span);
            if (d < 0.0f) d += span;
            return center - span * 0.5f + d;
        };

        for (int i = 0; i < flake_count; ++i) {
            u32 h = static_cast<u32>(i) * 2654435761u ^ 0x9E3779B9u;
            f32 rx = static_cast<f32>(h & 0x3FFu) * (span_xz / 1024.0f);
            f32 ry = static_cast<f32>((h >> 10) & 0x3FFu) * (span_y / 1024.0f);
            f32 rz = static_cast<f32>((h >> 20) & 0x3FFu) * (span_xz / 1024.0f);
            f32 ph = static_cast<f32>((h >> 5) & 0xFFu) * 0.0245f;
            f32 spd_var = 0.78f + static_cast<f32>(i % 5) * 0.11f;

            f32 fx = wrap_centered(rx + sim_time * wind_x + std::sin(sim_time * 1.35f + ph) * 1.45f, cam_pos.x, span_xz);
            f32 fy = wrap_centered(ry - sim_time * fall_spd * spd_var,                               cam_pos.y + (is_6dof_snow ? 0.0f : 3.5f), span_y);
            f32 fz = wrap_centered(rz + std::cos(sim_time * 1.15f + ph * 1.3f) * 1.25f,              cam_pos.z, span_xz);
            if (!is_6dof_snow && fy < 0.15f) continue;

            Vec3 p{fx, fy, fz};
            Vec3 d = p - cam_pos;
            f32 z_fwd = dot(d, cam_f);
            if (z_fwd < 1.35f || z_fwd > (is_6dof_snow ? 34.0f : 22.0f)) continue;
            if (std::fabs(dot(d, cam_r)) > z_fwd * 1.55f + 1.5f) continue;

            // Keep ambient snow outside covered roofs, while Blizzard FX swirls magically even indoors!
            if (!is_6dof_snow && !fx_blizzard_on) {
                bool under_roof = false;
                for (const auto& box : level.colliders) {
                    if (box.min.y > fy && box.min.y < fy + 7.5f && (box.max.y - box.min.y) < 3.5f &&
                        fx >= box.min.x && fx <= box.max.x && fz >= box.min.z && fz <= box.max.z) {
                        under_roof = true;
                        break;
                    }
                }
                if (under_roof) continue;
            }

            // Crisp camera-facing crystalline diamond snowflake (2 outward CCW triangles, sparkling HDR ice-white!)
            f32 sz = (is_6dof_snow ? 0.105f : 0.068f) * (0.75f + static_cast<f32>(i % 4) * 0.18f);
            f32 spin = sim_time * 2.4f + ph * 4.0f;
            Vec3 dr = (cam_r * std::cos(spin) + cam_u * std::sin(spin)) * sz;
            Vec3 du = (cam_u * std::cos(spin) - cam_r * std::sin(spin)) * sz;
            f32 tw = 1.35f + 0.65f * std::sin(sim_time * 5.0f + ph * 6.0f);

            u32 base = static_cast<u32>(verts.size());
            Vec3 q[4] = {p - dr, p + du, p + dr, p - du};
            for (int k = 0; k < 4; ++k) {
                verts.push_back({q[k].x, q[k].y, q[k].z, mat_snow, nrm.x, nrm.y, nrm.z, tw, 0.94f, 0.98f, 1.00f, -2.0f});
            }
            indices.push_back(base + 0); indices.push_back(base + 1); indices.push_back(base + 2);
            indices.push_back(base + 0); indices.push_back(base + 2); indices.push_back(base + 3);
        }
    }

    // 1B. Floating, Spinning Procedural Bonus Pickups (Candy, Confetti, Cream, Milk, 1-UP, Cocoa, Treat Jar & Bubble Jetpack!).
    for (std::size_t i = 0; i < pickups.size(); ++i) {
        const auto& pk = pickups[i];
        if (!pk.active) continue;
        f32 dist = 0.0f;
        if (!in_view(pk.cur_pos, 1.4f, 115.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 28.0f);
        f32 bob  = std::sin(sim_time * 3.0f + static_cast<f32>(i) * 0.9f) * 0.22f;
        f32 spin = sim_time * 2.1f + static_cast<f32>(i) * 0.7f;
        sculpt_pickup(verts, indices, pk.kind, pk.cur_pos + Vec3{0.0f, bob, 0.0f}, spin);
    }

    // 1C. Interactive World Situations (8-Bit Retro Gift, Rainbow Hallucination Plant, Elf DJ Booth, Pinata Switch & Lowering 3D Disco Ball!)
    for (const auto& sp : level.special_props) {
        if (sp.kind == SpecialPropKind::PinataStarSwitch && pinata_used_in_level) continue;  // Disappears after the level's 1 Pinata Party!
        f32 dist = 0.0f;
        if (!in_view(sp.pos, 2.8f, 145.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 28.0f);
        bool is_on = (sp.kind == SpecialPropKind::Retro8BitGift      && fx_8bit_timer > 0.0f) ||
                     (sp.kind == SpecialPropKind::HallucinationPlant && fx_halluc_timer > 0.0f) ||
                     (sp.kind == SpecialPropKind::ElfDjBooth         && fx_disco_timer > 0.0f) ||
                     (sp.kind == SpecialPropKind::BlizzardCrystal    && fx_snow_timer > 0.0f) ||
                     (sp.kind == SpecialPropKind::NoirFilmReel       && fx_noir_timer > 0.0f) ||
                     (sp.kind == SpecialPropKind::RetroTvConsole     && fx_crt_test_timer > 0.0f) ||
                     (sp.kind == SpecialPropKind::PinataStarSwitch   && pinata_phase != PinataPhase::Idle) ||
                     (sp.kind == SpecialPropKind::Comic2dBook        && fx_2d_timer > 0.0f);
        sculpt_special_prop(verts, indices, sp.kind, sp.pos, sim_time, is_on);
    }
    if (disco_drop_t > 0.02f) {
        f32 dist = 0.0f;
        if (in_view(disco_ball_pos, 4.0f, 180.0f, dist)) {
            ScopedMeshLod lod(dist >= 36.0f);
            f32 beat = 0.5f + 0.5f * std::sin(sim_time * 12.98f);
            sculpt_disco_ball(verts, indices, disco_anchor_pos, disco_ball_pos, sim_time * 1.95f, beat);
        }
    }
    if (pinata_phase == PinataPhase::Party && pinata_drop_t > 0.02f) {
        f32 dist = 0.0f;
        if (in_view(pinata_pos, 6.0f, 320.0f, dist)) {
            f32 beat   = 0.5f + 0.5f * std::sin(sim_time * 14.4f);
            f32 crack_glow = clamp_val(1.0f - (pinata_hp / max_val(pinata_max_hp, 1.0f)), 0.0f, 1.0f) * 0.45f;
            sculpt_pinata(verts, indices, pinata_anchor_pos, pinata_pos, pinata_spin_angle,
                          pinata_swing_x, pinata_swing_z, min_val(1.0f, pinata_hit_flash + crack_glow), beat);
        }
    }
    // Glowing Mexican Posada Fiesta Dance Floor Rings RIGHT WHERE THE PARTY IS!
    if ((pinata_phase == PinataPhase::Party || pinata_phase == PinataPhase::Loot) && level.mode == LevelMode::OnFootFPS) {
        Vec3 fc{pinata_anchor_pos.x, 0.14f, pinata_anchor_pos.z};
        f32  a  = sim_time * 1.4f;
        Vec3 rr{std::cos(a), 0.0f, -std::sin(a)};
        Vec3 rf{std::sin(a), 0.0f,  std::cos(a)};
        mesh_add_torus_ring(verts, indices, fc, rr, rf,  6.0f, 0.16f, 24, 4, {1.00f, 0.18f, 0.68f}, MAT_ORNAMENT_BRASS, 5.2f);
        mesh_add_torus_ring(verts, indices, fc, rf, rr, 11.5f, 0.14f, 28, 4, {1.00f, 0.86f, 0.18f}, MAT_ORNAMENT_BRASS, 4.6f);
        mesh_add_torus_ring(verts, indices, fc, rr, rf, 17.0f, 0.12f, 32, 4, {0.16f, 0.94f, 1.00f}, MAT_ORNAMENT_BRASS, 4.2f);
    }

    // 1C-2. Shimmering Hidden Ultra-Secret Pac-Man Portal Ring (on L1..L10) & Edible 3D Pac-Man Candies (inside Secret Maze!)
    if (level.has_ultra_secret_portal && !ultra_secret_used) {
        f32 dist = 0.0f;
        Vec3 pp = level.ultra_secret_portal_pos + Vec3{0.0f, 1.35f, 0.0f};
        if (in_view(pp, 3.0f, 120.0f, dist)) {
            f32 a = sim_time * 3.0f;
            Vec3 pr{std::cos(a), 0.0f, -std::sin(a)};
            Vec3 pc{0.55f + 0.45f * std::cos(a), 0.55f + 0.45f * std::cos(a + 2.1f), 0.55f + 0.45f * std::cos(a + 4.2f)};
            mesh_add_torus_ring(verts, indices, pp, pr, {0, 1, 0}, 1.55f, 0.14f, 16, 5, pc, MAT_ORNAMENT_BRASS, 6.2f);
            sculpt_plasma_portal(verts, indices, pp, pr, {0, 1, 0}, 1.42f, pc);
            mesh_add_sphere(verts, indices, pp, {0.46f, 0.46f, 0.24f}, 9, 6, {1.0f, 0.88f, 0.14f}, MAT_ORNAMENT_BRASS, 5.5f, -2.0f);
        }
    }
    // M9 Cozy Rising Woodsmoke Plumes above nearby Gingerbread Cottage Chimneys (hidden while whole world is collapsed!)
    if (level.mode == LevelMode::OnFootFPS && !level.is_pacman_secret && world_collapse_t() < 0.08f) {
        for (std::size_t ch = 0; ch < level.chimney_tops.size(); ++ch) {
            f32 dist = 0.0f;
            if (!in_view(level.chimney_tops[ch] + Vec3{0.0f, 2.2f, 0.0f}, 3.2f, 125.0f, dist)) continue;
            sculpt_chimney_smoke(verts, indices, level.chimney_tops[ch], sim_time, static_cast<u32>(ch * 13u + 7u));
        }
    }
    if (level.is_pacman_secret) {
        for (std::size_t ci = 0; ci < pac_candies.size(); ++ci) {
            const auto& c = pac_candies[ci];
            if (!c.active) continue;
            f32 dist = 0.0f;
            if (!in_view(c.pos, 1.2f, 95.0f, dist)) continue;
            f32 h = sim_time * 2.2f + static_cast<f32>(ci) * 0.35f;
            f32 bob = std::sin(sim_time * 4.5f + static_cast<f32>(ci)) * 0.14f;
            Vec3 cp = c.pos + Vec3{0.0f, bob, 0.0f};
            if (c.power) {
                Vec3 rc{0.55f + 0.45f * std::cos(h), 0.55f + 0.45f * std::cos(h + 2.1f), 0.55f + 0.45f * std::cos(h + 4.2f)};
                mesh_add_sphere(verts, indices, cp, {0.52f, 0.52f, 0.52f}, 9, 6, rc, MAT_ORNAMENT_BRASS, 7.2f, -2.0f);
                mesh_add_torus_ring(verts, indices, cp, {1, 0, 0}, {0, 0, 1}, 0.72f, 0.07f, 12, 4, {1.0f, 0.90f, 0.22f}, MAT_ORNAMENT_BRASS, 6.0f);
            } else {
                Vec3 pc = (ci % 2 == 0) ? Vec3{1.0f, 0.88f, 0.20f} : Vec3{1.0f, 0.28f, 0.84f};
                mesh_add_sphere(verts, indices, cp, {0.26f, 0.26f, 0.26f}, 6, 4, pc, MAT_CANDY_CANE, 4.4f, -2.0f);
            }
        }
    }

    // 1D. Spinning Ornate 3D Holiday Keys (with Towering Color-Coded Sky-Beacon Spires!) & Physically Sliding Locked Doors!
    const bool fps_key_spire = (level.mode == LevelMode::OnFootFPS);
    for (std::size_t k = 0; k < level.keys.size() && k < key_collected.size(); ++k) {
        if (key_collected[k]) continue;
        f32 dist = 0.0f;
        Vec3 cull_c = fps_key_spire ? (level.keys[k].pos + Vec3{0.0f, 5.0f, 0.0f}) : level.keys[k].pos;
        if (!in_view(cull_c, fps_key_spire ? 13.0f : 6.5f, 240.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 48.0f);
        f32 bob = std::sin(sim_time * 3.2f + static_cast<f32>(k)) * 0.25f;
        Vec3 kpos = level.keys[k].pos + Vec3{0.0f, bob, 0.0f};
        sculpt_holiday_key(verts, indices, level.keys[k].color, kpos, sim_time * 2.2f, fps_key_spire);
        if (!fps_key_spire) {
            Vec3 kcol = key_color_rgb(level.keys[k].color);
            f32 hr = 3.2f + 0.55f * std::sin(sim_time * 3.6f + static_cast<f32>(k));
            f32 ang = sim_time * 1.4f;
            Vec3 ar{std::cos(ang), 0.0f, -std::sin(ang)};
            mesh_add_torus_ring(verts, indices, kpos, {1, 0, 0}, {0, 0, 1}, hr, 0.14f, 18, 5, kcol, MAT_ORNAMENT_BRASS, 5.4f);
            mesh_add_torus_ring(verts, indices, kpos, ar, {0, 1, 0}, hr * 0.84f, 0.11f, 16, 4, kcol, MAT_ORNAMENT_BRASS, 4.8f);
        }
    }
    for (std::size_t d = 0; world_collapse_t() < 0.10f && d < level.locked_doors.size() && d < door_open_t.size(); ++d) {
        if (door_open_t[d] >= 0.99f) continue;
        const auto& ld = level.locked_doors[d];
        Vec3 lift{0.0f, door_open_t[d] * ld.open_height, 0.0f};
        Vec3 mn = ld.closed_box.min + lift;
        Vec3 mx = ld.closed_box.max + lift;
        f32 dist = 0.0f;
        if (!in_view((mn + mx) * 0.5f, length(mx - mn) * 0.5f + 1.5f, 195.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 34.0f);
        sculpt_locked_door(verts, indices, mn, mx, ld.color, sim_time);
    }

    // 1D-2. 6DoF 3D Guide Pulse: sweeping wave of holographic chevron rings & forward cones along first 6 BFS segments!
    if (level.mode == LevelMode::Flight6DoF && !level.is_pacman_secret &&
        guide_pulse_timer > 0.0f && guide_path.size() >= 2u) {
        const f32 fade = clamp_val(guide_pulse_timer / 1.5f, 0.0f, 1.0f);
        const std::size_t seg_count = min_val(guide_path.size() - 1u, static_cast<std::size_t>(6u));
        const std::size_t v_start = verts.size();
        for (std::size_t s = 0; s < seg_count; ++s) {
            Vec3 a = guide_path[s];
            Vec3 b = guide_path[s + 1u];
            Vec3 seg = b - a;
            f32 slen = length(seg);
            if (slen < 1.0f) continue;
            Vec3 dir = seg * (1.0f / slen);
            Vec3 ref = (std::fabs(dir.y) < 0.85f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
            Vec3 ar  = normalize_or(cross(ref, dir), {1.0f, 0.0f, 0.0f});
            Vec3 au  = normalize_or(cross(dir, ar),  {0.0f, 1.0f, 0.0f});
            static constexpr f32 kFracs[2] = {0.36f, 0.72f};
            for (int fi = 0; fi < 2; ++fi) {
                Vec3 p = a + seg * kFracs[fi];
                f32 dist = 0.0f;
                if (length_sq(p - cam_pos) < 4.5f * 4.5f) continue;
                if (!in_view(p, 3.2f, 220.0f, dist)) continue;
                f32 phase = static_cast<f32>(s) * 2.0f + static_cast<f32>(fi);
                f32 wave  = 0.45f + 0.55f * (0.5f + 0.5f * std::sin(sim_time * 6.5f - phase * 0.95f));
                f32 em    = (2.8f + 4.4f * wave) * fade;
                Vec3 col  = lerp(guide_color, {1.0f, 1.0f, 1.0f}, wave * 0.34f) * (0.45f + 0.55f * fade);
                mesh_add_torus_ring(verts, indices, p, ar, au, 2.3f * (0.85f + 0.20f * wave), 0.16f, 14, 4, col, MAT_ORNAMENT_BRASS, em);
                mesh_add_cylinder(verts, indices, p - dir * 0.8f, p + dir * 2.1f, 0.95f, 0.0f, 8, col, MAT_ORNAMENT_BRASS, em * 1.15f, -2.0f);
            }
        }
        for (std::size_t vi = v_start; vi < verts.size(); ++vi) verts[vi].rough_hint = -2.0f;
    }

    // 1E. M5/M10.3 Doom & Duke-3D Interactive Toys: Jump-Pads, Elevators, Cracked Walls, Explosive Barrels & Swirling Teleporters!
    for (const auto& jp : level.jump_pads) {
        f32 dist = 0.0f;
        if (!in_view(jp.pos, jp.radius + 1.5f, 130.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 30.0f);
        sculpt_jump_pad(verts, indices, jp.pos, jp.radius, sim_time);
    }
    for (const auto& tp : level.teleporters) {
        f32 d1 = 0.0f, d2 = 0.0f;
        if (in_view(tp.src_pos, 2.2f, 145.0f, d1)) {
            ScopedMeshLod lod(d1 >= 32.0f);
            sculpt_teleporter_pad(verts, indices, tp.src_pos, false, sim_time);
        }
        if (in_view(tp.dst_pos, 2.2f, 145.0f, d2)) {
            ScopedMeshLod lod(d2 >= 32.0f);
            sculpt_teleporter_pad(verts, indices, tp.dst_pos, true, sim_time);
        }
    }
    for (const auto& br : barrels) {
        if (br.exploded) continue;
        f32 dist = 0.0f;
        if (!in_view(br.pos + Vec3{0.0f, 0.8f, 0.0f}, 1.8f, 145.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 30.0f);
        sculpt_explosive_barrel(verts, indices, br.pos, br.is_seismic, br.igniting, br.hit_flash, sim_time);
    }
    for (std::size_t ei = 0; ei < level.elevators.size() && ei < elev_y.size(); ++ei) {
        const auto& el = level.elevators[ei];
        f32 ey = lerp_val(elev_prev_y[ei], elev_y[ei], interp_alpha);
        Vec3 ctr{el.base_pos.x, ey, el.base_pos.z};
        f32 dist = 0.0f;
        if (!in_view(ctr, el.travel_y + 3.5f, 160.0f, dist)) continue;
        ScopedMeshLod lod(dist >= 34.0f);
        sculpt_elevator_platform(verts, indices, ctr, el.half_ext, el.base_pos.y, el.travel_y, sim_time);
    }
    for (std::size_t cw = 0; world_collapse_t() < 0.10f && cw < level.crack_walls.size() && cw < crack_broken.size(); ++cw) {
        if (crack_broken[cw]) continue;
        const auto& w = level.crack_walls[cw];
        Vec3 ctr = (w.box.min + w.box.max) * 0.5f;
        f32 dist = 0.0f;
        if (!in_view(ctr, length(w.box.max - w.box.min) * 0.6f + 1.5f, 145.0f, dist)) continue;
        f32 dmg_r = clamp_val(1.0f - (crack_hp[cw] / 100.0f), 0.0f, 1.0f);
        sculpt_crack_wall(verts, indices, w.box.min, w.box.max, dmg_r, sim_time);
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
            } else if (last_pulse.weapon == WeaponSlot::ConfettiGrenadeLauncher) {
                mesh_add_sphere(verts, indices, last_pulse.start, {0.28f * fade, 0.28f * fade, 0.28f * fade}, 7, 5, {1.0f, 0.32f, 0.86f}, MAT_TOY_ENAMEL, 4.5f * fade);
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

    // 2B. Explosive 3D Rainbow Confetti Grenade Burst Clouds & Shockwave Rings!
    const Vec3 cb_pal[6] = {{1.0f, 0.12f, 0.32f}, {1.0f, 0.82f, 0.10f}, {0.16f, 0.94f, 0.42f}, {0.16f, 0.88f, 1.0f}, {0.98f, 0.22f, 0.88f}, {1.0f, 0.52f, 0.12f}};
    for (const auto& cb : confetti_bursts) {
        f32 t    = clamp_val(cb.age / max_val(cb.max_age, 0.01f), 0.0f, 1.0f);
        f32 fade = 1.0f - t;
        f32 rad  = 0.8f + t * 5.8f;
        mesh_add_torus_ring(verts, indices, cb.pos, {1, 0, 0}, {0, 0, 1}, rad, max_val(0.06f, 0.26f * fade), 14, 4, {1.0f, 0.84f, 0.22f}, MAT_ORNAMENT_BRASS, 5.5f * fade);
        for (int k = 0; k < 20; ++k) {
            f32 fk = static_cast<f32>(k);
            f32 az = fk * 2.39996f + static_cast<f32>(cb.seed % 19u);
            f32 el = -0.35f + static_cast<f32>(k % 7) * 0.24f;
            f32 spd = (3.6f + static_cast<f32>((k * 5) % 4) * 1.45f) * t;
            Vec3 cp = cb.pos + Vec3{std::cos(az) * std::cos(el) * spd, std::sin(el) * spd + 1.4f * t - 2.6f * t * t, std::sin(az) * std::cos(el) * spd};
            f32 sp = sim_time * 11.0f + fk;
            Vec3 r{std::cos(sp), std::sin(sp) * 0.5f, -std::sin(sp)};
            Vec3 u{0.0f, 1.0f, 0.0f};
            mesh_add_oriented_box(verts, indices, cp, normalize_or(r), u, normalize_or(cross(r, u)), {0.22f * fade, 0.11f * fade, 0.03f}, cb_pal[k % 6], MAT_TOY_ENAMEL, 4.4f * fade);
        }
    }

    // 2C. Flying 3D Baked Gingerbread Crumbs, Icing Chunks & Gumdrop Buttons during Chomp-Cam!
    for (const auto& cp : eaten_crumbs) {
        f32 fade = clamp_val(1.0f - (cp.age / max_val(cp.max_age, 0.01f)), 0.1f, 1.0f);
        Vec3 col{
            static_cast<f32>((cp.rgb >> 16) & 0xFFu) / 255.0f,
            static_cast<f32>((cp.rgb >> 8)  & 0xFFu) / 255.0f,
            static_cast<f32>(cp.rgb         & 0xFFu) / 255.0f
        };
        f32 r = cp.radius * (0.45f + 0.55f * fade);
        mesh_add_sphere(verts, indices, cp.pos, {r, r * 0.85f, r}, 6, 4, col, MAT_GINGERBREAD, 0.35f * fade, -1.0f);
    }

    // 2C-2. M6 Persistent 3D Snow / Confetti / Whipped-Cream Splat Decals (ring-buffered, zero Z-fighting!)
    for (const auto& dc : decals) {
        f32 dist = 0.0f;
        if (!in_view(dc.pos, dc.radius + 0.35f, 95.0f, dist)) continue;
        f32 rem = dc.max_age - dc.age;
        f32 fade = clamp_val(rem / 2.5f, 0.0f, 1.0f);
        sculpt_splat_decal(verts, indices, dc.pos, dc.normal, dc.radius, dc.kind, dc.seed, fade);
    }

    // 2D. Live M2 16-Player PartyMatch Remote Gingerbreads & 6DoF Pterodactyl Riders!
    if (party.role != PartyRole::Off) {
        static constexpr u32 kSlotRgb[8] = {
            0xFFD433u, 0x2CEEFFu, 0xFF3478u, 0x30FF78u,
            0xB84CFFu, 0xFF8C24u, 0x4C9BFFu, 0xFF4CE8u
        };
        for (u8 i = 0; i < kMaxPartyPlayers; ++i) {
            const auto& pp = party.players[i];
            if (!pp.active || (!party.dedicated_srv && i == party.local_id)) continue;
            Vec3 rpos = lerp(pp.prev_pos, pp.pos, interp_alpha);
            bool inv_glow = (pp.state != PartyPlayerState::Competing) || (pp.invinc_timer > 0.0f);
            WeaponSlot ws = static_cast<WeaponSlot>(min_val(static_cast<u32>(pp.weapon_slot), 4u));
            f32 spd = length(pp.vel);
            if (party.arena_mode == LevelMode::Flight6DoF) {
                sculpt_pterodactyl_rider(verts, indices, rpos, pp.rot, sim_time + static_cast<f32>(i) * 0.4f, spd, ws, 0.0f, inv_glow);
            } else {
                f32 dance_y = (pp.state == PartyPlayerState::LaughingTag) ? std::fabs(std::sin(sim_time * 12.0f + i)) * 0.45f : 0.0f;
                f32 dance_yaw = (pp.state == PartyPlayerState::LaughingTag) ? (pp.yaw + sim_time * 8.0f) : pp.yaw;
                sculpt_gingerbread_hero(verts, indices, rpos - Vec3{0.0f, 0.55f - dance_y, 0.0f},
                                        dance_yaw, pp.pitch, pp.anim_phase, spd, 0.0f, ws, 0.0f,
                                        sim_time + static_cast<f32>(i), inv_glow, false, false);
            }
            // Bright color-coded player slot ring + overhead Joy-Tag meter!
            u32 rgb = kSlotRgb[i & 7u];
            Vec3 sc{static_cast<f32>((rgb >> 16) & 0xFFu) / 255.0f, static_cast<f32>((rgb >> 8) & 0xFFu) / 255.0f, static_cast<f32>(rgb & 0xFFu) / 255.0f};
            f32 halo_y = (party.arena_mode == LevelMode::Flight6DoF) ? 1.55f : 1.75f;
            mesh_add_torus_ring(verts, indices, rpos + Vec3{0.0f, halo_y, 0.0f}, {1, 0, 0}, {0, 0, 1},
                                pp.state == PartyPlayerState::Competing ? 0.42f : 0.65f, 0.06f, 10, 4,
                                sc, MAT_ORNAMENT_BRASS, pp.state == PartyPlayerState::Competing ? 3.2f : 6.0f);
            // Overhead remaining seriousness bar (shrinks as you fill their Joy Meter!)
            f32 rem = clamp_val(1.0f - (pp.joy_meter / 100.0f), 0.0f, 1.0f);
            f32 bw  = 0.72f;
            Vec3 mr = cam_rot.right();
            Vec3 mu = cam_rot.up();
            Vec3 mf = -cam_rot.forward();
            Vec3 bar_p = rpos + Vec3{0.0f, halo_y + 0.35f, 0.0f};
            mesh_add_oriented_box(verts, indices, bar_p, mr, mu, mf, {bw * 0.52f, 0.09f, 0.03f}, {0.06f, 0.06f, 0.10f}, MAT_TOY_ENAMEL, 0.2f);
            if (rem > 0.02f) {
                f32 fw = bw * rem;
                mesh_add_oriented_box(verts, indices, bar_p - mr * ((bw - fw) * 0.5f) + mf * 0.02f, mr, mu, mf,
                                      {fw * 0.5f, 0.065f, 0.03f}, sc, MAT_ORNAMENT_BRASS, 3.8f);
            }
        }
    }

    // 3. 1st-Person Weapon/Cockpit OR 3rd-Person Playable Gingerbread Man / Full Pterodactyl Rider!
    if (eaten_phase != EatenPhase::Alive) {
        // Show Gingerbread Man shrinking into crumbs during first 0.55s of 3D Chomp-Cam!
        if (eaten_phase == EatenPhase::ChompCam3D && eaten_timer < 0.55f && level.mode == LevelMode::OnFootFPS) {
            sculpt_gingerbread_hero(verts, indices, eaten_spot - Vec3{0.0f, fps.radius + eaten_timer * 0.9f, 0.0f},
                                    fps.yaw + eaten_timer * 7.5f, 0.0f, 0.0f, 0.0f, 0.4f, active_weapon, 0.0f,
                                    sim_time, false, has_jetpack, false);
        }
        if (world_collapse_t() > 0.001f) {
            for (auto& v : verts) if (v.rough_hint >= -0.5f) v.rough_hint += 100.0f;
        }
        return;
    }
    bool scoped = (zoom_mag > 1.45f);
    f32 tp = scoped ? 0.0f : lerp_val(prev_tp_t, curr_tp_t, interp_alpha);
    bool is_3p = (tp > 0.18f);
    sculpt_weapon_viewmodel(verts, indices, active_weapon, cam_pos, cam_rot, sim_time, weapon_recoil, !is_3p && !scoped, !scoped);
    if (is_3p) {
        Vec3 body_p = interpolated_body_pos(interp_alpha);
        if (level.mode == LevelMode::OnFootFPS) {
            sculpt_gingerbread_hero(verts, indices, body_p, fps.yaw, fps.pitch, fps.bob_phase,
                                    current_speed(), fps.crouch_t, active_weapon, weapon_recoil,
                                    sim_time, invincible_timer > 0.0f, has_jetpack, fps.jetpack_active);
        } else {
            sculpt_pterodactyl_rider(verts, indices, body_p, cam_rot, sim_time, current_speed(),
                                     active_weapon, weapon_recoil, invincible_timer > 0.0f);
        }
    } else if (level.mode == LevelMode::Flight6DoF) {
        sculpt_pterodactyl_cockpit(verts, indices, cam_pos, cam_rot, sim_time, current_speed());
    }
    // Tag all dynamic meshes (+100 rough_hint) during Whole-World Collapse (Pinata OR Earthquake!) so ONLY static world walls sink in pbr_vs!
    if (world_collapse_t() > 0.001f) {
        for (auto& v : verts) {
            if (v.rough_hint >= -0.5f) v.rough_hint += 100.0f;
        }
    }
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
    f32 base_fov = (level.mode == LevelMode::OnFootFPS) ? cfg.fov_fps : cfg.fov_6dof;
    f32 fov      = clamp_val(base_fov / max_val(zoom_mag, 1.0f), 14.0f, 130.0f);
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
    u32 rscale = clamp_val(cfg.render_scale_pct, 75u, 200u);
    u.flags_pad[0] =
        (level.mode == LevelMode::Flight6DoF ? 1u : 0u) |
        ((output_mode & 3u) << 1u) |
        ((peak10 & 0x1FFFu) << 3u) |
        (flares_enable ? (1u << 16u) : 0u) |
        (rt_enable ? (1u << 17u) : 0u) |
        (flip_y_for_vk ? (1u << 18u) : 0u) |
        (qual << 19u) |
        (cfg.fxaa_enabled ? (1u << 21u) : 0u) |
        (cfg.rcas_sharpen ? (1u << 22u) : 0u) |
        ((rscale & 0x1FFu) << 23u);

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
    // Live pulsing Mexican Posada Fiesta Spotlights radiating over the Pinata & Loot Pile!
    if ((pinata_phase == PinataPhase::Party || pinata_phase == PinataPhase::Loot) && lc + 2u <= 24u) {
        f32 a    = sim_time * 3.1f;
        f32 beat = 0.72f + 0.28f * std::sin(sim_time * 14.4f);
        Vec3 lp_c = (pinata_phase == PinataPhase::Party) ? pinata_pos : Vec3{pinata_anchor_pos.x, 3.2f, pinata_anchor_pos.z};
        f32 str   = (pinata_phase == PinataPhase::Party) ? max_val(pinata_drop_t, 0.4f) : 0.95f;
        u.light_pos_rad[lc] = Vec4(lp_c + Vec3{std::cos(a) * 3.8f, 0.8f, std::sin(a) * 3.8f}, 48.0f);
        u.light_col_int[lc] = Vec4({1.0f, 0.20f, 0.72f}, (40.0f + pinata_hit_flash * 28.0f) * str * beat);
        ++lc;
        u.light_pos_rad[lc] = Vec4(lp_c + Vec3{-std::cos(a) * 3.8f, 0.8f, -std::sin(a) * 3.8f}, 48.0f);
        u.light_col_int[lc] = Vec4({1.0f, 0.84f, 0.16f}, (40.0f + pinata_hit_flash * 28.0f) * str * beat);
        ++lc;
    }
    // Flickering Doom Crimson-Amber Seismic Emergency Pulse Light during Magnitude 9.5 Earthquake!
    if (quake_timer > 0.0f && lc < 24u) {
        f32 strobe = 0.55f + 0.45f * std::sin(sim_time * 18.0f);
        u.light_pos_rad[lc] = Vec4(cam_pos + Vec3{0.0f, 3.5f, 0.0f}, 42.0f);
        u.light_col_int[lc] = Vec4({1.0f, 0.36f, 0.08f}, 30.0f * strobe * max_val(quake_collapse_t, 0.35f));
        ++lc;
    }
    if (!confetti_bursts.empty() && lc < 24u) {
        const auto& cb = confetti_bursts.back();
        f32 f = clamp_val(1.0f - cb.age / max_val(cb.max_age, 0.01f), 0.0f, 1.0f);
        u.light_pos_rad[lc] = Vec4(cb.pos, 26.0f);
        u.light_col_int[lc] = Vec4({1.0f, 0.45f, 0.88f}, 42.0f * f);
        ++lc;
    }
    for (const auto& t : targets) {
        if (!t.is_ally || lc >= 24u) continue;
        if (length_sq(t.pos - cam_pos) > 45.0f * 45.0f) continue;
        u.light_pos_rad[lc] = Vec4(t.pos + Vec3{0.0f, 1.5f, 0.0f}, 14.0f);
        u.light_col_int[lc] = Vec4({1.0f, 0.82f, 0.25f}, 16.0f);
        ++lc;
    }

    // Proximity Top-24 RT Occluder Selector around the player (cleared during Whole-World Collapse so collapsed walls cast zero ghost shadows!)
    constexpr u32 kMaxRt = 24u;
    u32 best_s_idx[kMaxRt];
    f32 best_s_d2[kMaxRt];
    u32 sc = 0;
    if (world_collapse_t() < 0.25f) {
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
    f32 w_glit   = max_val(disco_drop_t, (pinata_phase == PinataPhase::Party || pinata_phase == PinataPhase::Loot) ? 0.90f : 0.0f);
    u.fx_weights      = Vec4(w_8bit, w_crt, w_halluc, w_glit);
    u.disco_pos_phase = (pinata_collapse_t > 0.01f) ? Vec4(pinata_pos, sim_time * 2.45f)
                                                    : Vec4(disco_ball_pos, sim_time * 1.95f);

    // Pack the 3 new M4 Reality-Bending FX weights cleanly into unused flags_pad[1] (0 bytes struct growth!):
    //   bits 0..7 = Blizzard Snowstorm, bits 8..15 = 1940s Holiday Noir B&W, bits 16..23 = Flat 2D Comic Mode!
    u32 b_snow = static_cast<u32>(clamp_val(fx_snow_timer * 1.25f, 0.0f, 1.0f) * 255.0f + 0.5f);
    u32 b_noir = static_cast<u32>(clamp_val(fx_noir_timer * 1.25f, 0.0f, 1.0f) * 255.0f + 0.5f);
    u32 b_2d   = static_cast<u32>(clamp_val(fx_2d_timer   * 1.25f, 0.0f, 1.0f) * 255.0f + 0.5f);
    u.flags_pad[1] = (b_snow & 0xFFu) | ((b_noir & 0xFFu) << 8u) | ((b_2d & 0xFFu) << 16u);

    // M8 Pack Audio-Reactive Beat/Treble & Kinetic Speed-Warp into unused flags_pad[2] (0 bytes struct growth!):
    //   bits 0..7 = live LFE music beat, bits 8..15 = live treble shimmer, bits 16..23 = radial speed-lines warp, bits 24..31 = hurt pulse!
    u32 b_beat   = static_cast<u32>(clamp_val(audio_beat,   0.0f, 1.0f) * 255.0f + 0.5f);
    u32 b_treble = static_cast<u32>(clamp_val(audio_treble, 0.0f, 1.0f) * 255.0f + 0.5f);
    u32 b_warp   = static_cast<u32>(clamp_val(speed_warp,   0.0f, 1.0f) * 255.0f + 0.5f);
    u32 b_hurt   = static_cast<u32>(clamp_val(face_hurt_timer, 0.0f, 1.0f) * 255.0f + 0.5f);
    u.flags_pad[2] = (b_beat & 0xFFu) | ((b_treble & 0xFFu) << 8u) | ((b_warp & 0xFFu) << 16u) | ((b_hurt & 0xFFu) << 24u);

    // M9/M10 Pack Smooth Indoor Hearth GI, Edge Prism Blast Kick, Muzzle Flash & Whole-World Collapse (Pinata OR Earthquake!) into flags_pad[3] (0B growth!):
    //   bits 0..7 = smooth indoor_factor, bits 8..15 = blast_kick, bits 16..23 = weapon_recoil, bits 24..31 = world_collapse_t!
    u32 b_ind  = static_cast<u32>(clamp_val(cached_indoor,      0.0f, 1.0f) * 255.0f + 0.5f);
    u32 b_kick = static_cast<u32>(clamp_val(blast_kick,         0.0f, 1.0f) * 255.0f + 0.5f);
    u32 b_rec  = static_cast<u32>(clamp_val(weapon_recoil,      0.0f, 1.0f) * 255.0f + 0.5f);
    u32 b_col  = static_cast<u32>(clamp_val(world_collapse_t(), 0.0f, 1.0f) * 255.0f + 0.5f);
    u.flags_pad[3] = (b_ind & 0xFFu) | ((b_kick & 0xFFu) << 8u) | ((b_rec & 0xFFu) << 16u) | ((b_col & 0xFFu) << 24u);
}

AcousticBiome GameWorld::compute_acoustic_biome(f32* out_indoor) const {
    if (out_indoor) *out_indoor = 0.0f;
    if (level.is_pacman_secret || level.level_index == 6u || fx_disco_timer > 0.0f || pinata_active()) {
        return AcousticBiome::PsychedelicDisco;
    }
    if (level.mode == LevelMode::Flight6DoF) {
        return AcousticBiome::MoonlitIceCavern;
    }
    // 5-Ray Real-Time Acoustic Room Probe (+Y ceiling slab + 4 horizontal walls -> detects Houses, Tunnels & Sanctums!)
    const Vec3 p = curr_cam_pos;
    bool has_ceil = false;
    {
        f32 t = 0.0f;
        for (const auto& box : active_colliders) {
            if (box.min.y < p.y + 0.15f) continue;
            if ((box.max.x - box.min.x) < 1.5f || (box.max.z - box.min.z) < 1.5f) continue;
            if (ray_vs_aabb(p, Vec3{0.0f, 1.0f, 0.0f}, 12.5f, box, t)) {
                has_ceil = true;
                break;
            }
        }
    }
    int walls = 0;
    if (!enemy_has_los(p, p + Vec3{ 9.5f, 0.0f,  0.0f}, active_colliders)) ++walls;
    if (!enemy_has_los(p, p + Vec3{-9.5f, 0.0f,  0.0f}, active_colliders)) ++walls;
    if (!enemy_has_los(p, p + Vec3{ 0.0f, 0.0f,  9.5f}, active_colliders)) ++walls;
    if (!enemy_has_los(p, p + Vec3{ 0.0f, 0.0f, -9.5f}, active_colliders)) ++walls;
    f32 ind = has_ceil ? clamp_val(0.45f + static_cast<f32>(walls) * 0.14f, 0.0f, 1.0f)
                       : clamp_val(static_cast<f32>(walls) * 0.10f, 0.0f, 0.35f);
    if (out_indoor) *out_indoor = ind;
    return (ind >= 0.45f) ? AcousticBiome::GingerbreadHall : AcousticBiome::SnowPlaza;
}

AudioAtmosphere GameWorld::compute_audio_atmosphere(bool active_gameplay, bool menu_open) const {
    AudioAtmosphere out{};
    out.menu_muffle    = menu_open;
    out.ambient_active = active_gameplay && !menu_open;
    if (!active_gameplay || is_eaten()) return out;
    compute_acoustic_biome(&out.indoor_factor);

    const Vec3 player_pos = (level.mode == LevelMode::OnFootFPS) ? fps.pos : dof6.pos;
    const bool is_6dof    = (level.mode == LevelMode::Flight6DoF);

    // 1. Low-Vitality 40 Hz - 60 Hz Sub-Bass Heartbeat (ramps smoothly below 50% Crumb Energy -> 1.0 at <= 10%!)
    if (crumb_meter < 50.0f) {
        out.low_vitality = clamp_val((50.0f - crumb_meter) * (1.0f / 40.0f), 0.0f, 1.0f);
    }

    // 2. Lurking Around-the-Bend Danger, Surprise Ambush & Boss Telemetry -> 40 Hz LFE + Dynamic Tempo + Directional Drone!
    // During a Pinata Party Truce or 10s Recovery, keep music pure joyful fiesta with zero foreboding bass drones!
    f32 best_threat_score = 0.0f;
    for (const auto& t : targets) {
        if (pinata_phase != PinataPhase::Idle) break;
        if (t.is_ally) continue;
        Vec3 d  = t.pos - player_pos;
        f32 dist = length(d);

        // Active Bosses (L2 Pterodactyl, L5 Nutcracker Mech, L8 Queen Frost-Owl, L10 3-Phase Santa Claus!)
        if (!level.is_pacman_secret && is_boss_cast(t.kind)) {
            if (dist < 68.0f) {
                f32 prox = clamp_val(1.0f - (dist - 14.0f) / 54.0f, 0.35f, 1.0f);
                f32 ph_b = (t.kind == CastKind::SantaBoss)
                               ? (t.boss_phase >= 3u ? 1.00f : (t.boss_phase == 2u ? 0.86f : 0.72f))
                               : 0.80f;
                f32 bval = ph_b * (0.65f + 0.35f * prox);
                if (bval > out.boss) out.boss = bval;
                if (bval + 0.30f > best_threat_score) {
                    best_threat_score = bval + 0.30f;
                    out.threat_pos    = t.pos;
                    out.has_threat    = true;
                }
            }
            continue;
        }

        if (t.patrol_amp <= 0.01f && !level.is_pacman_secret) continue;
        if (!is_6dof && std::fabs(d.y) > 5.2f) continue;

        if (level.is_pacman_secret) {
            if (t.ai_state != EnemyAiState::Stunned && dist < 20.0f) {
                f32 p = clamp_val(1.0f - dist / 20.0f, 0.0f, 1.0f) * 0.78f;
                if (p > out.tension) out.tension = p;
                if (p > best_threat_score) { best_threat_score = p; out.threat_pos = t.pos; out.has_threat = true; }
            }
        } else if (t.alerted) {
            // Actively chasing / ambushing threat -> strong dynamic tempo, bass punch & 40 Hz swell!
            f32 eng_r = is_6dof ? 38.0f : 24.0f;
            if (dist < eng_r) {
                f32 p = 0.42f + 0.44f * clamp_val(1.0f - dist / eng_r, 0.0f, 1.0f);
                if (p > out.tension) out.tension = p;
                if (p > best_threat_score) { best_threat_score = p; out.threat_pos = t.pos; out.has_threat = true; }
            }
        } else {
            // Hidden RoomGuard lurking just around the bend -> subtle eerie 40 Hz foreboding + directional drone!
            f32 lurk_r = is_6dof ? 28.0f : 16.5f;
            if (dist < lurk_r) {
                f32 p = 0.18f + 0.32f * clamp_val(1.0f - dist / lurk_r, 0.0f, 1.0f);
                if (p > out.tension) out.tension = p;
                if (p > best_threat_score) { best_threat_score = p; out.threat_pos = t.pos; out.has_threat = true; }
            }
        }
    }

    // Immediate crisp jump-scare bass swell when an ambush guard pops out, Key-Pickup Closet wakes, or Mag 9.5 Earthquake shakes the world!
    if (ambush_spike_timer > 0.0f) {
        out.tension = clamp_val(out.tension + clamp_val(ambush_spike_timer, 0.0f, 1.0f) * 0.34f, 0.0f, 1.0f);
    }
    if (quake_timer > 0.0f) {
        out.tension = max_val(out.tension, 0.92f);
    }

    // 3. Visual-Matched Spherical FX Audio Layers (7 modes -> circling swooshes, RGB pink noise, noir projector, polar wind!)
    out.fx_halluc  = (fx_halluc_timer > 0.0f) ? clamp_val(fx_halluc_timer * 0.55f, 0.0f, 1.0f) : 0.0f;
    out.fx_crt_rgb = current_crt_intensity();
    out.fx_noir    = (fx_noir_timer   > 0.0f) ? clamp_val(fx_noir_timer   * 0.55f, 0.0f, 1.0f) : 0.0f;
    out.fx_8bit    = (fx_8bit_timer   > 0.0f) ? clamp_val(fx_8bit_timer   * 0.55f, 0.0f, 1.0f) : 0.0f;
    out.fx_snow    = (fx_snow_timer   > 0.0f) ? clamp_val(fx_snow_timer   * 0.55f, 0.0f, 1.0f) : 0.0f;
    out.fx_2d      = (fx_2d_timer     > 0.0f) ? clamp_val(fx_2d_timer     * 0.55f, 0.0f, 1.0f) : 0.0f;
    return out;
}

bool GameWorld::start_partymatch_host(const Config& cfg, u64 seed, bool dedicated) {
    u32 lvl_idx = clamp_val(cfg.pm_arena_level, 1u, 10u);
    load_level_index(lvl_idx, seed ? seed : 20261225ULL, cfg.pm_pickup_rules);
    targets.clear();  // Pure 16-Player Gingerbread PartyMatch arena!
    weapons_owned_mask = 0x1Fu;
    active_weapon      = WeaponSlot::CandyThrower;
    ammo_candy         = 160;
    ammo_confetti      = 60;
    ammo_grenade       = 30;
    ammo_cream         = 20;
    party_level_dirty  = true;
    return party.start_host(cfg, seed ? seed : 20261225ULL, level, dedicated, cfg.pm_bot_count);
}

bool GameWorld::join_partymatch_client(const char* ip_port, const Config& cfg) {
    return party.start_client(ip_port, cfg.udp_port, cfg);
}

void GameWorld::leave_partymatch() {
    party.stop();
    scoreboard_open = false;
}

void GameWorld::step_partymatch_net(f64 now_sec, const UnifiedInput& in, const Config& cfg) {
    if (party.role == PartyRole::Off) {
        // Pump LAN server auto-discovery & STUN public Internet IP probe while in PartyMatch lobby!
        if (party.sock.is_open()) {
            Vec3 dp{}, dv{};
            NetInputCmd empty{};
            party.step(now_sec, kSimDt, empty, level, cfg, dp, dv, 0.0f, 0.0f, Quat::identity());
        }
        return;
    }

    NetInputCmd cmd{};
    cmd.move_x = static_cast<i8>(in.move_right > 0.25f ? 1 : (in.move_right < -0.25f ? -1 : 0));
    cmd.move_y = static_cast<i8>((in.jump || in.move_up > 0.25f) ? 1 : ((in.crouch || in.move_up < -0.25f) ? -1 : 0));
    cmd.move_z = static_cast<i8>(in.move_fwd > 0.25f ? 1 : (in.move_fwd < -0.25f ? -1 : 0));
    cmd.roll   = static_cast<i8>(in.roll_input > 0.25f ? 1 : (in.roll_input < -0.25f ? -1 : 0));
    cmd.fire   = in.fire_pulse;
    cmd.sprint = in.sprint_boost;
    cmd.jump   = in.jump;
    cmd.weapon = static_cast<u8>(active_weapon);

    Vec3 p_pos = (level.mode == LevelMode::Flight6DoF) ? dof6.pos : fps.pos;
    Vec3 p_vel = (level.mode == LevelMode::Flight6DoF) ? dof6.vel : fps.vel;
    f32  p_yaw = (level.mode == LevelMode::Flight6DoF) ? 0.0f     : fps.yaw;
    f32  p_pit = (level.mode == LevelMode::Flight6DoF) ? 0.0f     : fps.pitch;
    Quat p_rot = (level.mode == LevelMode::Flight6DoF) ? dof6.rot : Quat::from_yaw_pitch(fps.yaw, fps.pitch);

    party.step(now_sec, kSimDt, cmd, level, cfg, p_pos, p_vel, p_yaw, p_pit, p_rot);

    // Client received WELCOME with authoritative 8-byte level_seed + arena_level -> synthesize exact identical map!
    if (party.welcome_ready) {
        party.welcome_ready = false;
        load_level_index(party.arena_level, party.level_seed, cfg.pm_pickup_rules);
        targets.clear();
        weapons_owned_mask = 0x1Fu;
        active_weapon      = WeaponSlot::CandyThrower;
        ammo_candy         = 160;
        ammo_confetti      = 60;
        ammo_grenade       = 30;
        ammo_cream         = 20;
        party_level_dirty  = true;
    }

    // Apply smooth server reconciliation back to local controller on Client!
    if (party.role == PartyRole::Client && party.connected) {
        if (level.mode == LevelMode::Flight6DoF) dof6.pos = p_pos;
        else                                     fps.pos  = p_pos;
    }

    // Drain remote & bot weapon shots into live 3D visual projectiles + Dolby Atmos SFX!
    for (const auto& se : party.pending_shots) {
        ProjectileKind pk = (se.weapon == 0u) ? ProjectileKind::AllySparkle
                          : (se.weapon == 1u) ? ProjectileKind::PeppermintWave
                          : (se.weapon == 2u) ? ProjectileKind::GiftBomb
                          : (se.weapon == 3u) ? ProjectileKind::ConfettiGrenade
                                              : ProjectileKind::Snowball;
        ProjectileEntity pr{};
        pr.kind       = pk;
        pr.pos        = se.origin + se.dir * 0.9f;
        pr.vel        = se.dir * 38.0f;
        pr.radius     = 0.28f;
        pr.power      = 0.0f;  // Visual + audio proxy (Host handles PartyMatch tagging!)
        pr.ttl        = 1.15f;
        pr.from_ally  = true;
        if (projectiles.size() < 96u) projectiles.push_back(pr);
        SfxKind sk = (se.weapon == 0u) ? SfxKind::WeaponFlute
                   : (se.weapon == 1u) ? SfxKind::WeaponCandy
                   : (se.weapon == 2u) ? SfxKind::WeaponPartyPopper
                   : (se.weapon == 3u) ? SfxKind::WeaponConfettiGrenadeLaunch
                                       : SfxKind::WeaponWhippedCreamBfg;
        emit_sfx(sk, se.origin, {}, 0.65f, 1.0f);
    }
    party.pending_shots.clear();

    // Drain joyful PartyMatch tags into festive rainbow confetti bursts + 3D laugh SFX!
    for (const auto& te : party.pending_tags) {
        if (confetti_bursts.size() < 16u) {
            confetti_bursts.push_back({te.pos + Vec3{0.0f, 1.0f, 0.0f}, 0.0f, 1.0f, static_cast<u32>(tick_count + te.tagged_id)});
        }
        emit_sfx(SfxKind::VoiceAllyCheer, te.pos, {}, 1.05f, 1.05f);
        if (te.tagger_id == party.local_id) add_score(250u, "PARTYMATCH JOY-TAG!");
    }
    party.pending_tags.clear();

    if (party.banner_timer > 0.0f && party.status_banner[0]) {
        std::snprintf(pickup_banner, sizeof(pickup_banner), "%.71s", party.status_banner);
        pickup_banner_timer = max_val(pickup_banner_timer, 0.25f);
    }
}

}  // namespace cd
