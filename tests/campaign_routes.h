#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "game/world.h"

// Test-only route planner. A path is just a suggestion: only GameWorld::step can
// move the player, collect a key, open a door or mark the objective complete.
namespace campaign_test {
using namespace cd;

inline bool detour(const LevelData& l, Vec3 p) {
    const bool fly = l.mode == LevelMode::Flight6DoF;
    if (l.has_ultra_secret_portal && length(p - l.ultra_secret_portal_pos) < (fly ? 9.9f : 4.6f)) return true;
    for (const auto& sp : l.special_props) {
        if (sp.kind != SpecialPropKind::PinataStarSwitch) continue;
        Vec3 center = sp.pos + Vec3{0, fly ? 0.f : 1.f, 0};
        if (length(p - center) < sp.trigger_radius + (fly ? 1.4f : 1.2f)) return true;
    }
    auto near_pad = [&](Vec3 pad, f32 radius) {
        return std::fabs(p.y - pad.y) < 2.1f && std::hypot(p.x - pad.x, p.z - pad.z) <= radius;
    };
    for (const auto& tp : l.teleporters) {
        if (near_pad(tp.src_pos, 2.6f) || (tp.two_way && near_pad(tp.dst_pos, 2.6f))) return true;
    }
    for (const auto& jp : l.jump_pads) if (near_pad(jp.pos, jp.radius + 0.9f)) return true;
    return false;
}

inline bool visible(const GameWorld& w, Vec3 goal) {
    const Vec3 eye = w.level.mode == LevelMode::Flight6DoF ? w.dof6.pos : w.fps.eye_position();
    const Vec3 ray = goal - eye;
    const f32 dist = length(ray);
    if (dist < 0.01f) return true;
    for (const auto& b : w.active_colliders) {
        f32 hit = 0;
        if (ray_vs_aabb(eye, ray / dist, dist, b, hit)) return false;
    }
    return true;
}

// One-metre floor samples with a separate node per storey; four-metre voxels
// in the 24 m flight tunnels. Index nearby geometry in 8 m horizontal bins.
inline std::vector<Vec3> route(const GameWorld& w, Vec3 goal, bool key) {
    const auto& l = w.level;
    const bool fly = l.mode == LevelMode::Flight6DoF;
    const int stride = fly ? 4 : 1;
    const int xmin = fly ? -84 : -168, zmin = fly ? -132 : -352;
    const int nx = fly ? 43 : 337, nz = fly ? 67 : 489;
    const int ny = 25;
    const f32 radius = fly ? w.dof6.radius : w.fps.radius;
    const f32 pad = radius + 0.05f;
    std::vector<Aabb> boxes = l.colliders;
    // Plan through a door only after a real pickup. Still collide with it until it slides open.
    for (const auto& d : l.locked_doors) if (!w.has_key(d.color)) boxes.push_back(d.closed_box);
    for (const auto& c : l.crack_walls) boxes.push_back(c.box);
    const int cols = (nx * stride + 7) / 8, rows = (nz * stride + 7) / 8;
    std::vector<std::vector<const Aabb*>> bins(cols * rows);
    auto col = [&](float x) { return std::clamp(int((x - xmin) / 8), 0, cols - 1); };
    auto row = [&](float z) { return std::clamp(int((z - zmin) / 8), 0, rows - 1); };
    for (const auto& b : boxes) {
        for (int z = row(b.min.z - pad); z <= row(b.max.z + pad); ++z)
            for (int x = col(b.min.x - pad); x <= col(b.max.x + pad); ++x)
                bins[z * cols + x].push_back(&b);
    }
    auto nearby = [&](Vec3 p) -> const auto& { return bins[row(p.z) * cols + col(p.x)]; };
    auto overlaps = [](const Aabb& b, Vec3 p, float margin) {
        return p.x >= b.min.x - margin && p.x <= b.max.x + margin &&
               p.z >= b.min.z - margin && p.z <= b.max.z + margin;
    };
    auto blocked = [&](Vec3 p, float margin) {
        const float bottom = fly ? p.y - pad : p.y + 0.72f;
        const float top = fly ? p.y + pad : p.y + 1.55f;
        for (auto b : nearby(p)) {
            if (b->max.y > bottom && b->min.y < top && overlaps(*b, p, margin)) return true;
        }
        return false;
    };

    struct Node { Vec3 p; int parent; };
    std::vector<Node> queue;
    std::vector<bool> visited(nx * ny * nz);
    auto visit = [&](Vec3 p, int parent) {
        int x = int(p.x - xmin) / stride, z = int(p.z - zmin) / stride;
        int y = fly ? int(p.y + 48) / stride : int(std::round(p.y * 2));
        if (x < 0 || x >= nx || z < 0 || z >= nz || y < 0 || y >= ny) return;
        int id = (z * nx + x) * ny + y;
        if (visited[id] || blocked(p, pad)) return;
        if (parent >= 0) {
            Vec3 prev = queue[parent].p, mid = (p + prev) * 0.5f;
            if (!fly) mid.y = std::max(p.y, prev.y);
            if (blocked(mid, fly ? pad : radius + 0.03f)) return;
            if (detour(l, p + Vec3{0, fly ? 0.f : radius, 0})) return;
        }
        visited[id] = true;
        queue.push_back({p, parent});
    };
    auto sample = [&](Vec3 p, int parent) {
        if (fly) { visit(p, parent); return; }
        // Never drop through an intact upper floor to a second candidate below it.
        bool supported = false;
        for (auto b : nearby(p)) {
            if (overlaps(*b, p, 0.05f) && std::fabs(b->max.y - p.y) < 0.6f) supported = true;
        }
        for (auto b : nearby(p)) {
            float y = b->max.y, dy = y - p.y;
            if (y < 0 || y > 11.5f || !overlaps(*b, p, 0.05f)) continue;
            if (parent < 0 ? std::fabs(dy) > 1.2f : (dy > 0.72f || dy < -5.5f)) continue;
            if (dy < -1.f && (supported || blocked(p, radius))) continue;
            visit({p.x, y, p.z}, parent);
        }
    };
    auto snap = [&](float x) { return std::round(x / stride) * stride; };
    Vec3 start = fly ? w.dof6.pos : w.fps.pos;
    sample({snap(start.x), fly ? snap(start.y) : start.y - radius, snap(start.z)}, -1);
    constexpr Vec3 directions[] = {{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0},{0,-1,0}};
    for (int i = 0; i < int(queue.size()); ++i) {
        Vec3 p = queue[i].p;
        if (length(p + Vec3{0, fly ? 0.f : 0.85f, 0} - goal) <= (fly ? 4.5f : key ? 1.35f : 2.5f)) {
            std::vector<Vec3> path;
            for (int j = i; j >= 0; j = queue[j].parent) path.push_back(queue[j].p);
            std::reverse(path.begin(), path.end());
            return path;
        }
        for (int d = 0; d < (fly ? 6 : 4); ++d) sample(p + directions[d] * float(stride), i);
    }
    return {};
}

inline bool travel(GameWorld& w, const Config& cfg, Vec3 goal, bool key) {
    const bool fly = w.level.mode == LevelMode::Flight6DoF;
    auto path = route(w, goal, key);
    if (path.empty()) return false;
    std::size_t next = 1;
    int replans = 0;
    for (int t = 0; t < 16000; ++t) {
        Vec3 p = fly ? w.dof6.pos : w.fps.pos;
        if (length(p - goal) <= (fly ? 4.5f : key ? 2.f : 2.7f)) return !key || visible(w, goal);
        // Momentum can carry us over a balcony edge. Replan from that actual landing,
        // never by restoring an earlier position or changing a door's state.
        if (!fly && w.fps.grounded && next < path.size() && path[next].y + w.fps.radius > p.y + 2.2f) {
            if (++replans > 4) return false;
            path = route(w, goal, key);
            if (path.empty()) return false;
            next = 1;
        }
        while (next + 1 < path.size()) {
            Vec3 delta = path[next] - p;
            if (fly ? length(delta) > 3.5f : (std::hypot(delta.x, delta.z) > 0.85f ||
                                             std::fabs(delta.y + w.fps.radius) > 1.2f)) break;
            ++next;
        }
        Vec3 dir = (next < path.size() ? path[next] : goal) - p;
        if (!fly) dir.y = 0;
        dir = normalize_or(dir);
        UnifiedInput in{};
        in.move_right = fly ? dot(w.dof6.rot.right(), dir) : dir.x;
        in.move_fwd = fly ? dot(w.dof6.rot.forward(), dir) : -dir.z;
        if (fly) in.move_up = dot(w.dof6.rot.up(), dir);
        w.step(in, cfg);
        if (w.teleport_cd > 0 || w.jump_pad_cd > 0 || w.fps.jetpack_active || w.ultra_secret_triggered ||
            w.pinata_used_in_level || w.world_collapse_t() > 0 || w.is_eaten()) return false;
    }
    return false;
}

inline bool replay(u32 lv, u64 seed) {
    Config cfg{};
    GameWorld w{};
    w.load_level_index(lv, seed);
    w.targets.clear();  // Isolate navigation from combat, including boss/guard checks at exits.
    const auto& l = w.level;
    const bool fly = l.mode == LevelMode::Flight6DoF;
    auto fail = [&](const char* what) {
        Vec3 p = fly ? w.dof6.pos : w.fps.pos;
        std::printf("Route L%u seed %llu failed: %s at (%.2f,%.2f,%.2f)\n", lv,
                    static_cast<unsigned long long>(seed), what, p.x, p.y, p.z);
        return false;
    };
    const std::size_t count = (lv == 2 || lv == 3 || lv == 4) ? 2 : 3;
    if (l.keys.size() != count || l.locked_doors.size() != count + (fly ? 0 : 1)) return fail("layout");
    for (std::size_t i = 0; i < count; ++i) {
        const auto& key = l.keys[i];
        if (static_cast<std::size_t>(key.color) != i || !travel(w, cfg, key.pos, true) ||
            !w.key_collected[i] || w.keys_owned_mask != (1u << (i + 1)) - 1u) return fail(key_color_name(key.color));
    }
    if (!travel(w, cfg, fly ? l.map_piece_pos : l.exit_pos, false) ||
        !(fly ? w.map_piece_collected : w.exit_gate_reached)) return fail("goal");
    for (std::size_t d = 0; d < l.locked_doors.size(); ++d) {
        if (!w.door_unlocked[d] || w.door_open_t[d] < 0.72f) return fail("door still solid");
    }
    return true;
}
}  // namespace campaign_test
