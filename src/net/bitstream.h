#pragma once

#include <cmath>
#include <cstring>
#include "core/math.h"
#include "core/types.h"

namespace cd {

// Zero-bloat bit-level serializer/deserializer for < 10 KB/s 16-player UDP PartyMatch!
struct BitWriter {
    u8*         buf      = nullptr;
    std::size_t cap_bits = 0;
    std::size_t bit_pos  = 0;

    BitWriter(u8* dst, std::size_t cap_bytes) : buf(dst), cap_bits(cap_bytes * 8u), bit_pos(0) {
        if (buf && cap_bytes > 0) std::memset(buf, 0, cap_bytes);
    }

    bool ok() const { return bit_pos <= cap_bits; }
    std::size_t bytes_written() const { return (bit_pos + 7u) >> 3u; }

    void write_bits(u32 value, u32 nbits) {
        if (nbits == 0 || nbits > 32) return;
        for (u32 i = 0; i < nbits; ++i) {
            if (bit_pos < cap_bits) {
                if ((value >> i) & 1u) {
                    buf[bit_pos >> 3u] = static_cast<u8>(buf[bit_pos >> 3u] | (1u << (bit_pos & 7u)));
                }
            }
            ++bit_pos;
        }
    }

    void write_bool(bool v) { write_bits(v ? 1u : 0u, 1u); }

    void write_u64(u64 v) {
        write_bits(static_cast<u32>(v & 0xFFFFFFFFULL), 32u);
        write_bits(static_cast<u32>((v >> 32u) & 0xFFFFFFFFULL), 32u);
    }

    void write_signed(i32 v, u32 nbits) {
        i32 half = 1 << (nbits - 1u);
        i32 clamped = clamp_val(v, -half, half - 1);
        u32 enc = static_cast<u32>(clamped + half);
        write_bits(enc, nbits);
    }

    void write_quantized(f32 v, f32 mn, f32 mx, u32 nbits) {
        u32 max_i = (nbits >= 32u) ? 0xFFFFFFFFu : ((1u << nbits) - 1u);
        f32 t = clamp_val((v - mn) / max_val(mx - mn, 1e-6f), 0.0f, 1.0f);
        u32 q = static_cast<u32>(t * static_cast<f32>(max_i) + 0.5f);
        write_bits(q, nbits);
    }

    // Smallest-Three Quaternion Compression (29 bits: 2b largest index + 3x9b signed components -> ~0.1 deg, zero gimbal lock!)
    void write_quat_smallest3(const Quat& q_in) {
        Quat q = Quat::normalize(q_in);
        f32 c[4] = {q.w, q.x, q.y, q.z};
        u32 max_i = 0;
        f32 max_v = std::fabs(c[0]);
        for (u32 i = 1; i < 4; ++i) {
            f32 av = std::fabs(c[i]);
            if (av > max_v) { max_v = av; max_i = i; }
        }
        f32 sign = (c[max_i] < 0.0f) ? -1.0f : 1.0f;
        write_bits(max_i, 2u);
        constexpr f32 kInvSqrt2 = 0.70710678f;
        for (u32 i = 0; i < 4; ++i) {
            if (i == max_i) continue;
            write_quantized(c[i] * sign, -kInvSqrt2, kInvSqrt2, 9u);
        }
    }

    // Octahedral unit-vector packing (16 bits -> 2x8b, crisp projectile direction!)
    void write_unit_vec_oct16(const Vec3& d_in) {
        Vec3 d = normalize_or(d_in, {0.0f, 0.0f, -1.0f});
        f32 l1 = std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z);
        f32 ox = d.x / max_val(l1, 1e-6f);
        f32 oy = d.y / max_val(l1, 1e-6f);
        if (d.z < 0.0f) {
            f32 tx = (1.0f - std::fabs(oy)) * (ox >= 0.0f ? 1.0f : -1.0f);
            f32 ty = (1.0f - std::fabs(ox)) * (oy >= 0.0f ? 1.0f : -1.0f);
            ox = tx;
            oy = ty;
        }
        write_quantized(ox, -1.0f, 1.0f, 8u);
        write_quantized(oy, -1.0f, 1.0f, 8u);
    }

