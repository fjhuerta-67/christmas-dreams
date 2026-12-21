#pragma once

#include <vector>
#include "audio/sound_engine.h"
#include "core/config.h"
#include "core/math.h"
#include "gfx/gpu_types.h"
#include "net/partymatch.h"
#include "sim/dof6_controller.h"
#include "sim/fps_controller.h"
#include "sim/level_gen.h"
#include "sim/proc_mesh.h"

namespace cd {

struct UnifiedInput {
    f32  move_right    = 0.0f;
    f32  move_fwd      = 0.0f;
    f32  move_up       = 0.0f;   // 6DoF Space/Ctrl vertical thrust
    f32  roll_input    = 0.0f;   // 6DoF Q/E roll
    f32  look_dx       = 0.0f;   // radians
    f32  look_dy       = 0.0f;   // radians
    bool jump          = false;
    bool crouch        = false;  // FPS Ctrl / C crouch behind tactical cover!
    bool jetpack       = false;  // FPS J key (or hold Space mid-air) once Bubble-Blower Jetpack is found!
    bool sprint_boost  = false;
    bool level_horizon = false;
    bool fire_pulse    = false;
    bool zoom_hold     = false;  // Right-Click hold -> Sniper Scope Zoom (2.5x, tap Z for 5x)!
    bool zoom_cycle    = false;  // Key 'Z' edge -> cycle Sniper Scope (Off -> 2.5x -> 5x -> Off)
    bool respawn_press = false;  // Space / Enter / Click -> Re-bake level, skip bite beat, or tickle!
    bool tickle_press  = false;  // Click / Space / E mash while caught in Ultra-Secret Pac-Man Maze!
    i32  select_weapon   = -1;     // 0..4 selects Friendship Arsenal slot (-1 = no change)
    i32  weapon_cycle    = 0;      // -1 / +1 mouse wheel or controller weapon cycle through unlocked guns!
    i32  belt_cycle      = 0;      // -1 / +1 cycle Duke-3D Portable Utility Belt ('G' / Gamepad D-Pad L-R)!
    bool belt_use        = false;  // Activate selected Utility Belt item ('F' / Gamepad D-Pad Down)!
    bool belt_quick_milk = false;  // 1-tap emergency sip from Portable Warm Milk Flask ('H')!
    i32  belt_use_slot   = -1;     // 0..4 direct touch tap on Utility Belt slot (-1 = none)!
};

enum class BeltSlot : u8 {
    MilkFlask   = 0,  // Duke 3D Portable Medkit: stores 0..100 reserve Crumb Energy (sips only what's needed!)
    SpringBoots = 1,  // 0..2 stashed pairs of 15s Peppermint Spring Boots Super-Jump
    TreatJar    = 2,  // 0..2 stashed Ultimate Treat Jars (difficulty-scaled Invincibility!)
    SuperCocoa  = 3,  // 0..2 stashed mugs of 10s Super Hot Cocoa (Turbo + 2x Joy!)
    TurboClock  = 4,  // 0..2 stashed Elf Turbo Clocks (12s 2.1x Rapid-Fire!)
    Count       = 5,
};

struct TargetEntity {
    CastKind     kind            = CastKind::CandyCane;
    EnemyAiState ai_state        = EnemyAiState::Patrol;
    Vec3         base_pos;
    Vec3         pos;
    Vec3         vel{};
    Vec3         charge_dir{};
    Vec3         patrol_axis;
    f32          patrol_amp      = 3.0f;
    f32          patrol_speed    = 1.2f;
    f32          radius          = 0.9f;
    f32          joy             = 0.0f;
    f32          max_joy         = 100.0f;
    f32          laugh_phase     = 0.0f;
    f32          state_timer     = 0.0f;
    f32          attack_cooldown = 1.6f;
    f32          hit_flash       = 0.0f;
    f32          los_lost_timer  = 0.0f;
    u32          boss_phase      = 1u;
    u8           armor_tier      = 0u;     // 0=None, 1=Tin Plate (L3-5), 2=Glacial Ice Mail (L6-8), 3=Royal Gold Plate (L9-10)!
    bool         is_ally          = false;
    bool         alerted          = false;  // Starts false (RoomGuard) until LOS or loud-weapon P_NoiseAlert!
    i32          infight_target   = -1;     // Classic Doom Monster Infighting rival index (-1 = targeting player)!
    f32          infight_timer    = 0.0f;   // Remaining grudge duration against rival enemy
    f32          boss_flinch_cd   = 0.0f;   // Prevents bosses from being permanently stun-locked by Doom pain flinch!
    Vec3         pinata_saved_pos{};        // Original map position restored after Pinata Party!
    bool         pinata_has_saved = false;
};

// M4 Tactical Strategy: strict weapon-vs-enemy & progressive armor immunity matrix!
bool weapon_can_affect_cast(WeaponSlot weapon, CastKind kind, u32 boss_phase = 1u, f32 hit_dist = 5.0f, u8 armor_tier = 0u);

struct ProjectileEntity {
    ProjectileKind kind       = ProjectileKind::Snowball;
    Vec3           pos;
    Vec3           vel;
    f32            radius     = 0.32f;
    f32            power      = 10.0f;  // Crumb nibble if enemy, Joy boost if Ally!
    f32            ttl        = 3.5f;
    i32            owner_id   = -1;
    CastKind       owner_kind = CastKind::CandyCane;
    bool           from_ally  = false;
};

struct BarrelEntity {
    Vec3 pos;
    f32  hp         = 35.0f;
    f32  fuse_timer = 0.0f;
    f32  hit_flash  = 0.0f;
    bool is_seismic = false;  // Armored Seismic TNT Keg (Grenade [4] or BFG [5] -> Mag 9.5 Earthquake!)
    bool igniting   = false;  // Brief staggered Doom chain-reaction fuse before detonation!
    bool exploded   = false;
};

struct PickupEntity {
    PickupKind kind          = PickupKind::PeppermintCandyJar;
    Vec3       base_pos;
    Vec3       cur_pos;      // Smoothly glides toward player during MagnetStarCharm bonus!
    bool       active        = true;
    f32        respawn_timer = 0.0f;
    bool       one_shot      = false;  // True for Enemy Gift Drops & Pinata Party loot shower (vanishes once collected!)
    bool       pinata_drop   = false;  // True for items burst out of the Pinata (tracks loot-grab completion!)
};

struct PulseTracer {
    Vec3       start;
    Vec3       end;
    WeaponSlot weapon     = WeaponSlot::CandyThrower;
    f32        ttl        = 0.0f;
    f32        max_ttl    = 0.24f;
    bool       hit_target = false;
};

struct BubbleParticle {
    Vec3 pos;
    Vec3 vel;
    f32  radius  = 0.14f;
    f32  age     = 0.0f;
    f32  max_age = 0.85f;
    f32  hue     = 0.0f;
    bool popped  = false;
};

struct ConfettiBurst {
    Vec3 pos;
    f32  age     = 0.0f;
    f32  max_age = 0.72f;
    u32  seed    = 1u;
};

struct CrumbParticle {
    Vec3 pos;
    Vec3 vel;
    f32  radius  = 0.14f;
    f32  age     = 0.0f;
    f32  max_age = 1.4f;
    u32  rgb     = 0xB35C26u;  // Baked gingerbread, icing white, or gumdrop red/green/gold!
};

// M6 Ring-Buffered 3D Surface Splat Decals (Flute Star, Candy Glaze, Confetti Ring, Whipped Cream BFG, Frost Crater!)
struct SplatDecal {
    Vec3 pos;
    Vec3 normal;
    f32  radius  = 0.45f;
    f32  age     = 0.0f;
    f32  max_age = 18.0f;
    u8   kind    = 0u;
    u32  seed    = 1u;
};

struct PacCandyEntity {
    Vec3 pos;
    bool active = true;
    bool power  = false;
};

enum class EatenPhase : u8 {
    Alive       = 0,
    ChompCam3D  = 1,  // 0.0..1.05s: Slow-mo 3D Chomp-Cam orbit + flying cookie crumbs & gumdrops!
    BiteCartoon = 2,  // 1.05..3.45s: Old-school comic bite-by-bite vignette + *BUUUURP!* cloud!
    GameOver    = 3,  // 0 lives left: "OUT OF FRESH BATCHES!" Cartoon Oven Re-Bake screen!
};

enum class PinataPhase : u8 {
    Idle    = 0,
    Party   = 1,  // Whole world's walls collapsed! Pinata dragged to world center, "Dale, Dale, Dale!", EVERY enemy dancing around it!
    Loot    = 2,  // Pinata broke! ALL power-ups, candy, ammo & extra life showered -> player picks them up!
    Recover = 3,  // 5 seconds of invincibility while ALL enemies return to their positions & world walls rise back up!
};

struct GameWorld {
    LevelData                     level;
    FpsController                 fps;
    Dof6Controller                dof6;
    std::vector<TargetEntity>     targets;
    std::vector<PickupEntity>     pickups;
    std::vector<ProjectileEntity> projectiles;
    std::vector<BubbleParticle>   bubbles;
    std::vector<ConfettiBurst>    confetti_bursts;
    std::vector<CrumbParticle>    eaten_crumbs;
    std::vector<SplatDecal>       decals;
    u32                           decal_write_idx = 0u;
    std::vector<PacCandyEntity>   pac_candies;
    std::vector<SoundEvent>       pending_sfx;
    std::vector<bool>             secret_found;
    f32                           voice_chatter_cd   = 0.8f;
    f32                           prev_wing_phase    = 0.0f;
    u32                           pac_waka_parity    = 0u;
    PulseTracer                   last_pulse{};
    WeaponSlot                    active_weapon      = WeaponSlot::ChristmasFlute;
    u8                            weapons_owned_mask = 0x01u;  // Bit 0..4: Flute always owned; earn 2..5 progressively!
    u32                           loaded_level_index = 0u;     // Tracks level transitions so earlier levels cap arsenal!
    f32                           ricochet_hint_cd   = 0.0f;

