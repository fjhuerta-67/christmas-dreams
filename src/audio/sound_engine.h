#pragma once

#include <atomic>
#include <cstddef>
#include "core/config.h"
#include "core/math.h"
#include "core/types.h"

namespace cd {

// 14 Procedural Soundtracks: 1 Signature Orchestral Song per Campaign Level (L1..L10) + Briefing/Ending/Disco!
enum class MusicTrack : u8 {
    Silent                   = 0,
    Level1_JingleBells       = 1,   // L1: Bright Holiday Brass, Celesta & Sleigh Bells (Jingle Bells, PD)
    Level2_DeckTheHalls      = 2,   // L2: Festive Baroque Strings & Glockenspiel (Deck the Halls, PD)
    Level3_SilentNight6DoF   = 3,   // L3: Soaring Moonlit Choir Pad, Harp & Sub-Bass (Silent Night, PD)
    Level4_SugarPlumFairy    = 4,   // L4: Crystalline FM Celesta & Pizzicato (Tchaikovsky 1892, PD)
    Level5_CarolOfTheBells   = 5,   // L5: Driving 4-Note Bell & String Ostinato (Shchedryk 1914, PD)
    Level6_ClockworkMadness  = 6,   // L6: Special Hypnotic Clockwork Toy-Ride Carousel Madness (Original Homage!)
    Level7_GodRestYeMerry    = 7,   // L7: Heroic Minor Orchestral Brass & LFE Timpani (Traditional, PD)
    Level8_AngelsGloria6DoF  = 8,   // L8: High-Altitude Cosmic Brass & Shimmering Arps (Gloria, PD)
    Level9_WeWishYouMerry    = 9,   // L9: Energetic Festive Brass Waltz & Sub-Bass (Traditional, PD)
    Level10_JoyToTheWorld    = 10,  // L10: Triumphant Santa Final Boss Fanfare & Timpani (Handel, PD)
    Briefing8Bit             = 11,  // Pre-Level Gingerbread Briefing (8-Bit C64/NES Chiptune!)
    Ending8Bit               = 12,  // 5-Scene Cartoon Ending Finale (8-Bit C64/NES Chiptune!)
    Disco8Bit                = 13,  // 124 BPM Funky Hi-Fi Christmas Disco (Elf DJ Booth & Ultra-Secret Pac-Man!)
    PinataDaleDale           = 14,  // Traditional Mexican Posada Song: "Dale, Dale, Dale!" (Mariachi Brass & Fiesta!)
};

enum class AcousticBiome : u8 {
    SnowPlaza        = 0,  // Soft high-damped snow absorption
    GingerbreadHall  = 1,  // Warm cozy woody early reflections
    MoonlitIceCavern = 2,  // Crisp bright crystalline 6DoF echoes!
    PsychedelicDisco = 3,  // Lush shimmering wide hall
};

enum class SfxKind : u8 {
    // Auto-Harmonizing Friendship Arsenal (locked to live level chord progression!)
    WeaponFlute = 0,
    WeaponCandy,
    WeaponPartyPopper,
    WeaponConfettiGrenadeLaunch,
    WeaponConfettiGrenadeBounce,
    WeaponConfettiGrenadeBoom,
    WeaponWhippedCreamBfg,

    // 3-Band Formant Gibberish Voices, Giggly Elves, Cast Timbres & Rare "F—(BLEEEP!)"
    VoiceElfGiggle,
    VoicePolarBearGrumble,
    VoiceSantaHoHoHo,
    VoiceBirdSwoop,
    VoicePterodactylWing,
    VoiceGibberishChatter,
    VoiceAllyCheer,
    VoiceBleep,

