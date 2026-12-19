#include "core/config.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cd {

f32 treat_jar_invincibility_sec(DifficultyLevel d) {
    switch (d) {
        case DifficultyLevel::CozyCocoa:     return 20.0f;
        case DifficultyLevel::FestiveBaker:  return 15.0f;
        case DifficultyLevel::BlizzardBlitz: return 10.0f;
        case DifficultyLevel::SantasOven:    return 6.0f;
    }
    return 15.0f;
}

f32 nibble_damage_scale(DifficultyLevel d) {
    switch (d) {
        case DifficultyLevel::CozyCocoa:     return 0.65f;
        case DifficultyLevel::FestiveBaker:  return 1.00f;
        case DifficultyLevel::BlizzardBlitz: return 1.35f;
        case DifficultyLevel::SantasOven:    return 1.75f;
    }
    return 1.00f;
}

const char* difficulty_label(DifficultyLevel d) {
    switch (d) {
        case DifficultyLevel::CozyCocoa:     return "COZY COCOA (EASY - 20S JAR)";
        case DifficultyLevel::FestiveBaker:  return "FESTIVE BAKER (NORMAL - 15S JAR)";
        case DifficultyLevel::BlizzardBlitz: return "BLIZZARD BLITZ (HARD - 10S JAR)";
        case DifficultyLevel::SantasOven:    return "SANTAS OVEN (NIGHTMARE - 6S JAR)";
    }
    return "FESTIVE BAKER";
}

const char* control_device_label(ControlDevice d) {
    switch (d) {
        case ControlDevice::KeyboardMouse: return "KEYBOARD + MOUSE";
        case ControlDevice::Gamepad:       return "CONTROLLER (GAMEPAD)";
        case ControlDevice::TouchScreen:   return "TOUCH SCREEN";
    }
    return "KEYBOARD + MOUSE";
}

const char* audio_mode_label(SpatialAudioMode m) {
    switch (m) {
        case SpatialAudioMode::Mono:           return "MONO";
        case SpatialAudioMode::Stereo:         return "STEREO";
        case SpatialAudioMode::Spherical:      return "SPHERICAL (ATMOS / 3D)";
        case SpatialAudioMode::HrtfHeadphones: return "HRTF (HEADPHONES)";
    }
    return "HRTF (HEADPHONES)";
}

const char* resolution_preset_label(ResolutionPreset p) {
    switch (p) {
        case ResolutionPreset::P720:          return "720P (1280X720)";
        case ResolutionPreset::P1080:         return "1080P (1920X1080)";
        case ResolutionPreset::QHD:           return "QHD (2560X1440)";
        case ResolutionPreset::K2:            return "2K (2048X1080)";
        case ResolutionPreset::K4:            return "4K (3840X2160)";
        case ResolutionPreset::Ultrawide21x9: return "21:9 (5120X1440)";
        case ResolutionPreset::Custom:        return "CUSTOM";
    }
    return "720P (1280X720)";
}

void resolution_preset_dims(ResolutionPreset p, u32& out_w, u32& out_h) {
    switch (p) {
        case ResolutionPreset::P720:          out_w = 1280; out_h = 720;  break;
        case ResolutionPreset::P1080:         out_w = 1920; out_h = 1080; break;
        case ResolutionPreset::QHD:           out_w = 2560; out_h = 1440; break;
        case ResolutionPreset::K2:            out_w = 2048; out_h = 1080; break;
        case ResolutionPreset::K4:            out_w = 3840; out_h = 2160; break;
        case ResolutionPreset::Ultrawide21x9: out_w = 5120; out_h = 1440; break;
        case ResolutionPreset::Custom:        break;  // Keep typed custom W x H
    }
}

const char* graphics_quality_label(GraphicsQuality q) {
    switch (q) {
        case GraphicsQuality::Low:    return "LOW (MAX FPS)";
        case GraphicsQuality::Medium: return "MEDIUM (RT SHADOWS)";
        case GraphicsQuality::High:   return "HIGH (RT + FLARES)";
        case GraphicsQuality::Ultra:  return "ULTRA (CINEMA VFX)";
    }
    return "HIGH (RT + FLARES)";
}