    // Optional Findable Bubble-Blower Jetpack Equipment + Procedural Audio Event Hooks!
    bool has_jetpack        = false;
    f32  bubble_spawn_accum = 0.0f;
    u32  bubble_pop_events  = 0;
    u32  crunch_events      = 0;
    u32  burp_events        = 0;
    u32  oven_ding_events   = 0;

    // 2-Step Rooftop Sniper Scope Zoom (Right-Click hold OR 'Z' toggle: 1.0x -> 2.5x -> 5.0x)!
    u8       zoom_toggle_level    = 0;     // 0=Off, 1=2.5x, 2=5.0x
    f32      zoom_mag             = 1.0f;  // Smoothed live magnification [1.0 .. 5.0]
    f32      scope_dist           = 0.0f;  // Live crosshair rangefinder distance (meters)
    bool     scope_has_target     = false;
    f32      scope_target_rem_pct = 0.0f;  // Remaining % before befriended
    CastKind scope_target_kind    = CastKind::CandyCane;
    u8       scope_target_armor   = 0u;

    // Option C "Eaten!" Sequence (3D Chomp-Cam + Flying Crumbs + Cartoon Bite-by-Bite + BURP + Oven Respawn / Game Over!)
    EatenPhase eaten_phase        = EatenPhase::Alive;
    f32        eaten_timer        = 0.0f;
    CastKind   eaten_by_kind      = CastKind::GigglyElf;
    Vec3       eaten_spot{};
    f32        eaten_yaw           = 0.0f;
    Quat       eaten_rot           = Quat::identity();
    Vec3       eaten_attacker_pos{};
    bool       eaten_second_crunch = false;
    bool       eaten_burp_fired    = false;
    bool       rebake_requested    = false;  // Set when player presses Space/Enter on GameOver screen!

