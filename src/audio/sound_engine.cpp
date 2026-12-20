#include "audio/sound_engine.h"
#include "audio/music_scores.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#if defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <spatialaudioclient.h>
#include <mmsystem.h>
#include <thread>
#elif defined(__ANDROID__) || defined(__linux__)
#include <dlfcn.h>
#include <thread>
#endif

namespace cd {

namespace {

inline f32 midi_to_hz(f32 midi) {
    return 440.0f * std::pow(2.0f, (midi - 69.0f) * (1.0f / 12.0f));
}

// The score uses integer MIDI pitches. Build the 512-byte table once, outside the audio callback.
const auto kNoteFrequencies = [] {
    std::array<f32, 128> hz{};
    for (u32 i = 0; i < hz.size(); ++i) hz[i] = midi_to_hz(static_cast<f32>(i));
    return hz;
}();

inline f32 note_hz(i32 note) {
    if (static_cast<u32>(note) < kNoteFrequencies.size()) return kNoteFrequencies[note];
    return midi_to_hz(static_cast<f32>(note));  // Preserve out-of-range transpositions.
}

// Band-limited PolyBLEP residual for silky, alias-free sparkling treble up to 20 kHz!
inline f32 poly_blep(f32 t, f32 dt) {
    if (dt <= 1e-6f) return 0.0f;
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

inline f32 blep_saw(f32 ph, f32 dt) {
    return (2.0f * ph - 1.0f) - poly_blep(ph, dt);
}

inline f32 blep_pulse(f32 ph, f32 dt, f32 pw) {
    f32 s = (ph < pw) ? 1.0f : -1.0f;
    s += poly_blep(ph, dt);
    f32 p2 = ph + (1.0f - pw);
    if (p2 >= 1.0f) p2 -= 1.0f;
    s -= poly_blep(p2, dt);
    return s;
}

inline f32 fast_white_noise(u32& state) {
    state = state * 1664525u + 1013904223u;
    return (static_cast<f32>((state >> 8) & 0xFFFFu) * (1.0f / 32767.5f)) - 1.0f;
}

// 2-pole resonant bandpass resonator for expressive Pixar-style Formant Voices & Giggly Elves!
struct FormantCoeffs {
    f32 g, c, r2;

    f32 step(f32 x, f32& y1, f32& y2) const {
        f32 y = g * x + c * y1 - r2 * y2;
        y2 = y1;
        y1 = y;
        return y;
    }
};

inline FormantCoeffs formant_coeffs(f32 freq_hz, f32 bw_hz) {
    constexpr f32 kInvSr = 1.0f / 48000.0f;
    f32 r  = std::exp(-kPi * clamp_val(bw_hz, 40.0f, 1800.0f) * kInvSr);
    f32 c  = 2.0f * r * std::cos(kTwoPi * clamp_val(freq_hz, 90.0f, 12000.0f) * kInvSr);
    return {(1.0f - r) * 1.4f, c, r * r};
}

inline f32 step_formant(f32 x, f32 freq_hz, f32 bw_hz, f32& y1, f32& y2) {
    return formant_coeffs(freq_hz, bw_hz).step(x, y1, y2);
}

// Compute listener-relative 3D coordinates (+X right, +Y up, -Z forward — matching OpenGL & Windows Atmos!),
// distance attenuation, and true 3D radial Doppler ratio!
struct SpatialCoords {
    f32 lx, ly, lz_neg_fwd;  // Listener-local coords (+X right, +Y up, -Z forward)
    f32 dist;
    f32 atten;
    f32 az;                  // Azimuth radians: 0=front, +pi/2=right, -pi/2=left, +-pi=back
    f32 el;                  // Elevation radians: +pi/2=above, -pi/2=below
    f32 doppler;             // Pitch multiplier [0.72 .. 1.38]
};

SpatialCoords eval_spatial(const ListenerPose& lis, const Vec3& src_pos, const Vec3& src_vel) {
    Vec3 rel = src_pos - lis.pos;
    f32 dist = length(rel);
    f32 safe_d = max_val(dist, 0.25f);

    // Full 6DoF quaternion world -> listener transform! (When upside-down in Descent 6DoF, above sounds below!)
    Vec3 loc = lis.rot.conjugate().rotate(rel);
    // In our camera convention: rot.right()=(1,0,0), rot.up()=(0,1,0), rot.forward()=(0,0,-1)
    // So loc.x = +right, loc.y = +up, loc.z = -forward!
    f32 fwd = -loc.z;
    f32 horiz = std::sqrt(loc.x * loc.x + fwd * fwd);

    SpatialCoords sc{};
    sc.lx         = loc.x;
    sc.ly         = loc.y;
    sc.lz_neg_fwd = loc.z;
    sc.dist       = dist;
    sc.atten      = 1.0f / (1.0f + 0.085f * dist + 0.0045f * dist * dist);
    sc.az         = std::atan2(loc.x, fwd);
    sc.el         = std::atan2(loc.y, max_val(horiz, 1e-4f));

    // True 3D radial Doppler shift (speed of sound = 343 m/s, gentle musical clamp)
    Vec3 dir = rel * (1.0f / safe_d);
    f32 v_rel = dot(lis.vel - src_vel, dir);  // Positive when approaching!
    sc.doppler = clamp_val(343.0f / max_val(343.0f - v_rel, 120.0f), 0.72f, 1.38f);
    return sc;
}

// Direction is fixed for a render block; only the ear delays' contents and filter states evolve per sample.
struct HrtfPan {
    f32 delay_l, delay_r;
    f32 shadow_l, shadow_r;
    f32 gain_l, gain_r;
    f32 el_boost;
    FormantCoeffs pinna;
};

HrtfPan compute_hrtf(f32 az, f32 el) {
    // Woodworth ITD, contralateral head shadow and analytical pinna elevation/front-back cues.
    const f32 pan = std::sin(az);
    const f32 itd_sec = (0.0875f / 343.0f) * (pan + az * 0.65f) * std::cos(el);
    const f32 delay = clamp_val(itd_sec * static_cast<f32>(SoundEngine::kSampleRate), -30.0f, 30.0f);
    const f32 back_damp = (std::cos(az) < 0.0f) ? 0.82f : 1.0f;
    return {
        max_val(0.0f, delay), max_val(0.0f, -delay),
        clamp_val(1.0f - max_val(0.0f,  pan) * 0.72f, 0.22f, 1.0f),
        clamp_val(1.0f - max_val(0.0f, -pan) * 0.72f, 0.22f, 1.0f),
        clamp_val(0.76f - pan * 0.44f, 0.24f, 1.12f) * back_damp,
        clamp_val(0.76f + pan * 0.44f, 0.24f, 1.12f) * back_damp,
        el * 0.32f, formant_coeffs(8200.0f + el * 2400.0f, 1600.0f),
    };
}

// Compute 7.1.4 Spherical VBAP speaker weights (FL, FR, FC, LFE, BL, BR, SL, SR, TFL, TFR, TBL, TBR)!
void compute_vbap_714(f32 az, f32 el, f32 out_g[12]) {
    for (int i = 0; i < 12; ++i) out_g[i] = 0.0f;
    f32 c_el = std::cos(el);
    f32 s_el = std::sin(el);
    f32 dx = std::sin(az) * c_el;  // +right
    f32 dz = std::cos(az) * c_el;  // +front
    f32 dy = s_el;                 // +up

    // Horizontal layer (7 ear-level speakers)
    static constexpr f32 kHorizAng[7] = {
        -0.5236f,  // 0: FL (-30 deg)
         0.5236f,  // 1: FR (+30 deg)
         0.0000f,  // 2: FC (  0 deg)
        -2.3562f,  // 4: BL (-135 deg)
         2.3562f,  // 5: BR (+135 deg)
        -1.5708f,  // 6: SL (-90 deg)
         1.5708f,  // 7: SR (+90 deg)
    };
    static constexpr int kHorizIdx[7] = {0, 1, 2, 4, 5, 6, 7};

    // Overhead height layer (4 Dolby Atmos ceiling speakers: TFL, TFR, TBL, TBR)
    static constexpr f32 kTopX[4] = {-0.55f,  0.55f, -0.55f,  0.55f};
    static constexpr f32 kTopZ[4] = { 0.55f,  0.55f, -0.55f, -0.55f};
    static constexpr f32 kTopY    = 0.625f;

    f32 sum_sq = 0.0f;
    f32 h_weight = clamp_val(1.0f - max_val(0.0f, dy) * 0.85f, 0.15f, 1.0f);
    for (int i = 0; i < 7; ++i) {
        f32 sx = std::sin(kHorizAng[i]);
        f32 sz = std::cos(kHorizAng[i]);
        f32 dp = dx * sx + dz * sz;
        f32 g  = (dp > 0.0f) ? (dp * dp * h_weight) : 0.0f;
        out_g[kHorizIdx[i]] = g;
        sum_sq += g * g;
    }
    f32 top_w = clamp_val((dy + 0.12f) * 1.15f, 0.0f, 1.0f);
    if (top_w > 0.001f) {
        for (int i = 0; i < 4; ++i) {
            f32 dp = dx * kTopX[i] + dz * kTopZ[i] + dy * kTopY;
            f32 g  = (dp > 0.0f) ? (dp * dp * top_w) : 0.0f;
            out_g[8 + i] = g;
            sum_sq += g * g;
        }
    }
    if (sum_sq > 1e-6f) {
        f32 inv_n = 1.0f / std::sqrt(sum_sq);
        for (int i = 0; i < 12; ++i) out_g[i] *= inv_n;
    } else {
        out_g[0] = 0.707f;
        out_g[1] = 0.707f;
    }
}

#if defined(__APPLE__)
struct MacAudioUnitBackend {
    AudioUnit au       = nullptr;
    u32       channels = 2;
    SpatialAudioMode mode = SpatialAudioMode::Spherical;
};

OSStatus mac_au_render_cb(
    void* inRefCon,
    AudioUnitRenderActionFlags* /*ioActionFlags*/,
    const AudioTimeStamp* /*inTimeStamp*/,
    UInt32 /*inBusNumber*/,
    UInt32 inNumberFrames,
    AudioBufferList* ioData) {
    auto* self = static_cast<SoundEngine*>(inRefCon);
    if (!ioData || ioData->mNumberBuffers == 0 || !ioData->mBuffers[0].mData) return noErr;
    auto* dst = static_cast<f32*>(ioData->mBuffers[0].mData);
    u32 ch = ioData->mBuffers[0].mNumberChannels;
    if (ch == 0u) ch = self->output_channel_count();
    if (ioData->mBuffers[0].mDataByteSize < inNumberFrames * ch * sizeof(f32)) return noErr;
    self->render_interleaved_f32(dst, inNumberFrames, ch, self->spatial_mode());
    return noErr;
}
#elif defined(_WIN32)
struct WinSpatialBackend {
    std::thread       thr;
    std::atomic<bool> quit{false};
    SpatialAudioMode  req_mode = SpatialAudioMode::Spherical;
};
#endif

}  // namespace

SoundEngine::SoundEngine() {
    std::snprintf(backend_label_, sizeof(backend_label_), "HEADLESS 48K 32F");
}

SoundEngine::~SoundEngine() {
    stop();
}

const char* SoundEngine::output_mode_label() const {
    return backend_label_;
}

void SoundEngine::set_track(MusicTrack track) {
    track_.store(static_cast<u8>(track), std::memory_order_relaxed);
}

void SoundEngine::set_track_for_level(u32 level_1_to_11) {
    if (level_1_to_11 == 11u) {
        set_track(MusicTrack::Disco8Bit);
    } else {
        u32 lv = clamp_val(level_1_to_11, 1u, 10u);
        set_track(static_cast<MusicTrack>(lv));
    }
}

void SoundEngine::set_volumes(f32 master, f32 music, f32 sfx) {
    vol_master_q16_.store(static_cast<u32>(clamp_val(master, 0.0f, 1.0f) * 65535.0f), std::memory_order_relaxed);
    vol_music_q16_.store (static_cast<u32>(clamp_val(music,  0.0f, 1.0f) * 65535.0f), std::memory_order_relaxed);
    vol_sfx_q16_.store   (static_cast<u32>(clamp_val(sfx,    0.0f, 1.0f) * 65535.0f), std::memory_order_relaxed);
}

void SoundEngine::set_spatial_mode(SpatialAudioMode mode) {
    spatial_mode_.store(static_cast<u8>(mode), std::memory_order_relaxed);
}

void SoundEngine::set_listener(const ListenerPose& pose) {
    u32 cur = listener_idx_.load(std::memory_order_relaxed);
    u32 nxt = 1u - cur;
    listener_slots_[nxt] = pose;
    listener_idx_.store(nxt, std::memory_order_release);
}

void SoundEngine::set_atmosphere(const AudioAtmosphere& atmo) {
    u32 cur = atmo_idx_.load(std::memory_order_relaxed);
    u32 nxt = 1u - cur;
    atmo_slots_[nxt] = atmo;
    atmo_idx_.store(nxt, std::memory_order_release);
}

bool SoundEngine::push_event(const SoundEvent& ev) {
    u32 w = q_write_.load(std::memory_order_relaxed);
    u32 r = q_read_.load(std::memory_order_acquire);
    if (((w + 1u) & (kQueueCapacity - 1u)) == r) return false;  // Full (lock-free drop safety)
    queue_[w] = ev;
    q_write_.store((w + 1u) & (kQueueCapacity - 1u), std::memory_order_release);
    return true;
}

void SoundEngine::play_2d(SfxKind kind, f32 gain, f32 pitch, u8 extra) {
    SoundEvent ev{};
    ev.kind  = kind;
    ev.extra = extra;
    ev.is_2d = 1;
    ev.gain  = gain;
    ev.pitch = pitch;
    push_event(ev);
}

void SoundEngine::play_3d(SfxKind kind, const Vec3& pos, const Vec3& vel, f32 gain, f32 pitch, f32 occlusion, u8 extra) {
    SoundEvent ev{};
    ev.kind      = kind;
    ev.extra     = extra;
    ev.is_2d     = 0;
    ev.pos       = pos;
    ev.vel       = vel;
    ev.gain      = gain;
    ev.pitch     = pitch;
    ev.occlusion = clamp_val(occlusion, 0.0f, 1.0f);
    push_event(ev);
}

void SoundEngine::drain_events() {
    u32 r = q_read_.load(std::memory_order_relaxed);
    u32 w = q_write_.load(std::memory_order_acquire);
    while (r != w) {
        spawn_voice(queue_[r]);
        r = (r + 1u) & (kQueueCapacity - 1u);
    }
    q_read_.store(r, std::memory_order_release);
}

void SoundEngine::spawn_voice(const SoundEvent& ev) {
    // Pick first inactive slot, or steal oldest voice so audio NEVER starves during 16-player chaos!
    u32 best = 0;
    f32 oldest_ratio = -1.0f;
    for (u32 i = 0; i < kMaxVoices; ++i) {
        if (!voices_[i].active) { best = i; break; }
        f32 ratio = voices_[i].age / max_val(voices_[i].dur, 0.05f);
        if (ratio > oldest_ratio) { oldest_ratio = ratio; best = i; }
    }

    Voice& v = voices_[best];
    v = Voice{};
    v.active    = true;
    v.is_2d     = (ev.is_2d != 0u);
    v.kind      = ev.kind;
    v.extra     = ev.extra;
    v.pos       = ev.pos;
    v.vel       = ev.vel;
    v.gain      = clamp_val(ev.gain, 0.05f, 2.2f);
    v.pitch     = clamp_val(ev.pitch, 0.45f, 2.4f);
    v.occlusion = clamp_val(ev.occlusion, 0.0f, 1.0f);
    voice_rng_  = voice_rng_ * 1664525u + 1013904223u;
    v.rng       = voice_rng_ | 1u;

    // Auto-Harmonizer: snap musical weapon pitches to the active level's live harmonic triad!
    f32 rnd0 = static_cast<f32>((v.rng >> 8)  & 0xFFu) * (1.0f / 255.0f);
    f32 rnd1 = static_cast<f32>((v.rng >> 16) & 0xFFu) * (1.0f / 255.0f);
    u8 c0 = cur_chord_[0];
    u8 c1 = cur_chord_[1];
    u8 c2 = cur_chord_[2];
    u8 chord_note = cur_chord_[(v.rng + ev.extra) % 3u];

    switch (ev.kind) {
        case SfxKind::WeaponFlute:
            v.dur = 0.28f;
            v.f0  = midi_to_hz(static_cast<f32>(chord_note) + 12.0f) * v.pitch;
            v.f1  = midi_to_hz(static_cast<f32>(c2) + 12.0f) * v.pitch;
            break;
        case SfxKind::WeaponCandy:
            v.dur = 0.20f;
            v.f0  = midi_to_hz(static_cast<f32>(chord_note) + 24.0f) * v.pitch;
            v.f1  = 160.0f;
            break;
        case SfxKind::WeaponPartyPopper:
            v.dur = 0.44f;
            v.f0  = midi_to_hz(static_cast<f32>(c0) + 12.0f);
            v.f1  = midi_to_hz(static_cast<f32>(c1) + 12.0f);
            v.f2  = midi_to_hz(static_cast<f32>(c2) + 12.0f);
            break;
        case SfxKind::WeaponConfettiGrenadeLaunch:
            v.dur = 0.24f;
            v.f0  = 148.0f;
            break;
        case SfxKind::WeaponConfettiGrenadeBounce:
            v.dur = 0.14f;
            v.f0  = midi_to_hz(static_cast<f32>(chord_note) + 19.0f);
            break;
        case SfxKind::WeaponConfettiGrenadeBoom:
            v.dur = 0.68f;
            v.f0  = midi_to_hz(static_cast<f32>(c0) + 12.0f);
            v.f1  = midi_to_hz(static_cast<f32>(c2) + 24.0f);
            break;
        case SfxKind::WeaponWhippedCreamBfg:
            v.dur = 0.78f;
            v.f0  = midi_to_hz(static_cast<f32>(c0));
            v.f1  = midi_to_hz(static_cast<f32>(c1) + 12.0f);
            v.f2  = midi_to_hz(static_cast<f32>(c2) + 12.0f);
            break;
        case SfxKind::VoiceElfGiggle:
            v.dur = 0.46f;
            v.f0  = (420.0f + rnd0 * 110.0f) * v.pitch;
            break;
        case SfxKind::VoicePolarBearGrumble:
            v.dur = 0.56f;
            v.f0  = (62.0f + rnd0 * 14.0f) * v.pitch;
            break;
        case SfxKind::VoiceSantaHoHoHo:
            v.dur = 0.92f;
            v.f0  = 84.0f * v.pitch;
            break;
        case SfxKind::VoiceBirdSwoop:
            v.dur = 0.34f;
            v.f0  = (980.0f + rnd0 * 320.0f) * v.pitch;
            break;
        case SfxKind::VoicePterodactylWing:
            v.dur = 0.52f;
            v.f0  = 42.0f * v.pitch;
            break;
        case SfxKind::VoiceGibberishChatter:
            v.dur = 0.36f;
            v.f0  = (260.0f + rnd0 * 220.0f) * v.pitch;
            v.f1  = 650.0f + rnd1 * 900.0f;
            break;
        case SfxKind::VoiceAllyCheer:
            v.dur = 0.58f;
            v.f0  = midi_to_hz(static_cast<f32>(c0) + 12.0f);
            v.f1  = midi_to_hz(static_cast<f32>(c1) + 12.0f);
            v.f2  = midi_to_hz(static_cast<f32>(c2) + 12.0f);
            break;
        case SfxKind::VoiceBleep:
            v.dur = 0.44f;
            v.f0  = (ev.extra == 1u) ? 2093.0f : 1000.0f;  // SleighBell vs Classic 1 kHz censor bleep!
            break;
        case SfxKind::BubblePop:
            v.dur = 0.028f + rnd0 * 0.012f;
            v.f0  = 390.0f + rnd0 * 240.0f;
            v.f1  = 1480.0f + rnd1 * 620.0f;
            break;
        case SfxKind::CookieCrunch:
            v.dur = 0.22f;
            break;
        case SfxKind::CartoonBurp:
            v.dur = 0.64f;
            break;
        case SfxKind::OvenDing:
            v.dur = 0.58f;
            v.f0  = 1567.98f;
            break;
        case SfxKind::PickupChime:
            v.dur = 0.32f;
            v.f0  = midi_to_hz(static_cast<f32>(c0) + 12.0f);
            v.f1  = midi_to_hz(static_cast<f32>(c2) + 24.0f);
            break;
        case SfxKind::KeyFanfare:
            v.dur = 0.65f;
            v.f0  = 523.25f; v.f1 = 659.25f; v.f2 = 783.99f;
            break;
        case SfxKind::DoorSlide:
            v.dur = 0.72f;
            v.f0  = 56.0f;
            break;
        case SfxKind::SecretFlourish:
            v.dur = 0.85f;
            v.f0  = 587.33f; v.f1 = 880.0f; v.f2 = 1174.66f;
            break;
        case SfxKind::PacCandyWaka:
            v.dur = 0.11f;
            v.f0  = ((ev.extra & 1u) == 0u) ? 340.0f : 520.0f;
            v.f1  = ((ev.extra & 1u) == 0u) ? 620.0f : 290.0f;
            break;
        case SfxKind::PacPowerSurge:
            v.dur = 0.72f;
            v.f0  = 220.0f;
            break;
        case SfxKind::TickleGiggle:
            v.dur = 0.16f;
            v.f0  = 540.0f + rnd0 * 320.0f;
            break;
        case SfxKind::TreatJarShimmer:
            v.dur = 0.85f;
            v.f0  = 523.25f;
            break;
        case SfxKind::PlayerNibble:
            v.dur = 0.18f;
            v.f0  = 210.0f;
            break;
        case SfxKind::ArmorRicochet:
            v.dur = 0.24f;
            v.f0  = (1420.0f + rnd0 * 320.0f) * v.pitch;
            v.f1  = 310.0f + rnd1 * 90.0f;
            break;
        case SfxKind::BlizzardWind:
            v.dur = 1.65f;
            v.f0  = (380.0f + rnd0 * 240.0f) * v.pitch;
            break;
        case SfxKind::FootstepSnow:
            v.dur = 0.13f;
            v.f0  = (920.0f + rnd0 * 240.0f) * v.pitch;
            v.f1  = (2850.0f + rnd1 * 650.0f) * v.pitch;
            break;
        case SfxKind::FootstepWood:
            v.dur = 0.11f;
            v.f0  = (142.0f + rnd0 * 32.0f) * v.pitch;
            v.f1  = (410.0f + rnd1 * 80.0f) * v.pitch;
            break;
        case SfxKind::IceSkateGlide:
            v.dur = 0.24f;
            v.f0  = (4600.0f + rnd0 * 1400.0f) * v.pitch;
            break;
        case SfxKind::JumpPadBoing:
            v.dur = 0.42f;
            v.f0  = 165.0f * v.pitch;
            v.f1  = 540.0f * v.pitch;
            break;
        case SfxKind::WallCrumble:
            v.dur = 0.92f;
            v.f0  = 46.0f;
            v.f1  = 340.0f + rnd0 * 180.0f;
            break;
        case SfxKind::HitMarkerTick: {
            v.dur = (ev.extra >= 2u) ? 0.16f : 0.065f;
            static constexpr f32 kPent[6] = {1.0f, 1.1225f, 1.2599f, 1.4983f, 1.6818f, 2.0f};
            f32 step_m = kPent[min_val<u32>(ev.extra, 5u)];
            v.f0  = 1850.0f * step_m;
            v.f1  = 880.0f * step_m;
            break;
        }
        case SfxKind::SleighFlyover:
            v.dur = 1.45f;
            v.f0  = 3150.0f + rnd0 * 480.0f;
            v.f1  = 4720.0f + rnd1 * 620.0f;
            break;
        case SfxKind::WeaponEmptyClick:
            v.dur = 0.075f;
            v.f0  = (1150.0f + rnd0 * 180.0f) * v.pitch;
            v.f1  = (2400.0f + rnd1 * 260.0f) * v.pitch;
            break;
        case SfxKind::HarpGlissando:
            v.dur = 0.72f;
            v.f0  = midi_to_hz(static_cast<f32>(cur_chord_[0]) + 12.0f);
            v.f1  = midi_to_hz(static_cast<f32>(cur_chord_[1]) + 12.0f);
            v.f2  = midi_to_hz(static_cast<f32>(cur_chord_[2]) + 12.0f);
            break;
        case SfxKind::PinataWhack:
            v.dur = 0.24f;
            v.f0  = (260.0f + rnd0 * 65.0f) * v.pitch;
            v.f1  = (1850.0f + rnd1 * 450.0f) * v.pitch;
            break;
        case SfxKind::PinataBurst:
            v.dur = 1.05f;
            v.f0  = 64.0f;
            v.f1  = 2400.0f;
            break;
    }

    // Pro Studio Sidechain Ducking + Home Theater LFE Sub-Harmonic Octave Punch on big explosions / BFG / Wall Crumble!
    if (ev.kind == SfxKind::WeaponWhippedCreamBfg ||
        ev.kind == SfxKind::WeaponConfettiGrenadeBoom ||
        ev.kind == SfxKind::WallCrumble ||
        ev.kind == SfxKind::PinataBurst ||
        ev.kind == SfxKind::VoiceSantaHoHoHo) {
        duck_env_     = min_val(duck_env_, 0.64f);
        sub_harm_env_ = max_val(sub_harm_env_, 0.85f);
    }
}

void SoundEngine::step_music_sample(
    f32& out_l, f32& out_r, f32& out_sub, f32& out_rear_l, f32& out_rear_r, f32& out_top, f32 music_vol) {
    out_l = out_r = out_sub = out_rear_l = out_rear_r = out_top = 0.0f;
    const u8 trk = track_.load(std::memory_order_relaxed);
    if (trk != cur_track_) {
        cur_track_ = trk;
        music_pos_ = 0.0;
    }
    if (trk == 0u || music_vol <= 0.001f) return;

    constexpr f32 kInvSr = 1.0f / static_cast<f32>(kSampleRate);
    const TrackScore& sc = scores::get_track_score(trk);

    // Dynamic Concert-Pitch Tempo Escalation (+0%..+26%) as lurking danger, ambush or boss ramps up!
    const f64 tempo_scale = 1.0 + static_cast<f64>(tension_env_) * 0.14 + static_cast<f64>(boss_env_) * 0.12;
    const u64 sample_idx  = static_cast<u64>(music_pos_);
    music_pos_ += tempo_scale;

    const u32 total_steps = static_cast<u32>(sample_idx / sc.step_samples);
    const u32 step        = total_steps % sc.num_steps;
    const u32 loop_count  = total_steps / sc.num_steps;
    const u32 pos_in_step = static_cast<u32>(sample_idx % sc.step_samples);
    const f32 step_frac   = static_cast<f32>(pos_in_step) / static_cast<f32>(sc.step_samples);

    // Special L6 Clockwork Madness playful key-change modulation (+0, +1, +2, +3 semitones across loops!)
    const i32 transpose = (sc.mod_semitones != 0) ? static_cast<i32>((loop_count % 4u) * static_cast<u32>(sc.mod_semitones)) : 0;

    // Publish current live chord triad for auto-harmonizing weapons!
    // Track 14 ("Dale, Dale, Dale!") changes harmony every half-measure (4 eighth-note steps: C -> F -> G -> C)!
    const u32 chord_slot = (trk == static_cast<u8>(MusicTrack::PinataDaleDale))
                               ? ((step / 4u) & 7u)
                               : ((step / 8u) % (sc.num_steps / 8u));
    cur_chord_[0] = static_cast<u8>(sc.chords[chord_slot][0] + transpose);
    cur_chord_[1] = static_cast<u8>(sc.chords[chord_slot][1] + transpose);
    cur_chord_[2] = static_cast<u8>(sc.chords[chord_slot][2] + transpose);

    // Resolve held lead note (walking back past sustain=1 tokens)
    u8 lead_note = sc.lead[step];
    u32 hold_steps = 0;
    u32 back_s = step;
    while (lead_note == 1u && hold_steps < 8u) {
        back_s = (back_s + sc.num_steps - 1u) % sc.num_steps;
        lead_note = sc.lead[back_s];
        ++hold_steps;
    }
    const f32 note_age = (static_cast<f32>(hold_steps) + step_frac) * (static_cast<f32>(sc.step_samples) * kInvSr);

    // 1. LEAD INSTRUMENT (Amiga-style smooth portamento glides + delayed 5.5 Hz vibrato + orchestral timbres!)
    f32 ch_lead = 0.0f;
    if (lead_note >= 24u) {
        f32 target_hz = note_hz(lead_note + transpose);
        if (lead_hz_cur_ < 20.0f || std::fabs(target_hz - lead_hz_cur_) > target_hz * 0.75f) {
            lead_hz_cur_ = target_hz;
        } else {
            // Silky ~16 ms Amiga Paula tracker portamento slide between adjacent melody notes!
            lead_hz_cur_ += 0.0042f * (target_hz - lead_hz_cur_);
        }
        f32 vib_depth = min_val(note_age * 3.2f, 1.0f) * 0.0052f;
        f32 vib = 1.0f + vib_depth * std::sin(note_age * 34.55f);  // Warm 5.5 Hz musical vibrato
        f32 hz  = lead_hz_cur_ * vib;
        f32 dt  = hz * kInvSr;
        lead_ph_  += dt; if (lead_ph_  >= 1.0f) lead_ph_  -= 1.0f;
        lead2_ph_ += dt * 1.0035f; if (lead2_ph_ >= 1.0f) lead2_ph_ -= 1.0f;  // Lush warm chorus detune!

        switch (sc.style) {
            case TrackStyle::RetroChiptune:
            case TrackStyle::Disco8BitHiFi: {
                // Authentic Commodore 64 SID 6581/8580 sweeping Pulse-Width Modulation (PWM) lead!
                f32 pw  = 0.18f + 0.30f * (0.5f + 0.5f * std::sin(note_age * 4.6f));
                f32 env = std::exp(-note_age * 2.2f) * (1.0f - std::exp(-note_age * 280.0f));
                f32 s1  = blep_pulse(lead_ph_, dt, pw);
                f32 s2  = blep_pulse(lead2_ph_, dt * 1.0035f, 1.0f - pw) * 0.42f;
                ch_lead = (s1 + s2) * env * 0.19f;
                break;
            }
            case TrackStyle::CelestaFairy:
            case TrackStyle::ClockworkToy: {
                // Sparkling FM Bell Celesta / Clockwork Calliope (zero harsh aliasing!)
                f32 mod_i = (sc.style == TrackStyle::ClockworkToy ? 2.4f : 1.8f) * std::exp(-note_age * 6.5f);
                f32 bell  = std::sin(kTwoPi * lead_ph_ + mod_i * std::sin(kTwoPi * lead_ph_ * 3.0f));
                f32 over  = std::sin(kTwoPi * lead_ph_ * 2.0f) * 0.22f * std::exp(-note_age * 8.0f);
                f32 env   = std::exp(-note_age * 3.4f) * (1.0f - std::exp(-note_age * 420.0f));
                ch_lead   = (bell + over) * env * 0.26f;
                break;
            }
            case TrackStyle::MoonlitChoir: {
                // Lush ethereal Aurora Choir + Bell shimmer for 6DoF Moonlit Flight!
                f32 env = std::exp(-note_age * 1.3f) * (1.0f - std::exp(-note_age * 22.0f));
                f32 s1  = std::sin(kTwoPi * lead_ph_);
                f32 s2  = std::sin(kTwoPi * lead2_ph_ * 2.0f) * 0.35f;
                f32 s3  = blep_saw(lead_ph_, dt) * 0.14f;
                ch_lead = (s1 + s2 + s3) * env * 0.22f;
                break;
            }
            case TrackStyle::BaroqueStrings:
            case TrackStyle::BellsOstinato: {
                // Bright Bowed & Plucked Holiday Strings + Glockenspiel chime!
                f32 env = std::exp(-note_age * 2.8f) * (1.0f - std::exp(-note_age * 180.0f));
                f32 str = (blep_saw(lead_ph_, dt) + blep_saw(lead2_ph_, dt * 1.0035f)) * 0.36f;
                f32 chi = std::sin(kTwoPi * lead_ph_ * 2.0f) * std::exp(-note_age * 9.0f) * 0.45f;
                ch_lead = (str * 0.55f + chi) * env * 0.24f;
                break;
            }
            case TrackStyle::BrassFestive:
            case TrackStyle::HeroicTimpani: {
                // Warm Dual-Detuned PolyBLEP French Horn / Holiday Brass!
                f32 atk = 1.0f - std::exp(-note_age * 45.0f);
                f32 env = std::exp(-note_age * 1.8f) * atk;
                f32 b1  = blep_saw(lead_ph_, dt) * 0.50f + std::sin(kTwoPi * lead_ph_) * 0.50f;
                f32 b2  = blep_pulse(lead2_ph_, dt, 0.42f) * 0.32f;
                ch_lead = (b1 + b2) * env * 0.21f;
                break;
            }
        }
    }

    // 2. SPARKLING ARPEGGIO / CELESTA HARP + AUTHENTIC 50 Hz PAL C64 SID FAST 3-NOTE ARPEGGIO!
    const bool sid_arp = (sc.style == TrackStyle::RetroChiptune || sc.style == TrackStyle::Disco8BitHiFi || bit8_env_ > 0.35f);
    u32 arp_div = sid_arp ? 960u : (sc.step_samples / 2u);  // 48000 / 960 = exact 50 Hz PAL C64 SID frame rate!
    u32 arp_idx = static_cast<u32>((sample_idx / max_val(arp_div, 480u)) % 3u);
    f32 arp_hz  = note_hz(cur_chord_[arp_idx] + (sc.style == TrackStyle::MoonlitChoir ? 12 : 0));
    f32 arp_dt  = arp_hz * kInvSr;
    arp_ph_ += arp_dt; if (arp_ph_ >= 1.0f) arp_ph_ -= 1.0f;
    arp_mod_ph_ += arp_dt * 3.0f; if (arp_mod_ph_ >= 1.0f) arp_mod_ph_ -= 1.0f;
    f32 ch_arp = 0.0f;
    if (sid_arp) {
        f32 sid_pw = 0.20f + 0.22f * (0.5f + 0.5f * std::sin(static_cast<f32>(sample_idx) * 0.00018f));
        ch_arp = blep_pulse(arp_ph_, arp_dt, sid_pw) * (0.38f + 0.62f * (1.0f - step_frac)) * 0.092f;
    } else {
        f32 harp_t = static_cast<f32>(sample_idx % max_val(arp_div, 512u)) * kInvSr;
        f32 henv = std::exp(-harp_t * 6.0f) * (1.0f - std::exp(-harp_t * 320.0f));
        ch_arp = std::sin(kTwoPi * arp_ph_ + 1.1f * henv * std::sin(kTwoPi * arp_mod_ph_)) * henv * 0.12f;
    }

    // 3. WARM AURORA CHOIR / STRING PAD (Envelops the 7.1.4 surround & ceiling speakers!)
    f32 ch_pad_l = 0.0f, ch_pad_r = 0.0f;
    if (sc.style != TrackStyle::RetroChiptune) {
        for (int k = 0; k < 3; ++k) {
            f32 phz = note_hz(cur_chord_[k] - 12) * (1.0f + static_cast<f32>(k - 1) * 0.002f);
            pad_ph_[k] += phz * kInvSr;
            if (pad_ph_[k] >= 1.0f) pad_ph_[k] -= 1.0f;
            f32 ps = std::sin(kTwoPi * pad_ph_[k]) * 0.048f;
            if (k == 0) { ch_pad_l += ps; ch_pad_r += ps; }
            else if (k == 1) ch_pad_l += ps * 1.25f;
            else ch_pad_r += ps * 1.25f;
        }
    }

    // 4. DEEP HI-FI CONTRABASS, TIMPANI & DEDICATED .1 LFE SUB-BASS FOUNDATION (35–110 Hz!)
    u8 bass_note = sc.bass[step];
    f32 ch_bass = 0.0f, ch_sub = 0.0f;
    if (bass_note >= 24u) {
        f32 bhz = note_hz(bass_note + transpose);
        f32 bdt = bhz * kInvSr;
        bass_ph_ += bdt; if (bass_ph_ >= 1.0f) bass_ph_ -= 1.0f;
        sub_ph_  += bdt * 0.5f; if (sub_ph_ >= 1.0f) sub_ph_ -= 1.0f;  // True sub-octave (36-65 Hz!)
        f32 benv = std::exp(-step_frac * 2.4f) * (1.0f - std::exp(-step_frac * 65.0f));
        f32 tri  = 4.0f * std::fabs(bass_ph_ - 0.5f) - 1.0f;
        ch_bass  = (tri * 0.65f + std::sin(kTwoPi * bass_ph_) * 0.35f) * benv * 0.24f;
        ch_sub   = std::sin(kTwoPi * sub_ph_) * benv * 0.28f;
    }

    // 5. HI-FI SLEIGH BELLS, CLOCKWORK TICKS & PUNCHY 50 HZ TIMPANI / DISCO KICK ON LFE!
    f32 ch_perc = 0.0f;
    bool hit_bell = ((sc.sleigh_mask & (1u << (step & 3u))) != 0u);
    if (hit_bell && step_frac < 0.35f) {
        f32 n = fast_white_noise(music_rng_);
        // High-pass shimmer for sparkling 10–16 kHz sleigh bells (zero harsh DC)
        bell_lp_ += 0.35f * (n - bell_lp_);
        f32 hp = n - bell_lp_;
        f32 penv = std::exp(-step_frac * (sc.style == TrackStyle::ClockworkToy ? 34.0f : 16.0f));
        ch_perc = hp * penv * 0.095f;
    }
    // M9 Crisp Toy Woodblock / Rimshot Backbeat on steps 4 & 12 (adds unmistakable Amiga/arcade groove!)
    if (((step & 7u) == 4u) && step_frac < 0.22f) {
        f32 rt   = step_frac * (static_cast<f32>(sc.step_samples) * kInvSr);
        f32 rim  = (std::sin(kTwoPi * 760.0f * rt) * 0.65f + std::sin(kTwoPi * 1620.0f * rt) * 0.35f) * std::exp(-rt * 62.0f);
        ch_perc += rim * 0.068f;
    }
    // Deep punchy 50 Hz LFE Kick / Orchestral Timpani on downbeats (+ dynamic danger/boss timpani surge!)
    bool danger_timpani = (tension_env_ > 0.35f || boss_env_ > 0.25f) && ((step % 4u) == 0u);
    bool hit_kick = (sc.style == TrackStyle::Disco8BitHiFi && (step % 4u) == 0u) ||
                    (sc.style == TrackStyle::HeroicTimpani && (step % 8u) == 0u) ||
                    (sc.style == TrackStyle::BrassFestive  && (step % 8u) == 0u) ||
                    danger_timpani;
    if (hit_kick && step_frac < 0.45f) {
        f32 kt = step_frac * (static_cast<f32>(sc.step_samples) * kInvSr);
        f32 kf = 115.0f * std::exp(-kt * 28.0f) + 46.0f;
        f32 k_gain = danger_timpani ? (0.28f + 0.22f * max_val(tension_env_, boss_env_)) : 0.34f;
        f32 ks = std::sin(kTwoPi * kf * kt) * std::exp(-kt * 11.0f) * k_gain;
        ch_sub  += ks;
        ch_bass += ks * 0.45f;
    }

    // Dynamic Bass Punch, Pro Sidechain Ducking Recovery & Real-Time Audio-Reactive Shader Meters!
    duck_env_ += 0.00010f * (1.0f - duck_env_);  // Smooth ~210ms studio sidechain recovery
    const f32 bass_boost = 1.0f + tension_env_ * 0.42f + boss_env_ * 0.58f;
    const f32 dyn_vol    = music_vol * duck_env_ * (1.0f + tension_env_ * 0.10f + boss_env_ * 0.16f);
    ch_bass *= bass_boost;
    ch_sub  *= bass_boost;

    // Publish lock-free live beat (sub/kick) & treble (bells/arp) envelopes for audio-reactive GPU shaders!
    f32 raw_beat   = clamp_val(std::fabs(ch_sub) * 2.8f + std::fabs(ch_bass) * 1.1f, 0.0f, 1.0f);
    f32 raw_treble = clamp_val(std::fabs(ch_perc) * 5.0f + std::fabs(ch_arp) * 3.6f, 0.0f, 1.0f);
    beat_env_   += ((raw_beat   > beat_env_)   ? 0.018f : 0.00045f) * (raw_beat   - beat_env_);
    treble_env_ += ((raw_treble > treble_env_) ? 0.022f : 0.00060f) * (raw_treble - treble_env_);
    if ((++meter_ctr_ & 127u) == 0u) {
        beat_energy_.store(beat_env_, std::memory_order_relaxed);
        treble_energy_.store(treble_env_, std::memory_order_relaxed);
    }

    // Wide 7.1.4 orchestral soundstage placement!
    out_l      = (ch_lead + ch_bass + ch_arp * 1.15f + ch_pad_l * 0.70f + ch_perc * 0.75f) * dyn_vol;
    out_r      = (ch_lead + ch_bass + ch_arp * 0.85f + ch_pad_r * 0.70f + ch_perc * 1.25f) * dyn_vol;
    out_sub    = ch_sub * dyn_vol;
    out_rear_l = (ch_pad_l * 1.10f + ch_arp * 0.45f + ch_perc * 0.35f) * dyn_vol;
    out_rear_r = (ch_pad_r * 1.10f + ch_arp * 0.45f + ch_perc * 0.35f) * dyn_vol;
    out_top    = (ch_arp * 0.55f + (ch_pad_l + ch_pad_r) * 0.40f + ch_perc * 0.45f) * dyn_vol;

    // Cozy Pause-Menu / Low-Vitality Warm Low-Pass Sweep (~850 Hz mellow velvet filter!)
    if (muffle_env_ > 0.01f) {
        f32 a = clamp_val(0.88f - muffle_env_ * 0.78f, 0.085f, 0.88f);
        music_lp_l_ += a * (out_l - music_lp_l_);
        music_lp_r_ += a * (out_r - music_lp_r_);
        out_l = out_l * (1.0f - muffle_env_) + music_lp_l_ * muffle_env_;
        out_r = out_r * (1.0f - muffle_env_) + music_lp_r_ * muffle_env_;
        out_rear_l *= (1.0f - 0.45f * muffle_env_);
        out_rear_r *= (1.0f - 0.45f * muffle_env_);
        out_top    *= (1.0f - 0.55f * muffle_env_);
    } else {
        music_lp_l_ = out_l;
        music_lp_r_ = out_r;
    }

    // Subtle 8-Bit C64/NES Sample-and-Hold Retro Crunch when 8-Bit FX Mode is active!
    if (bit8_env_ > 0.01f) {
        if ((bit8_ctr_++ & 3u) == 0u) {
            bit8_hold_l_ = std::floor(out_l * 24.0f + 0.5f) * (1.0f / 24.0f);
            bit8_hold_r_ = std::floor(out_r * 24.0f + 0.5f) * (1.0f / 24.0f);
        }
        f32 b = bit8_env_ * 0.42f;
        out_l = out_l * (1.0f - b) + bit8_hold_l_ * b;
        out_r = out_r * (1.0f - b) + bit8_hold_r_ * b;
    }
}

void SoundEngine::step_atmosphere_714(
    const AudioAtmosphere& atmo,
    AcousticBiome biome,
    const f32 threat_vbap[12],
    bool has_threat_pan,
    f32 threat_atten,
    f32 master_v,
    f32 ch[12]) {
    constexpr f32 kInvSr = 1.0f / static_cast<f32>(kSampleRate);

    // Smooth click-free envelope tracking (~0.35s attack, ~1.0s release)
    auto slew = [](f32& cur, f32 tgt, f32 atk, f32 rel) {
        f32 c = (tgt > cur) ? atk : rel;
        cur += c * (tgt - cur);
    };
    slew(tension_env_, clamp_val(atmo.tension,      0.0f, 1.0f), 0.00018f, 0.000045f);
    slew(boss_env_,    clamp_val(atmo.boss,         0.0f, 1.0f), 0.00014f, 0.000040f);
    slew(vit_env_,     clamp_val(atmo.low_vitality, 0.0f, 1.0f), 0.00022f, 0.000055f);
    slew(halluc_env_,  clamp_val(atmo.fx_halluc,    0.0f, 1.0f), 0.00020f, 0.000080f);
    slew(crt_env_,     clamp_val(atmo.fx_crt_rgb,   0.0f, 1.0f), 0.00020f, 0.000080f);
    slew(noir_env_,    clamp_val(atmo.fx_noir,      0.0f, 1.0f), 0.00020f, 0.000080f);
    slew(bit8_env_,    clamp_val(atmo.fx_8bit,      0.0f, 1.0f), 0.00025f, 0.000100f);
    slew(snow_env_,    clamp_val(atmo.fx_snow,      0.0f, 1.0f), 0.00016f, 0.000070f);
    slew(comic_env_,   clamp_val(atmo.fx_2d,        0.0f, 1.0f), 0.00025f, 0.000100f);
    slew(indoor_env_,  clamp_val(atmo.indoor_factor, 0.0f, 1.0f), 0.00022f, 0.000160f);
    slew(ambient_env_, (atmo.ambient_active && !atmo.menu_muffle) ? 1.0f : 0.0f, 0.00015f, 0.000180f);
    f32 muf_tgt = atmo.menu_muffle ? 0.92f : (atmo.low_vitality > 0.65f ? (atmo.low_vitality - 0.65f) * 1.4f : 0.0f);
    slew(muffle_env_,  clamp_val(muf_tgt, 0.0f, 0.95f), 0.00030f, 0.000240f);

    if (master_v <= 0.001f) return;

    // 1. LOW-VITALITY 40 Hz - 60 Hz SUB-BASS HEARTBEAT ("LUB-DUB" accelerating as crumbs drop!)
    if (vit_env_ > 0.01f) {
        f32 hb_rate = 1.08f + vit_env_ * 1.05f;  // ~65 BPM at 45% crumbs -> ~128 BPM at critical vitality!
        hb_cycle_ph_ += hb_rate * kInvSr;
        if (hb_cycle_ph_ >= 1.0f) hb_cycle_ph_ -= 1.0f;

        f32 hb_env = 0.0f;
        f32 hb_hz  = 46.0f;
        if (hb_cycle_ph_ < 0.22f) {
            // Beat 1 ("LUB"): deep visceral 40 Hz -> 52 Hz chest thump!
            f32 u = hb_cycle_ph_ * (1.0f / 0.22f);
            hb_env = std::sin(u * kPi) * std::exp(-u * 2.2f);
            hb_hz  = 40.0f + 12.0f * (1.0f - u);
        } else if (hb_cycle_ph_ >= 0.27f && hb_cycle_ph_ < 0.45f) {
            // Beat 2 ("DUB"): crisp secondary 48 Hz -> 60 Hz recoil kick!
            f32 u = (hb_cycle_ph_ - 0.27f) * (1.0f / 0.18f);
            hb_env = std::sin(u * kPi) * std::exp(-u * 2.6f) * 0.82f;
            hb_hz  = 48.0f + 12.0f * (1.0f - u);
        }
        hb_osc_ph_ += hb_hz * kInvSr;
        if (hb_osc_ph_ >= 1.0f) hb_osc_ph_ -= 1.0f;

        f32 hb_fund = std::sin(kTwoPi * hb_osc_ph_) * hb_env * vit_env_ * master_v;
        f32 hb_harm = std::sin(kTwoPi * hb_osc_ph_ * 2.0f) * hb_env * vit_env_ * master_v;
        ch[3] += hb_fund * 0.56f;   // Straight into the .1 LFE Home Theater Subwoofer!
        ch[0] += hb_harm * 0.11f;   // Warm 80-120 Hz chest presence on Stereo / Headphones!
        ch[1] += hb_harm * 0.11f;
    }

    // 2. LURKING DANGER / BOSS 40 Hz SUB-BASS TENSION PULSE + SPHERICAL FOREBODING DRONE!
    const f32 danger = max_val(tension_env_, boss_env_);
    if (danger > 0.015f) {
        sub40_ph_ += 40.0f * kInvSr;
        if (sub40_ph_ >= 1.0f) sub40_ph_ -= 1.0f;
        tension_lfo_ph_ += (0.85f + danger * 1.10f) * kInvSr;
        if (tension_lfo_ph_ >= 1.0f) tension_lfo_ph_ -= 1.0f;

        f32 swell = 0.5f + 0.5f * std::sin(kTwoPi * tension_lfo_ph_);
        f32 p_env = (0.28f + 0.72f * swell * swell) * danger * master_v;
        f32 sub40 = std::sin(kTwoPi * sub40_ph_) * p_env;
        f32 h80   = std::sin(kTwoPi * sub40_ph_ * 2.0f) * p_env;
        ch[3] += sub40 * 0.36f;     // Deep cinema 40 Hz home-theater tension pulse on .1 LFE!
        ch[0] += h80   * 0.055f;
        ch[1] += h80   * 0.055f;

        // Subtle Spherical Directional Foreboding Drone pointing toward the hidden threat/boss!
        if (has_threat_pan && danger > 0.06f) {
            f32 df1 = 110.0f + 4.0f * std::sin(kTwoPi * tension_lfo_ph_);
            f32 df2 = 164.81f;  // Dark open fifth shadow harmonic!
            drone_ph1_ += df1 * kInvSr; if (drone_ph1_ >= 1.0f) drone_ph1_ -= 1.0f;
            drone_ph2_ += df2 * kInvSr; if (drone_ph2_ >= 1.0f) drone_ph2_ -= 1.0f;
            f32 drone = (std::sin(kTwoPi * drone_ph1_) * 0.65f + std::sin(kTwoPi * drone_ph2_) * 0.35f) *
                        (0.55f + 0.45f * swell) * danger * threat_atten * 0.095f * master_v;
            for (int k = 0; k < 12; ++k) ch[k] += drone * threat_vbap[k];
        }
    }

    // 3. VISUAL-MATCHED SPHERICAL FX SOUNDSCAPES (True Paul Kellet 3-Stage Pink Noise + 7.1.4 Motion!)
    const bool any_fx_audio = (halluc_env_ > 0.01f) || (crt_env_ > 0.01f) || (noir_env_ > 0.01f) ||
                              (snow_env_ > 0.01f) || (comic_env_ > 0.01f);
    if (!any_fx_audio) return;

    const f32 wn = fast_white_noise(atmo_rng_);
    pink_b0_ = 0.99765f * pink_b0_ + wn * 0.0990460f;
    pink_b1_ = 0.96300f * pink_b1_ + wn * 0.2965164f;
    pink_b2_ = 0.57000f * pink_b2_ + wn * 1.0526913f;
    const f32 pink = (pink_b0_ + pink_b1_ + pink_b2_ + wn * 0.1848f) * 0.16f;

    // 3A. HALLUCINATION MODE: Dual 360-deg Circling Spherical Doppler Swooshes across Surround & Ceiling!
    if (halluc_env_ > 0.01f) {
        swoosh_az1_ += 2.45f * kInvSr; if (swoosh_az1_ >= kTwoPi) swoosh_az1_ -= kTwoPi;
        swoosh_az2_ -= 3.70f * kInvSr; if (swoosh_az2_ <  0.0f)   swoosh_az2_ += kTwoPi;
        swoosh_sh_ph_ += (520.0f + 260.0f * std::sin(swoosh_az1_ * 2.0f)) * kInvSr;
        if (swoosh_sh_ph_ >= 1.0f) swoosh_sh_ph_ -= 1.0f;

        f32 f1  = 340.0f + 1080.0f * (0.5f + 0.5f * std::sin(swoosh_az1_ * 1.5f));
        f32 f2  = 520.0f + 1350.0f * (0.5f + 0.5f * std::cos(swoosh_az2_ * 1.5f));
        f32 sw1 = step_formant(pink, f1, 210.0f, sw1_y1_, sw1_y2_) * 0.88f + std::sin(kTwoPi * swoosh_sh_ph_) * 0.045f;
        f32 sw2 = step_formant(pink, f2, 260.0f, sw2_y1_, sw2_y2_) * 0.72f;
        f32 hg  = halluc_env_ * 0.34f * master_v;

        f32 s1 = sw1 * hg, s2 = sw2 * hg;
        f32 x1 = std::sin(swoosh_az1_), z1 = std::cos(swoosh_az1_), h1 = 0.5f + 0.5f * std::sin(swoosh_az1_ * 1.7f);
        f32 x2 = std::sin(swoosh_az2_), z2 = std::cos(swoosh_az2_), h2 = 0.5f + 0.5f * std::cos(swoosh_az2_ * 1.3f);

        auto add_orbit = [&](f32 sig, f32 x, f32 z, f32 h) {
            f32 l = max_val(0.0f, 0.5f - 0.5f * x);
            f32 r = max_val(0.0f, 0.5f + 0.5f * x);
            f32 fr = max_val(0.0f, 0.5f + 0.5f * z);
            f32 bk = max_val(0.0f, 0.5f - 0.5f * z);
            f32 ear = 1.0f - h * 0.45f;
            ch[0]  += sig * l * fr * ear;
            ch[1]  += sig * r * fr * ear;
            ch[4]  += sig * l * bk * ear;
            ch[5]  += sig * r * bk * ear;
            ch[6]  += sig * l * (0.6f + 0.4f * (1.0f - std::fabs(z))) * ear;
            ch[7]  += sig * r * (0.6f + 0.4f * (1.0f - std::fabs(z))) * ear;
            ch[8]  += sig * l * fr * h * 0.85f;
            ch[9]  += sig * r * fr * h * 0.85f;
            ch[10] += sig * l * bk * h * 0.85f;
            ch[11] += sig * r * bk * h * 0.85f;
        };
        add_orbit(s1, x1, z1, h1);
        add_orbit(s2, x2, z2, h2);
    }

    // 3B. CLASSIC CRT TV / RGB MODE: Warm Voss Pink Noise + 60 Hz/180 Hz Raster Hum + RF Static Pops!
    if (crt_env_ > 0.01f) {
        hum60_ph_ += 60.0f * kInvSr;
        if (hum60_ph_ >= 1.0f) hum60_ph_ -= 1.0f;
        f32 hum    = (std::sin(kTwoPi * hum60_ph_) * 0.036f + std::sin(kTwoPi * hum60_ph_ * 3.0f) * 0.014f);
        crt_hp_lp_ += 0.22f * (wn - crt_hp_lp_);
        f32 pop    = (std::fabs(wn) > 0.992f) ? ((wn - crt_hp_lp_) * 0.16f) : 0.0f;
        f32 crt_s  = (pink * 0.155f + hum + pop) * crt_env_ * master_v;
        ch[0] += crt_s;
        ch[1] += crt_s * 0.96f;
        ch[2] += crt_s * 0.55f;
        ch[6] += crt_s * 0.28f;
        ch[7] += crt_s * 0.28f;
    }

    // 3C. 1940s HOLIDAY NOIR B&W MODE: 24 FPS 35mm Projector Flutter + Warm Celluloid Pink Noise & Crackles!
    if (noir_env_ > 0.01f) {
        noir_proj_ph_ += 24.0f * kInvSr;
        if (noir_proj_ph_ >= 1.0f) noir_proj_ph_ -= 1.0f;
        f32 shutter = (noir_proj_ph_ < 0.16f) ? std::sin(noir_proj_ph_ * (kPi / 0.16f)) : 0.0f;
        f32 crackle = (std::fabs(wn) > 0.994f) ? (wn * 0.14f) : 0.0f;
        f32 noir_s  = (pink * (0.10f + 0.06f * shutter) + crackle) * noir_env_ * master_v;
        ch[0] += noir_s * 0.92f;
        ch[1] += noir_s * 0.92f;
        ch[2] += noir_s * 0.60f;
        ch[4] += noir_s * 0.45f;
        ch[5] += noir_s * 0.45f;
    }

    // 3D. BLIZZARD WHITEOUT SNOWSTORM: Continuous Swirling Overhead Polar Wind (muffled naturally when sheltered indoors!)
    if (snow_env_ > 0.01f) {
        snow_az_ += 1.15f * kInvSr; if (snow_az_ >= kTwoPi) snow_az_ -= kTwoPi;
        f32 wf   = (320.0f - indoor_env_ * 130.0f) + 220.0f * (0.5f + 0.5f * std::sin(snow_az_ * 2.0f));
        f32 wind = step_formant(pink, wf, 190.0f, wnd_y1_, wnd_y2_) * snow_env_ * (1.0f - indoor_env_ * 0.58f) * 0.30f * master_v;
        f32 xl   = 0.5f - 0.45f * std::sin(snow_az_);
        f32 xr   = 0.5f + 0.45f * std::sin(snow_az_);
        ch[0]  += wind * xl * 0.45f;
        ch[1]  += wind * xr * 0.45f;
        ch[4]  += wind * xl * 0.72f;
        ch[5]  += wind * xr * 0.72f;
        ch[6]  += wind * xl * 0.85f;
        ch[7]  += wind * xr * 0.85f;
        ch[8]  += wind * xl * 0.95f;
        ch[9]  += wind * xr * 0.95f;
        ch[10] += wind * xl * 0.90f;
        ch[11] += wind * xr * 0.90f;
        ch[3]  += wind * 0.14f;
    }

    // 3E. FLAT 2D COMIC / PAPER-MARIO MODE: Light Crisp Paper-Sketchbook Texture!
    if (comic_env_ > 0.01f) {
        f32 paper = (pink - pink_b0_ * 0.12f) * 0.075f * comic_env_ * master_v;
        ch[0] += paper;
        ch[1] += paper * 0.95f;
    }

    // 4. M9 DYNAMIC CONTEXTUAL AMBIENT BEDS (Cozy Indoor Crackling Fireplace <-> Outdoor Arctic Breeze <-> 6DoF Crystal Cave!)
    if (ambient_env_ > 0.01f) {
        const f32 amb_g = ambient_env_ * master_v;
        if (biome == AcousticBiome::MoonlitIceCavern) {
            // Ethereal 6DoF Polar Glacial Crystal Resonance Hum (delicate shimmering fifths in overhead Atmos speakers!)
            cavern_ph_ += 110.0f * kInvSr;
            if (cavern_ph_ >= 1.0f) cavern_ph_ -= 1.0f;
            f32 slow = 0.55f + 0.45f * std::sin(cavern_ph_ * kTwoPi * 0.0045f);
            f32 crys = (std::sin(kTwoPi * cavern_ph_) * 0.45f + std::sin(kTwoPi * cavern_ph_ * 1.498f) * 0.35f +
                        std::sin(kTwoPi * cavern_ph_ * 3.005f) * 0.20f) * slow * 0.022f * amb_g;
            ch[4] += crys; ch[5] += crys * 0.92f;
            ch[8] += crys * 1.15f; ch[9] += crys * 1.15f;
        } else {
            // Cozy Gingerbread-House Crackling Hearth Fireplace (fades up warmly when sheltered indoors!)
            if (indoor_env_ > 0.05f) {
                hearth_lp_ += 0.014f * (pink - hearth_lp_);  // Warm 105 Hz hearth ember glow
                f32 pop_t = (std::fabs(wn) > 0.9965f) ? ((wn > 0.0f ? 1.0f : -1.0f) * (0.28f + 0.22f * std::fabs(pink))) : 0.0f;
                f32 fire  = (hearth_lp_ * 0.055f + pop_t * 0.14f) * indoor_env_ * amb_g;
                ch[0] += fire * 0.85f; ch[1] += fire * 0.95f; ch[2] += fire * 0.65f;
                ch[6] += fire * 0.35f; ch[7] += fire * 0.35f;
            }
            // Crisp Outdoor Arctic Breeze Whisper (fades down naturally as you step indoors!)
            f32 out_w = clamp_val(1.0f - indoor_env_, 0.0f, 1.0f);
            if (out_w > 0.05f && snow_env_ < 0.8f) {
                breeze_lp_ += 0.055f * (pink - breeze_lp_);
                f32 gust = 0.62f + 0.38f * std::sin(snow_az_ * 1.3f + 0.7f);
                snow_az_ += 0.35f * kInvSr; if (snow_az_ >= kTwoPi) snow_az_ -= kTwoPi;
                f32 br = breeze_lp_ * gust * out_w * 0.036f * amb_g;
                ch[4] += br * 0.80f; ch[5] += br * 0.80f;
                ch[8] += br * 0.90f; ch[9] += br * 0.90f;
            }
        }
    }
}

f32 SoundEngine::step_voice_mono(Voice& v, f32 doppler_ratio, f32 dist_m, f32& out_sub_send) {
    constexpr f32 kInvSr = 1.0f / static_cast<f32>(kSampleRate);
    out_sub_send = 0.0f;
    if (v.age >= v.dur) {
        v.active = false;
        return 0.0f;
    }
    const f32 t = v.age;
    const f32 u = t / max_val(v.dur, 0.001f);
    const f32 dop = v.is_2d ? 1.0f : doppler_ratio;
    f32 s = 0.0f;

    switch (v.kind) {
        case SfxKind::WeaponFlute: {
            // Physical-modeled breathy blown-tube Christmas Flute playing harmonizing festive notes!
            f32 vib = 1.0f + 0.008f * std::sin(t * 42.0f);
            f32 hz  = v.f0 * dop * vib;
            v.phase0 += hz * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            f32 env = (1.0f - std::exp(-t * 85.0f)) * std::exp(-u * 3.8f);
            f32 breath = fast_white_noise(v.rng) * 0.14f * std::exp(-u * 6.0f);
            f32 tube = std::sin(kTwoPi * v.phase0) * 0.72f + std::sin(kTwoPi * v.phase0 * 2.0f) * 0.22f + std::sin(kTwoPi * v.phase0 * 3.0f) * 0.06f;
            s = (tube + breath) * env * 0.55f;
            break;
        }
        case SfxKind::WeaponCandy: {
            // Pneumatic pop + sparkling modal peppermint glass chime tuned to active chord!
            f32 pop_f = (260.0f - 170.0f * u) * dop;
            v.phase1 += pop_f * kInvSr;
            f32 pop = std::sin(kTwoPi * v.phase1) * std::exp(-t * 48.0f) * 0.55f;
            v.phase0 += (v.f0 * dop) * kInvSr;
            f32 chime = (std::sin(kTwoPi * v.phase0) + 0.35f * std::sin(kTwoPi * v.phase0 * 2.756f)) * std::exp(-t * 16.0f) * 0.42f;
            s = pop + chime;
            out_sub_send = pop * 0.35f;
            break;
        }
        case SfxKind::WeaponPartyPopper: {
            // Deep 45 Hz LFE sub-bass cannon THWUMP-POP! + crisp crack + shimmering 14 kHz confetti bells + horn chord!
            f32 kf = (135.0f * std::exp(-t * 26.0f) + 44.0f) * dop;
            v.phase0 += kf * kInvSr;
            f32 thump = std::sin(kTwoPi * v.phase0) * std::exp(-t * 9.5f) * 0.85f;
            f32 crack = fast_white_noise(v.rng) * std::exp(-t * 36.0f) * 0.55f;
            v.phase1 += (v.f0 * dop) * kInvSr;
            v.phase2 += (v.f2 * dop) * kInvSr;
            f32 horn  = (blep_saw(std::fmod(v.phase1, 1.0f), v.f0 * kInvSr) + std::sin(kTwoPi * v.phase2)) * 0.22f * std::exp(-t * 6.5f);
            f32 bells = std::sin(kTwoPi * 6800.0f * t) * fast_white_noise(v.rng) * std::exp(-t * 9.0f) * 0.22f;
            s = thump + crack + horn + bells;
            out_sub_send = thump * 0.95f;
            break;
        }
        case SfxKind::WeaponConfettiGrenadeLaunch: {
            f32 lf = (175.0f * std::exp(-t * 18.0f) + 58.0f) * dop;
            v.phase0 += lf * kInvSr;
            f32 thoomp = std::sin(kTwoPi * v.phase0) * std::exp(-t * 13.0f) * 0.80f;
            f32 hiss = fast_white_noise(v.rng) * std::exp(-t * 28.0f) * 0.25f;
            s = thoomp + hiss;
            out_sub_send = thoomp * 0.70f;
            break;
        }
        case SfxKind::WeaponConfettiGrenadeBounce: {
            f32 bf = v.f0 * (1.0f + 0.18f * std::exp(-t * 30.0f)) * dop;
            v.phase0 += bf * kInvSr;
            s = std::sin(kTwoPi * v.phase0) * std::exp(-t * 24.0f) * 0.45f;
            break;
        }
        case SfxKind::WeaponConfettiGrenadeBoom: {
            // Massive 38 Hz LFE sub-bass boom + sparkling firework confetti cascade!
            f32 bf = (110.0f * std::exp(-t * 14.0f) + 38.0f) * dop;
            v.phase0 += bf * kInvSr;
            f32 boom = std::sin(kTwoPi * v.phase0) * std::exp(-t * 5.2f) * 0.95f;
            f32 burst = fast_white_noise(v.rng) * std::exp(-t * 8.0f) * 0.48f;
            v.phase1 += (v.f1 * dop) * kInvSr;
            f32 sparkle = std::sin(kTwoPi * v.phase1) * (0.5f + 0.5f * std::sin(t * 72.0f)) * std::exp(-t * 4.5f) * 0.34f;
            s = boom + burst + sparkle;
            out_sub_send = boom * 1.15f;
            break;
        }
        case SfxKind::WeaponWhippedCreamBfg: {
            // Pressurized 35–80 Hz LFE canister roar + bubbly swept foam + creamy SPLAT + lush orchestral chord swell!
            f32 rf = (82.0f - 44.0f * u) * dop;
            v.phase0 += rf * kInvSr;
            f32 roar = std::sin(kTwoPi * v.phase0) * std::exp(-u * 2.2f) * 0.92f;
            f32 foam = step_formant(fast_white_noise(v.rng), 360.0f + 1400.0f * std::sin(u * kPi), 260.0f, v.bp1_y1, v.bp1_y2) * std::exp(-u * 2.4f) * 0.52f;
            v.phase1 += (v.f1 * dop) * kInvSr;
            v.phase2 += (v.f2 * dop) * kInvSr;
            f32 swell = (std::sin(kTwoPi * v.phase1) + std::sin(kTwoPi * v.phase2)) * std::sin(u * kPi) * 0.28f;
            s = roar + foam + swell;
            out_sub_send = roar * 1.20f;
            break;
        }
        case SfxKind::VoiceElfGiggle: {
            // Rapid pitch-bouncing 3-syllable formant "hee-hee-hee!"
            f32 syl = std::fmod(t * 7.2f, 1.0f);
            f32 senv = std::sin(syl * kPi) * (1.0f - u * 0.35f);
            f32 f0 = v.f0 * (1.0f + 0.24f * std::sin(syl * kPi)) * dop;
            v.phase0 += f0 * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            f32 glot = blep_saw(v.phase0, f0 * kInvSr);
            f32 fm1 = step_formant(glot, 680.0f, 120.0f, v.bp1_y1, v.bp1_y2);
            f32 fm2 = step_formant(glot, 2350.0f, 220.0f, v.bp2_y1, v.bp2_y2);
            s = (fm1 * 0.55f + fm2 * 0.65f) * senv * 0.55f;
            break;
        }
        case SfxKind::VoicePolarBearGrumble: {
            // Deep 60 Hz chest-rumbling Polar Bear growl (hits LFE subwoofer!)
            f32 f0 = v.f0 * (1.0f - 0.20f * u + 0.06f * std::sin(t * 36.0f)) * dop;
            v.phase0 += f0 * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            f32 glot = blep_saw(v.phase0, f0 * kInvSr);
            f32 fm1 = step_formant(glot, 280.0f, 95.0f, v.bp1_y1, v.bp1_y2);
            f32 fm2 = step_formant(glot, 720.0f, 140.0f, v.bp2_y1, v.bp2_y2);
            f32 env = std::sin(u * kPi);
            s = (fm1 * 0.72f + fm2 * 0.35f + std::sin(kTwoPi * v.phase0) * 0.45f) * env * 0.65f;
            out_sub_send = std::sin(kTwoPi * v.phase0) * env * 0.75f;
            break;
        }
        case SfxKind::VoiceSantaHoHoHo: {
            // Warm booming 3-syllable Santa "HO-HO-HO!"
            f32 syl = std::fmod(t * 3.4f, 1.0f);
            f32 senv = std::sin(syl * kPi) * (1.0f - 0.15f * u);
            f32 step_pitch = 1.08f - 0.10f * std::floor(t * 3.4f);
            f32 f0 = v.f0 * max_val(step_pitch, 0.75f) * dop;
            v.phase0 += f0 * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            f32 glot = blep_saw(v.phase0, f0 * kInvSr) + fast_white_noise(v.rng) * (syl < 0.20f ? 0.35f : 0.05f);
            f32 fm1 = step_formant(glot, 480.0f, 110.0f, v.bp1_y1, v.bp1_y2);
            f32 fm2 = step_formant(glot, 920.0f, 150.0f, v.bp2_y1, v.bp2_y2);
            s = (fm1 * 0.68f + fm2 * 0.44f) * senv * 0.72f;
            out_sub_send = std::sin(kTwoPi * v.phase0) * senv * 0.55f;
            break;
        }
        case SfxKind::VoiceBirdSwoop: {
            f32 f0 = v.f0 * (1.25f - 0.55f * u + 0.12f * std::sin(t * 58.0f)) * dop;
            v.phase0 += f0 * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            f32 sq = step_formant(blep_saw(v.phase0, f0 * kInvSr), 1950.0f, 340.0f, v.bp1_y1, v.bp1_y2);
            f32 air = fast_white_noise(v.rng) * 0.22f;
            s = (sq * 0.65f + air) * std::sin(u * kPi) * 0.50f;
            break;
        }
        case SfxKind::VoicePterodactylWing: {
            // Deep 40 Hz LFE air-displacement wingbeat whoosh!
            f32 wf = (52.0f - 18.0f * u) * dop;
            v.phase0 += wf * kInvSr;
            f32 whoosh = step_formant(fast_white_noise(v.rng), 220.0f + 160.0f * std::sin(u * kPi), 180.0f, v.bp1_y1, v.bp1_y2);
            f32 sub    = std::sin(kTwoPi * v.phase0) * std::sin(u * kPi) * 0.78f;
            s = (sub * 0.65f + whoosh * 0.45f) * 0.62f;
            out_sub_send = sub * 0.95f;
            break;
        }
        case SfxKind::VoiceGibberishChatter: {
            // Expressive Toy-Story / Banjo-Kazooie melodic gibberish syllables!
            f32 syl = std::fmod(t * 6.0f, 1.0f);
            f32 f0 = v.f0 * (0.90f + 0.30f * std::sin(t * 21.0f)) * dop;
            v.phase0 += f0 * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            f32 glot = blep_saw(v.phase0, f0 * kInvSr);
            f32 fm1 = step_formant(glot, v.f1 + 320.0f * std::sin(t * 17.0f), 140.0f, v.bp1_y1, v.bp1_y2);
            f32 fm2 = step_formant(glot, v.f1 * 1.9f, 220.0f, v.bp2_y1, v.bp2_y2);
            s = (fm1 * 0.55f + fm2 * 0.45f) * std::sin(syl * kPi) * 0.48f;
            break;
        }
        case SfxKind::VoiceAllyCheer: {
            // Rising joyful arpeggio chime + happy cheer!
            f32 hz = (u < 0.33f ? v.f0 : (u < 0.66f ? v.f1 : v.f2)) * dop;
            v.phase0 += hz * kInvSr;
            f32 bell = (std::sin(kTwoPi * v.phase0) + 0.35f * std::sin(kTwoPi * v.phase0 * 2.0f)) * std::exp(-std::fmod(u * 3.0f, 1.0f) * 4.0f);
            s = bell * (1.0f - u * 0.3f) * 0.52f;
            break;
        }
        case SfxKind::VoiceBleep: {
            // Rare Gingerbread Man "F—(BLEEEP!)" (0..0.065s breathy /f/ onset -> crisp 1 kHz censor tone or sleigh bell!)
            if (t < 0.065f) {
                f32 f_fricative = step_formant(fast_white_noise(v.rng), 3600.0f, 900.0f, v.bp1_y1, v.bp1_y2);
                s = f_fricative * 0.45f;
            } else {
                f32 bt = t - 0.065f;
                v.phase0 += v.f0 * kInvSr;
                if (v.extra == 1u) {
                    // Festive Sleigh-Bell bleep option!
                    s = (std::sin(kTwoPi * v.phase0) + 0.5f * std::sin(kTwoPi * v.phase0 * 2.4f)) * std::exp(-bt * 6.5f) * 0.52f;
                } else {
                    // Classic TV 1 kHz censor bleep!
                    f32 env = clamp_val(bt * 80.0f, 0.0f, 1.0f) * clamp_val((v.dur - t) * 50.0f, 0.0f, 1.0f);
                    s = std::sin(kTwoPi * v.phase0) * env * 0.48f;
                }
            }
            break;
        }
        case SfxKind::BubblePop: {
            f32 hz = (v.f0 + (v.f1 - v.f0) * (u * u)) * dop;
            v.phase0 += hz * kInvSr;
            s = std::sin(kTwoPi * v.phase0) * std::sin(u * kPi) * std::exp(-u * 1.4f) * 0.32f;
            break;
        }
        case SfxKind::CookieCrunch: {
            f32 wn = fast_white_noise(v.rng);
            f32 crack = 0.45f + 0.55f * std::fabs(std::sin(t * 92.0f));
            f32 thump = std::sin(t * (1200.0f - 520.0f * u)) * std::exp(-u * 6.0f);
            f32 env   = std::sin(u * kPi) * std::exp(-u * 2.2f);
            s = (wn * 0.58f * crack + thump * 0.42f) * env * 0.58f;
            break;
        }
        case SfxKind::CartoonBurp: {
            f32 flutter = 1.0f + 0.16f * std::sin(t * 170.0f);
            f32 f0 = (118.0f - 64.0f * u + (u > 0.84f ? (u - 0.84f) * 180.0f : 0.0f)) * flutter;
            v.phase0 += f0 * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            f32 glottis = (v.phase0 < 0.35f) ? (1.0f - v.phase0 * 2.4f) : (-0.35f + v.phase0 * 0.4f);
            f32 f_form = 440.0f - 210.0f * u + 45.0f * std::sin(t * 48.0f);
            v.phase1 += f_form * kInvSr * kTwoPi;
            f32 formant = std::sin(v.phase1) * (0.55f + 0.45f * std::sin(v.phase0 * kTwoPi));
            f32 rasp = fast_white_noise(v.rng) * 0.18f;
            f32 env  = clamp_val(t * 18.0f, 0.0f, 1.0f) * std::exp(-max_val(0.0f, u - 0.55f) * 4.5f) * (1.0f - u * 0.25f);
            s = (glottis * 0.42f + formant * 0.50f + rasp) * env * 0.65f;
            out_sub_send = glottis * env * 0.40f;
            break;
        }
        case SfxKind::OvenDing: {
            f32 d1 = std::sin(t * 1567.98f * kTwoPi) * std::exp(-t * 6.0f);
            f32 d2 = std::sin(t * 4320.0f  * kTwoPi) * std::exp(-t * 14.0f) * 0.38f;
            s = (d1 + d2) * 0.44f;
            break;
        }
        case SfxKind::PickupChime: {
            f32 hz = (u < 0.42f) ? v.f0 : v.f1;
            v.phase0 += hz * kInvSr;
            s = (std::sin(kTwoPi * v.phase0) + 0.30f * std::sin(kTwoPi * v.phase0 * 2.0f)) * std::exp(-u * 4.5f) * 0.46f;
            break;
        }
        case SfxKind::KeyFanfare:
        case SfxKind::SecretFlourish: {
            int seg = static_cast<int>(u * 4.0f);
            f32 mult = (seg == 0) ? 1.0f : (seg == 1 ? 1.25f : (seg == 2 ? 1.5f : 2.0f));
            v.phase0 += (v.f0 * mult) * kInvSr;
            f32 env = std::exp(-std::fmod(u * 4.0f, 1.0f) * 3.8f) * (1.0f - u * 0.25f);
            s = (std::sin(kTwoPi * v.phase0) + 0.40f * std::sin(kTwoPi * v.phase0 * 2.0f)) * env * 0.50f;
            break;
        }
        case SfxKind::DoorSlide: {
            f32 rumble = step_formant(fast_white_noise(v.rng), 95.0f, 60.0f, v.bp1_y1, v.bp1_y2);
            v.phase0 += 54.0f * kInvSr;
            f32 env = std::sin(u * kPi);
            s = (rumble * 0.60f + std::sin(kTwoPi * v.phase0) * 0.45f) * env * 0.62f;
            out_sub_send = s * 0.85f;
            break;
        }
        case SfxKind::PacCandyWaka: {
            f32 hz = v.f0 + (v.f1 - v.f0) * u;
            v.phase0 += hz * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            s = blep_pulse(v.phase0, hz * kInvSr, 0.35f) * std::sin(u * kPi) * 0.36f;
            break;
        }
        case SfxKind::PacPowerSurge:
        case SfxKind::TreatJarShimmer: {
            f32 hz = v.f0 * std::pow(2.0f, u * 2.0f) * (1.0f + 0.04f * std::sin(t * 50.0f));
            v.phase0 += hz * kInvSr;
            s = (std::sin(kTwoPi * v.phase0) + 0.45f * std::sin(kTwoPi * v.phase0 * 1.5f)) * std::sin(u * kPi) * 0.48f;
            out_sub_send = std::sin(kTwoPi * v.phase0 * 0.25f) * std::sin(u * kPi) * 0.35f;
            break;
        }
        case SfxKind::TickleGiggle: {
            f32 hz = v.f0 * (1.0f + 0.35f * std::sin(u * kPi));
            v.phase0 += hz * kInvSr;
            s = std::sin(kTwoPi * v.phase0) * std::sin(u * kPi) * 0.44f;
            break;
        }
        case SfxKind::PlayerNibble: {
            f32 hz = 240.0f - 130.0f * u;
            v.phase0 += hz * kInvSr;
            s = (std::sin(kTwoPi * v.phase0) * 0.6f + fast_white_noise(v.rng) * 0.4f) * std::exp(-u * 4.5f) * 0.52f;
            break;
        }
        case SfxKind::ArmorRicochet: {
            // Crisp metallic *TINK-BOING!* warning when a light weapon bounces off armored creatures!
            f32 tink_f  = (v.f0 * (1.15f - 0.45f * u)) * dop;
            f32 boing_f = (v.f1 * (1.0f + 0.32f * std::sin(t * 78.0f))) * dop;
            v.phase0 += tink_f  * kInvSr;
            v.phase1 += boing_f * kInvSr;
            f32 tink  = (std::sin(kTwoPi * v.phase0) + 0.45f * std::sin(kTwoPi * v.phase0 * 2.41f)) * std::exp(-t * 28.0f);
            f32 boing = std::sin(kTwoPi * v.phase1) * std::exp(-t * 11.0f) * 0.55f;
            s = (tink * 0.62f + boing * 0.52f) * 0.65f;
            break;
        }
        case SfxKind::BlizzardWind: {
            // Swirling howling arctic wind sweeping across surround & overhead Atmos height speakers!
            f32 wn   = fast_white_noise(v.rng);
            f32 howl = v.f0 * (0.72f + 0.52f * std::sin(u * kPi) + 0.18f * std::sin(t * 9.5f));
            f32 w1   = step_formant(wn, howl, 160.0f, v.bp1_y1, v.bp1_y2);
            f32 w2   = step_formant(wn, howl * 2.1f, 340.0f, v.bp2_y1, v.bp2_y2);
            f32 env  = std::sin(u * kPi);
            s = (w1 * 0.68f + w2 * 0.32f) * env * 0.46f;
            out_sub_send = w1 * env * 0.24f;
            break;
        }
        case SfxKind::FootstepSnow: {
            // Dual-burst fresh powder snow crunch (heel + toe granular micro-ice crush!)
            f32 wn = fast_white_noise(v.rng);
            f32 g1 = step_formant(wn, v.f0, 420.0f, v.bp1_y1, v.bp1_y2);
            f32 g2 = step_formant(wn, v.f1, 900.0f, v.bp2_y1, v.bp2_y2);
            f32 grain = (0.55f + 0.45f * std::sin(t * 140.0f)) * std::sin(u * kPi) * std::exp(-u * 2.1f);
            s = (g1 * 0.60f + g2 * 0.55f) * grain * 0.42f;
            break;
        }
        case SfxKind::FootstepWood: {
            // Warm hollow wooden house floor / stairs thump!
            v.phase0 += v.f0 * kInvSr;
            v.phase1 += v.f1 * kInvSr;
            f32 body = std::sin(kTwoPi * v.phase0) * std::exp(-t * 42.0f);
            f32 tap  = std::sin(kTwoPi * v.phase1) * std::exp(-t * 95.0f) * 0.45f;
            f32 clk  = fast_white_noise(v.rng) * std::exp(-t * 160.0f) * 0.18f;
            s = (body + tap + clk) * 0.48f;
            out_sub_send = body * 0.12f;
            break;
        }
        case SfxKind::IceSkateGlide: {
            // Crisp metallic steel-on-ice skating blade scrape!
            f32 wn = fast_white_noise(v.rng);
            f32 f_sw = v.f0 * (0.82f + 0.34f * std::sin(u * kPi));
            f32 blade = step_formant(wn, f_sw, 520.0f, v.bp1_y1, v.bp1_y2);
            f32 env   = std::sin(u * kPi) * std::exp(-u * 1.2f);
            s = blade * env * 0.38f;
            break;
        }
        case SfxKind::JumpPadBoing: {
            // Elastic FM Gumdrop spring *BOING-WHOOSH!* + punchy 52 Hz LFE launch!
            f32 sw = v.f0 + (v.f1 - v.f0) * (1.0f - std::exp(-u * 4.5f));
            f32 wob = 1.0f + 0.14f * std::sin(t * 58.0f) * std::exp(-u * 2.2f);
            v.phase0 += sw * wob * kInvSr;
            v.phase1 += 52.0f * (1.3f - 0.5f * u) * kInvSr;
            f32 env = (1.0f - std::exp(-t * 140.0f)) * std::exp(-u * 3.2f);
            s = (std::sin(kTwoPi * v.phase0) * 0.65f + std::sin(kTwoPi * v.phase0 * 2.0f) * 0.25f) * env * 0.62f;
            out_sub_send = std::sin(kTwoPi * v.phase1) * std::exp(-u * 4.5f) * 0.55f;
            break;
        }
        case SfxKind::WallCrumble: {
            // 46 Hz LFE structural boom + cascading cookie-brick clatter!
            f32 wn = fast_white_noise(v.rng);
            v.phase0 += v.f0 * (1.25f - 0.45f * u) * kInvSr;
            f32 sub  = std::sin(kTwoPi * v.phase0) * std::exp(-u * 3.8f);
            f32 brk1 = step_formant(wn, v.f1 * (1.2f - 0.5f * u), 220.0f, v.bp1_y1, v.bp1_y2);
            f32 brk2 = step_formant(wn, 1450.0f - 600.0f * u, 420.0f, v.bp2_y1, v.bp2_y2);
            f32 pat  = (0.45f + 0.55f * std::fabs(std::sin(t * 34.0f + 1.1f * std::sin(t * 13.0f))));
            f32 env  = std::exp(-u * 2.4f);
            s = (sub * 0.55f + (brk1 * 0.65f + brk2 * 0.42f) * pat) * env * 0.72f;
            out_sub_send = sub * 0.78f;
            break;
        }
        case SfxKind::HitMarkerTick: {
            // Crisp CoD/Quake tactical *TCIK!* + escalating pentatonic Joy-Streak sparkle!
            v.phase0 += v.f0 * kInvSr;
            v.phase1 += v.f1 * kInvSr;
            f32 tcik = (std::sin(kTwoPi * v.phase0) * 0.72f + fast_white_noise(v.rng) * 0.28f) * std::exp(-t * 95.0f);
            f32 ding = (v.extra >= 2u) ? (std::sin(kTwoPi * v.phase1) * std::exp(-t * 22.0f) * 0.36f) : 0.0f;
            s = (tcik * 0.58f + ding) * 0.62f;
            break;
        }
        case SfxKind::SleighFlyover: {
            // Sparkling overhead Atmos ceiling sleigh-bells + polar slipstream swoosh!
            f32 wn = fast_white_noise(v.rng);
            v.phase0 += v.f0 * dop * kInvSr;
            v.phase1 += v.f1 * dop * kInvSr;
            f32 jingle = (0.45f + 0.55f * std::fabs(std::sin(t * 22.0f)));
            f32 bells  = (std::sin(kTwoPi * v.phase0) + 0.7f * std::sin(kTwoPi * v.phase1)) * jingle;
            f32 air    = step_formant(wn, 780.0f * dop, 340.0f, v.bp1_y1, v.bp1_y2);
            f32 env    = std::sin(u * kPi);
            s = (bells * 0.28f + air * 0.32f) * env * 0.56f;
            break;
        }
        case SfxKind::WeaponEmptyClick: {
            // Crisp mechanical toy-trigger double-click (*TCIK-CLACK!*) when out of ammo!
            v.phase0 += v.f0 * kInvSr;
            v.phase1 += v.f1 * kInvSr;
            f32 c1 = (std::sin(kTwoPi * v.phase0) * 0.65f + fast_white_noise(v.rng) * 0.35f) * std::exp(-t * 145.0f);
            f32 t2 = max_val(0.0f, t - 0.028f);
            f32 c2 = (t > 0.028f) ? (std::sin(kTwoPi * v.phase1) * std::exp(-t2 * 165.0f) * 0.55f) : 0.0f;
            s = (c1 + c2) * 0.58f;
            break;
        }
        case SfxKind::HarpGlissando: {
            // Sparkling 8-note ascending magical Christmas harp glissando (Locked Doors & Secret Vaults!)
            static constexpr f32 kScale[8] = {1.0f, 1.1225f, 1.2599f, 1.4983f, 1.6818f, 2.0f, 2.2449f, 2.5198f};
            int note_i = clamp_val(static_cast<int>(u * 8.0f), 0, 7);
            f32 nt     = t - static_cast<f32>(note_i) * (v.dur / 8.0f);
            f32 hz     = v.f0 * kScale[note_i];
            v.phase0 += hz * kInvSr; if (v.phase0 >= 1.0f) v.phase0 -= 1.0f;
            v.phase1 += (hz * 2.0f) * kInvSr; if (v.phase1 >= 1.0f) v.phase1 -= 1.0f;
            f32 pluck = std::exp(-max_val(nt, 0.0f) * 14.0f) * (1.0f - std::exp(-max_val(nt, 0.0f) * 320.0f));
            f32 tail  = std::exp(-u * 1.4f);
            s = (std::sin(kTwoPi * v.phase0) * 0.72f + std::sin(kTwoPi * v.phase1) * 0.28f) * pluck * tail * 0.58f;
            break;
        }
        case SfxKind::PinataWhack: {
            // Festive wooden stick *THWACK!* + hollow papier-mache thump + rattling candies inside!
            f32 wn = fast_white_noise(v.rng);
            v.phase0 += (v.f0 * (1.25f - 0.50f * u)) * dop * kInvSr;
            f32 thump = std::sin(kTwoPi * v.phase0) * std::exp(-t * 36.0f);
            f32 paper = step_formant(wn, v.f1, 680.0f, v.bp1_y1, v.bp1_y2) * std::exp(-t * 22.0f);
            f32 shake = step_formant(wn, 3400.0f, 950.0f, v.bp2_y1, v.bp2_y2) * (0.4f + 0.6f * std::fabs(std::sin(t * 72.0f))) * std::exp(-u * 2.4f);
            s = (thump * 0.65f + paper * 0.45f + shake * 0.30f) * 0.68f;
            out_sub_send = thump * 0.24f;
            break;
        }
        case SfxKind::PinataBurst: {
            // Giant joyous Pinata *CRACK-BOOM!* + sparkling cascading shower of candies, coins & confetti!
            f32 wn = fast_white_noise(v.rng);
            v.phase0 += (v.f0 * (1.6f - 0.8f * u)) * kInvSr;
            v.phase1 += (1180.0f + 980.0f * std::fabs(std::sin(t * 38.0f))) * kInvSr;
            f32 boom   = std::sin(kTwoPi * v.phase0) * std::exp(-t * 9.5f);
            f32 crack  = step_formant(wn, 1950.0f - 850.0f * u, 520.0f, v.bp1_y1, v.bp1_y2) * std::exp(-t * 14.0f);
            f32 shower = (std::sin(kTwoPi * v.phase1) * 0.45f + step_formant(wn, 4200.0f, 1100.0f, v.bp2_y1, v.bp2_y2) * 0.55f)
                         * (0.45f + 0.55f * std::fabs(std::sin(t * 48.0f))) * std::exp(-u * 1.6f);
            s = (boom * 0.58f + crack * 0.48f + shower * 0.44f) * 0.78f;
            out_sub_send = boom * 0.82f;
            break;
        }
    }

    // Smooth Acoustic Wall Occlusion + M9 Physical Winter-Air High-Frequency Distance Absorption (18 kHz close -> ~2.2 kHz far)!
    const f32 air_damp = v.is_2d ? 0.0f : clamp_val((dist_m - 8.0f) / 62.0f, 0.0f, 0.68f);
    const f32 eff_damp = clamp_val(v.occlusion + air_damp * (1.0f - v.occlusion * 0.5f), 0.0f, 0.94f);
    if (eff_damp > 0.02f && !v.is_2d) {
        f32 alpha = clamp_val(0.92f - eff_damp * 0.80f, 0.08f, 0.92f);
        v.lp_state += alpha * (s - v.lp_state);
        s = v.lp_state;
    }

    v.age += kInvSr;
    return s * v.gain;
}

void SoundEngine::step_fdn_reverb(f32 in_l, f32 in_r, AcousticBiome biome, f32 out_4[4]) {
    // Biome-adaptive decay & HF snow/ice damping!
    f32 fb   = 0.62f;
    f32 damp = 0.52f;
    if (biome == AcousticBiome::GingerbreadHall)       { fb = 0.66f; damp = 0.45f; }
    else if (biome == AcousticBiome::MoonlitIceCavern) { fb = 0.78f; damp = 0.20f; }  // Sparkling bright 6DoF echoes!
    else if (biome == AcousticBiome::PsychedelicDisco) { fb = 0.74f; damp = 0.30f; }

    f32 d[4] = {
        fdn_buf0_[fdn_idx_[0]],
        fdn_buf1_[fdn_idx_[1]],
        fdn_buf2_[fdn_idx_[2]],
        fdn_buf3_[fdn_idx_[3]],
    };
    for (int i = 0; i < 4; ++i) {
        fdn_lp_[i] = d[i] * (1.0f - damp) + fdn_lp_[i] * damp;
        out_4[i]   = fdn_lp_[i];
    }
    // Unitary 4x4 Householder feedback matrix: y_i = x_i - 0.5 * sum(x)
    f32 half_sum = 0.5f * (fdn_lp_[0] + fdn_lp_[1] + fdn_lp_[2] + fdn_lp_[3]);
    f32 inj[4] = {in_l, in_r, in_l * 0.7f - in_r * 0.7f, in_l * 0.7f + in_r * 0.7f};
    fdn_buf0_[fdn_idx_[0]] = clamp_val((fdn_lp_[0] - half_sum) * fb + inj[0] * 0.32f, -2.0f, 2.0f);
    fdn_buf1_[fdn_idx_[1]] = clamp_val((fdn_lp_[1] - half_sum) * fb + inj[1] * 0.32f, -2.0f, 2.0f);
    fdn_buf2_[fdn_idx_[2]] = clamp_val((fdn_lp_[2] - half_sum) * fb + inj[2] * 0.26f, -2.0f, 2.0f);
    fdn_buf3_[fdn_idx_[3]] = clamp_val((fdn_lp_[3] - half_sum) * fb + inj[3] * 0.26f, -2.0f, 2.0f);

    if (++fdn_idx_[0] >= kFdn0) fdn_idx_[0] = 0;
    if (++fdn_idx_[1] >= kFdn1) fdn_idx_[1] = 0;
    if (++fdn_idx_[2] >= kFdn2) fdn_idx_[2] = 0;
    if (++fdn_idx_[3] >= kFdn3) fdn_idx_[3] = 0;
}

void SoundEngine::apply_master_eq_limiter(f32 ch_12[12], u32 active_count) {
    // 1. Dedicated 110 Hz 2-pole LFE Low-Pass Filter + M9 Home Theater 52 Hz Sub-Harmonic Octave Punch!
    if (sub_harm_env_ > 0.002f) {
        sub_harm_ph_ += 52.0f * (1.0f / static_cast<f32>(kSampleRate));
        if (sub_harm_ph_ >= 1.0f) sub_harm_ph_ -= 1.0f;
        f32 sub_p = std::sin(kTwoPi * sub_harm_ph_) * sub_harm_env_ * 0.24f;
        ch_12[3] += sub_p;
        if (active_count <= 2u) {
            ch_12[0] += sub_p * 0.45f;
            ch_12[1] += sub_p * 0.45f;
        }
        sub_harm_env_ *= 0.99965f;  // ~60 ms tight cinema chest-thump decay!
    }
    constexpr f32 kLfeA = 0.0143f;  // ~110 Hz @ 48 kHz
    eq_.lfe_lp1 += kLfeA * (ch_12[3] - eq_.lfe_lp1);
    eq_.lfe_lp2 += kLfeA * (eq_.lfe_lp1 - eq_.lfe_lp2);
    ch_12[3] = eq_.lfe_lp2 * 1.45f;

    // 2. Balanced Hi-Fi Bass Low-Shelf (~75 Hz, +2.4 dB) + Silky Air High-Shelf (~9.5 kHz, +1.8 dB)
    constexpr f32 kLowA  = 0.0098f;
    constexpr f32 kHighA = 0.55f;
    f32 peak = 0.0f;
    for (u32 c = 0; c < active_count; ++c) {
        if (c == 3u) {
            f32 a = std::fabs(ch_12[3]);
            if (a > peak) peak = a;
            continue;
        }
        f32 x = ch_12[c];
        eq_.low_z[c]  += kLowA  * (x - eq_.low_z[c]);
        eq_.high_z[c] += kHighA * (x - eq_.high_z[c]);
        f32 hi = x - eq_.high_z[c];
        f32 y  = x + eq_.low_z[c] * 0.30f + hi * 0.20f;
        // Subtle warm even/odd analog saturation before true-peak limiter!
        y = y / (1.0f + 0.14f * std::fabs(y));
        ch_12[c] = y;
        f32 a = std::fabs(y);
        if (a > peak) peak = a;
    }

    // 3. Linked True-Peak Mastering Limiter (-1.0 dBTP = 0.891 ceiling — preserves 3D spatial imaging!)
    constexpr f32 kCeil = 0.891f;
    f32 target_g = (peak > kCeil) ? (kCeil / peak) : 1.0f;
    f32 coeff = (target_g < eq_.lim_env) ? 0.35f : 0.0018f;
    eq_.lim_env += coeff * (target_g - eq_.lim_env);
    for (u32 c = 0; c < active_count; ++c) {
        ch_12[c] = clamp_val(ch_12[c] * eq_.lim_env, -0.98f, 0.98f);
    }
}

void SoundEngine::render_interleaved_f32(f32* out_interleaved, u32 frame_count, u32 num_channels, SpatialAudioMode mode) {
    if (!out_interleaved || frame_count == 0u || num_channels == 0u) return;
    drain_events();

    const ListenerPose    lis  = listener_slots_[listener_idx_.load(std::memory_order_acquire)];
    const AudioAtmosphere atmo = atmo_slots_[atmo_idx_.load(std::memory_order_acquire)];
    const f32 master_v = static_cast<f32>(vol_master_q16_.load(std::memory_order_relaxed)) * (1.0f / 65535.0f);
    const f32 music_v  = static_cast<f32>(vol_music_q16_.load(std::memory_order_relaxed))  * (1.0f / 65535.0f) * master_v;
    const f32 sfx_v    = static_cast<f32>(vol_sfx_q16_.load(std::memory_order_relaxed))    * (1.0f / 65535.0f) * master_v;

    // Precompute spherical directional pan for lurking danger/boss foreboding drone once per audio block!
    f32  threat_vbap[12]{};
    f32  threat_atten   = 0.0f;
    bool has_threat_pan = false;
    if (atmo.has_threat) {
        SpatialCoords tsc = eval_spatial(lis, atmo.threat_pos, {});
        compute_vbap_714(tsc.az, tsc.el, threat_vbap);
        threat_atten   = clamp_val(tsc.atten * 1.35f, 0.22f, 1.0f);
        has_threat_pan = true;
    }

    // Precompute per-voice spatial parameters & integrate flying emitter velocity for live 3D Doppler flybys!
    const f32 block_dt = static_cast<f32>(frame_count) * (1.0f / static_cast<f32>(kSampleRate));
    const bool use_hrtf = (num_channels == 2u) && (mode == SpatialAudioMode::HrtfHeadphones || mode == SpatialAudioMode::Spherical);
    SpatialCoords v_sc[kMaxVoices];
    // Each block uses just one layout. Share the speaker scratch space with the HRTF coefficients.
    union VoicePan {
        f32 gains[12]{};
        HrtfPan hrtf;
    };
    VoicePan v_pan[kMaxVoices];
    u32 voice_end = 0;  // Voices can expire mid-block, but only drain_events() can add them.
    for (u32 i = 0; i < kMaxVoices; ++i) {
        if (!voices_[i].active) continue;
        voice_end = i + 1u;
        if (voices_[i].is_2d) continue;
        v_sc[i] = eval_spatial(lis, voices_[i].pos, voices_[i].vel);
        voices_[i].pos += voices_[i].vel * block_dt;
        if (num_channels >= 6u) {
            compute_vbap_714(v_sc[i].az, v_sc[i].el, v_pan[i].gains);
        } else if (use_hrtf) {
            v_pan[i].hrtf = compute_hrtf(v_sc[i].az, v_sc[i].el);
        } else {
            const f32 pan = std::sin(v_sc[i].az);
            v_pan[i].gains[0] = std::sqrt(clamp_val(0.5f * (1.0f - pan), 0.05f, 1.0f));
            v_pan[i].gains[1] = std::sqrt(clamp_val(0.5f * (1.0f + pan), 0.05f, 1.0f));
        }
    }

    for (u32 f = 0; f < frame_count; ++f) {
        f32 ch[12]{};

        // 1. Procedural 48 kHz Orchestral Level Soundtrack + Adaptive Atmos Tension / 40-60 Hz Heartbeat / FX Soundscapes!
        f32 ml, mr, msub, mrl, mrr, mtop;
        step_music_sample(ml, mr, msub, mrl, mrr, mtop, music_v);
        ch[0]  += ml;
        ch[1]  += mr;
        ch[2]  += (ml + mr) * 0.22f;
        ch[3]  += msub;
        ch[4]  += mrl;
        ch[5]  += mrr;
        ch[6]  += mrl * 0.85f;
        ch[7]  += mrr * 0.85f;
        ch[8]  += mtop * 0.70f;
        ch[9]  += mtop * 0.70f;
        ch[10] += mtop * 0.55f;
        ch[11] += mtop * 0.55f;
        step_atmosphere_714(atmo, lis.biome, threat_vbap, has_threat_pan, threat_atten, master_v, ch);

        f32 rev_in_l = ml * 0.25f, rev_in_r = mr * 0.25f;

        // 2. 48 Active 3D Spherical / Open-HRTF SFX & Formant Voice Channels!
        if (sfx_v > 0.001f) {
            for (u32 i = 0; i < voice_end; ++i) {
                Voice& v = voices_[i];
                if (!v.active) continue;
                f32 sub_send = 0.0f;
                f32 mono = step_voice_mono(v, v.is_2d ? 1.0f : v_sc[i].doppler, v.is_2d ? 0.0f : v_sc[i].dist, sub_send) * sfx_v;
                if (v.is_2d) {
                    ch[0] += mono;
                    ch[1] += mono;
                    ch[2] += mono * 0.45f;
                    ch[3] += sub_send * sfx_v;
                    rev_in_l += mono * 0.14f;
                    rev_in_r += mono * 0.14f;
                } else {
                    const SpatialCoords& sc = v_sc[i];
                    f32 att = mono * sc.atten;
                    ch[3] += sub_send * sfx_v * sc.atten;

                    if (num_channels >= 6u) {
                        for (int k = 0; k < 12; ++k) ch[k] += att * v_pan[i].gains[k];
                        rev_in_l += att * (0.28f + 0.18f * v.occlusion);
                        rev_in_r += att * (0.28f + 0.18f * v.occlusion);
                    } else if (use_hrtf) {
                        const HrtfPan& h = v_pan[i].hrtf;
                        v.itd_ring[v.itd_wr & 63u] = att;

                        auto tap = [&](f32 delay) -> f32 {
                            u32 i0 = static_cast<u32>(delay);
                            f32 frac = delay - static_cast<f32>(i0);
                            f32 a = v.itd_ring[(v.itd_wr - i0) & 63u];
                            f32 b = v.itd_ring[(v.itd_wr - i0 - 1u) & 63u];
                            return a + (b - a) * frac;
                        };
                        f32 sl = tap(h.delay_l);
                        f32 sr = tap(h.delay_r);
                        ++v.itd_wr;

                        v.hrtf_l_lp += h.shadow_l * (sl - v.hrtf_l_lp);
                        v.hrtf_r_lp += h.shadow_r * (sr - v.hrtf_r_lp);
                        f32 pinna = h.pinna.step((sl + sr) * 0.5f, v.pinna_z1, v.pinna_z2);
                        f32 ear_l = v.hrtf_l_lp * h.gain_l + pinna * h.el_boost * h.gain_l;
                        f32 ear_r = v.hrtf_r_lp * h.gain_r + pinna * h.el_boost * h.gain_r;
                        ch[0] += ear_l;
                        ch[1] += ear_r;
                        rev_in_l += ear_l * 0.25f;
                        rev_in_r += ear_r * 0.25f;
                    } else {
                        // Clean wide 2.0 Stereo or Mono speaker pan!
                        ch[0] += att * v_pan[i].gains[0];
                        ch[1] += att * v_pan[i].gains[1];
                        rev_in_l += att * 0.20f;
                        rev_in_r += att * 0.20f;
                    }
                }
            }
        }

        // 3. 4-Channel Householder FDN Arctic Reverb enveloping all surround & height speakers!
        f32 rev4[4];
        step_fdn_reverb(rev_in_l, rev_in_r, lis.biome, rev4);
        ch[0]  += rev4[0] * 0.24f;
        ch[1]  += rev4[1] * 0.24f;
        ch[4]  += rev4[2] * 0.42f;
        ch[5]  += rev4[3] * 0.42f;
        ch[6]  += rev4[0] * 0.36f;
        ch[7]  += rev4[1] * 0.36f;
        ch[8]  += rev4[2] * 0.34f;
        ch[9]  += rev4[3] * 0.34f;
        ch[10] += rev4[1] * 0.32f;
        ch[11] += rev4[0] * 0.32f;

        // Fold 7.1.4 bed cleanly to target output layout BEFORE Hi-Fi Mastering Bus!
        if (num_channels == 1u || mode == SpatialAudioMode::Mono) {
            f32 m = (ch[0] + ch[1] + ch[2] * 0.7f + ch[3] * 0.65f + (ch[4] + ch[5]) * 0.4f) * 0.50f;
            ch[0] = m;
            apply_master_eq_limiter(ch, 1u);
            for (u32 c = 0; c < num_channels; ++c) out_interleaved[f * num_channels + c] = ch[0];
        } else if (num_channels == 2u) {
            ch[0] += ch[2] * 0.55f + ch[3] * 0.72f + (ch[4] + ch[6] + ch[8]  + ch[10]) * 0.32f;
            ch[1] += ch[2] * 0.55f + ch[3] * 0.72f + (ch[5] + ch[7] + ch[9]  + ch[11]) * 0.32f;
            apply_master_eq_limiter(ch, 2u);
            out_interleaved[f * 2u + 0u] = ch[0];
            out_interleaved[f * 2u + 1u] = ch[1];
        } else if (num_channels == 6u) {
            // 5.1 Surround (FL, FR, FC, LFE, SL/BL, SR/BR) — fold height & side/back smoothly!
            ch[0] += ch[8]  * 0.55f;
            ch[1] += ch[9]  * 0.55f;
            ch[4] += ch[6]  * 0.70f + ch[10] * 0.55f;
            ch[5] += ch[7]  * 0.70f + ch[11] * 0.55f;
            apply_master_eq_limiter(ch, 6u);
            for (u32 c = 0; c < 6u; ++c) out_interleaved[f * 6u + c] = ch[c];
        } else if (num_channels == 8u) {
            // 7.1 Surround (FL, FR, FC, LFE, BL, BR, SL, SR) — fold overhead heights into front/rear!
            ch[0] += ch[8]  * 0.50f;
            ch[1] += ch[9]  * 0.50f;
            ch[4] += ch[10] * 0.50f;
            ch[5] += ch[11] * 0.50f;
            apply_master_eq_limiter(ch, 8u);
            for (u32 c = 0; c < 8u; ++c) out_interleaved[f * 8u + c] = ch[c];
        } else {
            // Full 12-channel 7.1.4 Dolby Atmos Bed!
            apply_master_eq_limiter(ch, 12u);
            u32 lim_ch = min_val(num_channels, 12u);
            for (u32 c = 0; c < lim_ch; ++c) out_interleaved[f * num_channels + c] = ch[c];
            for (u32 c = lim_ch; c < num_channels; ++c) out_interleaved[f * num_channels + c] = 0.0f;
        }
    }
}

void SoundEngine::render_stereo_i16(i16* out_interleaved, u32 frame_count, SpatialAudioMode mode) {
    constexpr u32 kChunk = 256u;
    f32 tmp[kChunk * 2u];
    u32 done = 0;
    while (done < frame_count) {
        u32 n = min_val(kChunk, frame_count - done);
        render_interleaved_f32(tmp, n, 2u, mode);
        for (u32 i = 0; i < n * 2u; ++i) {
            out_interleaved[done * 2u + i] = static_cast<i16>(clamp_val(tmp[i] * 32760.0f, -32767.0f, 32767.0f));
        }
        done += n;
    }
}

u32 SoundEngine::render_atmos_planar(
    f32* bed_12[12],
    f32* obj_bufs,
    AtmosObjectOut* obj_meta,
    u32 max_objects,
    u32 frame_count) {
    drain_events();

    const ListenerPose    lis  = listener_slots_[listener_idx_.load(std::memory_order_acquire)];
    const AudioAtmosphere atmo = atmo_slots_[atmo_idx_.load(std::memory_order_acquire)];
    const f32 master_v = static_cast<f32>(vol_master_q16_.load(std::memory_order_relaxed)) * (1.0f / 65535.0f);
    const f32 music_v  = static_cast<f32>(vol_music_q16_.load(std::memory_order_relaxed))  * (1.0f / 65535.0f) * master_v;
    const f32 sfx_v    = static_cast<f32>(vol_sfx_q16_.load(std::memory_order_relaxed))    * (1.0f / 65535.0f) * master_v;

    f32  threat_vbap[12]{};
    f32  threat_atten   = 0.0f;
    bool has_threat_pan = false;
    if (atmo.has_threat) {
        SpatialCoords tsc = eval_spatial(lis, atmo.threat_pos, {});
        compute_vbap_714(tsc.az, tsc.el, threat_vbap);
        threat_atten   = clamp_val(tsc.atten * 1.35f, 0.22f, 1.0f);
        has_threat_pan = true;
    }

    // Assign up to max_objects active 3D voices to discrete live Dolby Atmos Dynamic Objects!
    const u32 obj_cap = min_val(max_objects, kMaxAtmosObjects);
    i32 voice_to_obj[kMaxVoices];
    SpatialCoords v_sc[kMaxVoices];
    f32 v_pan[kMaxVoices][12];
    u32 voice_end = 0;
    u32 obj_used = 0;
    for (u32 i = 0; i < obj_cap; ++i) obj_meta[i] = {0.0f, 0.0f, -1.0f, 0.0f, false};

    const f32 block_dt = static_cast<f32>(frame_count) * (1.0f / static_cast<f32>(kSampleRate));
    for (u32 i = 0; i < kMaxVoices; ++i) {
        if (!voices_[i].active) continue;
        voice_end = i + 1u;
        if (voices_[i].is_2d) continue;
        v_sc[i] = eval_spatial(lis, voices_[i].pos, voices_[i].vel);
        voices_[i].pos += voices_[i].vel * block_dt;
        if (obj_used < obj_cap) {
            voice_to_obj[i] = static_cast<i32>(obj_used);
            // Clamp object coordinates into comfortable Atmos room radius [0.5m .. 30m] while preserving exact 3D direction!
            f32 d = max_val(v_sc[i].dist, 0.5f);
            f32 mapped_d = clamp_val(d * 0.25f, 0.5f, 20.0f);
            f32 s = mapped_d / d;
            obj_meta[obj_used] = {v_sc[i].lx * s, v_sc[i].ly * s, v_sc[i].lz_neg_fwd * s, 1.0f, true};
            ++obj_used;
        } else {
            // Voices beyond the object budget use the same bed pan for the entire block.
            voice_to_obj[i] = -1;
            compute_vbap_714(v_sc[i].az, v_sc[i].el, v_pan[i]);
        }
    }

    for (u32 f = 0; f < frame_count; ++f) {
        f32 ch[12]{};
        f32 ml, mr, msub, mrl, mrr, mtop;
        step_music_sample(ml, mr, msub, mrl, mrr, mtop, music_v);
        ch[0]  = ml;
        ch[1]  = mr;
        ch[2]  = (ml + mr) * 0.22f;
        ch[3]  = msub;
        ch[4]  = mrl;
        ch[5]  = mrr;
        ch[6]  = mrl * 0.85f;
        ch[7]  = mrr * 0.85f;
        ch[8]  = mtop * 0.75f;
        ch[9]  = mtop * 0.75f;
        ch[10] = mtop * 0.60f;
        ch[11] = mtop * 0.60f;
        step_atmosphere_714(atmo, lis.biome, threat_vbap, has_threat_pan, threat_atten, master_v, ch);

        f32 rev_in_l = ml * 0.25f, rev_in_r = mr * 0.25f;

        for (u32 i = 0; i < voice_end; ++i) {
            Voice& v = voices_[i];
            if (!v.active) continue;
            f32 sub_send = 0.0f;
            f32 mono = step_voice_mono(v, v.is_2d ? 1.0f : v_sc[i].doppler, v.is_2d ? 0.0f : v_sc[i].dist, sub_send) * sfx_v;
            if (v.is_2d) {
                ch[0] += mono; ch[1] += mono; ch[2] += mono * 0.45f;
                ch[3] += sub_send * sfx_v;
                rev_in_l += mono * 0.14f; rev_in_r += mono * 0.14f;
            } else {
                f32 att = mono * v_sc[i].atten;
                ch[3] += sub_send * sfx_v * v_sc[i].atten;  // Route physical sub-bass straight to Home Theater .1 LFE!
                if (voice_to_obj[i] >= 0) {
                    u32 oid = static_cast<u32>(voice_to_obj[i]);
                    obj_bufs[oid * frame_count + f] = clamp_val(att * 0.90f, -0.95f, 0.95f);
                } else {
                    for (int k = 0; k < 12; ++k) ch[k] += att * v_pan[i][k];
                }
                rev_in_l += att * (0.26f + 0.18f * v.occlusion);
                rev_in_r += att * (0.26f + 0.18f * v.occlusion);
            }
        }

        // 7.1.4 Arctic FDN Reverb enveloping all 12 Dolby Atmos bed speakers (incl. overhead ceiling heights!)
        f32 rev4[4];
        step_fdn_reverb(rev_in_l, rev_in_r, lis.biome, rev4);
        ch[0]  += rev4[0] * 0.24f; ch[1]  += rev4[1] * 0.24f;
        ch[4]  += rev4[2] * 0.44f; ch[5]  += rev4[3] * 0.44f;
        ch[6]  += rev4[0] * 0.38f; ch[7]  += rev4[1] * 0.38f;
        ch[8]  += rev4[2] * 0.38f; ch[9]  += rev4[3] * 0.38f;
        ch[10] += rev4[1] * 0.36f; ch[11] += rev4[0] * 0.36f;

        apply_master_eq_limiter(ch, 12u);
        for (int k = 0; k < 12; ++k) {
            if (bed_12[k]) bed_12[k][f] = ch[k];
        }
    }
    return obj_used;
}

#if defined(_WIN32)
namespace {

bool run_win_atmos_loop(SoundEngine* self, IMMDevice* device, std::atomic<bool>& quit, char* label_out, std::size_t label_sz, std::atomic<bool>& atmos_flag, std::atomic<u32>& ch_flag) {
    ISpatialAudioClient* sp = nullptr;
    if (FAILED(device->Activate(__uuidof(ISpatialAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&sp))) || !sp) {
        return false;
    }
    UINT32 max_dyn = 0;
    if (FAILED(sp->GetMaxDynamicObjectCount(&max_dyn)) || max_dyn == 0u) {
        sp->Release();
        return false;
    }

    IAudioFormatEnumerator* fmt_enum = nullptr;
    if (FAILED(sp->GetSupportedAudioObjectFormatEnumerator(&fmt_enum)) || !fmt_enum) {
        sp->Release();
        return false;
    }
    UINT32 fmt_cnt = 0;
    fmt_enum->GetCount(&fmt_cnt);
    WAVEFORMATEX* chosen_fmt = nullptr;
    for (UINT32 i = 0; i < fmt_cnt; ++i) {
        WAVEFORMATEX* wf = nullptr;
        if (SUCCEEDED(fmt_enum->GetFormat(i, &wf)) && wf && wf->nSamplesPerSec == SoundEngine::kSampleRate && wf->nChannels == 1) {
            chosen_fmt = wf;
            break;
        }
    }
    if (!chosen_fmt && fmt_cnt > 0) {
        fmt_enum->GetFormat(0, &chosen_fmt);
    }
    if (!chosen_fmt) {
        fmt_enum->Release();
        sp->Release();
        return false;
    }

    static constexpr AudioObjectType kBedTypes[12] = {
        AudioObjectType_FrontLeft,    AudioObjectType_FrontRight,   AudioObjectType_FrontCenter,  AudioObjectType_LowFrequency,
        AudioObjectType_BackLeft,     AudioObjectType_BackRight,    AudioObjectType_SideLeft,     AudioObjectType_SideRight,
        AudioObjectType_TopFrontLeft, AudioObjectType_TopFrontRight,AudioObjectType_TopBackLeft,  AudioObjectType_TopBackRight,
    };
    u32 mask_714 = 0u;
    for (int k = 0; k < 12; ++k) mask_714 |= static_cast<u32>(kBedTypes[k]);

    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!ev) {
        fmt_enum->Release();
        sp->Release();
        return false;
    }

