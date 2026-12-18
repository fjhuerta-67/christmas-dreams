#pragma once

#include <atomic>
#include <cstddef>
#include "core/config.h"
#include "core/types.h"

namespace cd {

enum class ChiptuneTrack : u8 {
    Silent    = 0,  // Live gameplay (still plays crisp Bubble-Blower *bloop-POP!* SFX!)
    Briefing  = 1,  // "Deck the Halls" 8-bit C64/NES Christmas Chiptune (Pre-Level Briefing!)
    Ending    = 2,  // "Jingle Bells" 8-bit Triumph Finale Chiptune (Cartoon Ending!)
    Disco8Bit = 3,  // 124 BPM Funky 8-Bit Christmas Disco (Elf DJ Disco Ball!)
};

// Zero-dependency 48 kHz Procedural 8-Bit Chiptune + Bubble-Pop Synth!
// Compiles cleanly on macOS (AudioToolbox AudioQueue), Windows (WinMM waveOut), and headless Linux tests.
class ChiptuneAudio {
public:
    static constexpr u32 kSampleRate = 48000;

    ChiptuneAudio() = default;
    ~ChiptuneAudio();

    bool start();
    void stop();

    void set_track(ChiptuneTrack track);
    void set_volumes(f32 master, f32 music, f32 sfx);
    void trigger_bubble_pop();  // Lock-free: queues a crisp soft soap-bubble *bloop-POP!* chirp!
    void trigger_crunch();      // Lock-free: crispy gingerbread cookie *CRUNCH!* SFX
    void trigger_burp();        // Lock-free: hilarious cartoon *BUUUURP!* SFX after eating Ginger!
    void trigger_oven_ding();   // Lock-free: warm golden bakery oven *DING!* on fresh-baked respawn!

    // Pure portable stereo 16-bit PCM synthesis (used by OS audio callbacks AND headless unit tests!).
    void render_stereo_i16(i16* out_interleaved, std::size_t frame_count);

private:
    struct BubbleVoice {
        bool active    = false;
        f32  phase     = 0.0f;
        f32  time_sec  = 0.0f;
        f32  dur_sec   = 0.028f;
        f32  f_start   = 440.0f;
        f32  f_end     = 1760.0f;
        f32  pan       = 0.0f;
    };

    std::atomic<u8>  track_{0};
    std::atomic<u32> pop_requests_{0};
    std::atomic<u32> crunch_requests_{0};
    std::atomic<u32> burp_requests_{0};
    std::atomic<u32> ding_requests_{0};
    std::atomic<u32> vol_music_q16_{39321};  // ~0.60
    std::atomic<u32> vol_sfx_q16_{49152};    // ~0.75
    std::atomic<bool> running_{false};

    // Audio-thread synth state (single writer in render_stereo_i16)
    u8          cur_track_     = 0;
    u64         sample_cursor_ = 0;
    f32         lead_phase_    = 0.0f;
    f32         arp_phase_     = 0.0f;
    f32         bass_phase_    = 0.0f;
    u32         lfsr_          = 0x7FFFu;
    u32         pop_rng_       = 0x12252026u;
    BubbleVoice pops_[6]{};
    f32         crunch_t_      = -1.0f;
    f32         burp_t_        = -1.0f;
    f32         burp_phase_    = 0.0f;
    f32         burp_formant_  = 0.0f;
    f32         ding_t_        = -1.0f;

    void* backend_ = nullptr;
};

}  // namespace cd