const char* tex_filter_label(TexFilterMode f) {
    switch (f) {
        case TexFilterMode::Bilinear:  return "BILINEAR";
        case TexFilterMode::Trilinear: return "TRILINEAR (MIPMAPS)";
        case TexFilterMode::Aniso16x:  return "TRILINEAR + 16X ANISO";
    }
    return "TRILINEAR + 16X ANISO";
}

const char* demoscene_fx_label(DemosceneFxLevel fx) {
    switch (fx) {
        case DemosceneFxLevel::Subtle:          return "SUBTLE (CALM PIXAR)";
        case DemosceneFxLevel::ClassicC64:      return "CLASSIC C64 DEMOSCENE";
        case DemosceneFxLevel::FullPsychedelic: return "FULL PSYCHEDELIC C64!";
    }
    return "CLASSIC C64 DEMOSCENE";
}

const char* pickup_rule_label(PickupRuleMode r) {
    switch (r) {
        case PickupRuleMode::All7Standard:    return "ALL 7 (INC. TREAT JAR)";
        case PickupRuleMode::ClassicAmmoOnly: return "CLASSIC AMMO & MILK";
        case PickupRuleMode::ChaosDoubleJars: return "PARTY CHAOS (2X JARS!)";
    }
    return "ALL 7 (INC. TREAT JAR)";
}

LevelMode level_mode_for_index(u32 level_1_to_10) {
    // Strictly separated: L3, L5, L8 are Pure 6DoF Pterodactyl Flight; all others are On-Foot FPS!
    if (level_1_to_10 == 3u || level_1_to_10 == 5u || level_1_to_10 == 8u) {
        return LevelMode::Flight6DoF;
    }
    return LevelMode::OnFootFPS;
}

const char* level_name_short(u32 level_1_to_10) {
    switch (level_1_to_10) {
        case 1:  return "L1 PEPPERMINT OUTPOST";
        case 2:  return "L2 THE FROZEN NEST";
        case 3:  return "L3 MOONLIT CANYONS (6DOF)";
        case 4:  return "L4 CANDY FACTORY";
        case 5:  return "L5 PLASMA TUNNEL (6DOF)";
        case 6:  return "L6 CLOCKWORK MADNESS";
        case 7:  return "L7 GLACIER PALACE";
        case 8:  return "L8 COMET TRENCH (6DOF)";
        case 9:  return "L9 NEON GIFT VAULT";
        case 10: return "L10 SANTAS WORKSHOP";
        case 11: return "ULTRA SECRET PAC-MAN!";
        default: return "L1 PEPPERMINT OUTPOST";
    }
}

const char* level_fx_tagline(u32 level_1_to_10) {
    switch (level_1_to_10) {
        case 1:  return "POLAR AURORA + C64 CHASER BARS";
        case 2:  return "AMIGA COPPER BARS + RGB CAUSTICS";
        case 3:  return "22-DEG LUNAR HALO + STARFIELD";
        case 4:  return "ROTOZOOM FLOORS + 3D METABALLS";
        case 5:  return "C64 SINE PLASMA + NEON TUNNEL";
        case 6:  return "12-WAY KALEIDOSCOPE + CHECKERS";
        case 7:  return "MOIRE CRYSTAL RINGS + KEFRENS";
        case 8:  return "AMIGA WARP STARS + COMET TRAILS";
        case 9:  return "C64 COLOR-CYCLE FLOOR + BEAMS";
        case 10: return "DUAL PLASMA DOME + FIREWORKS";
        default: return "POLAR AURORA";
    }
}

