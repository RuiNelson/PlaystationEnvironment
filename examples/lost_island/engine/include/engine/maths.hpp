#pragma once

#include "hw/gte.hpp"

#include "clib/numbers.h"

/**
 * Whole numbers only. 4096 is one, and also a full turn.
 *
 * The world's axes are the GTE's: x to the east, y DOWN, z to the north. So higher places have
 * smaller y, and the sea is at 0. Places are in 4096ths of a metre; the island's own data and
 * what the GTE gets are in 256ths. A heading of 0 looks north, and 1024 east.
 */

constexpr s32 kOne   = 4096;
constexpr s32 kMetre = 4096;

[[gnu::always_inline]] constexpr s32 times(s32 a, s32 b) { return (a * b) >> 12; }
template <typename T> [[gnu::always_inline]] constexpr T least(T a, T b) { return a < b ? a : b; }
template <typename T> [[gnu::always_inline]] constexpr T most(T a, T b) { return a > b ? a : b; }
template <typename T> [[gnu::always_inline]] constexpr T limit(T value, T low, T high) { return value < low ? low : value > high ? high : value; }
[[gnu::always_inline]] constexpr s32 distance(s32 a) { return a < 0 ? -a : a; }
/// From a to b, by part of 4096.
[[gnu::always_inline]] constexpr s32 between(s32 a, s32 b, s32 part) { return a + times(b - a, part); }
/// The shortest way from one angle to another, -2048 to 2047.
[[gnu::always_inline]] constexpr s32 turn(s32 from, s32 to) { return ((to - from + 2048) & 4095) - 2048; }
/// Nearer to a goal, by @p step at most.
constexpr s32 approach(s32 value, s32 goal, s32 step) {
    return value < goal ? least(value + step, goal) : most(value - step, goal);
}

struct Vector {
    s32 x, y, z;
    constexpr Vector operator+(const Vector &o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vector operator-(const Vector &o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vector operator>>(u32 shift) const { return {x >> shift, y >> shift, z >> shift}; }
    constexpr Vector operator<<(u32 shift) const { return {x << shift, y << shift, z << shift}; }
};

/// A step of some length in a heading.
inline Vector ahead(s32 heading, s32 length) { return {times(ec_sine(heading), length), 0, times(ec_cosine(heading), length)}; }
inline s32    heading(const Vector &way) { return ec_angle(way.x, way.z); }

/// How long a way is on the map. Good to a few 4096ths of a metre up to 500 m.
inline s32 length(s32 x, s32 z) {
    x         = distance(x);
    z         = distance(z);
    u32 shift = 0;
    while ((x | z) >= 0x8000) {
        x >>= 1;
        z >>= 1;
        ++shift;
    }
    return static_cast<s32>(ec_root(static_cast<u32>(x * x) + static_cast<u32>(z * z)) << shift);
}

/// Laid out as the GTE wants it.
struct Matrix {
    s16 m[9];
    s16 unused = 0;
};
static_assert(sizeof(Matrix) == 20);

constexpr Matrix kStraight = {{kOne, 0, 0, 0, kOne, 0, 0, 0, kOne}};

/// Something that stands upright and looks to a heading.
inline Matrix upright(s32 heading, s32 size = kOne) {
    const s16 c = static_cast<s16>(times(ec_cosine(heading), size)), s = static_cast<s16>(times(ec_sine(heading), size));
    return {{c, 0, s, 0, static_cast<s16>(size), 0, static_cast<s16>(-s), 0, c}};
}
/// The world as it is seen by someone who looks to a heading, and down by an angle.
inline Matrix view(s32 heading, s32 down) {
    const s32 c = ec_cosine(heading), s = ec_sine(heading), cp = ec_cosine(down), sp = ec_sine(down);
    return {{static_cast<s16>(c), 0, static_cast<s16>(-s), static_cast<s16>(-times(s, sp)), static_cast<s16>(cp), static_cast<s16>(-times(c, sp)),
             static_cast<s16>(times(s, cp)), static_cast<s16>(sp), static_cast<s16>(times(c, cp))}};
}
/// Turned about x, then y, then z.
inline Matrix turned(s32 x, s32 y, s32 z) {
    const s32 cx = ec_cosine(x), sx = ec_sine(x), cy = ec_cosine(y), sy = ec_sine(y), cz = ec_cosine(z), sz = ec_sine(z);
    const s32 sxsy = times(sx, sy), cxsy = times(cx, sy);
    return {{static_cast<s16>(times(cy, cz)), static_cast<s16>(times(sxsy, cz) - times(cx, sz)), static_cast<s16>(times(cxsy, cz) + times(sx, sz)),
             static_cast<s16>(times(cy, sz)), static_cast<s16>(times(sxsy, sz) + times(cx, cz)), static_cast<s16>(times(cxsy, sz) - times(sx, cz)),
             static_cast<s16>(-sy), static_cast<s16>(times(sx, cy)), static_cast<s16>(times(cx, cy))}};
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