    // Ultra-Secret Psychedelic Pac-Man Candy Maze & Tickle Struggle State!
    u32  pac_return_level       = 1u;
    bool ultra_secret_triggered = false;  // Touched secret portal -> launch 8-bit Dancing Splash!
    bool ultra_secret_used      = false;  // Prevents re-triggering the same portal instantly on return!
    bool pac_victory            = false;
    bool pac_woke_up            = false;  // Caught by one of the 4 Pac-Land chasers -> wake right back up to campaign!
    f32  pac_victory_timer      = 0.0f;
    bool pac_return_requested   = false;
    bool pac_prev_automap       = false;
    i32  tickle_chaser_idx      = -1;     // >= 0 when a chaser caught you -> MASH to tickle!
    f32  tickle_progress        = 0.0f;   // 0..100% laugh meter
    f32  tickle_timer           = 0.0f;   // 4.5s countdown to tickle them!
    bool prev_tickle_down       = false;

    // Arcade Scoring & Friendship Combo Multiplier System!
    u32  score               = 0;
    u32  combo_mult          = 1;     // 1x..5x Friendship Chain Multiplier
    f32  combo_timer         = 0.0f;
    u32  lives_lost_in_level = 0;
    bool level_clear_scored  = false;
    f32  score_popup_timer   = 0.0f;
    char score_popup[56]     = {};