    void write_string(const char* s, u32 max_len) {
        u32 n = 0;
        if (s) {
            while (s[n] && n < max_len) ++n;
        }
        write_bits(n, 6u);
        for (u32 i = 0; i < n; ++i) write_bits(static_cast<u8>(s[i]), 8u);
    }
};

struct BitReader {
    const u8*   buf      = nullptr;
    std::size_t cap_bits = 0;
    std::size_t bit_pos  = 0;
    bool        overflow = false;

    BitReader(const u8* src, std::size_t len_bytes) : buf(src), cap_bits(len_bytes * 8u), bit_pos(0), overflow(false) {}

    bool ok() const { return !overflow && bit_pos <= cap_bits; }

    u32 read_bits(u32 nbits) {
        if (nbits == 0 || nbits > 32) return 0;
        if (bit_pos + nbits > cap_bits) {
            overflow = true;
            return 0;
        }
        u32 v = 0;
        for (u32 i = 0; i < nbits; ++i) {
            if ((buf[bit_pos >> 3u] >> (bit_pos & 7u)) & 1u) {
                v |= (1u << i);
            }
            ++bit_pos;
        }
        return v;
    }

    bool read_bool() { return read_bits(1u) != 0u; }

    u64 read_u64() {
        u64 lo = read_bits(32u);
        u64 hi = read_bits(32u);
        return lo | (hi << 32u);
    }

    i32 read_signed(u32 nbits) {
        i32 half = 1 << (nbits - 1u);
        return static_cast<i32>(read_bits(nbits)) - half;
    }

    f32 read_quantized(f32 mn, f32 mx, u32 nbits) {
        u32 max_i = (nbits >= 32u) ? 0xFFFFFFFFu : ((1u << nbits) - 1u);
        u32 q = read_bits(nbits);
        return mn + (static_cast<f32>(q) / static_cast<f32>(max_i)) * (mx - mn);
    }

    Quat read_quat_smallest3() {
        u32 max_i = read_bits(2u);
        f32 c[4] = {};
        f32 sum_sq = 0.0f;
        constexpr f32 kInvSqrt2 = 0.70710678f;
        for (u32 i = 0; i < 4; ++i) {
            if (i == max_i) continue;
            c[i] = read_quantized(-kInvSqrt2, kInvSqrt2, 9u);
            sum_sq += c[i] * c[i];
        }
        c[max_i] = std::sqrt(max_val(0.0f, 1.0f - sum_sq));
        return Quat::normalize({c[0], c[1], c[2], c[3]});
    }

    Vec3 read_unit_vec_oct16() {
        f32 ox = read_quantized(-1.0f, 1.0f, 8u);
        f32 oy = read_quantized(-1.0f, 1.0f, 8u);
        f32 oz = 1.0f - std::fabs(ox) - std::fabs(oy);
        if (oz < 0.0f) {
            f32 tx = (1.0f - std::fabs(oy)) * (ox >= 0.0f ? 1.0f : -1.0f);
            f32 ty = (1.0f - std::fabs(ox)) * (oy >= 0.0f ? 1.0f : -1.0f);
            ox = tx;
            oy = ty;
        }
        return normalize_or({ox, oy, oz}, {0.0f, 0.0f, -1.0f});
    }

    void read_string(char* out, std::size_t cap) {
        u32 n = read_bits(6u);
        std::size_t w = 0;
        for (u32 i = 0; i < n; ++i) {
            char ch = static_cast<char>(read_bits(8u));
            if (out && cap > 1 && w + 1 < cap) out[w++] = ch;
        }
        if (out && cap > 0) out[w] = '\0';
    }
};

// Classic Glenn Fiedler wrap-safe 16-bit sequence comparison!
inline bool seq_more_recent(u16 s1, u16 s2) {
    u32 a = static_cast<u32>(s1);
    u32 b = static_cast<u32>(s2);
    return ((a > b) && (a - b <= 32768u)) || ((b > a) && (b - a > 32768u));
}

}  // namespace cd
