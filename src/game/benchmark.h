#pragma once

#include <memory>
#include <vector>
#include "game/world.h"

namespace cd {

struct BenchmarkStats {
    static constexpr f32 kSpikeMs = 1000.0f / 30.0f;
    u32 frames = 0, spikes = 0;
    f32 average_fps = 0, low_fps = 0, worst_ms = 0;
    f32 peaks_ms[60]{};

    // Reserve only when launched, so the sampler doesn't reallocate during ordinary runs.
    void prepare() { samples_ms.reserve(60u * 240u); }
    void record(f64 dt, f64 timeline);
    void finish();
    f32 scene_fps(u32 scene) const;

private:
    std::vector<f32> samples_ms;
    f64 seconds = 0;
    f64 scene_seconds[6]{};
    u32 scene_frames[6]{};
};

// An isolated playback. The campaign is never moved, serialized or stepped.
struct Benchmark {
    BenchmarkStats stats;
    bool start(const GameWorld& campaign);
    void stop();
    bool active() const { return demo != nullptr; }
    bool finished() const { return active() && time >= 60.0; }
    bool warming_up() const { return active() && !measuring; }
    f64 elapsed() const { return time; }
    u32 chapter() const { return min_val(5u, static_cast<u32>(time / 10.0)); }
    static const char* chapter_name(u32 scene);
    f32 live_fps() const { return rate; }
    GameWorld& world() { return *demo; }
    bool needs_upload() const { return last_present < 0; }
    void presented(f64 now);
    f32 alpha() const;

private:
    std::unique_ptr<GameWorld> demo;
    f64 time = 0, last_present = -1, warm_start = 0, rate_time = 0;
    u32 tick = 0, rate_frames = 0;
    f32 rate = 0;
    bool measuring = false;
    void load_stage(u32 level);
    void step_script();
};

}  // namespace cd