    // Dashboard Ammo, Lives, Non-violent Cookie Crispness & Active Buff Timers!
    i32  lives               = 3;
    i32  ammo_candy          = 0;    // Max 120 (CandyThrower — unlock L1!)
    i32  ammo_confetti       = 0;    // Max 40  (Party Popper — unlock L2!)
    i32  ammo_grenade        = 0;    // Max 20  (Confetti Grenade Launcher — unlock L3/L4!)
    i32  ammo_cream          = 0;    // Max 12  (Whipped Cream BFG — unlock L5/L6!)
    f32  crumb_meter         = 100.0f;
    f32  shield_meter        = 0.0f; // Cyan Frost Overshield (0..100 from FrostShieldBell — absorbs nibbles first!)
    f32  invincible_timer    = 0.0f; // Ultimate Christmas Treat Jar (20s / 15s / 10s / 6s!)
    f32  super_cocoa_timer   = 0.0f; // 10s Turbo Speed + Double Joy Power!
    f32  rapid_fire_timer    = 0.0f; // 12s Elf Turbo Clock (2.1x Rapid-Fire Overclock!)
    f32  spring_boots_timer  = 0.0f; // 15s Bouncy Peppermint Springs (Super-Jump + Speed!)
    f32  magnet_star_timer   = 0.0f; // 15s North Star Pickup Magnet + 2x Score Bonus!

    // Duke Nukem 3D Portable Holiday Utility Belt (save powerups & health for when you really need them!)
    BeltSlot belt_selected     = BeltSlot::MilkFlask;
    f32      belt_milk_reserve = 0.0f;  // 0..100 reserve Crumb Energy
    u8       belt_boots        = 0u;    // 0..2 Spring Boots charges
    u8       belt_treat_jar    = 0u;    // 0..2 Ultimate Treat Jar charges
    u8       belt_cocoa        = 0u;    // 0..2 Super Hot Cocoa charges
    u8       belt_clock        = 0u;    // 0..2 Elf Turbo Clock charges
    f32  nibble_cooldown     = 0.0f;
    f32  last_nibble_time    = -99.0f;
    i32  last_nibble_source  = -1;
    bool bleep_used_in_level = false;
    u32  bleep_trigger_count = 0;

    // Animated Classic-Doom Gingerbread Man Face & HUD Banner State!
    f32  face_happy_timer    = 0.0f;
    f32  face_hurt_timer     = 0.0f;
    f32  face_bleep_timer    = 0.0f;
    f32  pickup_banner_timer = 0.0f;
    char pickup_banner[72]   = {};

    // Interactive Reality-Bending World Situations (7 Playable Modes: 8-Bit, CRT TV, Short Trip, Club Disco, Snowstorm, Noir B&W, Flat 2D!)
    f32              fx_8bit_timer      = 0.0f;  // 11.0s: "8-BIT MODE ACTIVATED!"
    f32              fx_crt_test_timer  = 0.0f;  // 12.0s: Retro TV Console / F6 (also auto-active at crumb_meter <= 25%)
    f32              fx_halluc_timer    = 0.0f;  //  8.5s: "HALLUCINATION MODE!" (punchy burst!)
    f32              fx_disco_timer     = 0.0f;  // 14.0s: Earned Hidden Elf DJ Club Room -> 3D Mirror Disco Ball!
    f32              fx_snow_timer      = 0.0f;  // 12.0s: Blizzard Whiteout Snowstorm + howling Atmos wind!
    f32              fx_noir_timer      = 0.0f;  // 12.0s: 1940s Holiday Noir High-Contrast B&W Cinema!
    f32              fx_2d_timer        = 0.0f;  // 12.0s: Flat 2D Comic / Paper-Mario Cel-Shaded + Sobel Ink!
    f32              blizzard_wind_cd   = 0.0f;
    f32              ambush_spike_timer = 0.0f;  // Brief jump-scare 40 Hz tension swell on ambush / Key-Closet!
    u8               fx_cycle_cursor    = 0u;    // F4 cycle through all 7 modes!
    f32              disco_drop_t       = 0.0f;  // Smooth [0..1] mechanical winch lowering/retracting
    Vec3             disco_anchor_pos   = {0.0f, 14.5f, 0.0f};
    Vec3             disco_ball_pos     = {0.0f, 14.5f, 0.0f};
    bool             low_crumb_tv_alert = false;
    std::vector<f32> special_cooldown;

