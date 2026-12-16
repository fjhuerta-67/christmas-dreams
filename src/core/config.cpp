#include "core/config.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cd {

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

void apply_kv(const char* key, const char* val, Config& c) {
    if (eq(key, "dm_mode")) {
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
        if (eq(val, "auto_atmos_or_hrtf")) c.spatial_mode = SpatialAudioMode::AutoAtmosOrHrtf;
        else if (eq(val, "open_hrtf_headphones")) c.spatial_mode = SpatialAudioMode::OpenHrtfHeadphones;
        else if (eq(val, "surround_pcm")) c.spatial_mode = SpatialAudioMode::SurroundPcm;
        else if (eq(val, "stereo")) c.spatial_mode = SpatialAudioMode::Stereo;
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
    }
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
    if (s == SpatialAudioMode::OpenHrtfHeadphones) return "open_hrtf_headphones";
    if (s == SpatialAudioMode::SurroundPcm) return "surround_pcm";
    if (s == SpatialAudioMode::Stereo) return "stereo";
    return "auto_atmos_or_hrtf";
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

        // Strip inline comments (# or ;)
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
        "[deathmatch]\n"
        "dm_mode = %s\n"
        "dm_max_players = %u\n"
        "dm_time_limit_sec = %u\n"
        "dm_arena_mode = %s\n"
        "dm_seed = %llu\n\n"
        "[graphics]\n"
        "hdr_mode = %s\n"
        "hdr_peak_nits = %u\n"
        "rt_tier = %s\n"
        "anamorphic_flares = %s\n"
        "fov_fps = %.1f\n"
        "fov_6dof = %.1f\n"
        "fps_cap = %u\n"
        "window_width = %u\n"
        "window_height = %u\n\n"
        "[controls]\n"
        "mouse_sens_fps = %.6f\n"
        "mouse_sens_6dof = %.6f\n"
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
        "udp_port = %u\n",
        dm_mode_str(c.dm_mode),
        c.dm_max_players,
        c.dm_time_limit_sec,
        c.dm_arena_mode == LevelMode::Flight6DoF ? "6dof" : "fps",
        static_cast<unsigned long long>(c.dm_seed),
        hdr_mode_str(c.hdr_mode),
        c.hdr_peak_nits,
        rt_tier_str(c.rt_tier),
        c.anamorphic_flares ? "on" : "off",
        c.fov_fps,
        c.fov_6dof,
        c.fps_cap,
        c.window_width,
        c.window_height,
        c.mouse_sens_fps,
        c.mouse_sens_6dof,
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
        static_cast<unsigned>(c.udp_port));
    std::fclose(f);
    return true;
}

}  // namespace cd