    // Iconic Cartoon, Pac-Man & World Action SFX
    BubblePop,
    CookieCrunch,
    CartoonBurp,
    OvenDing,
    PickupChime,
    KeyFanfare,
    DoorSlide,
    SecretFlourish,
    PacCandyWaka,
    PacPowerSurge,
    TickleGiggle,
    TreatJarShimmer,
    PlayerNibble,
    ArmorRicochet,   // Crisp metallic *TINK-BOING!* when shooting an immune enemy with wrong weapon!
    BlizzardWind,    // Swirling howling polar blizzard wind across Atmos surround & ceiling channels!
    // M8 Physical Procedural Foley, Toys & Atmos Ceiling Flyovers!
    FootstepSnow,    // Crisp granular fresh-powder snow crunch synced to walk bob
    FootstepWood,    // Warm hollow gingerbread-house / wooden stairs footstep
    IceSkateGlide,   // High-Q metallic ice-skate blade glide scrape on frozen rinks
    JumpPadBoing,    // Elastic FM spring *BOING-WHOOSH!* + LFE launch punch
    WallCrumble,     // 44 Hz LFE rubble boom + cascading cookie-brick clatter
    HitMarkerTick,   // Crisp tactical crosshair hit *TCIK!* + escalating pentatonic streak chime
    SleighFlyover,   // Sparkling metallic sleigh-bells sweeping across Atmos ceiling height speakers!
    // M9 Tactile Combat & Celebration Cues!
    WeaponEmptyClick,// Crisp mechanical toy-trigger *TCIK-CLACK!* when pulling trigger on empty ammo
    HarpGlissando,   // Sparkling 8-note ascending magical Christmas harp glissando (doors & secret vaults!)
    // M10 Mexican Posada Pinata Party SFX!
    PinataWhack,     // Festive wooden stick *THWACK!* + papery papier-mache rattle + candy shake inside!
    PinataBurst,     // Giant clay-pot/papier-mache *CRACK-BOOM!* + joyous cascading candy & confetti shower!
};

struct SoundEvent {
    SfxKind kind      = SfxKind::BubblePop;
    u8      extra     = 0;       // e.g., BleepStyle or chord voice offset
    u8      is_2d     = 0;       // 1 = listener-centered 2D / stereo bed
    u8      pad       = 0;
    Vec3    pos       = {};      // World-space emitter position (meters)
    Vec3    vel       = {};      // World-space emitter velocity (m/s) for true 3D Doppler!
    f32     gain      = 1.0f;
    f32     pitch     = 1.0f;
    f32     occlusion = 0.0f;    // [0..1] SDF/ray acoustic wall occlusion -> smooth LP filter!
};

struct ListenerPose {
    Vec3          pos   = {};
    Vec3          vel   = {};
    Quat          rot   = Quat::identity();  // Full 6DoF listener orientation!
    AcousticBiome biome = AcousticBiome::SnowPlaza;
};

// Real-time lock-free Home-Theater Atmos Tension, Low-Vitality Heartbeat & Visual-Matched FX Telemetry!
struct AudioAtmosphere {
    f32  tension      = 0.0f;  // [0..1] Lurking around-the-bend & ambush danger -> 40 Hz LFE swell + dynamic tempo/bass!
    f32  boss         = 0.0f;  // [0..1] Boss encounter intensity (Pterodactyl / Santa Phases 1-3) -> bass/timpani drive!
    f32  low_vitality = 0.0f;  // [0..1] Low Crumb Energy (< 50% -> 1.0 critical) -> 40 Hz-60 Hz LUB-DUB LFE heartbeat!
    f32  fx_halluc    = 0.0f;  // [0..1] Hallucination Mode -> dual 360-deg circling Doppler swooshes across 7.1.4!
    f32  fx_crt_rgb   = 0.0f;  // [0..1] Classic CRT TV / RGB Low-Vitality -> warm Voss pink noise + 60 Hz hum + static!
    f32  fx_noir      = 0.0f;  // [0..1] 1940s Holiday Noir B&W -> 24fps 35mm film projector flutter + celluloid pink hiss!
    f32  fx_8bit      = 0.0f;  // [0..1] 8-Bit C64/NES Mode -> crisp subtle SID sample-hold grit & sparkle!
    f32  fx_snow      = 0.0f;  // [0..1] Blizzard Whiteout -> continuous swirling overhead polar wind bed!
    f32  fx_2d        = 0.0f;  // [0..1] Flat 2D Comic Mode -> subtle crisp halftone paper rustle!
    Vec3 threat_pos    = {};    // World-space nearest hidden/ambushing threat or boss -> spherical directional foreboding drone!
    bool has_threat    = false;
    bool menu_muffle    = false; // Smooth warm low-pass sweep over music when Config Menu / pause is open!
    bool ambient_active = false; // Enables subtle Indoor Fireplace / Outdoor Arctic Breeze / 6DoF Crystal Cave beds!
    f32  indoor_factor  = 0.0f;  // [0..1] Real-time ray-probed indoor enclosure -> muffles outside wind & warms room acoustics!
};

// M3 48 kHz / 32-bit Float Spherical 3D Audio Engine:
// - Windows: Native Dolby Atmos (ISpatialAudioClient 7.1.4 bed + up to 24 live 3D Audio Objects!)
//            -> automatic WASAPI 48 kHz 32f Multi-Channel (7.1/5.1/2.0) -> WinMM safety fallback.
// - macOS:   Native CoreAudio AudioUnit 48 kHz 32-bit Float (7.1/5.1 HDMI AVR or 2.0 Open-HRTF!).
// - Linux:   Headless deterministic 32-bit float / 16-bit PCM renderer for CI & DSP verification.
class SoundEngine {
public:
    static constexpr u32 kSampleRate      = 48000;
    static constexpr u32 kMaxVoices       = 48;
    static constexpr u32 kMaxAtmosObjects = 24;
    static constexpr u32 kQueueCapacity   = 256;  // Power-of-two lock-free SPSC ring buffer!

