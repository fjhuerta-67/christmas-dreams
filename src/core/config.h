#pragma once

#include "core/types.h"

namespace cd {

enum class DifficultyLevel : u8 {
    CozyCocoa     = 0,  // Easy      (Treat Jar Invincibility = 20s, 0.85x nibbles)
    FestiveBaker  = 1,  // Normal    (Treat Jar Invincibility = 15s, 1.25x nibbles)
    BlizzardBlitz = 2,  // Hard      (Treat Jar Invincibility = 10s, 1.65x nibbles)
    SantasOven    = 3,  // Nightmare (Treat Jar Invincibility =  6s, 2.15x nibbles)
};

enum class ControlDevice : u8 {
    KeyboardMouse = 0,
    Gamepad       = 1,
    TouchScreen   = 2,
};

enum class ResolutionPreset : u8 {
    P720          = 0,  // 1280 x 720
    P1080         = 1,  // 1920 x 1080
    QHD           = 2,  // 2560 x 1440
    K2            = 3,  // 2048 x 1080
    K4            = 4,  // 3840 x 2160
    Ultrawide21x9 = 5,  // 5120 x 1440
    Custom        = 6,  // User-typed W x H
};

enum class GraphicsQuality : u8 {
    Low    = 0,  // Fast Gouraud + PBR Atlas (no RT rays/flares)
    Medium = 1,  // + Analytic RT Soft Shadows + HDR Bloom
    High   = 2,  // + RT Mirror Reflections + Anamorphic Flares + Jewel Halos (Default)
    Ultra  = 3,  // Max Cinema VFX: Full RT + Dual-Ring Bloom + Boosted Flares & Diamond Sparkles
};

enum class TexFilterMode : u8 {
    Bilinear  = 0,  // Classic linear magnification/minification (mip 0)
    Trilinear = 1,  // Full 8-level mipmap chain + linear mip blending (zero shimmer!)
    Aniso16x  = 2,  // Trilinear + 16x hardware Anisotropic Filtering (razor-sharp hallways! Default)
};

enum class DemosceneFxLevel : u8 {
    Subtle          = 0,  // Calm Toy-Story photorealistic mood
    ClassicC64      = 1,  // Classic C64/Amiga rasterbars, plasma, caustics & kaleidoscopes (Default!)
    FullPsychedelic = 2,  // Hardcore C64 demoscene overdrive — vivid dancing colors & cycling skies!
};

enum class PickupRuleMode : u8 {
    All7Standard    = 0,  // All 7 pickups incl. Ultimate Christmas Treat Jar!
    ClassicAmmoOnly = 1,  // Candy, Confetti, Cream & Warm Milk only
    ChaosDoubleJars = 2,  // Party Chaos: extra Treat Jars, Super Cocoa & Whipped Cream BFG!
};

enum class DeathmatchMode : u8 {
    TimedJoyTag       = 0,  // Default PartyMatch mode (M2 locked)
    LastSeriousCookie = 1,  // Cheer-Squad mode
};
using PartyMatchMode = DeathmatchMode;

enum class HdrMode : u8 {
    Auto  = 0,
    Hdr10 = 1,
    Sdr   = 2,
};

enum class RtTier : u8 {
    Auto        = 0,
    HardwareRt  = 1,
    SdfFallback = 2,
};

enum class HorizonAssist : u8 {
    Off    = 0,
    Gentle = 1,
    Strong = 2,
};

enum class SpatialAudioMode : u8 {
    Mono               = 0,
    Stereo             = 1,
    Spherical          = 2,  // 5.1/7.1 Surround / Dolby Atmos Spatial
    HrtfHeadphones     = 3,  // Open-HRTF Binaural Headphones (Default)
    // Legacy aliases preserved for existing tests & config compatibility
    AutoAtmosOrHrtf    = Spherical,
    OpenHrtfHeadphones = HrtfHeadphones,
    SurroundPcm        = Spherical,
};

enum class BleepStyle : u8 {
    Classic1kHz = 0,  // Default "F—(BLEEEP!)" TV censor tone
    SleighBell  = 1,  // Festive sleigh-bell chime bleep
};

enum class NetProfile : u8 {
    Auto        = 0,
    Normal30Hz  = 1,
    SlowNet20Hz = 2,
};

// Portable cross-platform KeyCode (Keyboard + Mouse — customizable in Config Menu!)
enum class KeyCode : u8 {
    None = 0,
    A = 1, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    Space, LShift, LCtrl, Tab,
    Up, Down, Left, Right,
    MouseLeft, MouseRight,
    Count
};

struct KeyBindings {
    KeyCode move_fwd     = KeyCode::W;
    KeyCode move_back    = KeyCode::S;
    KeyCode strafe_left  = KeyCode::A;
    KeyCode strafe_right = KeyCode::D;
    KeyCode jump_up      = KeyCode::Space;
    KeyCode crouch_down  = KeyCode::LCtrl;
    KeyCode roll_left    = KeyCode::Q;
    KeyCode roll_right   = KeyCode::E;
    KeyCode sprint_boost = KeyCode::LShift;
    KeyCode horizon_lvl  = KeyCode::R;
    KeyCode fire         = KeyCode::MouseLeft;
    KeyCode toggle_mode  = KeyCode::Tab;
};

struct Config {
    // 1. Difficulty Level, Active Campaign Level (1..10), Progression Lock & Dev Mode Gate!
    DifficultyLevel difficulty         = DifficultyLevel::FestiveBaker;
    u32             active_level       = 1;      // 1..10 (strictly separated On-Foot FPS & Pure 6DoF!)
    u32             max_unlocked_level = 1;      // Campaign progression lock (1..10); beat a level to unlock the next!
    bool            campaign_completed = false;  // Set true after befriending Santa Claus on L10!
    bool            dev_mode_unlocked  = false;  // Session Dev Mode gate (password: feb0375j$) -> unlocks all levels & dev keys!
    bool            third_person       = false;  // 'V' key toggles 1st-Person <-> 3rd-Person in BOTH FPS & 6DoF!