const char* key_code_label(KeyCode k) {
    static const char* kNames[] = {
        "NONE",
        "A","B","C","D","E","F","G","H","I","J","K","L","M",
        "N","O","P","Q","R","S","T","U","V","W","X","Y","Z",
        "0","1","2","3","4","5","6","7","8","9",
        "SPACE","SHIFT","CTRL","TAB",
        "UP","DOWN","LEFT","RIGHT",
        "LMB","RMB"
    };
    u32 idx = static_cast<u32>(k);
    if (idx < static_cast<u32>(KeyCode::Count)) return kNames[idx];
    return "NONE";
}

namespace {

void trim_inplace(char* s) {
    char* start = s;
    while (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n') ++start;
    if (start != s) std::memmove(s, start, std::strlen(start) + 1);
    std::size_t n = std::strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
}

bool eq(const char* a, const char* b) { return std::strcmp(a, b) == 0; }

bool parse_bool(const char* v, bool def) {
    if (eq(v, "1") || eq(v, "true") || eq(v, "on") || eq(v, "yes")) return true;
    if (eq(v, "0") || eq(v, "false") || eq(v, "off") || eq(v, "no")) return false;
    return def;
}

KeyCode parse_key(const char* v, KeyCode def) {
    for (u32 i = 1; i < static_cast<u32>(KeyCode::Count); ++i) {
        if (eq(v, key_code_label(static_cast<KeyCode>(i)))) return static_cast<KeyCode>(i);
    }
    return def;
}

void apply_kv(const char* key, const char* val, Config& c) {
    if (eq(key, "difficulty")) {
        if (eq(val, "cozy_cocoa")) c.difficulty = DifficultyLevel::CozyCocoa;
        else if (eq(val, "festive_baker")) c.difficulty = DifficultyLevel::FestiveBaker;
        else if (eq(val, "blizzard_blitz")) c.difficulty = DifficultyLevel::BlizzardBlitz;
        else if (eq(val, "santas_oven")) c.difficulty = DifficultyLevel::SantasOven;
    } else if (eq(key, "control_device")) {
        if (eq(val, "keyboard_mouse")) c.control_device = ControlDevice::KeyboardMouse;
        else if (eq(val, "gamepad")) c.control_device = ControlDevice::Gamepad;
        else if (eq(val, "touch")) c.control_device = ControlDevice::TouchScreen;
    } else if (eq(key, "touch_hud_overlay")) {
        c.touch_hud_overlay = parse_bool(val, c.touch_hud_overlay);
    } else if (eq(key, "bind_fwd")) { c.binds.move_fwd = parse_key(val, c.binds.move_fwd);
    } else if (eq(key, "bind_back")) { c.binds.move_back = parse_key(val, c.binds.move_back);
    } else if (eq(key, "bind_left")) { c.binds.strafe_left = parse_key(val, c.binds.strafe_left);
    } else if (eq(key, "bind_right")) { c.binds.strafe_right = parse_key(val, c.binds.strafe_right);
    } else if (eq(key, "bind_jump")) { c.binds.jump_up = parse_key(val, c.binds.jump_up);
    } else if (eq(key, "bind_crouch")) { c.binds.crouch_down = parse_key(val, c.binds.crouch_down);
    } else if (eq(key, "bind_roll_l")) { c.binds.roll_left = parse_key(val, c.binds.roll_left);
    } else if (eq(key, "bind_roll_r")) { c.binds.roll_right = parse_key(val, c.binds.roll_right);
    } else if (eq(key, "bind_sprint")) { c.binds.sprint_boost = parse_key(val, c.binds.sprint_boost);
    } else if (eq(key, "bind_horizon")) { c.binds.horizon_lvl = parse_key(val, c.binds.horizon_lvl);
    } else if (eq(key, "bind_fire")) { c.binds.fire = parse_key(val, c.binds.fire);
    } else if (eq(key, "bind_mode")) { c.binds.toggle_mode = parse_key(val, c.binds.toggle_mode);
    } else if (eq(key, "fullscreen")) {
        c.fullscreen = parse_bool(val, c.fullscreen);
    } else if (eq(key, "third_person")) {
        c.third_person = parse_bool(val, c.third_person);
    } else if (eq(key, "res_preset")) {
        if (eq(val, "720p")) c.res_preset = ResolutionPreset::P720;
        else if (eq(val, "1080p")) c.res_preset = ResolutionPreset::P1080;
        else if (eq(val, "qhd")) c.res_preset = ResolutionPreset::QHD;
        else if (eq(val, "2k")) c.res_preset = ResolutionPreset::K2;
        else if (eq(val, "4k")) c.res_preset = ResolutionPreset::K4;
        else if (eq(val, "21x9")) c.res_preset = ResolutionPreset::Ultrawide21x9;
        else if (eq(val, "custom")) c.res_preset = ResolutionPreset::Custom;
    } else if (eq(key, "graphics_quality")) {
        if (eq(val, "low")) c.graphics_quality = GraphicsQuality::Low;
        else if (eq(val, "medium")) c.graphics_quality = GraphicsQuality::Medium;
        else if (eq(val, "high")) c.graphics_quality = GraphicsQuality::High;
        else if (eq(val, "ultra")) c.graphics_quality = GraphicsQuality::Ultra;
    } else if (eq(key, "tex_filter")) {
        if (eq(val, "bilinear")) c.tex_filter = TexFilterMode::Bilinear;
        else if (eq(val, "trilinear")) c.tex_filter = TexFilterMode::Trilinear;
        else if (eq(val, "aniso16x")) c.tex_filter = TexFilterMode::Aniso16x;
    } else if (eq(key, "fxaa_enabled")) {
        c.fxaa_enabled = parse_bool(val, c.fxaa_enabled);
    } else if (eq(key, "rcas_sharpen")) {
        c.rcas_sharpen = parse_bool(val, c.rcas_sharpen);
    } else if (eq(key, "render_scale_pct")) {
        c.render_scale_pct = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 75u, 200u);
    } else if (eq(key, "demoscene_fx")) {
        if (eq(val, "subtle")) c.demoscene_fx = DemosceneFxLevel::Subtle;
        else if (eq(val, "classic_c64")) c.demoscene_fx = DemosceneFxLevel::ClassicC64;
        else if (eq(val, "full_psychedelic")) c.demoscene_fx = DemosceneFxLevel::FullPsychedelic;
    } else if (eq(key, "active_level")) {
        c.active_level = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 1u, 10u);
    } else if (eq(key, "max_unlocked_level")) {
        c.max_unlocked_level = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 1u, 10u);
    } else if (eq(key, "campaign_completed")) {
        c.campaign_completed = parse_bool(val, c.campaign_completed);
    } else if (eq(key, "level_ranks")) {
        for (int i = 0; i < 10; ++i) {
            char ch = (val[i] != '\0') ? val[i] : '-';
            c.level_ranks[i] = (ch == 'S' || ch == 'A' || ch == 'B' || ch == 'C') ? ch : '-';
        }
        c.level_ranks[10] = '\0';
    } else if (eq(key, "high_score")) {
        c.high_score = static_cast<u32>(std::strtoul(val, nullptr, 10));
    } else if (eq(key, "pm_arena_level")) {
        c.pm_arena_level = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 1u, 10u);
    } else if (eq(key, "pm_pickup_rules")) {
        if (eq(val, "all_7")) c.pm_pickup_rules = PickupRuleMode::All7Standard;
        else if (eq(val, "classic_ammo")) c.pm_pickup_rules = PickupRuleMode::ClassicAmmoOnly;
        else if (eq(val, "chaos_double")) c.pm_pickup_rules = PickupRuleMode::ChaosDoubleJars;
    } else if (eq(key, "dm_mode")) {
        if (eq(val, "timed_joy_tag")) c.dm_mode = DeathmatchMode::TimedJoyTag;
        else if (eq(val, "last_serious_cookie")) c.dm_mode = DeathmatchMode::LastSeriousCookie;
    } else if (eq(key, "dm_max_players")) {
        c.dm_max_players = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 2u, 16u);
    } else if (eq(key, "dm_time_limit_sec")) {
        c.dm_time_limit_sec = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 30u, 3600u);
    } else if (eq(key, "dm_arena_mode")) {
        if (eq(val, "fps")) c.dm_arena_mode = LevelMode::OnFootFPS;
        else if (eq(val, "6dof")) c.dm_arena_mode = LevelMode::Flight6DoF;
    } else if (eq(key, "dm_seed")) {
        c.dm_seed = eq(val, "random") ? 0ULL : static_cast<u64>(std::strtoull(val, nullptr, 10));
    } else if (eq(key, "hdr_mode")) {
        if (eq(val, "auto")) c.hdr_mode = HdrMode::Auto;
        else if (eq(val, "hdr10")) c.hdr_mode = HdrMode::Hdr10;
        else if (eq(val, "sdr")) c.hdr_mode = HdrMode::Sdr;
    } else if (eq(key, "hdr_peak_nits")) {
        c.hdr_peak_nits = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 200u, 4000u);
    } else if (eq(key, "rt_tier")) {
        if (eq(val, "auto")) c.rt_tier = RtTier::Auto;
        else if (eq(val, "hardware_rt")) c.rt_tier = RtTier::HardwareRt;
        else if (eq(val, "sdf_fallback")) c.rt_tier = RtTier::SdfFallback;
    } else if (eq(key, "anamorphic_flares")) {
        c.anamorphic_flares = parse_bool(val, c.anamorphic_flares);
    } else if (eq(key, "fov_fps")) {
        c.fov_fps = clamp_val(static_cast<f32>(std::atof(val)), 70.0f, 125.0f);
    } else if (eq(key, "fov_6dof")) {
        c.fov_6dof = clamp_val(static_cast<f32>(std::atof(val)), 70.0f, 130.0f);
    } else if (eq(key, "fps_cap")) {
        c.fps_cap = static_cast<u32>(std::strtoul(val, nullptr, 10));
    } else if (eq(key, "window_width")) {
        c.window_width = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 640u, 7680u);
    } else if (eq(key, "window_height")) {
        c.window_height = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 360u, 4320u);
    } else if (eq(key, "mouse_sens_fps")) {
        c.mouse_sens_fps = clamp_val(static_cast<f32>(std::atof(val)), 0.0001f, 0.02f);
    } else if (eq(key, "mouse_sens_6dof")) {
        c.mouse_sens_6dof = clamp_val(static_cast<f32>(std::atof(val)), 0.0001f, 0.02f);
    } else if (eq(key, "gamepad_move_sens")) {
        c.gamepad_move_sens = clamp_val(static_cast<f32>(std::atof(val)), 0.30f, 2.00f);
    } else if (eq(key, "gamepad_aim_sens") || eq(key, "gamepad_sens")) {
        c.gamepad_aim_sens = clamp_val(static_cast<f32>(std::atof(val)), 0.30f, 4.00f);
    } else if (eq(key, "invert_pitch_fps")) {
        c.invert_pitch_fps = parse_bool(val, c.invert_pitch_fps);
    } else if (eq(key, "invert_pitch_6dof")) {
        c.invert_pitch_6dof = parse_bool(val, c.invert_pitch_6dof);
    } else if (eq(key, "dof6_horizon_assist")) {
        if (eq(val, "off")) c.dof6_horizon_assist = HorizonAssist::Off;
        else if (eq(val, "gentle")) c.dof6_horizon_assist = HorizonAssist::Gentle;
        else if (eq(val, "strong")) c.dof6_horizon_assist = HorizonAssist::Strong;
    } else if (eq(key, "vol_master")) {
        c.vol_master = clamp_val(static_cast<f32>(std::atof(val)), 0.0f, 1.0f);
    } else if (eq(key, "vol_music")) {
        c.vol_music = clamp_val(static_cast<f32>(std::atof(val)), 0.0f, 1.0f);
    } else if (eq(key, "vol_sfx")) {
        c.vol_sfx = clamp_val(static_cast<f32>(std::atof(val)), 0.0f, 1.0f);
    } else if (eq(key, "spatial_mode")) {
        if (eq(val, "mono")) c.spatial_mode = SpatialAudioMode::Mono;
        else if (eq(val, "stereo")) c.spatial_mode = SpatialAudioMode::Stereo;
        else if (eq(val, "spherical") || eq(val, "auto_atmos_or_hrtf") || eq(val, "surround_pcm")) c.spatial_mode = SpatialAudioMode::Spherical;
        else if (eq(val, "hrtf") || eq(val, "open_hrtf_headphones")) c.spatial_mode = SpatialAudioMode::HrtfHeadphones;
    } else if (eq(key, "bleep_style")) {
        if (eq(val, "classic_1khz")) c.bleep_style = BleepStyle::Classic1kHz;
        else if (eq(val, "sleigh_bell")) c.bleep_style = BleepStyle::SleighBell;
    } else if (eq(key, "net_profile")) {
        if (eq(val, "auto")) c.net_profile = NetProfile::Auto;
        else if (eq(val, "normal_30hz")) c.net_profile = NetProfile::Normal30Hz;
        else if (eq(val, "slow_net_20hz")) c.net_profile = NetProfile::SlowNet20Hz;
    } else if (eq(key, "net_max_kbps")) {
        c.net_max_kbps = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 5u, 256u);
    } else if (eq(key, "udp_port")) {
        c.udp_port = static_cast<u16>(clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 1024u, 65535u));
    } else if (eq(key, "pm_bot_count")) {
        c.pm_bot_count = clamp_val(static_cast<u32>(std::strtoul(val, nullptr, 10)), 0u, 15u);
    } else if (eq(key, "pm_join_addr")) {
        std::snprintf(c.pm_join_addr, sizeof(c.pm_join_addr), "%.47s", val);
    }
}

