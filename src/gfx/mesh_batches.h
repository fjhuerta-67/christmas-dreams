#pragma once

#include <vector>
#include "gfx/gpu_types.h"

namespace cd {

// Normal per-frame working set. Each in-flight slot grows independently for
// unusually dense parties and menus, without reserving peak sizes up front.
constexpr u32 kInitialDynamicVertexBytes = 2 * 1024 * 1024;
constexpr u32 kInitialDynamicIndexBytes = 768 * 1024;
constexpr u32 kInitialUiBytes = 1536 * 1024;

// Keep the original triangle order and GPU buffers. Bounds are built once on
// level upload. Consecutive visible batches share one draw and need no copies.
class StaticMeshBatches {
    struct Bounds { Vec3 lo, hi; };
    static constexpr u32 kBatch = 512 * 3;  // indices, always whole triangles
    std::vector<Bounds> bounds;
    u32 count = 0;

public:
    void build(const std::vector<PbrVertex>& vertices, const std::vector<u32>& indices) {
        count = static_cast<u32>(indices.size());
        bounds.clear();
        bounds.reserve((count + kBatch - 1) / kBatch);
        for (u32 first = 0; first < count; first += kBatch) {
            const auto& v = vertices[indices[first]];
            Bounds b{{v.px, v.py, v.pz}, {v.px, v.py, v.pz}};
            const u32 end = min_val(first + kBatch, count);
            for (u32 i = first + 1; i < end; ++i) {
                const auto& p = vertices[indices[i]];
                b.lo = {min_val(b.lo.x, p.px), min_val(b.lo.y, p.py), min_val(b.lo.z, p.pz)};
                b.hi = {max_val(b.hi.x, p.px), max_val(b.hi.y, p.py), max_val(b.hi.z, p.pz)};
            }
            bounds.push_back(b);
        }
    }

    template<class Draw>
    void draw_visible(const SceneUniforms& frame, Draw draw) const {
        if (!count) return;
        // The vertex shader moves the world during a party or earthquake. Its
        // unmodified bounds aren't reliable until the walls are back in place.
        if ((frame.flags_pad[3] >> 24) != 0 || bounds.size() == 1) {
            draw(0, count);
            return;
        }
        // Clip-space side planes w +/- x and w +/- y work with either Y sign,
        // all aspect ratios and zoom. Infinite reverse-Z needs no far plane.
        const auto& m = frame.view_proj.m;
        Vec4 planes[4];
        for (int i = 0; i < 4; ++i) {
            const int axis = i / 2;
            const float s = (i & 1) ? -1.0f : 1.0f;
            planes[i] = {m[3] + s * m[axis], m[7] + s * m[axis + 4],
                         m[11] + s * m[axis + 8], m[15] + s * m[axis + 12]};
        }
        auto outside = [&](const Bounds& b) {
            for (const auto& p : planes) {
                // Reject only if even the most positive corner is out of view.
                float d = p.x * (p.x < 0 ? b.lo.x : b.hi.x) + p.y * (p.y < 0 ? b.lo.y : b.hi.y) +
                          p.z * (p.z < 0 ? b.lo.z : b.hi.z) + p.w;
                if (d < -0.02f) return true;
            }
            return false;
        };
        u32 first = 0, offset = 0;
        for (const auto& b : bounds) {
            if (outside(b)) {
                if (first < offset) draw(first, offset - first);
                first = offset + kBatch;
            }
            offset += kBatch;
        }
        if (first < count) draw(first, count - first);
    }
};

}  // namespace cd