    // M10.2 Whole-World Mexican Posada Pinata Party (1 per level! Walls collapse around YOU -> Dance -> Break -> Loot -> 5s Invincible Return!)
    PinataPhase pinata_phase              = PinataPhase::Idle;
    Vec3        pinata_anchor_pos         = {};
    Vec3        pinata_pos                = {};
    f32         pinata_drop_t             = 0.0f;
    f32         pinata_collapse_t         = 0.0f;
    f32         pinata_hp                 = 100.0f;
    f32         pinata_max_hp             = 100.0f;
    f32         pinata_swing_x            = 0.0f;
    f32         pinata_swing_z            = 0.0f;
    f32         pinata_swing_vx           = 0.0f;
    f32         pinata_swing_vz           = 0.0f;
    f32         pinata_spin_angle         = 0.0f;
    f32         pinata_spin_vel           = 2.4f;
    f32         pinata_jolt_y             = 0.0f;
    f32         pinata_hit_flash          = 0.0f;
    f32         pinata_loot_timer         = 0.0f;
    f32         pinata_loot_elapsed       = 0.0f;
    f32         pinata_recover_timer      = 0.0f;
    f32         pinata_crowd_hit_cd       = 0.0f;
    f32         pinata_bump_cd            = 0.0f;
    bool        pinata_colliders_restored = true;
    bool        pinata_used_in_level      = false;  // Strictly 1 Pinata Party per level; disappears once used!

    // M10.3 Doom Chain-Reaction Holiday Barrels, Magnitude 9.5 Seismic Earthquake Easter Egg, Infighting & Teleporters!
    std::vector<BarrelEntity> barrels;
    f32  quake_timer              = 0.0f;   // Active Magnitude 9.5 Earthquake duration (counts 14s -> 0s)
    f32  quake_collapse_t         = 0.0f;   // Smooth [0..1] world wall collapse during Earthquake
    f32  quake_shake              = 0.0f;   // Decaying screen tremor intensity
    f32  quake_rumble_cd          = 0.0f;   // Periodic LFE aftershock rumble timer
    bool quake_colliders_restored = true;
    f32  teleport_cd              = 0.0f;
    f32  infight_banner_cd        = 0.0f;
    f32  rjump_banner_cd          = 0.0f;
    u32  barrels_exploded         = 0u;
    u32  telefrags_count          = 0u;
    u32  infights_triggered       = 0u;

    bool map_piece_collected = false;
    bool exit_gate_reached   = false;
    bool campaign_victory    = false;  // Set when Santa Claus (L10) is befriended -> triggers Cartoon Ending!

    // Classic Doom Holiday Keys, Sliding Locked Doors & Toggleable 'M' Automap!
    u8                keys_owned_mask      = 0;  // bit0=Red, bit1=Blue, bit2=Gold
    std::vector<bool> key_collected;
    std::vector<bool> door_unlocked;
    std::vector<f32>  door_open_t;
    std::vector<Aabb> active_colliders;
    std::size_t       elev_collider_base   = 0;
    std::vector<f32>  elev_y;
    std::vector<f32>  elev_prev_y;
    std::vector<f32>  crack_hp;
    std::vector<bool> crack_broken;
    f32               jump_pad_cd          = 0.0f;
    bool              on_ice_now           = false;
    f32               locked_hint_cooldown = 0.0f;
    bool              automap_open         = false;

    // Classic Doom Explored-Only Fog-of-War Automap Grid (64x64 cells -> reveals walls/doors/stations only as you explore!)
    static constexpr int kMapFogDim = 64;
    f32 map_min_x = -160.0f, map_max_x = 160.0f;
    f32 map_min_z = -200.0f, map_max_z = 130.0f;
    u8  map_explored[kMapFogDim * kMapFogDim] = {};