const char* diff_str(DifficultyLevel d) {
    if (d == DifficultyLevel::CozyCocoa) return "cozy_cocoa";
    if (d == DifficultyLevel::BlizzardBlitz) return "blizzard_blitz";
    if (d == DifficultyLevel::SantasOven) return "santas_oven";
    return "festive_baker";
}
const char* ctrl_str(ControlDevice d) {
    if (d == ControlDevice::Gamepad) return "gamepad";
    if (d == ControlDevice::TouchScreen) return "touch";
    return "keyboard_mouse";
}
const char* res_str(ResolutionPreset p) {
    switch (p) {
        case ResolutionPreset::P720: return "720p";
        case ResolutionPreset::P1080: return "1080p";
        case ResolutionPreset::QHD: return "qhd";
        case ResolutionPreset::K2: return "2k";
        case ResolutionPreset::K4: return "4k";
        case ResolutionPreset::Ultrawide21x9: return "21x9";
        case ResolutionPreset::Custom: return "custom";
    }
    return "720p";
}
const char* qual_str(GraphicsQuality q) {
    if (q == GraphicsQuality::Low) return "low";
    if (q == GraphicsQuality::Medium) return "medium";
    if (q == GraphicsQuality::Ultra) return "ultra";
    return "high";
}
const char* tex_filter_str(TexFilterMode f) {
    if (f == TexFilterMode::Bilinear) return "bilinear";
    if (f == TexFilterMode::Trilinear) return "trilinear";
    return "aniso16x";
}
const char* demo_fx_str(DemosceneFxLevel fx) {
    if (fx == DemosceneFxLevel::Subtle) return "subtle";
    if (fx == DemosceneFxLevel::FullPsychedelic) return "full_psychedelic";
    return "classic_c64";
}
const char* pickup_rule_str(PickupRuleMode r) {
    if (r == PickupRuleMode::ClassicAmmoOnly) return "classic_ammo";
    if (r == PickupRuleMode::ChaosDoubleJars) return "chaos_double";
    return "all_7";
}
const char* dm_mode_str(DeathmatchMode m) {
    return m == DeathmatchMode::LastSeriousCookie ? "last_serious_cookie" : "timed_joy_tag";
}
const char* hdr_mode_str(HdrMode m) {
    if (m == HdrMode::Hdr10) return "hdr10";
    if (m == HdrMode::Sdr) return "sdr";
    return "auto";
}
const char* rt_tier_str(RtTier t) {
    if (t == RtTier::HardwareRt) return "hardware_rt";
    if (t == RtTier::SdfFallback) return "sdf_fallback";
    return "auto";
}
const char* horizon_str(HorizonAssist h) {
    if (h == HorizonAssist::Off) return "off";
    if (h == HorizonAssist::Strong) return "strong";
    return "gentle";
}
const char* spatial_str(SpatialAudioMode s) {
    if (s == SpatialAudioMode::Mono) return "mono";
    if (s == SpatialAudioMode::Stereo) return "stereo";
    if (s == SpatialAudioMode::Spherical) return "spherical";
    return "hrtf";
}
const char* bleep_str(BleepStyle b) {
    return b == BleepStyle::SleighBell ? "sleigh_bell" : "classic_1khz";
}
const char* net_profile_str(NetProfile p) {
    if (p == NetProfile::Normal30Hz) return "normal_30hz";
    if (p == NetProfile::SlowNet20Hz) return "slow_net_20hz";
    return "auto";
}

}  // namespace

