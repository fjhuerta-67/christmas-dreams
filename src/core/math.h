#pragma once

#include <cmath>
#include "core/types.h"

namespace cd {

struct Vec3 {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(f32 x_, f32 y_, f32 z_) : x(x_), y(y_), z(z_) {}

    constexpr Vec3 operator+(const Vec3& r) const { return {x + r.x, y + r.y, z + r.z}; }
    constexpr Vec3 operator-(const Vec3& r) const { return {x - r.x, y - r.y, z - r.z}; }
    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    constexpr Vec3 operator*(f32 s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(f32 s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& r) { x += r.x; y += r.y; z += r.z; return *this; }
    Vec3& operator-=(const Vec3& r) { x -= r.x; y -= r.y; z -= r.z; return *this; }
    Vec3& operator*=(f32 s) { x *= s; y *= s; z *= s; return *this; }

    constexpr f32 operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
    f32& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
};

constexpr Vec3 operator*(f32 s, const Vec3& v) { return {v.x * s, v.y * s, v.z * s}; }

inline f32 dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

inline f32 length_sq(const Vec3& v) { return dot(v, v); }
inline f32 length(const Vec3& v) { return std::sqrt(length_sq(v)); }

inline Vec3 normalize_or(const Vec3& v, const Vec3& fallback = {0.0f, 0.0f, -1.0f}) {
    f32 len2 = length_sq(v);
    if (len2 < 1e-12f) return fallback;
    return v * (1.0f / std::sqrt(len2));
}

inline Vec3 lerp(const Vec3& a, const Vec3& b, f32 t) {
    return a + (b - a) * t;
}

struct Vec4 {
    f32 x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    constexpr Vec4() = default;
    constexpr Vec4(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(const Vec3& v, f32 w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
};

// Right-handed quaternion (w, x, y, z). Essential for gimbal-lock-free 6DoF flight.
struct Quat {
    f32 w = 1.0f;
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;

    constexpr Quat() = default;
    constexpr Quat(f32 w_, f32 x_, f32 y_, f32 z_) : w(w_), x(x_), y(y_), z(z_) {}

    static Quat identity() { return {1.0f, 0.0f, 0.0f, 0.0f}; }

    static Quat from_axis_angle(const Vec3& axis, f32 radians) {
        Vec3 n = normalize_or(axis, {0.0f, 1.0f, 0.0f});
        f32 half = radians * 0.5f;
        f32 s = std::sin(half);
        return {std::cos(half), n.x * s, n.y * s, n.z * s};
    }

    static Quat from_yaw_pitch(f32 yaw_rad, f32 pitch_rad) {
        Quat qy = from_axis_angle({0.0f, 1.0f, 0.0f}, yaw_rad);
        Quat qp = from_axis_angle({1.0f, 0.0f, 0.0f}, pitch_rad);
        return normalize(qy * qp);
    }

    Quat operator*(const Quat& r) const {
        return {
            w * r.w - x * r.x - y * r.y - z * r.z,
            w * r.x + x * r.w + y * r.z - z * r.y,
            w * r.y - x * r.z + y * r.w + z * r.x,
            w * r.z + x * r.y - y * r.x + z * r.w,
        };
    }

    Quat conjugate() const { return {w, -x, -y, -z}; }

    static Quat normalize(const Quat& q) {
        f32 len2 = q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z;
        if (len2 < 1e-12f) return identity();
        f32 inv = 1.0f / std::sqrt(len2);
        return {q.w * inv, q.x * inv, q.y * inv, q.z * inv};
    }

    Vec3 rotate(const Vec3& v) const {
        Vec3 qv{x, y, z};
        Vec3 t = 2.0f * cross(qv, v);
        return v + w * t + cross(qv, t);
    }

    // Standard right-handed camera basis: +X right, +Y up, -Z forward.
    Vec3 right() const { return rotate({1.0f, 0.0f, 0.0f}); }
    Vec3 up() const { return rotate({0.0f, 1.0f, 0.0f}); }
    Vec3 forward() const { return rotate({0.0f, 0.0f, -1.0f}); }

    static Quat slerp(const Quat& a, const Quat& b_in, f32 t) {
        Quat b = b_in;
        f32 d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
        if (d < 0.0f) {
            d = -d;
            b = {-b.w, -b.x, -b.y, -b.z};
        }
        if (d > 0.9995f) {
            return normalize({
                lerp_val(a.w, b.w, t),
                lerp_val(a.x, b.x, t),
                lerp_val(a.y, b.y, t),
                lerp_val(a.z, b.z, t),
            });
        }
        f32 theta = std::acos(clamp_val(d, -1.0f, 1.0f));
        f32 sin_t = std::sin(theta);
        f32 wa = std::sin((1.0f - t) * theta) / sin_t;
        f32 wb = std::sin(t * theta) / sin_t;
        return normalize({
            wa * a.w + wb * b.w,
            wa * a.x + wb * b.x,
            wa * a.y + wb * b.y,
            wa * a.z + wb * b.z,
        });
    }

    // Smallest-Three 29-bit compression hook for M2 6DoF UDP netcode (2b idx + 3x9b signed).
    static u32 pack_smallest_three_29b(const Quat& q_in) {
        Quat q = normalize(q_in);
        f32 comps[4] = {q.w, q.x, q.y, q.z};
        u32 max_idx = 0;
        f32 max_abs = std::fabs(comps[0]);
        for (u32 i = 1; i < 4; ++i) {
            f32 a = std::fabs(comps[i]);
            if (a > max_abs) {
                max_abs = a;
                max_idx = i;
            }
        }
        f32 sign = (comps[max_idx] < 0.0f) ? -1.0f : 1.0f;
        constexpr f32 kInvSqrt2 = 0.7071067811865475244f;
        u32 bits = (max_idx & 3u) << 27u;
        u32 shift = 18u;
        for (u32 i = 0; i < 4; ++i) {
            if (i == max_idx) continue;
            f32 v = clamp_val((comps[i] * sign) / kInvSqrt2, -1.0f, 1.0f);
            u32 q9 = static_cast<u32>(std::lround((v * 0.5f + 0.5f) * 511.0f)) & 0x1FFu;
            bits |= (q9 << shift);
            shift -= 9u;
        }
        return bits;
    }

    static Quat unpack_smallest_three_29b(u32 bits) {
        constexpr f32 kInvSqrt2 = 0.7071067811865475244f;
        u32 max_idx = (bits >> 27u) & 3u;
        f32 comps[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        f32 sum_sq = 0.0f;
        u32 shift = 18u;
        for (u32 i = 0; i < 4; ++i) {
            if (i == max_idx) continue;
            u32 q9 = (bits >> shift) & 0x1FFu;
            f32 v = (static_cast<f32>(q9) / 511.0f * 2.0f - 1.0f) * kInvSqrt2;
            comps[i] = v;
            sum_sq += v * v;
            shift -= 9u;
        }
        comps[max_idx] = std::sqrt(max_val(0.0f, 1.0f - sum_sq));
        return normalize({comps[0], comps[1], comps[2], comps[3]});
    }
};

// Column-major 4x4 matrix matching Vulkan / Slang conventions.
struct Mat4 {
    f32 m[16] = {};

    static Mat4 identity() {
        Mat4 r{};
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }

    Mat4 operator*(const Mat4& b) const {
        Mat4 r{};
        for (int c = 0; c < 4; ++c) {
            for (int row = 0; row < 4; ++row) {
                r.m[c * 4 + row] =
                    m[0 * 4 + row] * b.m[c * 4 + 0] +
                    m[1 * 4 + row] * b.m[c * 4 + 1] +
                    m[2 * 4 + row] * b.m[c * 4 + 2] +
                    m[3 * 4 + row] * b.m[c * 4 + 3];
            }
        }
        return r;
    }

    Vec4 mul(const Vec4& v) const {
        return {
            m[0] * v.x + m[4] * v.y + m[8]  * v.z + m[12] * v.w,
            m[1] * v.x + m[5] * v.y + m[9]  * v.z + m[13] * v.w,
            m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
            m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w,
        };
    }

    // View matrix from camera position + orientation quaternion.
    static Mat4 view_from_pos_quat(const Vec3& pos, const Quat& rot) {
        Vec3 r = rot.right();
        Vec3 u = rot.up();
        Vec3 f = rot.forward();
        Vec3 b = -f;  // +Z points out of the screen in RH camera space.

        Mat4 v = identity();
        v.m[0] = r.x; v.m[4] = r.y; v.m[8]  = r.z; v.m[12] = -dot(r, pos);
        v.m[1] = u.x; v.m[5] = u.y; v.m[9]  = u.z; v.m[13] = -dot(u, pos);
        v.m[2] = b.x; v.m[6] = b.y; v.m[10] = b.z; v.m[14] = -dot(b, pos);
        return v;
    }

    // Vulkan clip space (Y-down, Z in [0, 1]) Reverse-Z infinite far plane for ultra-crisp depth.
    static Mat4 perspective_vk_reverse_z(f32 fov_y_deg, f32 aspect, f32 near_z) {
        f32 f = 1.0f / std::tan(fov_y_deg * kDeg2Rad * 0.5f);
        Mat4 p{};
        p.m[0]  = f / aspect;
        p.m[5]  = -f;       // Vulkan NDC Y points downward.
        p.m[10] = 0.0f;     // Reverse-Z infinite far plane maps z=-near -> 1.0, z=-inf -> 0.0.
        p.m[11] = -1.0f;
        p.m[14] = near_z;
        return p;
    }

    // Apple Metal / DirectX 12 clip space (Y-up, Z in [0, 1]) Reverse-Z infinite far plane.
    static Mat4 perspective_metal_reverse_z(f32 fov_y_deg, f32 aspect, f32 near_z) {
        f32 f = 1.0f / std::tan(fov_y_deg * kDeg2Rad * 0.5f);
        Mat4 p{};
        p.m[0]  = f / aspect;
        p.m[5]  = f;        // Metal / DX12 NDC Y points upward.
        p.m[10] = 0.0f;
        p.m[11] = -1.0f;
        p.m[14] = near_z;
        return p;
    }

    // Builds world-space ray matrix mapping NDC (x, y, 0, 1) -> world ray direction for procedural skybox.
    static Mat4 sky_ray_matrix(const Quat& rot, f32 fov_y_deg, f32 aspect, bool flip_y_for_vk) {
        f32 tan_half = std::tan(fov_y_deg * kDeg2Rad * 0.5f);
        Vec3 r = rot.right() * (tan_half * aspect);
        Vec3 u = rot.up() * (flip_y_for_vk ? -tan_half : tan_half);
        Vec3 f = rot.forward();
        Mat4 res = identity();
        res.m[0] = r.x; res.m[1] = r.y; res.m[2]  = r.z; res.m[3]  = 0.0f;
        res.m[4] = u.x; res.m[5] = u.y; res.m[6]  = u.z; res.m[7]  = 0.0f;
        res.m[8] = f.x; res.m[9] = f.y; res.m[10] = f.z; res.m[11] = 0.0f;
        return res;
    }
};

}  // namespace cd
