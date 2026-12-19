#pragma once

#include <vector>
#include "core/math.h"
#include "gfx/gpu_types.h"

namespace cd {

// Demoscene Turbo #3: Thread-safe Distance LOD tessellation guard (>=28m uses 7x5 spheres & 6-seg cylinders -> 3x fewer distant tris!).
void mesh_set_lod_coarse(bool coarse);
bool mesh_is_lod_coarse();
struct ScopedMeshLod {
    bool prev = false;
    explicit ScopedMeshLod(bool coarse) : prev(mesh_is_lod_coarse()) { mesh_set_lod_coarse(coarse); }
    ~ScopedMeshLod() { mesh_set_lod_coarse(prev); }
};

// Procedural Toy-Story CGI mesh sculpting primitives (0 external mesh/FBX files!).
void mesh_add_box(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn,
    const Vec3& mx,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f,
    f32 rough_hint = 0.0f);

void mesh_add_oriented_box(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_r,
    const Vec3& axis_u,
    const Vec3& axis_b,  // +Z back (right-handed: axis_r x axis_u == axis_b)
    const Vec3& half_ext,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f,
    f32 rough_hint = 0.0f);

void mesh_add_sphere(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& radii,
    int segs_lon,
    int segs_lat,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f,
    f32 rough_hint = 0.0f);

void mesh_add_cylinder(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& p0,
    const Vec3& p1,
    f32 r0,
    f32 r1,
    int segs,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f,
    f32 rough_hint = 0.0f);

void mesh_add_torus_ring(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_r,
    const Vec3& axis_u,
    f32 major_r,
    f32 minor_r,
    int major_segs,
    int minor_segs,
    const Vec3& color,
    MaterialId mat,
    f32 emissive = 0.0f);

// Toy-Story sculpted ChristmasLand cast & first-person Friendship Arsenal!
enum class CastKind : u8 {
    CandyCane      = 0,
    GigglyElf      = 1,
    Penguin        = 2,
    PolarBear      = 3,
    NastyBird      = 4,
    Reindeer       = 5,  // Tall glowing-red-nose antler charger!
    Pterodactyl    = 6,  // L2 Boss: Giant soaring crystal-roost mount!
    SantaBoss      = 7,  // L10 Final Boss: 3-Phase Workshop & Golden Sleigh Santa!
    NutcrackerMech = 8,  // L5 Mid-Boss: Giant Clockwork Nutcracker Toy Mech!
    FrostOwlQueen  = 9,  // L8 Mid-Boss: Majestic Crystalline Queen Frost-Owl!
};

enum class EnemyAiState : u8 {
    Patrol     = 0,
    Chase      = 1,
    Windup     = 2,
    Charge     = 3,
    Stunned    = 4,
    AllyFollow = 5,
    RoomGuard  = 6,  // Classic Doom/Wolfenstein stationary room sentinel awaiting LOS or loud-weapon noise!
};

enum class ProjectileKind : u8 {
    Snowball        = 0,  // Giggly Elf ranged orb
    SnowBoulder     = 1,  // Polar Bear 3-way boulder spread
    IceDart         = 2,  // 6DoF Nasty Bird / Pterodactyl dart
    GiftBomb        = 3,  // Santa Phase 1 bouncing present
    PeppermintWave  = 4,  // Santa Phase 2 jumpable ring orb
    AllySparkle     = 5,  // Befriended Ally golden cheer bolt!
    ConfettiGrenade = 6,  // Player Slot 4 arcing, bouncing 3D Glitter Confetti Grenade!
};

enum class WeaponSlot : u8 {
    ChristmasFlute          = 0,  // Key '1' (Starter — Always owned!)
    CandyThrower            = 1,  // Key '2' (Unlock in L1)
    PartyPopper             = 2,  // Key '3' (Unlock in L2)
    ConfettiGrenadeLauncher = 3,  // Key '4' (Unlock in L3/L4 — Bouncing Confetti Grenades!)
    WhippedCreamLauncher    = 4,  // Key '5' (Unlock in L5/L6 — Heavy BFG Finisher!)
};

enum class PickupKind : u8 {
    PeppermintCandyJar   = 0,  // +25 CandyThrower ammo (unlocks Slot 2!)
    PartyConfettiBox     = 1,  // +8  Party Popper confetti shells (unlocks Slot 3!)
    WhippedCreamTank     = 2,  // +2  Whipped Cream BFG canisters (unlocks Slot 5!)
    WarmMilkMug          = 3,  // +30% Crumb Energy
    GoldenStarCookie     = 4,  // +1  Extra Life (1-UP!)
    SuperHotCocoa        = 5,  // 10s Turbo Speed + 2x Joy Power
    UltimateTreatJar     = 6,  // Skill-scaled Invincibility (20s/15s/10s/6s)!
    BubbleJetpack        = 7,  // Optional Findable Colorful Bubble-Blower Jetpack (or 100% Soap Refill)!
    ConfettiGrenadeCrate = 8,  // +6  Confetti Grenades (unlocks Slot 4 Confetti Grenade Launcher!)
    FrostShieldBell      = 9,  // +60 Cyan Frost Overshield Armor (absorbs nibbles before Crumb Energy!)
    RapidFireCandyClock  = 10, // 12s Elf Turbo Overclock (2.1x Weapon Fire Rate!)
    SpringBootsBox       = 11, // 15s Bouncy Peppermint Super-Jump (leaps onto +4.8m rooftops!) + 20% Speed!
    MagnetStarCharm      = 12, // 15s North Star Pickup Magnet (13m pull!) + 2x Arcade Score Bonus!
};

// Interactive Duke-Nukem x C64 Demoscene Reality-Bending World Situations (7 Playable Modes)!
enum class SpecialPropKind : u8 {
    Retro8BitGift      = 0,  // Touch -> "8-BIT MODE ACTIVATED!" (11s C64/Amiga pixelation)
    HallucinationPlant = 1,  // Touch -> "HALLUCINATION MODE!" (8.5s liquid wave + hue rotation)
    ElfDjBooth         = 2,  // Hidden Club Room -> Lowers 3D Mirror Disco Ball + 14s 8-bit disco!
    BlizzardCrystal    = 3,  // Touch -> "BLIZZARD SNOWSTORM!" (12s 3D whiteout + howling Atmos wind)
    NoirFilmReel       = 4,  // Touch -> "1940S HOLIDAY NOIR!" (12s crisp B&W cinema + film grain)
    RetroTvConsole     = 5,  // Touch -> "CLASSIC VINTAGE TV!" (12s playable Trinitron CRT mode)
    Comic2dBook        = 6,  // Touch -> "FLAT 2D COMIC MODE!" (12s flat cel-shaded + Sobel black ink!)
    PinataStarSwitch   = 7,  // Shoot or Touch -> ARENA COLLAPSE + GLITTERING 7-POINT MEXICAN PINATA PARTY ("DALE, DALE, DALE!")
};

// Classic Doom-style Holiday Keys (starting from L2: 2-3 Locked Key Doors per level!)
enum class KeyColor : u8 {
    PeppermintRed = 0,
    GlacierBlue   = 1,
    GoldenStar    = 2,
};

Vec3        key_color_rgb(KeyColor kc);
const char* key_color_name(KeyColor kc);

void sculpt_holiday_key(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    KeyColor color,
    const Vec3& pos,
    f32 spin_rad,
    bool fps_sky_beacon = true);

void sculpt_locked_door(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn,
    const Vec3& mx,
    KeyColor color,
    f32 sim_time);

// M5 Duke-3D Interactive World Toys: Gumdrop Jump-Pad, Candy-Cane Elevator & Cracked Secret Wall!
void sculpt_jump_pad(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& pos,
    f32 radius,
    f32 sim_time);

void sculpt_elevator_platform(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& half_ext,
    f32 base_y,
    f32 travel_y,
    f32 sim_time);

void sculpt_crack_wall(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& mn,
    const Vec3& mx,
    f32 damage_ratio,
    f32 sim_time);

// M6 Dynamic 3D Surface Splat Decals (Confetti rings, Whipped Cream BFG splats, Candy glaze & Frost craters!)
void sculpt_splat_decal(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& pos,
    const Vec3& normal,
    f32 radius,
    u8 kind,
    u32 seed,
    f32 fade_alpha);

void sculpt_special_prop(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    SpecialPropKind kind,
    const Vec3& base_pos,
    f32 sim_time,
    bool active_fx);

void sculpt_disco_ball(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& anchor_top,
    const Vec3& ball_pos,
    f32 spin_rad,
    f32 beat_pulse);

// M10 Glittering 7-Point Mexican Posada Star Pinata lowering on a glowing golden fiesta rope!
void sculpt_pinata(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& anchor_top,
    const Vec3& pinata_pos,
    f32 spin_rad,
    f32 swing_x,
    f32 swing_z,
    f32 hit_flash,
    f32 beat_pulse);

void sculpt_pickup(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    PickupKind kind,
    const Vec3& pos,
    f32 spin_rad);

// Minimum weapon tier (1..4) required to break each creature's immunity + progressive level armor!
u8 min_weapon_tier_for_cast(CastKind kind, u32 boss_phase = 1u, u8 armor_tier = 0u);

void sculpt_character(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    CastKind kind,
    const Vec3& pos,
    f32 yaw_rad,
    f32 anim_phase,
    f32 joy_ratio,
    bool is_ally,
    EnemyAiState ai_state = EnemyAiState::Patrol,
    f32 hit_flash = 0.0f,
    u32 boss_phase = 1u,
    u8 armor_tier = 0u);

void sculpt_projectile(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    ProjectileKind kind,
    const Vec3& pos,
    f32 sim_time);

void sculpt_weapon_viewmodel(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    WeaponSlot slot,
    const Vec3& cam_pos,
    const Quat& cam_rot,
    f32 sim_time,
    f32 recoil,
    bool draw_gun = true,
    bool draw_crosshair = true);

// Playable 3rd-Person Toy-Story Hero Avatars ('V' key toggles 1st-Person <-> 3rd-Person in BOTH modes!).
void sculpt_gingerbread_hero(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& feet_pos,
    f32 yaw_rad,
    f32 pitch_rad,
    f32 stride_phase,
    f32 speed,
    f32 crouch_t,
    WeaponSlot weapon,
    f32 recoil,
    f32 sim_time,
    bool invincible,
    bool has_jetpack = false,
    bool jetpack_active = false);

// Live Shimmering Pastel-Rainbow Soap Bubble & Crisp Pop Sparkle Ring for the Bubble-Blower Jetpack!
void sculpt_soap_bubble(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& pos,
    f32 radius,
    f32 hue,
    bool popping,
    f32 pop_t);

// M9 Swirling Demoscene Plasma Portal Disc (rough_hint = -4.0f) & Cozy Rising Chimney Woodsmoke Plume (rough_hint = -5.0f)!
void sculpt_plasma_portal(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_u,
    const Vec3& axis_v,
    f32 radius,
    const Vec3& tint_col);

void sculpt_chimney_smoke(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& chimney_top,
    f32 sim_time,
    u32 seed);

void sculpt_pterodactyl_rider(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center_pos,
    const Quat& rot,
    f32 sim_time,
    f32 speed,
    WeaponSlot weapon,
    f32 recoil,
    bool invincible);

// Iconic Toy-Story ChristmasLand architectural props (0 external models!).
void prop_add_gingerbread_house(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 width,
    f32 depth,
    f32 wall_h,
    f32 yaw_rad);

void prop_add_snow_igloo(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 radius,
    f32 door_yaw_rad);

void prop_add_giant_candy_cane(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    f32 shaft_r,
    f32 yaw_rad,
    bool with_red_bow = true);

void prop_add_wrapped_present(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    const Vec3& size,
    const Vec3& paper_col,
    const Vec3& ribbon_col,
    f32 yaw_rad = 0.0f);

void prop_add_christmas_tree(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    f32 base_radius);

// Subdivided Gouraud-friendly snow floor so vertex lighting from 24 fairy lights forms silky light pools!
void mesh_add_subdivided_snow_floor(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    f32 half_x,
    f32 half_z,
    f32 y_level,
    int segs_x,
    int segs_z,
    const Vec3& color);

// Procedural ChristmasLand Toys, Snowmen, Lollipops, Toy Blocks & North Pole Lamps!
void prop_add_snowman(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 scale,
    f32 yaw_rad);

void prop_add_toy_nutcracker(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 scale,
    f32 yaw_rad);

void prop_add_giant_lollipop(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    f32 disc_radius,
    f32 yaw_rad,
    const Vec3& candy_col);

void prop_add_toy_cluster(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 scale,
    f32 yaw_rad);

void prop_add_north_pole_lamp(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    const Vec3& glow_col);

// Waist-high (1.20m) FPS tactical cover props: stand (1.53m eye) peeks over, crouch (0.83m) hides safely behind!
void prop_add_snowball_fort(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 width,
    f32 yaw_rad);

void prop_add_gift_barricade(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 yaw_rad);

void prop_add_parked_sleigh(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 yaw_rad);

// Rich 6DoF Flying Wonderland Spectacles + Friendly Pterodactyl Cockpit Frame!
void sculpt_pterodactyl_cockpit(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& cam_pos,
    const Quat& cam_rot,
    f32 sim_time,
    f32 speed);

void prop_add_giant_wreath_ring(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    const Vec3& axis_r,
    const Vec3& axis_u,
    f32 radius);

void prop_add_hot_air_balloon(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    f32 radius,
    const Vec3& col_a,
    const Vec3& col_b);

void prop_add_cloud_bank(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& center,
    f32 scale,
    const Vec3& tint);

void prop_add_sky_train_viaduct(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    f32 y_deck,
    f32 z_pos,
    f32 half_span,
    const Vec3& pier_col,
    const Vec3& trim_col);

void prop_add_garland_cable(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& p0,
    const Vec3& p1,
    f32 sag,
    int bulbs);

void prop_add_icicle_chandelier(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& top_anchor,
    f32 length_y,
    f32 spread_r,
    const Vec3& glow_col);

void prop_add_candy_windmill(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_center,
    f32 height,
    f32 yaw_rad);

// Classic Doom Chain-Reaction Holiday Firecracker Barrel & Armored Seismic TNT Keg!
void sculpt_explosive_barrel(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& base_pos,
    bool is_seismic,
    bool igniting,
    f32 hit_flash,
    f32 sim_time);

// Classic Doom Swirling North-Pole Star Teleporter Pad!
void sculpt_teleporter_pad(
    std::vector<PbrVertex>& verts,
    std::vector<u32>& indices,
    const Vec3& pos,
    bool is_destination_tint,
    f32 sim_time);

}  // namespace cd
