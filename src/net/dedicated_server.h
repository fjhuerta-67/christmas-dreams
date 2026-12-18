#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "core/config.h"
#include "game/world.h"

namespace cd {

// Built-in Headless Dedicated UDP Server Mode (`ChristmasDreams --dedicated --level 1 --port 27125 --bots 7`).
// Runs with ZERO window, GPU, or audio init so you can host a 16-player Internet PartyMatch on any $5 VPS,
// home server, Mac, or PC! Returns true if --dedicated was handled (caller should exit(0)).
inline bool maybe_run_dedicated_server(
    int argc,
    char** argv,
    Config& cfg,
    f64 (*time_fn)(),
    void (*sleep_ms_fn)(u32)) {
    bool is_ded = false;
    u64  seed   = cfg.dm_seed ? cfg.dm_seed : 20261225ULL;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dedicated") == 0 || std::strcmp(argv[i], "-dedicated") == 0) {
            is_ded = true;
        } else if (std::strcmp(argv[i], "--level") == 0 && i + 1 < argc) {
            cfg.pm_arena_level = clamp_val(static_cast<u32>(std::strtoul(argv[++i], nullptr, 10)), 1u, 10u);
        } else if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            cfg.udp_port = static_cast<u16>(clamp_val(static_cast<u32>(std::strtoul(argv[++i], nullptr, 10)), 1024u, 65535u));
        } else if (std::strcmp(argv[i], "--bots") == 0 && i + 1 < argc) {
            cfg.pm_bot_count = clamp_val(static_cast<u32>(std::strtoul(argv[++i], nullptr, 10)), 0u, 15u);
        } else if (std::strcmp(argv[i], "--maxplayers") == 0 && i + 1 < argc) {
            cfg.dm_max_players = clamp_val(static_cast<u32>(std::strtoul(argv[++i], nullptr, 10)), 2u, 16u);
        } else if (std::strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            ++i;
            cfg.dm_mode = (std::strcmp(argv[i], "cookie") == 0) ? DeathmatchMode::LastSeriousCookie : DeathmatchMode::TimedJoyTag;
        } else if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            seed = static_cast<u64>(std::strtoull(argv[++i], nullptr, 10));
        }
    }
    if (!is_ded) return false;

    std::printf("===================================================================\n");
    std::printf(" CDInteractive - Christmas Dreams | 16P Dedicated UDP PartyMatch\n");
    std::printf(" Arena: L%u (%s) | Port: UDP %u | Max: %u | Bots: %u\n",
                cfg.pm_arena_level, level_name_short(cfg.pm_arena_level),
                static_cast<unsigned>(cfg.udp_port), cfg.dm_max_players, cfg.pm_bot_count);
    std::printf(" Press Ctrl+C to stop server.\n");
    std::printf("===================================================================\n");
    std::fflush(stdout);

    GameWorld world{};
    if (!world.start_partymatch_host(cfg, seed, true)) {
        std::printf("[ERR] Could not bind UDP port %u!\n", static_cast<unsigned>(cfg.udp_port));
        std::fflush(stdout);
        return true;
    }

    UnifiedInput empty_in{};
    f64 prev_t   = time_fn();
    f64 accum    = 0.0;
    f64 log_next = prev_t + 3.0;
    for (;;) {
        f64 now = time_fn();
        f64 dt  = clamp_val(now - prev_t, 0.0, 0.1);
        prev_t  = now;
        accum  += dt;
        while (accum >= static_cast<f64>(kSimDt)) {
            world.step_partymatch_net(now, empty_in, cfg);
            world.pending_sfx.clear();
            accum -= static_cast<f64>(kSimDt);
        }
        if (now >= log_next) {
            log_next = now + 5.0;
            std::printf("[DEDICATED] Public(STUN): %s | Active: %u/%u (Humans: %u) | Time: %.0fs | Out: %.1f KB/s\n",
                        world.party.public_str,
                        world.party.active_player_count(), world.party.max_players,
                        world.party.human_player_count(),
                        max_val(0.0f, world.party.time_left_sec),
                        world.party.stats.kbps_out);
            std::fflush(stdout);
        }
        sleep_ms_fn(2u);
    }
}

}  // namespace cd