bool parse_config_text(const char* text, Config& out_cfg) {
    if (!text) return false;
    const char* p = text;
    char line[256];
    while (*p) {
        std::size_t len = 0;
        while (*p && *p != '\n' && len < sizeof(line) - 1) {
            line[len++] = *p++;
        }
        while (*p && *p != '\n') ++p;
        if (*p == '\n') ++p;
        line[len] = '\0';

        for (std::size_t i = 0; line[i]; ++i) {
            if (line[i] == '#' || line[i] == ';') {
                line[i] = '\0';
                break;
            }
        }
        trim_inplace(line);
        if (line[0] == '\0' || line[0] == '[') continue;

        char* eq_pos = std::strchr(line, '=');
        if (!eq_pos) continue;
        *eq_pos = '\0';
        char* key = line;
        char* val = eq_pos + 1;
        trim_inplace(key);
        trim_inplace(val);
        if (key[0] && val[0]) {
            apply_kv(key, val, out_cfg);
        }
    }
    return true;
}

bool load_config(const char* path, Config& out_cfg) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    if (sz <= 0 || sz > 65536) {
        std::fclose(f);
        return false;
    }
    std::fseek(f, 0, SEEK_SET);
    char buf[65537];
    std::size_t rd = std::fread(buf, 1, static_cast<std::size_t>(sz), f);
    std::fclose(f);
    buf[rd] = '\0';
    return parse_config_text(buf, out_cfg);
}