    UINT32 want_dyn = (max_dyn > SoundEngine::kMaxAtmosObjects) ? SoundEngine::kMaxAtmosObjects : max_dyn;
    SpatialAudioObjectRenderStreamActivationParams params{};
    params.ObjectFormat          = chosen_fmt;
    params.StaticObjectTypeMask  = static_cast<AudioObjectType>(mask_714);
    params.MinDynamicObjectCount = 0;
    params.MaxDynamicObjectCount = want_dyn;
    params.Category              = AudioCategory_GameEffects;
    params.EventHandle           = ev;
    params.NotifyObject          = nullptr;

    PROPVARIANT pv{};
    pv.vt             = VT_BLOB;
    pv.blob.cbSize    = sizeof(params);
    pv.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

    ISpatialAudioObjectRenderStream* stream = nullptr;
    HRESULT hr = sp->ActivateSpatialAudioStream(&pv, __uuidof(ISpatialAudioObjectRenderStream), reinterpret_cast<void**>(&stream));
    if (FAILED(hr) || !stream) {
        // Retry with 5.1 static bed + dynamic objects if endpoint only supports 5.1 bed!
        u32 mask_51 = static_cast<u32>(AudioObjectType_FrontLeft) | static_cast<u32>(AudioObjectType_FrontRight) |
                      static_cast<u32>(AudioObjectType_FrontCenter) | static_cast<u32>(AudioObjectType_LowFrequency) |
                      static_cast<u32>(AudioObjectType_SideLeft) | static_cast<u32>(AudioObjectType_SideRight);
        params.StaticObjectTypeMask = static_cast<AudioObjectType>(mask_51);
        hr = sp->ActivateSpatialAudioStream(&pv, __uuidof(ISpatialAudioObjectRenderStream), reinterpret_cast<void**>(&stream));
        if (FAILED(hr) || !stream) {
            CloseHandle(ev);
            fmt_enum->Release();
            sp->Release();
            return false;
        }
    }
    const bool has_714_bed = (static_cast<u32>(params.StaticObjectTypeMask) == mask_714);
    fmt_enum->Release();