    SoundEngine();
    ~SoundEngine();

    bool start(SpatialAudioMode mode);
    void stop();
    void reconfigure_mode(SpatialAudioMode mode);

    const char*      output_mode_label() const;
    bool             is_atmos_active() const { return atmos_active_.load(std::memory_order_relaxed); }
    u32              output_channel_count() const { return active_channels_.load(std::memory_order_relaxed); }
    SpatialAudioMode spatial_mode() const { return static_cast<SpatialAudioMode>(spatial_mode_.load(std::memory_order_relaxed)); }

    // Lock-free calls from the 60 Hz sim/main thread (zero malloc, zero mutex!):
    void set_track(MusicTrack track);
    void set_track_for_level(u32 level_1_to_11);
    void set_volumes(f32 master, f32 music, f32 sfx);
    void set_spatial_mode(SpatialAudioMode mode);
    void set_listener(const ListenerPose& pose);
    void set_atmosphere(const AudioAtmosphere& atmo);
    bool push_event(const SoundEvent& ev);

    // Convenience helpers
    void play_2d(SfxKind kind, f32 gain = 1.0f, f32 pitch = 1.0f, u8 extra = 0);
    void play_3d(SfxKind kind, const Vec3& pos, const Vec3& vel = {}, f32 gain = 1.0f, f32 pitch = 1.0f, f32 occlusion = 0.0f, u8 extra = 0);

    // Pure portable 48 kHz / 32-bit Float rendering entrypoints (OS audio callbacks + headless tests!):
    // num_channels: 1=Mono, 2=Stereo/Open-HRTF, 6=5.1, 8=7.1, 12=7.1.4 Atmos Bed!
    void render_interleaved_f32(f32* out_interleaved, u32 frame_count, u32 num_channels, SpatialAudioMode mode);
    void render_stereo_i16(i16* out_interleaved, u32 frame_count, SpatialAudioMode mode = SpatialAudioMode::HrtfHeadphones);

    // Native Dolby Atmos Object-First Renderer:
    // Fills 12 planar 7.1.4 static bed channels (FL,FR,FC,LFE,BL,BR,SL,SR,TFL,TFR,TBL,TBR)
    // AND up to max_objects discrete 3D mono objects with listener-relative (x,y,z) positions!
    struct AtmosObjectOut {
        f32  x, y, z;       // Listener-relative position in meters (+X right, +Y up, -Z forward!)
        f32  gain;
        bool active;
    };
    u32 render_atmos_planar(
        f32* bed_12[12],
        f32* obj_bufs,          // Flat [max_objects * frame_count] mono float buffers
        AtmosObjectOut* obj_meta,
        u32 max_objects,
        u32 frame_count);

