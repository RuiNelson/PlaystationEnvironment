#pragma once

#include "hardware.hpp"

/// Whole numbers only: the console has no others. 4096 is one, and also a full turn.

constexpr s32 kOne = 4096;

namespace detail {
consteval double sine(double x) { // of -pi to pi
    double sum = 0, term = x;
    for (int i = 1; i < 24; i += 2) {
        sum += term;
        term *= -x * x / ((i + 1) * (i + 2));
    }
    return sum;
}
struct SineTable {
    s16 values[1025];
    consteval SineTable() : values() {
        for (int i = 0; i <= 1024; ++i)
            values[i] = static_cast<s16>(sine(i * 3.14159265358979323846 / 2048) * 4096 + 0.5);
    }
};
inline constexpr SineTable kSine;
} // namespace detail

constexpr s32 sine(s32 angle) {
    const u32 a = static_cast<u32>(angle) & 4095, part = a & 1023;
    switch (a >> 10) {
        case 0:  return detail::kSine.values[part];
        case 1:  return detail::kSine.values[1024 - part];
        case 2:  return -detail::kSine.values[part];
        default: return -detail::kSine.values[1024 - part];
    }
}
[[gnu::always_inline]] constexpr s32 cosine(s32 angle) { return sine(angle + 1024); }

[[gnu::always_inline]] constexpr s32 times(s32 a, s32 b) { return (a * b) >> 12; }
template <typename T> [[gnu::always_inline]] constexpr T least(T a, T b) { return a < b ? a : b; }
template <typename T> [[gnu::always_inline]] constexpr T most(T a, T b) { return a > b ? a : b; }
template <typename T> [[gnu::always_inline]] constexpr T limit(T value, T low, T high) { return value < low ? low : value > high ? high : value; }
[[gnu::always_inline]] constexpr s32 distance(s32 a) { return a < 0 ? -a : a; }

constexpr u32 root(u32 value) {
    u32 result = 0;
    for (u32 bit = 1u << 30; bit != 0; bit >>= 2) {
        if (value >= result + bit) {
            value -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
    }
    return result;
}

struct Vector {
    s32 x, y, z;
    constexpr Vector operator+(const Vector &o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vector operator-(const Vector &o) const { return {x - o.x, y - o.y, z - o.z}; }
};

/// Laid out as the GTE wants it.
struct Matrix {
    s16 m[9];
    s16 unused = 0;
};
static_assert(sizeof(Matrix) == 20);

constexpr Matrix kStraight = {{kOne, 0, 0, 0, kOne, 0, 0, 0, kOne}};

/// About the axis across a rider, which is how wheels, cranks and jaws turn: forwards.
constexpr Matrix rolled(s32 angle) {
    const s16 c = static_cast<s16>(cosine(angle)), s = static_cast<s16>(sine(angle));
    return {{c, static_cast<s16>(-s), 0, s, c, 0, 0, 0, kOne}};
}

namespace gte {

inline void rotation(const Matrix &a) {
    const u32 *const w = reinterpret_cast<const u32 *>(a.m);
    control<0>(w[0]);
    control<1>(w[1]);
    control<2>(w[2]);
    control<3>(w[3]);
    control<4>(static_cast<u32>(s32{a.m[8]}));
}
inline void translation(const Vector &t) {
    control<5>(static_cast<u32>(t.x));
    control<6>(static_cast<u32>(t.y));
    control<7>(static_cast<u32>(t.z));
}
/// The rotation that is set times a vector of 16-bit numbers.
template <u32 C = kRotate>
inline Vector rotate(s32 x, s32 y, s32 z) {
    set<0>((static_cast<u32>(x) & 0xFFFF) | static_cast<u32>(y) << 16);
    set<1>(static_cast<u32>(z));
    run<C>();
    return {static_cast<s32>(get<25>()), static_cast<s32>(get<26>()), static_cast<s32>(get<27>())};
}
/// The rotation that is set times b.
inline Matrix product(const Matrix &b) {
    Matrix out;
    for (int i = 0; i < 3; ++i) {
        const Vector column = rotate(b.m[i], b.m[3 + i], b.m[6 + i]);
        out.m[i]     = static_cast<s16>(column.x);
        out.m[3 + i] = static_cast<s16>(column.y);
        out.m[6 + i] = static_cast<s16>(column.z);
    }
    return out;
}

} // namespace gte