    // 6DoF 3D per-cell fog-of-war (0=unseen, 1=peeked same-deck neighbor, 2=visited; never leaks across decks!).
    u8 dof6_explored[LevelData::kDof6X * LevelData::kDof6Y * LevelData::kDof6Z] = {};

    // 6DoF On-Demand & Auto-Lost 3D Guide Pulse ([P] / D-Pad Up, or quiet auto-pulse after 18s without a new cell).
    f32               guide_pulse_timer = 0.0f;
    f32               guide_lost_timer  = 0.0f;
    i32               guide_last_cell   = -1;
    u8                guide_last_keys   = 0u;
    u8                guide_last_doors  = 0u;
    i32               guide_goal_deck   = -1;
    bool              guide_has_goal    = false;
    f32               guide_goal_dist   = 0.0f;
    Vec3              guide_color       = {1.0f, 0.25f, 0.35f};
    Vec3              guide_next_wp     = {};
    char              guide_label[24]   = {};
    std::vector<Vec3> guide_path;

    // M5 Game Feel: Gamepad Rumble/Haptics, Crisp Crosshair Hit-Markers & Joy Combo Streaks!
    f32  rumble_low       = 0.0f;
    f32  rumble_high      = 0.0f;
    f32  hitmarker_timer  = 0.0f;
    bool hitmarker_crit   = false;
    bool hitmarker_immune = false;
    u32  streak_count     = 0u;
    f32  streak_timer     = 0.0f;
    u32  crack_broken_cnt = 0u;

    // M8/M9 Audio-Reactive Shaders, Speed Warp, Indoor Oven GI, Prism Blast Kick & Foley!
    f32  audio_beat        = 0.0f;
    f32  audio_treble      = 0.0f;
    f32  speed_warp        = 0.0f;
    f32  blast_kick        = 0.0f;  // M9 Edge-only anamorphic chromatic dispersion pulse on BFG / Blast / Jump-Pad!
    f32  cached_indoor     = 0.0f;  // M9 Smooth [0..1] indoor factor for cozy golden hearth GI vs polar snow bounce!
    f32  prev_bob_step     = 0.0f;
    f32  skate_sfx_cd      = 0.0f;
    f32  sleigh_flyover_cd = 6.0f;
    u32  footprint_side    = 0u;

    // Fixed-tick interpolation state for silky 120-240+ FPS rendering + 1st/3rd Person Camera ('V')!
    bool third_person   = false;
    f32  prev_tp_t      = 0.0f;
    f32  curr_tp_t      = 0.0f;
    Vec3 prev_cam_pos{};
    Quat prev_cam_rot   = Quat::identity();
    Vec3 curr_cam_pos{};
    Quat curr_cam_rot   = Quat::identity();
    Vec3 prev_body_pos{};
    Vec3 curr_body_pos{};

    f32  sim_time      = 0.0f;
    f32  fire_cooldown = 0.0f;
    f32  weapon_recoil = 0.0f;
    u64  tick_count    = 0;

    // Live M2 16-Player Slow-Network UDP PartyMatch (Internet + LAN + STUN NAT Punch + AI Bots)!
    PartyMatchSession party{};
    bool              scoreboard_open   = false;
    bool              party_level_dirty = false;  // Set when Client receives WELCOME seed -> upload GPU static mesh!

