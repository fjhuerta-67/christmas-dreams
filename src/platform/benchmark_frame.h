#pragma once

#include <cstdio>
#include "game/benchmark.h"
#include "platform/platform.h"

namespace cd {

inline void benchmark_message(UiState& ui, const char* message) {
    std::snprintf(ui.status_msg, sizeof(ui.status_msg), "%s", message);
    ui.saved_flash = 3.0f;
}

inline void launch_benchmark(Benchmark& run, const GameWorld& campaign, UiState& ui) {
    if (!run.start(campaign)) {
        benchmark_message(ui, "LEAVE PARTYMATCH BEFORE RUNNING THE BENCHMARK");
    }
}

// A menu-owned frame, shared by all hosts. Do not run campaign logic, network
// input, progression or score saving while the demo owns the renderer.
template<class Renderer>
void benchmark_frame(Benchmark& run, const GameWorld& campaign, const Config& cfg,
                     UiState& ui, const MenuEvents& ev, PlatformWindow& win,
                     Renderer& renderer, SoundEngine& audio, std::vector<PbrVertex>& verts,
                     std::vector<u32>& indices, std::vector<UiVertex>& hud) {
    auto leave = [&](const char* message) {
        run.stop();
        if (!renderer.upload_static_level(campaign.level.vertices, campaign.level.indices)) {
            message = "COULD NOT RESTORE LEVEL GRAPHICS";
        }
        if (message) benchmark_message(ui, message);
        platform_set_title(win, "CDInteractive - Christmas Dreams");
    };
    const bool button = ev.mouse_click && ev.mouse_y_01 >= 0.815f && ev.mouse_y_01 <= 0.92f;
    const bool back = run.finished() ? (button && ev.mouse_x_01 >= 0.52f && ev.mouse_x_01 <= 0.84f)
                                     : (ev.mouse_click && ev.mouse_x_01 >= 0.8f && ev.mouse_y_01 <= 0.14f);
    if (ev.toggle_menu || ev.nav_back || back) {
        leave(nullptr);
        return;
    }
    if (!win.width || !win.height || win.resized) {
        leave("BENCHMARK STOPPED - DISPLAY CHANGED");
        return;
    }
    if (run.finished() && (ev.nav_enter || (button && ev.mouse_x_01 >= 0.16f && ev.mouse_x_01 <= 0.48f))) {
        if (!run.start(campaign)) { leave("BENCHMARK UNAVAILABLE"); return; }
    }
    GameWorld& w = run.world();
    if (run.needs_upload() && !renderer.upload_static_level(w.level.vertices, w.level.indices)) {
        leave("BENCHMARK STOPPED - LEVEL UPLOAD FAILED");
        return;
    }
    const f32 alpha = run.alpha();
    const Vec3 pos = w.interpolated_cam_pos(alpha);
    const Quat rot = w.interpolated_cam_rot(alpha);
    const f32 aspect = static_cast<f32>(win.width) / win.height;
    const bool results = run.finished();
    if (results) audio.set_track(MusicTrack::Briefing8Bit);
    else if (w.pinata_active()) audio.set_track(MusicTrack::PinataDaleDale);
    else if (w.fx_disco_timer > 0.0f) audio.set_track(MusicTrack::Disco8Bit);
    else audio.set_track_for_level(w.level.level_index);
    audio.set_listener({pos, (w.curr_cam_pos - w.prev_cam_pos) * kSimTickHz, rot, w.compute_acoustic_biome()});
    audio.set_atmosphere(w.compute_audio_atmosphere(!results, results));
    for (const auto& sound : w.pending_sfx) audio.push_event(sound);
    w.pending_sfx.clear();
    w.audio_beat = audio.live_beat_energy();
    w.audio_treble = audio.live_treble_energy();

    SceneUniforms uniforms{};
    w.fill_scene_uniforms(cfg, pos, rot, aspect, renderer.flip_y, renderer.output_mode, uniforms);
    w.build_dynamic_mesh(pos, rot, verts, indices, alpha);
    build_benchmark_ui(run, cfg, aspect, renderer.gpu_name, renderer.output_mode_label(), audio.output_mode_label(), hud);
    bool submitted = false;
    if (!renderer.draw_frame(win, cfg, uniforms, verts, indices, hud, &submitted) || !submitted) {
        leave("BENCHMARK INTERRUPTED - TRY AGAIN");
        return;
    }
    const u32 previous = static_cast<u32>(run.elapsed());
    const bool loading = run.needs_upload();
    run.presented(platform_time_sec());
    if (loading || previous != static_cast<u32>(run.elapsed())) {
        char title[128];
        if (run.finished()) {
            std::snprintf(title, sizeof(title), "Christmas Dreams - Benchmark results | %.1f FPS | 1%% low %.1f FPS",
                          run.stats.average_fps, run.stats.low_fps);
        } else {
            std::snprintf(title, sizeof(title), "Christmas Dreams - Benchmark | %s | %02u/60s | %.1f FPS",
                          Benchmark::chapter_name(run.chapter()), static_cast<u32>(run.elapsed()), run.live_fps());
        }
        platform_set_title(win, title);
    }
}

}  // namespace cd
