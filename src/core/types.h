#pragma once

#include <cstddef>
#include <cstdint>

namespace cd {

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i8  = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using f32 = float;
using f64 = double;

constexpr f32 kPi      = 3.14159265358979323846f;
constexpr f32 kTwoPi   = 6.28318530717958647692f;
constexpr f32 kHalfPi  = 1.57079632679489661923f;
constexpr f32 kDeg2Rad = kPi / 180.0f;
constexpr f32 kRad2Deg = 180.0f / kPi;

// Fixed deterministic simulation cadence (locked in M2 spec: 60 Hz).
constexpr u32 kSimTickHz = 60;
constexpr f32 kSimDt     = 1.0f / static_cast<f32>(kSimTickHz);

// Strict level separation: a level is ALWAYS either On-Foot FPS or Pure 6DoF Flight.
enum class LevelMode : u8 {
    OnFootFPS  = 0,
    Flight6DoF = 1,
};

template <typename T>
constexpr T clamp_val(T v, T lo, T hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

template <typename T>
constexpr T min_val(T a, T b) {
    return a < b ? a : b;
}

template <typename T>
constexpr T max_val(T a, T b) {
    return a > b ? a : b;
}

template <typename T>
constexpr T lerp_val(T a, T b, f32 t) {
    return a + (b - a) * t;
}

}  // namespace cd