    void load_level(LevelMode mode, u64 seed);
    void load_level_index(u32 level_1_to_10, u64 seed, PickupRuleMode rules = PickupRuleMode::All7Standard);
    void load_pacman_secret_level(u32 from_level_1_to_10, u64 seed);
    bool start_partymatch_host(const Config& cfg, u64 seed, bool dedicated = false);
    bool join_partymatch_client(const char* ip_port, const Config& cfg);
    void leave_partymatch();
    void step_partymatch_net(f64 now_sec, const UnifiedInput& in, const Config& cfg);
    void step(const UnifiedInput& in, const Config& cfg);
    void add_score(u32 pts, const char* reason);
    void emit_sfx(SfxKind kind, const Vec3& pos, const Vec3& vel = {}, f32 gain = 1.0f, f32 pitch = 1.0f, bool is_2d = false, u8 extra = 0);
    void award_level_clear_bonus();
    u32  pac_candies_remaining() const;
    bool record_nibble(i32 attacker_id, f32 crumb_loss);
    void toggle_special_fx(u32 slot_1_to_8);  // 1=8-Bit, 2=CRT, 3=Trip, 4=Disco, 5=Snow, 6=Noir, 7=Flat2D, 8=F4 Cycle!
    f32  current_crt_intensity() const;
    AudioAtmosphere compute_audio_atmosphere(bool active_gameplay = true, bool menu_open = false) const;
    AcousticBiome   compute_acoustic_biome(f32* out_indoor = nullptr) const;
    void rebuild_active_colliders();
    void reset_pinata_state();
    void reset_automap_fog();
    void reveal_automap_around(f32 wx, f32 wz, f32 radius);
    bool is_automap_explored(f32 wx, f32 wz) const;
    bool is_automap_box_explored(f32 x0, f32 z0, f32 x1, f32 z1) const;
    bool reveal_dof6_around(const Vec3& pos);
    void reset_dof6_guide();
    void update_dof6_guide(bool trigger_pulse, bool play_sfx);
    void trigger_dof6_guide_pulse();
    bool has_key(KeyColor kc) const { return (keys_owned_mask & (1u << static_cast<u8>(kc))) != 0u; }
    bool has_weapon(WeaponSlot w) const { return (weapons_owned_mask & (1u << static_cast<u8>(w))) != 0u; }
    u32  belt_slot_amount(BeltSlot slot) const;
    bool cycle_belt(i32 delta);
    bool use_belt_slot(BeltSlot slot, const Config& cfg);
    bool is_eaten() const { return eaten_phase != EatenPhase::Alive; }
    bool pinata_active() const { return pinata_phase == PinataPhase::Party || pinata_phase == PinataPhase::Loot; }
    bool quake_active() const { return quake_timer > 0.0f; }
    f32  world_collapse_t() const { return max_val(pinata_collapse_t, quake_collapse_t); }
    void start_pinata_party(const Vec3& center, f32 anchor_y);
    void whack_pinata(f32 dmg, const Vec3& from_pos, bool by_player);
    void start_earthquake(const Vec3& epicenter);
    bool damage_barrel(std::size_t idx, f32 dmg, WeaponSlot weapon, const Vec3& hit_pos, bool from_chain = false);
    void detonate_barrel(std::size_t idx);
    void spawn_loot_drop(PickupKind kind, const Vec3& pos, bool is_pinata_drop = false);
    void start_eaten_sequence(i32 attacker_id);
    const TargetEntity* active_boss() const;
    void add_rumble(f32 low_freq, f32 high_freq);
    void trigger_hitmarker(bool crit, bool immune);
    char compute_level_rank(f32* out_par_sec = nullptr) const;
    bool damage_crack_wall(std::size_t idx, f32 dmg, const Vec3& hit_pos);
    void spawn_decal(const Vec3& pos, const Vec3& normal, f32 radius, u8 kind);

    u32         allies_count() const;
    u32         secrets_found_count() const;
    u16         pickup_active_bitmask() const;
    const char* active_weapon_name() const;
    void set_third_person(bool enable, bool show_banner = true);
    Vec3 interpolated_cam_pos(f32 alpha) const { return lerp(prev_cam_pos, curr_cam_pos, alpha); }
    Quat interpolated_cam_rot(f32 alpha) const { return Quat::slerp(prev_cam_rot, curr_cam_rot, alpha); }
    Vec3 interpolated_body_pos(f32 alpha) const { return lerp(prev_body_pos, curr_body_pos, alpha); }
    Vec3 interpolated_view_pos(f32 alpha) const;  // Spring-arm wall-safe 1st/3rd person render camera!
    f32  current_speed() const;

    // Builds Toy-Story sculpted cast, 1P/3P hero/weapon viewmodel, crosshair, and signature weapon FX.
    void build_dynamic_mesh(
        const Vec3& cam_pos,
        const Quat& cam_rot,
        std::vector<PbrVertex>& verts,
        std::vector<u32>& indices,
        f32 interp_alpha = 1.0f) const;

    // Populates universal SceneUniforms (lights + SDF RT occluders + HDR/sky matrices) for Vulkan & Metal!
    void fill_scene_uniforms(
        const Config& cfg,
        const Vec3& cam_pos,
        const Quat& cam_rot,
        f32 aspect,
        bool flip_y_for_vk,
        u32 output_mode,
        SceneUniforms& out_u) const;
};

}  // namespace cd