    if (FAILED(stream->Start())) {
        stream->Release();
        CloseHandle(ev);
        sp->Release();
        return false;
    }

    atmos_flag.store(true, std::memory_order_relaxed);
    ch_flag.store(has_714_bed ? 12u : 6u, std::memory_order_relaxed);
    std::snprintf(label_out, label_sz, "ATMOS %s+%uOBJ", has_714_bed ? "7.1.4" : "5.1", static_cast<unsigned>(want_dyn));

    ISpatialAudioObject* bed_objs[12]{};
    ISpatialAudioObject* dyn_objs[SoundEngine::kMaxAtmosObjects]{};
    std::vector<f32> bed_flat(12u * 2048u, 0.0f);
    std::vector<f32> obj_scratch(SoundEngine::kMaxAtmosObjects * 2048u, 0.0f);
    SoundEngine::AtmosObjectOut obj_meta[SoundEngine::kMaxAtmosObjects]{};

    while (!quit.load(std::memory_order_relaxed)) {
        if (WaitForSingleObject(ev, 80) != WAIT_OBJECT_0) continue;
        UINT32 avail_dyn = 0, frames = 0;
        if (FAILED(stream->BeginUpdatingAudioObjects(&avail_dyn, &frames))) break;
        if (frames == 0 || frames > 2048) {
            stream->EndUpdatingAudioObjects();
            continue;
        }

        // Ensure static bed channels are active
        for (int k = 0; k < 12; ++k) {
            if ((static_cast<u32>(params.StaticObjectTypeMask) & static_cast<u32>(kBedTypes[k])) == 0u) continue;
            BOOL act = FALSE;
            if (bed_objs[k] && (FAILED(bed_objs[k]->IsActive(&act)) || !act)) {
                bed_objs[k]->Release();
                bed_objs[k] = nullptr;
            }
            if (!bed_objs[k]) {
                stream->ActivateSpatialAudioObject(kBedTypes[k], &bed_objs[k]);
            }
        }

        f32* bed_ptrs[12];
        for (int k = 0; k < 12; ++k) bed_ptrs[k] = bed_flat.data() + static_cast<std::size_t>(k) * 2048u;

        u32 cap = min_val(want_dyn, static_cast<u32>(SoundEngine::kMaxAtmosObjects));
        self->render_atmos_planar(bed_ptrs, obj_scratch.data(), obj_meta, cap, frames);

        // Copy 7.1.4 static bed buffers straight to Windows Spatial Audio / Dolby Atmos!
        for (int k = 0; k < 12; ++k) {
            if (!bed_objs[k]) continue;
            BYTE* dst = nullptr;
            UINT32 bytes = 0;
            if (SUCCEEDED(bed_objs[k]->GetBuffer(&dst, &bytes)) && dst && bytes >= frames * sizeof(f32)) {
                std::memcpy(dst, bed_ptrs[k], frames * sizeof(f32));
            }
        }

        // Update live 3D Dolby Atmos Dynamic Objects with exact 6DoF listener-relative (x, y, z)!
        for (u32 o = 0; o < cap; ++o) {
            if (obj_meta[o].active) {
                BOOL act = FALSE;
                if (dyn_objs[o] && (FAILED(dyn_objs[o]->IsActive(&act)) || !act)) {
                    dyn_objs[o]->Release();
                    dyn_objs[o] = nullptr;
                }
                if (!dyn_objs[o] && avail_dyn > 0) {
                    if (SUCCEEDED(stream->ActivateSpatialAudioObject(AudioObjectType_Dynamic, &dyn_objs[o])) && dyn_objs[o]) {
                        --avail_dyn;
                    }
                }
                if (dyn_objs[o]) {
                    dyn_objs[o]->SetPosition(obj_meta[o].x, obj_meta[o].y, obj_meta[o].z);
                    dyn_objs[o]->SetVolume(1.0f);
                    BYTE* dst = nullptr;
                    UINT32 bytes = 0;
                    if (SUCCEEDED(dyn_objs[o]->GetBuffer(&dst, &bytes)) && dst && bytes >= frames * sizeof(f32)) {
                        std::memcpy(dst, obj_scratch.data() + o * frames, frames * sizeof(f32));
                    }
                }
            } else if (dyn_objs[o]) {
                dyn_objs[o]->SetEndOfStream(0);
                dyn_objs[o]->Release();
                dyn_objs[o] = nullptr;
            }
        }

        if (FAILED(stream->EndUpdatingAudioObjects())) break;
    }

