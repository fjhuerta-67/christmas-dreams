#include "audio/chiptune.h"

#include <cmath>
#include <cstring>
#include "core/math.h"

#if defined(__APPLE__)
#include <AudioToolbox/AudioQueue.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <thread>
#endif

namespace cd {

namespace {

inline f32 midi_to_hz(u8 midi) {
    return 440.0f * std::pow(2.0f, (static_cast<f32>(midi) - 69.0f) / 12.0f);
}

// Track 1: "Deck the Halls" (Traditional, Public Domain) — 64 eighth-note steps in C Major!
// Encoding: 0 = rest, 1 = sustain previous note, >= 24 = MIDI pitch.
static const u8 kDeckLead[64] = {
    79, 1, 1, 77, 76, 1, 74, 1,  72, 1, 74, 1, 76, 1, 72, 1,
    74, 76, 77, 74, 76, 1, 1, 74, 72, 1, 71, 1, 72, 1, 0, 0,
    74, 1, 1, 76, 77, 1, 74, 1,  76, 1, 1, 77, 79, 1, 74, 1,
    76, 77, 79, 76, 81, 1, 79, 77, 76, 1, 74, 1, 72, 1, 0, 0,
};
static const u8 kDeckBass[64] = {
    48, 0, 55, 0, 48, 0, 55, 0,  48, 0, 55, 0, 48, 0, 55, 0,
    50, 0, 55, 0, 48, 0, 55, 0,  43, 0, 47, 0, 48, 0, 55, 0,
    43, 0, 50, 0, 43, 0, 50, 0,  48, 0, 55, 0, 43, 0, 50, 0,
    48, 0, 55, 0, 45, 0, 53, 0,  43, 0, 50, 0, 48, 0, 55, 0,
};
// Chord root per 8 steps (for sparkling C64 3-note arpeggio!)
static const u8 kDeckChord[8][3] = {
    {60, 64, 67}, {60, 64, 67}, {62, 65, 69}, {60, 64, 67},
    {55, 59, 62}, {60, 64, 67}, {60, 64, 67}, {55, 59, 62},
};

// Track 2: "Jingle Bells" Chorus (James Lord Pierpont, 1857, Public Domain) — 64 eighth-note steps in C Major!
static const u8 kJingleLead[64] = {
    76, 1, 76, 1, 76, 1, 1, 0,   76, 1, 76, 1, 76, 1, 1, 0,
    76, 1, 79, 1, 72, 1, 1, 74,  76, 1, 1, 1, 1, 1, 0, 0,
    77, 1, 77, 1, 77, 1, 1, 77,  77, 1, 76, 1, 76, 1, 76, 76,
    79, 1, 79, 1, 77, 1, 74, 1,  72, 1, 1, 1, 1, 1, 0, 0,
};
static const u8 kJingleBass[64] = {
    48, 0, 55, 0, 48, 0, 55, 0,  48, 0, 55, 0, 48, 0, 55, 0,
    48, 0, 55, 0, 48, 0, 52, 0,  48, 0, 55, 0, 52, 0, 55, 0,
    41, 0, 48, 0, 41, 0, 48, 0,  48, 0, 55, 0, 48, 0, 52, 0,
    43, 0, 50, 0, 43, 0, 47, 0,  48, 0, 55, 0, 48, 0, 55, 0,
};
static const u8 kJingleChord[8][3] = {
    {60, 64, 67}, {60, 64, 67}, {60, 64, 67}, {60, 64, 67},
    {65, 69, 72}, {60, 64, 67}, {55, 59, 62}, {60, 64, 67},
};

// Track 3: 124 BPM Funky 8-Bit Elf DJ Christmas Disco Groove (32 sixteenth-note steps!)
static const u8 kDiscoLead[32] = {
    72, 0, 75, 0, 79, 1, 0, 77,  75, 0, 72, 0, 70, 1, 0, 0,
    72, 0, 75, 0, 82, 1, 79, 0,  77, 0, 75, 0, 74, 1, 70, 0,
};
static const u8 kDiscoBass[32] = {
    36, 48, 36, 48, 36, 48, 39, 51,  41, 53, 41, 53, 43, 55, 43, 55,
    36, 48, 36, 48, 39, 51, 39, 51,  41, 53, 41, 53, 43, 55, 46, 58,
};
static const u8 kDiscoChord[4][3] = {
    {60, 63, 67}, {65, 68, 72}, {60, 63, 67}, {67, 70, 74},
};

#if defined(__APPLE__)
struct MacAudioBackend {
    AudioQueueRef       queue = nullptr;
    AudioQueueBufferRef bufs[3]{};
};

void mac_audio_cb(void* user_data, AudioQueueRef aq, AudioQueueBufferRef buf) {
    auto* self = static_cast<ChiptuneAudio*>(user_data);
    constexpr u32 kFrames = 1024;
    auto* dst = static_cast<i16*>(buf->mAudioData);
    self->render_stereo_i16(dst, kFrames);
    buf->mAudioDataByteSize = kFrames * 2u * sizeof(i16);
    AudioQueueEnqueueBuffer(aq, buf, 0, nullptr);
}
#elif defined(_WIN32)
struct WinAudioBackend {
    HWAVEOUT    hwo = nullptr;
    HANDLE      ev  = nullptr;
    WAVEHDR     hdrs[3]{};
    i16         pcm[3][1024 * 2]{};
    std::thread thr;
    std::atomic<bool> quit{false};
};
#endif

}  // namespace

ChiptuneAudio::~ChiptuneAudio() {
    stop();
}

void ChiptuneAudio::set_track(ChiptuneTrack track) {
    track_.store(static_cast<u8>(track), std::memory_order_relaxed);
}

void ChiptuneAudio::set_volumes(f32 master, f32 music, f32 sfx) {
    f32 m = clamp_val(master * music, 0.0f, 1.0f);
    f32 s = clamp_val(master * sfx,   0.0f, 1.0f);
    vol_music_q16_.store(static_cast<u32>(m * 65535.0f), std::memory_order_relaxed);
    vol_sfx_q16_.store(static_cast<u32>(s * 65535.0f), std::memory_order_relaxed);
}

void ChiptuneAudio::trigger_bubble_pop() {
    pop_requests_.fetch_add(1u, std::memory_order_relaxed);
}

void ChiptuneAudio::trigger_crunch() {
    crunch_requests_.fetch_add(1u, std::memory_order_relaxed);
}

void ChiptuneAudio::trigger_burp() {
    burp_requests_.fetch_add(1u, std::memory_order_relaxed);
}

void ChiptuneAudio::trigger_oven_ding() {
    ding_requests_.fetch_add(1u, std::memory_order_relaxed);
}

void ChiptuneAudio::render_stereo_i16(i16* out_interleaved, std::size_t frame_count) {
    const u8 trk = track_.load(std::memory_order_relaxed);
    if (trk != cur_track_) {
        cur_track_     = trk;
        sample_cursor_ = 0;
    }

    // Drain any queued Bubble-Blower *bloop-POP!* requests into tiny pitch-varied voices!
    u32 new_pops = pop_requests_.exchange(0u, std::memory_order_relaxed);
    if (new_pops > 4u) new_pops = 4u;
    for (u32 p = 0; p < new_pops; ++p) {
        pop_rng_ = pop_rng_ * 1664525u + 1013904223u;
        f32 r0 = static_cast<f32>((pop_rng_ >> 8) & 0xFFu) / 255.0f;
        f32 r1 = static_cast<f32>((pop_rng_ >> 16) & 0xFFu) / 255.0f;
        for (auto& v : pops_) {
            if (!v.active) {
                v.active   = true;
                v.phase    = 0.0f;
                v.time_sec = 0.0f;
                v.dur_sec  = 0.026f + r0 * 0.012f;
                v.f_start  = 390.0f + r0 * 240.0f;
                v.f_end    = 1480.0f + r1 * 620.0f;
                v.pan      = (r1 - 0.5f) * 0.70f;
                break;
            }
        }
    }

    // Drain any queued Cookie *CRUNCH!*, Cartoon *BUUUURP!* & Bakery Oven *DING!* SFX!
    if (crunch_requests_.exchange(0u, std::memory_order_relaxed) > 0u) {
        crunch_t_ = 0.0f;
    }
    if (burp_requests_.exchange(0u, std::memory_order_relaxed) > 0u) {
        burp_t_       = 0.0f;
        burp_phase_   = 0.0f;
        burp_formant_ = 0.0f;
    }
    if (ding_requests_.exchange(0u, std::memory_order_relaxed) > 0u) {
        ding_t_ = 0.0f;
    }

    const f32 music_vol = static_cast<f32>(vol_music_q16_.load(std::memory_order_relaxed)) / 65535.0f;
    const f32 sfx_vol   = static_cast<f32>(vol_sfx_q16_.load(std::memory_order_relaxed)) / 65535.0f;
    const f32 inv_sr    = 1.0f / static_cast<f32>(kSampleRate);

    // Step duration in samples per track (snappy C64/NES tempo!)
    u32 step_samples = 10400;  // ~138 BPM 8th-note
    u32 num_steps    = 64;
    if (trk == static_cast<u8>(ChiptuneTrack::Ending)) {
        step_samples = 9800;   // ~147 BPM celebratory finale!
        num_steps    = 64;
    } else if (trk == static_cast<u8>(ChiptuneTrack::Disco8Bit)) {
        step_samples = 5806;   // 124 BPM 16th-note disco groove!
        num_steps    = 32;
    }

    for (std::size_t i = 0; i < frame_count; ++i) {
        f32 mix_l = 0.0f;
        f32 mix_r = 0.0f;

        if (trk != 0u && music_vol > 0.001f) {
            const u64 sc = sample_cursor_++;
            const u32 step = static_cast<u32>((sc / step_samples) % num_steps);
            const u32 pos_in_step = static_cast<u32>(sc % step_samples);
            const f32 step_frac = static_cast<f32>(pos_in_step) / static_cast<f32>(step_samples);

            // Resolve active lead note (walking backward past sustain=1 tokens!)
            const u8* lead_tbl = (trk == 1u) ? kDeckLead : (trk == 2u ? kJingleLead : kDiscoLead);
            const u8* bass_tbl = (trk == 1u) ? kDeckBass : (trk == 2u ? kJingleBass : kDiscoBass);
            u8 lead_note = lead_tbl[step];
            u32 hold_steps = 0;
            u32 back_s = step;
            while (lead_note == 1u && hold_steps < 8u) {
                back_s = (back_s + num_steps - 1u) % num_steps;
                lead_note = lead_tbl[back_s];
                ++hold_steps;
            }

            // 1. 25% Duty-Cycle C64/NES Pulse Lead!
            f32 ch_lead = 0.0f;
            if (lead_note >= 24u) {
                f32 note_age = (static_cast<f32>(hold_steps) + step_frac) * (static_cast<f32>(step_samples) * inv_sr);
                f32 vib = 1.0f + 0.0035f * std::sin(note_age * 36.0f);
                f32 hz  = midi_to_hz(lead_note) * vib;
                lead_phase_ += hz * inv_sr;
                if (lead_phase_ >= 1.0f) lead_phase_ -= 1.0f;
                f32 env = std::exp(-note_age * 2.4f) * (1.0f - std::exp(-note_age * 260.0f));
                ch_lead = (lead_phase_ < 0.25f ? 1.0f : -1.0f) * env * 0.22f;
            }

            // 2. Classic C64 15 Hz Chord Arpeggio Sparkle (12.5% narrow pulse)!
            const u8* chord = (trk == 1u) ? kDeckChord[(step / 8u) % 8u]
                            : (trk == 2u) ? kJingleChord[(step / 8u) % 8u]
                                          : kDiscoChord[(step / 8u) % 4u];
            u32 arp_idx = static_cast<u32>((sc / 3000u) % 3u);
            f32 arp_hz  = midi_to_hz(chord[arp_idx]);
            arp_phase_ += arp_hz * inv_sr;
            if (arp_phase_ >= 1.0f) arp_phase_ -= 1.0f;
            f32 arp_env = 0.35f + 0.65f * (1.0f - step_frac);
            f32 ch_arp  = (arp_phase_ < 0.14f ? 1.0f : -1.0f) * arp_env * 0.095f;

            // 3. Warm Bouncy NES Triangle Bass!
            u8 bass_note = bass_tbl[step];
            f32 ch_bass  = 0.0f;
            if (bass_note >= 24u) {
                f32 bhz = midi_to_hz(bass_note);
                bass_phase_ += bhz * inv_sr;
                if (bass_phase_ >= 1.0f) bass_phase_ -= 1.0f;
                f32 tri = 4.0f * std::fabs(bass_phase_ - 0.5f) - 1.0f;
                f32 benv = std::exp(-step_frac * 2.2f);
                ch_bass = tri * benv * 0.26f;
            }

            // 4. Crisp 8-Bit LFSR Sleigh-Bell / Disco Hi-Hat Shimmer!
            f32 ch_perc = 0.0f;
            bool bell_hit = (trk == 3u) ? ((step % 2u) == 1u) : ((step % 2u) == 0u);
            if (bell_hit && step_frac < 0.28f) {
                if ((sc & 3u) == 0u) {
                    u32 bit = ((lfsr_ >> 0u) ^ (lfsr_ >> 1u)) & 1u;
                    lfsr_ = (lfsr_ >> 1u) | (bit << 14u);
                }
                f32 n = (lfsr_ & 1u) ? 1.0f : -1.0f;
                f32 penv = std::exp(-step_frac * 18.0f);
                ch_perc = n * penv * 0.065f;
            }

            // Wide playful retro stereo placement (lead centered, arp & bells slightly widened!)
            mix_l += (ch_lead + ch_bass + ch_arp * 1.25f + ch_perc * 0.75f) * music_vol;
            mix_r += (ch_lead + ch_bass + ch_arp * 0.75f + ch_perc * 1.25f) * music_vol;
        }

        // 5. Crisp Subtle Soap-Bubble *bloop-POP!* Voices (runs in ALL modes including gameplay!)
        if (sfx_vol > 0.001f) {
            for (auto& v : pops_) {
                if (!v.active) continue;
                f32 u = v.time_sec / v.dur_sec;
                if (u >= 1.0f) {
                    v.active = false;
                    continue;
                }
                // Classic soap-bubble acoustic pitch sweep (exponential rise + gentle pop crest!)
                f32 hz = v.f_start + (v.f_end - v.f_start) * (u * u);
                v.phase += hz * inv_sr * 6.2831853f;
                f32 env = std::sin(u * 3.1415926f) * std::exp(-u * 1.4f);
                f32 s = std::sin(v.phase) * env * 0.20f * sfx_vol;
                mix_l += s * (1.0f - max_val(0.0f, v.pan));
                mix_r += s * (1.0f + min_val(0.0f, v.pan));
                v.time_sec += inv_sr;
            }

            // 6. Crispy Gingerbread Cookie *CRUNCH!* SFX (0.22s bursty noise + jaw snap!)
            if (crunch_t_ >= 0.0f) {
                if (crunch_t_ >= 0.22f) {
                    crunch_t_ = -1.0f;
                } else {
                    pop_rng_ = pop_rng_ * 1664525u + 1013904223u;
                    f32 wn = (static_cast<f32>((pop_rng_ >> 9) & 0x7FFFu) / 16383.5f) - 1.0f;
                    f32 u = crunch_t_ / 0.22f;
                    f32 crack = 0.45f + 0.55f * std::fabs(std::sin(crunch_t_ * 92.0f));
                    f32 thump = std::sin(crunch_t_ * (1200.0f - 520.0f * u)) * std::exp(-u * 6.0f);
                    f32 env   = std::sin(u * 3.1415926f) * std::exp(-u * 2.2f);
                    f32 cs    = (wn * 0.58f * crack + thump * 0.42f) * env * 0.48f * sfx_vol;
                    mix_l += cs;
                    mix_r += cs;
                    crunch_t_ += inv_sr;
                }
            }

            // 7. Hilarious Cartoon *BUUUURP!* SFX (0.64s guttural throat wobble + vocal mouth formant!)
            if (burp_t_ >= 0.0f) {
                if (burp_t_ >= 0.64f) {
                    burp_t_ = -1.0f;
                } else {
                    f32 u = burp_t_ / 0.64f;
                    // Pitch plunges from 118 Hz down to 54 Hz with bubbly 27 Hz throat flutter & cheeky up-lip tail!
                    f32 flutter = 1.0f + 0.16f * std::sin(burp_t_ * 170.0f);
                    f32 f0 = (118.0f - 64.0f * u + (u > 0.84f ? (u - 0.84f) * 180.0f : 0.0f)) * flutter;
                    burp_phase_ += f0 * inv_sr;
                    if (burp_phase_ >= 1.0f) burp_phase_ -= 1.0f;
                    // Saw-pulse glottal buzz excited through sweeping vowel formant (440 Hz -> 230 Hz)!
                    f32 glottis = (burp_phase_ < 0.35f) ? (1.0f - burp_phase_ * 2.4f) : (-0.35f + burp_phase_ * 0.4f);
                    f32 f_form = 440.0f - 210.0f * u + 45.0f * std::sin(burp_t_ * 48.0f);
                    burp_formant_ += f_form * inv_sr * 6.2831853f;
                    f32 formant = std::sin(burp_formant_) * (0.55f + 0.45f * std::sin(burp_phase_ * 6.2831853f));
                    pop_rng_ = pop_rng_ * 1664525u + 1013904223u;
                    f32 rasp = ((static_cast<f32>((pop_rng_ >> 9) & 0x7FFFu) / 16383.5f) - 1.0f) * 0.18f;
                    f32 env  = clamp_val(burp_t_ * 18.0f, 0.0f, 1.0f) * std::exp(-max_val(0.0f, u - 0.55f) * 4.5f) * (1.0f - u * 0.25f);
                    f32 bs   = (glottis * 0.42f + formant * 0.50f + rasp) * env * 0.52f * sfx_vol;
                    mix_l += bs;
                    mix_r += bs;
                    burp_t_ += inv_sr;
                }
            }

            // 8. Warm Golden Bakery Oven *DING!* SFX (0.55s bright bell overtone chime!)
            if (ding_t_ >= 0.0f) {
                if (ding_t_ >= 0.55f) {
                    ding_t_ = -1.0f;
                } else {
                    f32 d1 = std::sin(ding_t_ * 1567.98f * 6.2831853f) * std::exp(-ding_t_ * 6.2f);
                    f32 d2 = std::sin(ding_t_ * 4320.0f  * 6.2831853f) * std::exp(-ding_t_ * 14.0f) * 0.38f;
                    f32 ds = (d1 + d2) * 0.34f * sfx_vol;
                    mix_l += ds;
                    mix_r += ds;
                    ding_t_ += inv_sr;
                }
            }
        }

        // Smooth soft-clipping to prevent any digital harshness!
        mix_l = std::tanh(mix_l) * 24000.0f;
        mix_r = std::tanh(mix_r) * 24000.0f;
        out_interleaved[i * 2 + 0] = static_cast<i16>(clamp_val(mix_l, -32767.0f, 32767.0f));
        out_interleaved[i * 2 + 1] = static_cast<i16>(clamp_val(mix_r, -32767.0f, 32767.0f));
    }
}

bool ChiptuneAudio::start() {
    if (running_.load()) return true;
#if defined(__APPLE__)
    auto* bk = new MacAudioBackend{};
    AudioStreamBasicDescription fmt{};
    fmt.mSampleRate       = static_cast<Float64>(kSampleRate);
    fmt.mFormatID         = kAudioFormatLinearPCM;
    fmt.mFormatFlags      = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    fmt.mFramesPerPacket  = 1;
    fmt.mChannelsPerFrame = 2;
    fmt.mBitsPerChannel   = 16;
    fmt.mBytesPerPacket   = 4;
    fmt.mBytesPerFrame    = 4;

    if (AudioQueueNewOutput(&fmt, mac_audio_cb, this, nullptr, nullptr, 0, &bk->queue) != noErr || !bk->queue) {
        delete bk;
        return false;
    }
    constexpr u32 kBufBytes = 1024u * 4u;
    for (int i = 0; i < 3; ++i) {
        if (AudioQueueAllocateBuffer(bk->queue, kBufBytes, &bk->bufs[i]) != noErr) {
            AudioQueueDispose(bk->queue, true);
            delete bk;
            return false;
        }
        std::memset(bk->bufs[i]->mAudioData, 0, kBufBytes);
        bk->bufs[i]->mAudioDataByteSize = kBufBytes;
        AudioQueueEnqueueBuffer(bk->queue, bk->bufs[i], 0, nullptr);
    }
    if (AudioQueueStart(bk->queue, nullptr) != noErr) {
        AudioQueueDispose(bk->queue, true);
        delete bk;
        return false;
    }
    backend_ = bk;
    running_.store(true);
    return true;
#elif defined(_WIN32)
    auto* bk = new WinAudioBackend{};
    bk->ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    WAVEFORMATEX wf{};
    wf.wFormatTag      = WAVE_FORMAT_PCM;
    wf.nChannels       = 2;
    wf.nSamplesPerSec  = kSampleRate;
    wf.wBitsPerSample  = 16;
    wf.nBlockAlign     = 4;
    wf.nAvgBytesPerSec = kSampleRate * 4;
    if (!bk->ev || waveOutOpen(&bk->hwo, WAVE_MAPPER, &wf, reinterpret_cast<DWORD_PTR>(bk->ev), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        if (bk->ev) CloseHandle(bk->ev);
        delete bk;
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        bk->hdrs[i].lpData         = reinterpret_cast<LPSTR>(bk->pcm[i]);
        bk->hdrs[i].dwBufferLength = sizeof(bk->pcm[i]);
        waveOutPrepareHeader(bk->hwo, &bk->hdrs[i], sizeof(WAVEHDR));
        waveOutWrite(bk->hwo, &bk->hdrs[i], sizeof(WAVEHDR));
    }
    bk->thr = std::thread([this, bk]() {
        while (!bk->quit.load(std::memory_order_relaxed)) {
            WaitForSingleObject(bk->ev, 25);
            if (bk->quit.load(std::memory_order_relaxed)) break;
            for (int i = 0; i < 3; ++i) {
                if (bk->hdrs[i].dwFlags & WHDR_DONE) {
                    render_stereo_i16(bk->pcm[i], 1024);
                    waveOutWrite(bk->hwo, &bk->hdrs[i], sizeof(WAVEHDR));
                }
            }
        }
    });
    backend_ = bk;
    running_.store(true);
    return true;
#else
    running_.store(true);
    return true;
#endif
}

void ChiptuneAudio::stop() {
    if (!running_.exchange(false)) return;
#if defined(__APPLE__)
    auto* bk = static_cast<MacAudioBackend*>(backend_);
    backend_ = nullptr;
    if (bk) {
        if (bk->queue) {
            AudioQueueStop(bk->queue, true);
            AudioQueueDispose(bk->queue, true);
        }
        delete bk;
    }
#elif defined(_WIN32)
    auto* bk = static_cast<WinAudioBackend*>(backend_);
    backend_ = nullptr;
    if (bk) {
        bk->quit.store(true);
        if (bk->ev) SetEvent(bk->ev);
        if (bk->thr.joinable()) bk->thr.join();
        if (bk->hwo) {
            waveOutReset(bk->hwo);
            for (int i = 0; i < 3; ++i) {
                waveOutUnprepareHeader(bk->hwo, &bk->hdrs[i], sizeof(WAVEHDR));
            }
            waveOutClose(bk->hwo);
        }
        if (bk->ev) CloseHandle(bk->ev);
        delete bk;
    }
#endif
}

}  // namespace cd
