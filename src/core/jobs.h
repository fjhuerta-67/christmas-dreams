#pragma once

#include <atomic>
#include <thread>
#include <vector>
#include "core/types.h"

namespace cd {

// Lightweight, zero-dependency multi-core parallel_for across all available CPU cores.
// Each task receives its exact index [0, count), allowing deterministic per-task seeds & output slots!
inline u32 hardware_worker_count() {
    u32 n = std::thread::hardware_concurrency();
    return (n > 0u) ? n : 4u;
}

template <typename Fn>
void parallel_for(u32 count, Fn&& fn) {
    if (count == 0u) return;
    u32 threads = hardware_worker_count();
    if (count == 1u || threads <= 1u) {
        for (u32 i = 0u; i < count; ++i) fn(i);
        return;
    }

    u32 worker_count = (threads < count) ? threads : count;
    std::atomic<u32> next_idx{0u};
    std::vector<std::thread> workers;
    workers.reserve(worker_count - 1u);

    auto worker_loop = [&]() {
        for (;;) {
            u32 idx = next_idx.fetch_add(1u, std::memory_order_relaxed);
            if (idx >= count) break;
            fn(idx);
        }
    };

    for (u32 w = 1u; w < worker_count; ++w) {
        workers.emplace_back(worker_loop);
    }
    worker_loop();  // Main thread participates as worker 0 (zero idle wait!)
    for (auto& t : workers) {
        if (t.joinable()) t.join();
    }
}

}  // namespace cd