    for (int k = 0; k < 12; ++k) if (bed_objs[k]) bed_objs[k]->Release();
    for (u32 o = 0; o < SoundEngine::kMaxAtmosObjects; ++o) if (dyn_objs[o]) dyn_objs[o]->Release();
    stream->Stop();
    stream->Release();
    CloseHandle(ev);
    sp->Release();
    atmos_flag.store(false, std::memory_order_relaxed);
    return true;
}

bool run_win_wasapi_loop(SoundEngine* self, IMMDevice* device, SpatialAudioMode req_mode, std::atomic<bool>& quit, char* label_out, std::size_t label_sz, std::atomic<u32>& ch_flag) {
    IAudioClient* client = nullptr;
    if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) || !client) {
        return false;
    }
    WAVEFORMATEX* mix = nullptr;
    if (FAILED(client->GetMixFormat(&mix)) || !mix) {
        client->Release();
        return false;
    }
    u32 hw_ch = mix->nChannels;
    CoTaskMemFree(mix);

    constexpr DWORD kMaskMono   = 0x0004u;  // SPEAKER_FRONT_CENTER
    constexpr DWORD kMaskStereo = 0x0003u;  // FL | FR
    constexpr DWORD kMask51     = 0x003Fu;  // FL | FR | FC | LFE | BL | BR
    constexpr DWORD kMask71Surr = 0x063Fu;  // FL | FR | FC | LFE | BL | BR | SL | SR
    u32 ch = 2u;
    DWORD ch_mask = kMaskStereo;
    if (req_mode == SpatialAudioMode::Mono) {
        ch = 1u; ch_mask = kMaskMono;
    } else if (req_mode == SpatialAudioMode::Spherical && hw_ch >= 8u) {
        ch = 8u; ch_mask = kMask71Surr;
    } else if (req_mode == SpatialAudioMode::Spherical && hw_ch >= 6u) {
        ch = 6u; ch_mask = kMask51;
    }