    // Exposed live musical harmony, adaptive tempo & real-time audio-reactive shader telemetry!
    u8  current_chord_midi(u32 idx_0_to_2) const { return cur_chord_[idx_0_to_2 % 3u]; }
    f64 music_position_samples() const { return music_pos_; }
    f32 active_tempo_scale() const { return 1.0f + tension_env_ * 0.14f + boss_env_ * 0.12f; }
    f32 live_beat_energy() const { return beat_energy_.load(std::memory_order_relaxed); }
    f32 live_treble_energy() const { return treble_energy_.load(std::memory_order_relaxed); }

private:
    struct Voice {
        bool    active      = false;
        bool    is_2d       = false;
        SfxKind kind        = SfxKind::BubblePop;
        u8      extra       = 0;
        Vec3    pos         = {};
        Vec3    vel         = {};
        f32     gain        = 1.0f;
        f32     pitch       = 1.0f;
        f32     occlusion   = 0.0f;
        f32     age         = 0.0f;
        f32     dur         = 0.25f;
        f32     phase0      = 0.0f;
        f32     phase1      = 0.0f;
        f32     phase2      = 0.0f;
        f32     f0          = 440.0f;
        f32     f1          = 880.0f;
        f32     f2          = 1320.0f;
        f32     lp_state    = 0.0f;   // Occlusion + air absorption filter
        f32     bp1_y1      = 0.0f, bp1_y2 = 0.0f;  // Formant resonator 1
        f32     bp2_y1      = 0.0f, bp2_y2 = 0.0f;  // Formant resonator 2
        f32     hrtf_l_lp   = 0.0f;   // Head-shadow + pinna state L
        f32     hrtf_r_lp   = 0.0f;   // Head-shadow + pinna state R
        f32     pinna_z1    = 0.0f, pinna_z2 = 0.0f;
        f32     itd_ring[64]{};       // Fractional Woodworth ITD ear delay ring
        u8      itd_wr      = 0;
        u32     rng         = 1u;
    };

    // 4-Channel Prime-Length Householder FDN Arctic Reverb!
    static constexpr u32 kFdn0 = 1327;
    static constexpr u32 kFdn1 = 1741;
    static constexpr u32 kFdn2 = 2237;
    static constexpr u32 kFdn3 = 2791;

    struct MasterEq {
        f32 low_z[12]{};   // Warm 75 Hz bass low-shelf per channel
        f32 high_z[12]{};  // Silky 9.5 kHz air high-shelf per channel
        f32 lfe_lp1 = 0.0f;
        f32 lfe_lp2 = 0.0f;
        f32 lim_env = 1.0f;
    };

    void drain_events();
    void spawn_voice(const SoundEvent& ev);
    void step_music_sample(f32& out_l, f32& out_r, f32& out_sub, f32& out_rear_l, f32& out_rear_r, f32& out_top, f32 music_vol);
    void step_atmosphere_714(const AudioAtmosphere& atmo, AcousticBiome biome, const f32 threat_vbap[12], bool has_threat_pan, f32 threat_atten, f32 master_v, f32 ch[12]);
    f32  step_voice_mono(Voice& v, f32 doppler_ratio, f32 dist_m, f32& out_sub_send);
    void step_fdn_reverb(f32 in_l, f32 in_r, AcousticBiome biome, f32 out_4[4]);
    void apply_master_eq_limiter(f32 ch_12[12], u32 active_mask_count);

    // Lock-free SPSC Event Queue
    SoundEvent       queue_[kQueueCapacity]{};
    std::atomic<u32> q_write_{0};
    std::atomic<u32> q_read_{0};

    // Lock-free Double-Buffered Listener & Atmos Atmosphere Snapshots (seq-lock free atomic index flip!)
    ListenerPose     listener_slots_[2]{};
    std::atomic<u32> listener_idx_{0};
    AudioAtmosphere  atmo_slots_[2]{};
    std::atomic<u32> atmo_idx_{0};

    std::atomic<u8>   track_{0};
    std::atomic<u8>   spatial_mode_{static_cast<u8>(SpatialAudioMode::Spherical)};
    std::atomic<u32>  vol_master_q16_{55705};  // 0.85
    std::atomic<u32>  vol_music_q16_{45875};   // 0.70
    std::atomic<u32>  vol_sfx_q16_{58982};     // 0.90
    std::atomic<bool> running_{false};
    std::atomic<bool> atmos_active_{false};
    std::atomic<u32>  active_channels_{2};
    std::atomic<f32>  beat_energy_{0.0f};
    std::atomic<f32>  treble_energy_{0.0f};
    char              backend_label_[40] = "HEADLESS 48K 32F";

