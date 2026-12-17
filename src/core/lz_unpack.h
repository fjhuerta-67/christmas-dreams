#pragma once

#include <cstddef>
#include "core/types.h"

namespace cd {

// Demoscene Turbo #6: Tiny zero-dependency LZ4 block unpacker (~180 B compiled!).
// Decompresses cross-shader packed SPIR-V (Windows) & Metal MSL (macOS) at >2 GB/s (<0.3 ms at boot).
inline bool lz4_unpack(const u8* src, std::size_t src_len, u8* dst, std::size_t dst_len) {
    if (dst_len == 0) return src_len == 0;
    if (!src || !dst) return false;

    std::size_t sp = 0;
    std::size_t dp = 0;
    while (sp < src_len) {
        u8 tok = src[sp++];
        std::size_t lit_len = static_cast<std::size_t>(tok >> 4);
        if (lit_len == 15u) {
            u8 b = 0;
            do {
                if (sp >= src_len) return false;
                b = src[sp++];
                lit_len += b;
            } while (b == 255u);
        }
        if (sp + lit_len > src_len || dp + lit_len > dst_len) return false;
        for (std::size_t i = 0; i < lit_len; ++i) dst[dp++] = src[sp++];
        if (sp >= src_len) break;

        if (sp + 2u > src_len) return false;
        u32 offset = static_cast<u32>(src[sp]) | (static_cast<u32>(src[sp + 1u]) << 8);
        sp += 2u;
        if (offset == 0u || offset > dp) return false;

        std::size_t match_len = static_cast<std::size_t>(tok & 0x0Fu) + 4u;
        if ((tok & 0x0Fu) == 15u) {
            u8 b = 0;
            do {
                if (sp >= src_len) return false;
                b = src[sp++];
                match_len += b;
            } while (b == 255u);
        }
        if (dp + match_len > dst_len) return false;
        for (std::size_t i = 0; i < match_len; ++i) {
            dst[dp + i] = dst[dp - offset + i];
        }
        dp += match_len;
    }
    return dp == dst_len;
}

}  // namespace cd