    auto try_init = [&](u32 want_ch, DWORD want_mask) -> bool {
        WAVEFORMATEXTENSIBLE wf{};
        wf.Format.wFormatTag           = WAVE_FORMAT_EXTENSIBLE;
        wf.Format.nChannels            = static_cast<WORD>(want_ch);
        wf.Format.nSamplesPerSec       = SoundEngine::kSampleRate;
        wf.Format.wBitsPerSample       = 32;
        wf.Format.nBlockAlign          = static_cast<WORD>(want_ch * 4u);
        wf.Format.nAvgBytesPerSec      = SoundEngine::kSampleRate * want_ch * 4u;
        wf.Format.cbSize               = 22;
        wf.Samples.wValidBitsPerSample = 32;
        wf.dwChannelMask               = want_mask;
        static constexpr GUID kSubtypeIeeeFloat = {0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
        wf.SubFormat                   = kSubtypeIeeeFloat;
        DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        return SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 200000, 0, reinterpret_cast<const WAVEFORMATEX*>(&wf), nullptr));
    };

    if (!try_init(ch, ch_mask)) {
        ch = 2u; ch_mask = kMaskStereo;
        if (!try_init(ch, ch_mask)) {
            client->Release();
            return false;
        }
    }

    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    IAudioRenderClient* render = nullptr;
    UINT32 buf_frames = 0;
    if (!ev || FAILED(client->SetEventHandle(ev)) ||
        FAILED(client->GetBufferSize(&buf_frames)) ||
        FAILED(client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render))) || !render) {
        if (render) render->Release();
        if (ev) CloseHandle(ev);
        client->Release();
        return false;
    }

    if (FAILED(client->Start())) {
        render->Release();
        CloseHandle(ev);
        client->Release();
        return false;
    }

    ch_flag.store(ch, std::memory_order_relaxed);
    if (ch == 8u)      std::snprintf(label_out, label_sz, "WASAPI 7.1 32F");
    else if (ch == 6u) std::snprintf(label_out, label_sz, "WASAPI 5.1 32F");
    else if (ch == 1u) std::snprintf(label_out, label_sz, "WASAPI MONO 32F");
    else if (req_mode == SpatialAudioMode::Stereo) std::snprintf(label_out, label_sz, "WASAPI 2.0 32F");
    else               std::snprintf(label_out, label_sz, "OPEN-HRTF 32F");

    while (!quit.load(std::memory_order_relaxed)) {
        if (WaitForSingleObject(ev, 50) != WAIT_OBJECT_0) continue;
        UINT32 pad = 0;
        if (FAILED(client->GetCurrentPadding(&pad))) break;
        UINT32 avail = (buf_frames > pad) ? (buf_frames - pad) : 0u;
        if (avail == 0u) continue;
        BYTE* dst = nullptr;
        if (SUCCEEDED(render->GetBuffer(avail, &dst)) && dst) {
            self->render_interleaved_f32(reinterpret_cast<f32*>(dst), avail, ch, req_mode);
            render->ReleaseBuffer(avail, 0);
        }
    }

    client->Stop();
    render->Release();
    CloseHandle(ev);
    client->Release();
    return true;
}

