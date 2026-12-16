#pragma once

#include "core/types.h"

namespace cd {

enum class DeathmatchMode : u8 {
    TimedJoyTag       = 0,  // Default (M2 locked)
    LastSeriousCookie = 1,  // Cheer-Squad mode
};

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
    AutoAtmosOrHrtf    = 0,
    OpenHrtfHeadphones = 1,
    SurroundPcm        = 2,
    Stereo             = 3,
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

struct Config {
    // Deathmatch & Match
    DeathmatchMode dm_mode           = DeathmatchMode::TimedJoyTag;
    u32            dm_max_players    = 16;
    u32            dm_time_limit_sec = 300;
    LevelMode      dm_arena_mode     = LevelMode::OnFootFPS;
    u64            dm_seed           = 0;  // 0 = random

    // Graphics & HDR10
    HdrMode hdr_mode          = HdrMode::Auto;
    u32     hdr_peak_nits     = 1000;
    RtTier  rt_tier           = RtTier::Auto;
    bool    anamorphic_flares = true;
    f32     fov_fps           = 100.0f;
    f32     fov_6dof          = 105.0f;
    u32     fps_cap           = 0;  // 0 = uncapped
    u32     window_width      = 1280;
    u32     window_height     = 720;

    // Controls (strictly tuned per movement mode)
    f32           mouse_sens_fps      = 0.0022f;
    f32           mouse_sens_6dof     = 0.0026f;
    bool          invert_pitch_fps    = false;
    bool          invert_pitch_6dof   = false;
    HorizonAssist dof6_horizon_assist = HorizonAssist::Gentle;

    // 3D Spherical Hi-Fi Audio
    f32              vol_master   = 0.85f;
    f32              vol_music    = 0.70f;
    f32              vol_sfx      = 0.90f;
    SpatialAudioMode spatial_mode = SpatialAudioMode::AutoAtmosOrHrtf;
    BleepStyle       bleep_style  = BleepStyle::Classic1kHz;

    // Slow-Network UDP
    NetProfile net_profile  = NetProfile::Auto;
    u32        net_max_kbps = 20;
    u16        udp_port     = 27125;  // Dec 25!
};

bool load_config(const char* path, Config& out_cfg);
bool save_config(const char* path, const Config& cfg);
bool parse_config_text(const char* text, Config& out_cfg);

}  // namespace cd
