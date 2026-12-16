#pragma once

#include "core/types.h"

namespace cd {

// Deterministic SplitMix64 + PCG-style PRNG guaranteed identical across Windows/Linux/Android/Xbox.
struct Rng {
    u64 state = 0xC00C1E520261225ULL;

    explicit constexpr Rng(u64 seed) : state(seed ? seed : 0xC00C1E520261225ULL) {}

    u64 next_u64() {
        u64 z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    u32 next_u32() {
        return static_cast<u32>(next_u64() >> 32);
    }

    // Uniform float in [0, 1).
    f32 next_f32() {
        return static_cast<f32>(next_u32() >> 8) * (1.0f / 16777216.0f);
    }

    f32 range_f32(f32 lo, f32 hi) {
        return lo + (hi - lo) * next_f32();
    }

    i32 range_i32(i32 lo, i32 hi_inclusive) {
        if (hi_inclusive <= lo) return lo;
        u32 span = static_cast<u32>(hi_inclusive - lo + 1);
        return lo + static_cast<i32>(next_u32() % span);
    }
};

// Cross-platform deterministic FNV-1a 32-bit checksum for seed-synced level verification.
struct Hasher32 {
    u32 hash = 2166136261u;

    void feed_bytes(const void* data, std::size_t len) {
        const auto* p = static_cast<const u8*>(data);
        for (std::size_t i = 0; i < len; ++i) {
            hash ^= static_cast<u32>(p[i]);
            hash *= 16777619u;
        }
    }

    void feed_u32(u32 v) {
        u8 b[4] = {
            static_cast<u8>(v & 0xFFu),
            static_cast<u8>((v >> 8) & 0xFFu),
            static_cast<u8>((v >> 16) & 0xFFu),
            static_cast<u8>((v >> 24) & 0xFFu),
        };
        feed_bytes(b, 4);
    }

    void feed_q16(f32 v) {
        // Quantize float to millimeter integer before hashing so FP rounding cannot diverge across CPUs.
        i32 mm = static_cast<i32>(v * 1000.0f);
        feed_u32(static_cast<u32>(mm));
    }
};

}  // namespace cd