void run_win_waveout_fallback(SoundEngine* self, SpatialAudioMode req_mode, std::atomic<bool>& quit, char* label_out, std::size_t label_sz, std::atomic<u32>& ch_flag) {
    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    WAVEFORMATEX wf{};
    wf.wFormatTag      = WAVE_FORMAT_PCM;
    wf.nChannels       = 2;
    wf.nSamplesPerSec  = SoundEngine::kSampleRate;
    wf.wBitsPerSample  = 16;
    wf.nBlockAlign     = 4;
    wf.nAvgBytesPerSec = SoundEngine::kSampleRate * 4;
    HWAVEOUT hwo = nullptr;
    if (!ev || waveOutOpen(&hwo, WAVE_MAPPER, &wf, reinterpret_cast<DWORD_PTR>(ev), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        if (ev) CloseHandle(ev);
        return;
    }
    ch_flag.store(2u, std::memory_order_relaxed);
    std::snprintf(label_out, label_sz, "WINMM HRTF 48K");
    WAVEHDR hdrs[3]{};
    i16 pcm[3][1024 * 2]{};
    for (int i = 0; i < 3; ++i) {
        hdrs[i].lpData = reinterpret_cast<LPSTR>(pcm[i]);
        hdrs[i].dwBufferLength = sizeof(pcm[i]);
        waveOutPrepareHeader(hwo, &hdrs[i], sizeof(WAVEHDR));
        self->render_stereo_i16(pcm[i], 1024, req_mode);
        waveOutWrite(hwo, &hdrs[i], sizeof(WAVEHDR));
    }
    while (!quit.load(std::memory_order_relaxed)) {
        WaitForSingleObject(ev, 50);
        for (int i = 0; i < 3; ++i) {
            if ((hdrs[i].dwFlags & WHDR_DONE) && !quit.load(std::memory_order_relaxed)) {
                self->render_stereo_i16(pcm[i], 1024, req_mode);
                waveOutWrite(hwo, &hdrs[i], sizeof(WAVEHDR));
            }
        }
    }
    waveOutReset(hwo);
    for (int i = 0; i < 3; ++i) waveOutUnprepareHeader(hwo, &hdrs[i], sizeof(WAVEHDR));
    waveOutClose(hwo);
    CloseHandle(ev);
}

}  // namespace
#elif defined(__ANDROID__)
namespace {

using AAudioStreamBuilder = void;
using AAudioStream        = void;
using AAudioDataCb        = int32_t (*)(AAudioStream*, void*, void*, int32_t);
using AAudioCreateBldFn   = int32_t (*)(AAudioStreamBuilder**);
using AAudioSetIntFn      = void (*)(AAudioStreamBuilder*, int32_t);
using AAudioSetCbFn       = void (*)(AAudioStreamBuilder*, AAudioDataCb, void*);
using AAudioOpenFn        = int32_t (*)(AAudioStreamBuilder*, AAudioStream**);
using AAudioDelBldFn      = int32_t (*)(AAudioStreamBuilder*);
using AAudioStreamFn      = int32_t (*)(AAudioStream*);

struct AndroidAAudioBackend {
    void*            so       = nullptr;
    AAudioStream*    stream   = nullptr;
    AAudioStreamFn   fn_stop  = nullptr;
    AAudioStreamFn   fn_close = nullptr;
    SoundEngine*     engine   = nullptr;
    u32              channels = 2u;
    SpatialAudioMode mode     = SpatialAudioMode::HrtfHeadphones;
};

int32_t android_aaudio_cb(AAudioStream*, void* user, void* audio_data, int32_t num_frames) {
    auto* bk = static_cast<AndroidAAudioBackend*>(user);
    if (!bk || !bk->engine || !audio_data || num_frames <= 0) return 0;
    bk->engine->render_interleaved_f32(static_cast<f32*>(audio_data), static_cast<u32>(num_frames), bk->channels, bk->mode);
    return 0;  // AAUDIO_CALLBACK_RESULT_CONTINUE
}

}  // namespace
#elif defined(__linux__)
namespace {

struct LinuxAlsaBackend {
    void*            so        = nullptr;
    void*            pcm       = nullptr;
    int (*fn_close)(void*)     = nullptr;
    long (*fn_writei)(void*, const void*, unsigned long) = nullptr;
    int (*fn_recover)(void*, int, int)                   = nullptr;
    SoundEngine*     engine    = nullptr;
    u32              channels  = 2u;
    SpatialAudioMode mode      = SpatialAudioMode::Stereo;
    std::atomic<bool> quit{false};
    std::thread      thr;
};

void linux_alsa_thread_main(LinuxAlsaBackend* bk) {
    f32 buf[512 * 8];
    while (!bk->quit.load(std::memory_order_relaxed)) {
        bk->engine->render_interleaved_f32(buf, 512u, bk->channels, bk->mode);
        long rc = bk->fn_writei(bk->pcm, buf, 512ul);
        if (rc < 0 && bk->fn_recover) {
            bk->fn_recover(bk->pcm, static_cast<int>(rc), 1);
        }
    }
}

}  // namespace
#endif