    // Audio-thread synth state (single-writer!)
    u8    cur_track_     = 0;
    f64   music_pos_     = 0.0;
    u8    cur_chord_[3]  = {60, 64, 67};
    f32   lead_ph_       = 0.0f;
    f32   lead2_ph_      = 0.0f;
    f32   lead_hz_cur_   = 0.0f;  // M9 Amiga-style smooth portamento frequency glide!
    f32   arp_ph_        = 0.0f;
    f32   arp_mod_ph_    = 0.0f;
    f32   bass_ph_       = 0.0f;
    f32   sub_ph_        = 0.0f;
    f32   pad_ph_[3]{};
    f32   bell_lp_       = 0.0f;
    u32   music_rng_     = 0x12252026u;
    u32   voice_rng_     = 0xC00C1E26u;

    // Adaptive 40 Hz-60 Hz Tension, Low-Vitality Heartbeat & Visual-Matched Spherical FX DSP State!
    f32   tension_env_    = 0.0f;
    f32   boss_env_       = 0.0f;
    f32   vit_env_        = 0.0f;
    f32   halluc_env_     = 0.0f;
    f32   crt_env_        = 0.0f;
    f32   noir_env_       = 0.0f;
    f32   bit8_env_       = 0.0f;
    f32   snow_env_       = 0.0f;
    f32   comic_env_      = 0.0f;
    f32   sub40_ph_       = 0.0f;
    f32   tension_lfo_ph_ = 0.0f;
    f32   hb_cycle_ph_    = 0.0f;
    f32   hb_osc_ph_      = 0.0f;
    f32   drone_ph1_      = 0.0f;
    f32   drone_ph2_      = 0.0f;
    f32   swoosh_az1_     = 0.0f;
    f32   swoosh_az2_     = 2.1f;
    f32   swoosh_sh_ph_   = 0.0f;
    f32   hum60_ph_       = 0.0f;
    f32   noir_proj_ph_   = 0.0f;
    f32   snow_az_        = 0.0f;
    f32   pink_b0_        = 0.0f;
    f32   pink_b1_        = 0.0f;
    f32   pink_b2_        = 0.0f;
    f32   sw1_y1_ = 0.0f, sw1_y2_ = 0.0f;
    f32   sw2_y1_ = 0.0f, sw2_y2_ = 0.0f;
    f32   wnd_y1_ = 0.0f, wnd_y2_ = 0.0f;
    f32   crt_hp_lp_      = 0.0f;
    f32   bit8_hold_l_    = 0.0f;
    f32   bit8_hold_r_    = 0.0f;
    u32   bit8_ctr_       = 0u;
    f32   duck_env_       = 1.0f;   // Pro studio sidechain ducking envelope (explosions / BFG / bosses)
    f32   muffle_env_     = 0.0f;   // Smooth menu / critical low-vitality warm low-pass sweep
    f32   indoor_env_     = 0.0f;   // Smooth indoor shelter wind attenuation
    f32   music_lp_l_     = 0.0f;
    f32   music_lp_r_     = 0.0f;
    f32   beat_env_       = 0.0f;
    f32   treble_env_     = 0.0f;
    f32   ambient_env_    = 0.0f;  // M9 Smooth crossfade for Cozy Fireplace / Arctic Breeze / 6DoF Crystal Cavern!
    f32   hearth_lp_      = 0.0f;
    f32   breeze_lp_      = 0.0f;
    f32   cavern_ph_      = 0.0f;
    f32   sub_harm_ph_    = 0.0f;  // M9 Home Theater 52 Hz LFE sub-harmonic octave punch!
    f32   sub_harm_env_   = 0.0f;
    u32   meter_ctr_      = 0u;
    u32   atmo_rng_       = 0x40602026u;

    Voice voices_[kMaxVoices]{};

    // Arctic FDN Reverb state
    f32   fdn_buf0_[kFdn0]{};
    f32   fdn_buf1_[kFdn1]{};
    f32   fdn_buf2_[kFdn2]{};
    f32   fdn_buf3_[kFdn3]{};
    u32   fdn_idx_[4]{};
    f32   fdn_lp_[4]{};

    MasterEq eq_{};
    void*    backend_ = nullptr;
};

}  // namespace cd