    // PartyMatch (Multiplayer — formerly Deathmatch!)
    DeathmatchMode dm_mode           = DeathmatchMode::TimedJoyTag;
    u32            dm_max_players    = 16;
    u32            dm_time_limit_sec = 300;
    LevelMode      dm_arena_mode     = LevelMode::OnFootFPS;
    u32            pm_arena_level    = 1;  // 1..10 selectable PartyMatch arena!
    PickupRuleMode pm_pickup_rules   = PickupRuleMode::All7Standard;
    u64            dm_seed           = 0;  // 0 = random

    // 2. Controls (Keyboard/Mouse, Gamepad Controller, Touch Screen + Customizable Keybinds!)
    ControlDevice control_device      = ControlDevice::KeyboardMouse;
    bool          touch_hud_overlay   = false;
    KeyBindings   binds{};
    f32           mouse_sens_fps      = 0.0022f;
    f32           mouse_sens_6dof     = 0.0026f;
    f32           gamepad_move_sens   = 1.00f;   // Left-stick movement/strafe responsiveness (0.30x..2.00x)
    f32           gamepad_aim_sens    = 1.25f;   // Right-stick aiming/turn speed multiplier (0.30x..4.00x)
    bool          invert_pitch_fps    = false;
    bool          invert_pitch_6dof   = false;
    HorizonAssist dof6_horizon_assist = HorizonAssist::Off;

    // 3a. Sound (Mono / Stereo / Spherical Dolby Atmos 7.1.4 / HRTF Headphones)
    f32              vol_master   = 0.85f;
    f32              vol_music    = 0.70f;
    f32              vol_sfx      = 0.90f;
    SpatialAudioMode spatial_mode = SpatialAudioMode::Spherical;
    BleepStyle       bleep_style  = BleepStyle::Classic1kHz;

    // 3b & 3c. Video Resolution, Fullscreen & Graphics Quality
    bool             fullscreen        = false;  // Windowed (default) vs Native/Borderless Fullscreen (F11 / Alt+Enter)
    ResolutionPreset res_preset        = ResolutionPreset::P720;
    u32              window_width      = 1280;
    u32              window_height     = 720;
    GraphicsQuality  graphics_quality  = GraphicsQuality::High;
    TexFilterMode    tex_filter        = TexFilterMode::Aniso16x;  // Bilinear / Trilinear / 16x Anisotropic!
    bool             fxaa_enabled      = true;                     // Crisp FXAA edge anti-aliasing!
    bool             rcas_sharpen      = true;                     // AMD-style RCAS contrast-adaptive sharpening!
    u32              render_scale_pct  = 100;                      // 75 (Perf), 100 (Native), 125/150/200 (SSAA Supersampling!)
    DemosceneFxLevel demoscene_fx      = DemosceneFxLevel::ClassicC64;
    HdrMode          hdr_mode          = HdrMode::Auto;
    u32              hdr_peak_nits     = 1000;
    RtTier           rt_tier           = RtTier::Auto;
    bool             anamorphic_flares = true;
    f32              fov_fps           = 100.0f;
    f32              fov_6dof          = 105.0f;
    u32              fps_cap           = 0;  // 0 = uncapped

    // Slow-Network UDP & Arcade High Score
    NetProfile net_profile     = NetProfile::Auto;
    u32        net_max_kbps    = 20;
    u16        udp_port        = 27125;  // Dec 25!
    u32        pm_bot_count    = 7;      // 0..15 smart AI Gingerbread Bots for instant 16P PartyMatch!
    char       pm_join_addr[48]= "127.0.0.1:27125";
    char       level_ranks[12] = "----------";  // Best S/A/B/C rank per campaign level L1..L10 ('-' = unranked)!
    u32        high_score      = 0;
};

f32         treat_jar_invincibility_sec(DifficultyLevel d);
f32         nibble_damage_scale(DifficultyLevel d);
const char* difficulty_label(DifficultyLevel d);
const char* control_device_label(ControlDevice d);
const char* audio_mode_label(SpatialAudioMode m);
const char* resolution_preset_label(ResolutionPreset p);
void        resolution_preset_dims(ResolutionPreset p, u32& out_w, u32& out_h);
const char* graphics_quality_label(GraphicsQuality q);
const char* tex_filter_label(TexFilterMode f);
const char* demoscene_fx_label(DemosceneFxLevel fx);
const char* pickup_rule_label(PickupRuleMode r);
LevelMode   level_mode_for_index(u32 level_1_to_10);
const char* level_name_short(u32 level_1_to_10);
const char* level_fx_tagline(u32 level_1_to_10);
const char* key_code_label(KeyCode k);

bool load_config(const char* path, Config& out_cfg);
bool save_config(const char* path, const Config& cfg);
bool parse_config_text(const char* text, Config& out_cfg);

}  // namespace cd