bool SoundEngine::start(SpatialAudioMode mode) {
    if (running_.load()) return true;
    spatial_mode_.store(static_cast<u8>(mode), std::memory_order_relaxed);

#if defined(__APPLE__)
    AudioComponentDescription desc{};
    desc.componentType         = kAudioUnitType_Output;
    desc.componentSubType      = kAudioUnitSubType_DefaultOutput;
    desc.componentManufacturer = kAudioUnitManufacturer_Apple;
    AudioComponent comp = AudioComponentFindNext(nullptr, &desc);
    if (!comp) return false;

    auto* bk = new MacAudioUnitBackend{};
    bk->mode = mode;
    if (AudioComponentInstanceNew(comp, &bk->au) != noErr || !bk->au) {
        delete bk;
        return false;
    }

    // Query active macOS device channel count (auto-detects 7.1 / 5.1 HDMI AVR vs 2.0 MacBook/AirPods!)
    AudioStreamBasicDescription hw_fmt{};
    UInt32 hw_sz = sizeof(hw_fmt);
    u32 ch = 2u;
    if (AudioUnitGetProperty(bk->au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &hw_fmt, &hw_sz) == noErr) {
        if (mode == SpatialAudioMode::Mono) ch = 1u;
        else if (mode == SpatialAudioMode::Spherical && hw_fmt.mChannelsPerFrame >= 8u) ch = 8u;
        else if (mode == SpatialAudioMode::Spherical && hw_fmt.mChannelsPerFrame >= 6u) ch = 6u;
    }
    bk->channels = ch;

    AudioStreamBasicDescription fmt{};
    fmt.mSampleRate       = static_cast<Float64>(kSampleRate);
    fmt.mFormatID         = kAudioFormatLinearPCM;
    fmt.mFormatFlags      = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    fmt.mFramesPerPacket  = 1;
    fmt.mChannelsPerFrame = ch;
    fmt.mBitsPerChannel   = 32;
    fmt.mBytesPerPacket   = ch * 4u;
    fmt.mBytesPerFrame    = ch * 4u;

    if (AudioUnitSetProperty(bk->au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &fmt, sizeof(fmt)) != noErr) {
        // Safe fallback to 2-channel 32-bit float Open-HRTF!
        ch = 2u; bk->channels = 2u;
        fmt.mChannelsPerFrame = 2; fmt.mBytesPerPacket = 8; fmt.mBytesPerFrame = 8;
        AudioUnitSetProperty(bk->au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &fmt, sizeof(fmt));
    }

    AURenderCallbackStruct cb{};
    cb.inputProc       = mac_au_render_cb;
    cb.inputProcRefCon = this;
    if (AudioUnitSetProperty(bk->au, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof(cb)) != noErr ||
        AudioUnitInitialize(bk->au) != noErr ||
        AudioOutputUnitStart(bk->au) != noErr) {
        AudioComponentInstanceDispose(bk->au);
        delete bk;
        return false;
    }

    active_channels_.store(ch, std::memory_order_relaxed);
    if (ch == 8u)      std::snprintf(backend_label_, sizeof(backend_label_), "COREAUDIO 7.1 32F");
    else if (ch == 6u) std::snprintf(backend_label_, sizeof(backend_label_), "COREAUDIO 5.1 32F");
    else if (ch == 1u) std::snprintf(backend_label_, sizeof(backend_label_), "COREAUDIO MONO");
    else if (mode == SpatialAudioMode::Stereo) std::snprintf(backend_label_, sizeof(backend_label_), "COREAUDIO 2.0 32F");
    else               std::snprintf(backend_label_, sizeof(backend_label_), "OPEN-HRTF 32F");

    backend_ = bk;
    running_.store(true);
    return true;

#elif defined(_WIN32)
    auto* bk = new WinSpatialBackend{};
    bk->req_mode = mode;
    bk->thr = std::thread([this, bk]() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

        IMMDeviceEnumerator* en = nullptr;
        IMMDevice* dev = nullptr;
        bool ok = false;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) && en) {
            if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev) {
                // PATH A: Native Windows Dolby Atmos / Spatial Sound (7.1.4 bed + up to 24 live 3D objects!)
                if (bk->req_mode == SpatialAudioMode::Spherical) {
                    ok = run_win_atmos_loop(this, dev, bk->quit, backend_label_, sizeof(backend_label_), atmos_active_, active_channels_);
                }
                // PATH B: Universal Hi-Fi WASAPI 48 kHz 32-bit Float (Auto-detects 7.1 / 5.1 AVR or 2.0 Open-HRTF!)
                if (!ok && !bk->quit.load(std::memory_order_relaxed)) {
                    ok = run_win_wasapi_loop(this, dev, bk->req_mode, bk->quit, backend_label_, sizeof(backend_label_), active_channels_);
                }
                dev->Release();
            }
            en->Release();
        }
        // PATH C: WinMM safety fallback!
        if (!ok && !bk->quit.load(std::memory_order_relaxed)) {
            run_win_waveout_fallback(this, bk->req_mode, bk->quit, backend_label_, sizeof(backend_label_), active_channels_);
        }
        if (SUCCEEDED(co_hr)) CoUninitialize();
    });
    backend_ = bk;
    running_.store(true);
    return true;