bool save_config(const char* path, const Config& c) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    std::fprintf(f,
        "# Christmas Dreams - Config Options\n"
        "[game]\n"
        "difficulty = %s\n"
        "active_level = %u\n"
        "third_person = %s\n\n"
        "[partymatch]\n"
        "dm_mode = %s\n"
        "dm_max_players = %u\n"
        "dm_time_limit_sec = %u\n"
        "dm_arena_mode = %s\n"
        "pm_arena_level = %u\n"
        "pm_pickup_rules = %s\n"
        "dm_seed = %llu\n\n"
        "[graphics]\n"
        "fullscreen = %s\n"
        "res_preset = %s\n"
        "window_width = %u\n"
        "window_height = %u\n"
        "graphics_quality = %s\n"
        "tex_filter = %s\n"
        "fxaa_enabled = %s\n"
        "rcas_sharpen = %s\n"
        "render_scale_pct = %u\n"
        "demoscene_fx = %s\n"
        "hdr_mode = %s\n"
        "hdr_peak_nits = %u\n"
        "rt_tier = %s\n"
        "anamorphic_flares = %s\n"
        "fov_fps = %.1f\n"
        "fov_6dof = %.1f\n"
        "fps_cap = %u\n\n"
        "[controls]\n"
        "control_device = %s\n"
        "touch_hud_overlay = %s\n"
        "bind_fwd = %s\n"
        "bind_back = %s\n"
        "bind_left = %s\n"
        "bind_right = %s\n"
        "bind_jump = %s\n"
        "bind_crouch = %s\n"
        "bind_roll_l = %s\n"
        "bind_roll_r = %s\n"
        "bind_sprint = %s\n"
        "bind_horizon = %s\n"
        "bind_fire = %s\n"
        "bind_mode = %s\n"
        "mouse_sens_fps = %.6f\n"
        "mouse_sens_6dof = %.6f\n"
        "gamepad_move_sens = %.2f\n"
        "gamepad_aim_sens = %.2f\n"
        "invert_pitch_fps = %s\n"
        "invert_pitch_6dof = %s\n"
        "dof6_horizon_assist = %s\n\n"
        "[audio]\n"
        "vol_master = %.2f\n"
        "vol_music = %.2f\n"
        "vol_sfx = %.2f\n"
        "spatial_mode = %s\n"
        "bleep_style = %s\n\n"
        "[network]\n"
        "net_profile = %s\n"
        "net_max_kbps = %u\n"
        "udp_port = %u\n"
        "pm_bot_count = %u\n"
        "pm_join_addr = %s\n"
        "max_unlocked_level = %u\n"
        "campaign_completed = %s\n"
        "level_ranks = %.10s\n"
        "high_score = %u\n",
        diff_str(c.difficulty),
        c.active_level,
        c.third_person ? "on" : "off",
        dm_mode_str(c.dm_mode),
        c.dm_max_players,
        c.dm_time_limit_sec,
        c.dm_arena_mode == LevelMode::Flight6DoF ? "6dof" : "fps",
        c.pm_arena_level,
        pickup_rule_str(c.pm_pickup_rules),
        static_cast<unsigned long long>(c.dm_seed),
        c.fullscreen ? "on" : "off",
        res_str(c.res_preset),
        c.window_width,
        c.window_height,
        qual_str(c.graphics_quality),
        tex_filter_str(c.tex_filter),
        c.fxaa_enabled ? "on" : "off",
        c.rcas_sharpen ? "on" : "off",
        c.render_scale_pct,
        demo_fx_str(c.demoscene_fx),
        hdr_mode_str(c.hdr_mode),
        c.hdr_peak_nits,
        rt_tier_str(c.rt_tier),
        c.anamorphic_flares ? "on" : "off",
        c.fov_fps,
        c.fov_6dof,
        c.fps_cap,
        ctrl_str(c.control_device),
        c.touch_hud_overlay ? "on" : "off",
        key_code_label(c.binds.move_fwd),
        key_code_label(c.binds.move_back),
        key_code_label(c.binds.strafe_left),
        key_code_label(c.binds.strafe_right),
        key_code_label(c.binds.jump_up),
        key_code_label(c.binds.crouch_down),
        key_code_label(c.binds.roll_left),
        key_code_label(c.binds.roll_right),
        key_code_label(c.binds.sprint_boost),
        key_code_label(c.binds.horizon_lvl),
        key_code_label(c.binds.fire),
        key_code_label(c.binds.toggle_mode),
        c.mouse_sens_fps,
        c.mouse_sens_6dof,
        c.gamepad_move_sens,
        c.gamepad_aim_sens,
        c.invert_pitch_fps ? "on" : "off",
        c.invert_pitch_6dof ? "on" : "off",
        horizon_str(c.dof6_horizon_assist),
        c.vol_master,
        c.vol_music,
        c.vol_sfx,
        spatial_str(c.spatial_mode),
        bleep_str(c.bleep_style),
        net_profile_str(c.net_profile),
        c.net_max_kbps,
        static_cast<unsigned>(c.udp_port),
        c.pm_bot_count,
        c.pm_join_addr,
        c.max_unlocked_level,
        c.campaign_completed ? "on" : "off",
        c.level_ranks,
        c.high_score);
    std::fclose(f);
    return true;
}

}  // namespace cd