#elif defined(__ANDROID__)
    auto* bk = new AndroidAAudioBackend{};
    bk->engine   = this;
    bk->mode     = mode;
    bk->channels = (mode == SpatialAudioMode::Mono) ? 1u : 2u;
    bk->so       = dlopen("libaaudio.so", RTLD_NOW | RTLD_LOCAL);
    if (bk->so) {
        auto fn_create = reinterpret_cast<AAudioCreateBldFn>(dlsym(bk->so, "AAudio_createStreamBuilder"));
        auto fn_dir    = reinterpret_cast<AAudioSetIntFn>(dlsym(bk->so, "AAudioStreamBuilder_setDirection"));
        auto fn_rate   = reinterpret_cast<AAudioSetIntFn>(dlsym(bk->so, "AAudioStreamBuilder_setSampleRate"));
        auto fn_ch     = reinterpret_cast<AAudioSetIntFn>(dlsym(bk->so, "AAudioStreamBuilder_setChannelCount"));
        auto fn_fmt    = reinterpret_cast<AAudioSetIntFn>(dlsym(bk->so, "AAudioStreamBuilder_setFormat"));
        auto fn_perf   = reinterpret_cast<AAudioSetIntFn>(dlsym(bk->so, "AAudioStreamBuilder_setPerformanceMode"));
        auto fn_cb     = reinterpret_cast<AAudioSetCbFn>(dlsym(bk->so, "AAudioStreamBuilder_setDataCallback"));
        auto fn_open   = reinterpret_cast<AAudioOpenFn>(dlsym(bk->so, "AAudioStreamBuilder_openStream"));
        auto fn_del    = reinterpret_cast<AAudioDelBldFn>(dlsym(bk->so, "AAudioStreamBuilder_delete"));
        auto fn_start  = reinterpret_cast<AAudioStreamFn>(dlsym(bk->so, "AAudioStream_requestStart"));
        bk->fn_stop    = reinterpret_cast<AAudioStreamFn>(dlsym(bk->so, "AAudioStream_requestStop"));
        bk->fn_close   = reinterpret_cast<AAudioStreamFn>(dlsym(bk->so, "AAudioStream_close"));
        AAudioStreamBuilder* bld = nullptr;
        if (fn_create && fn_open && fn_del && fn_start && fn_create(&bld) == 0 && bld) {
            if (fn_dir)  fn_dir(bld, 0);                                       // OUTPUT
            if (fn_rate) fn_rate(bld, static_cast<int32_t>(kSampleRate)); // 48000 Hz
            if (fn_ch)   fn_ch(bld, static_cast<int32_t>(bk->channels));
            if (fn_fmt)  fn_fmt(bld, 2);                                       // PCM_FLOAT
            if (fn_perf) fn_perf(bld, 12);                                     // LOW_LATENCY
            if (fn_cb)   fn_cb(bld, &android_aaudio_cb, bk);
            if (fn_open(bld, &bk->stream) == 0 && bk->stream) {
                fn_start(bk->stream);
                fn_del(bld);
                backend_ = bk;
                active_channels_.store(bk->channels, std::memory_order_relaxed);
                std::snprintf(backend_label_, sizeof(backend_label_), "AAUDIO %uCH 32F", bk->channels);
                running_.store(true);
                return true;
            }
            fn_del(bld);
        }
        dlclose(bk->so);
    }
    delete bk;
    active_channels_.store(2u, std::memory_order_relaxed);
    std::snprintf(backend_label_, sizeof(backend_label_), "ANDROID SILENT");
    running_.store(true);
    return true;

#elif defined(__linux__)
    void* so = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (so) {
        using OpenFn    = int (*)(void**, const char*, int, int);
        using ParamsFn  = int (*)(void*, int, int, unsigned int, unsigned int, int, unsigned int);
        using WriteiFn  = long (*)(void*, const void*, unsigned long);
        using RecoverFn = int (*)(void*, int, int);
        using CloseFn   = int (*)(void*);
        auto fn_open    = reinterpret_cast<OpenFn>(dlsym(so, "snd_pcm_open"));
        auto fn_params  = reinterpret_cast<ParamsFn>(dlsym(so, "snd_pcm_set_params"));
        auto fn_writei  = reinterpret_cast<WriteiFn>(dlsym(so, "snd_pcm_writei"));
        auto fn_recover = reinterpret_cast<RecoverFn>(dlsym(so, "snd_pcm_recover"));
        auto fn_close   = reinterpret_cast<CloseFn>(dlsym(so, "snd_pcm_close"));
        void* pcm = nullptr;
        u32 ch = (mode == SpatialAudioMode::Mono) ? 1u : 2u;
        if (fn_open && fn_params && fn_writei && fn_close && fn_open(&pcm, "default", 0, 0) >= 0 && pcm) {
            if (fn_params(pcm, 14, 3, ch, kSampleRate, 1, 40000u) >= 0) {
                auto* bk = new LinuxAlsaBackend{};
                bk->so         = so;
                bk->pcm        = pcm;
                bk->fn_close   = fn_close;
                bk->fn_writei  = fn_writei;
                bk->fn_recover = fn_recover;
                bk->engine     = this;
                bk->channels   = ch;
                bk->mode       = mode;
                bk->thr        = std::thread(linux_alsa_thread_main, bk);
                backend_       = bk;
                active_channels_.store(ch, std::memory_order_relaxed);
                std::snprintf(backend_label_, sizeof(backend_label_),
                              mode == SpatialAudioMode::HrtfHeadphones ? "ALSA HRTF 32F" : "ALSA %uCH 32F", ch);
                running_.store(true);
                return true;
            }
            fn_close(pcm);
        }
        dlclose(so);
    }
    active_channels_.store(mode == SpatialAudioMode::Mono ? 1u : (mode == SpatialAudioMode::Spherical ? 12u : 2u), std::memory_order_relaxed);
    std::snprintf(backend_label_, sizeof(backend_label_), "HEADLESS 48K 32F");
    running_.store(true);
    return true;

#else
    active_channels_.store(mode == SpatialAudioMode::Mono ? 1u : (mode == SpatialAudioMode::Spherical ? 12u : 2u), std::memory_order_relaxed);
    std::snprintf(backend_label_, sizeof(backend_label_), "HEADLESS 48K 32F");
    running_.store(true);
    return true;
#endif
}

void SoundEngine::stop() {
    if (!running_.exchange(false)) return;
#if defined(__APPLE__)
    if (auto* bk = static_cast<MacAudioUnitBackend*>(backend_)) {
        if (bk->au) {
            AudioOutputUnitStop(bk->au);
            AudioUnitUninitialize(bk->au);
            AudioComponentInstanceDispose(bk->au);
        }
        delete bk;
        backend_ = nullptr;
    }
#elif defined(_WIN32)
    if (auto* bk = static_cast<WinSpatialBackend*>(backend_)) {
        bk->quit.store(true, std::memory_order_relaxed);
        if (bk->thr.joinable()) bk->thr.join();
        delete bk;
        backend_ = nullptr;
    }
#elif defined(__ANDROID__)
    if (auto* bk = static_cast<AndroidAAudioBackend*>(backend_)) {
        if (bk->stream) {
            if (bk->fn_stop)  bk->fn_stop(bk->stream);
            if (bk->fn_close) bk->fn_close(bk->stream);
        }
        if (bk->so) dlclose(bk->so);
        delete bk;
        backend_ = nullptr;
    }
#elif defined(__linux__)
    if (auto* bk = static_cast<LinuxAlsaBackend*>(backend_)) {
        bk->quit.store(true, std::memory_order_relaxed);
        if (bk->thr.joinable()) bk->thr.join();
        if (bk->pcm && bk->fn_close) bk->fn_close(bk->pcm);
        if (bk->so) dlclose(bk->so);
        delete bk;
        backend_ = nullptr;
    }
#endif
}

void SoundEngine::reconfigure_mode(SpatialAudioMode mode) {
    if (running_.load()) {
        stop();
        start(mode);
    } else {
        set_spatial_mode(mode);
    }
}

}  // namespace cd
