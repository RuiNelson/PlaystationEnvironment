#include "engine/light.hpp"

#include "hw/machine.hpp"

namespace light {

namespace {

struct State {
    const u32 *palette;
    u32       *levels;
    Hour       hour;
    u32        next; ///< the level to bring up to date, or kLevels when all are
} state;

/// How much haze a level has.
constexpr s32 strength(u32 level) { return static_cast<s32>(level) * 200; } // 73% at the last

u32 tinted(u32 color, const Color &tint) {
    const u32 r = ((color & 255) * tint.r) >> 7, g = ((color >> 8 & 255) * tint.g) >> 7, b = ((color >> 16 & 255) * tint.b) >> 7;
    return least(r, 255u) | least(g, 255u) << 8 | least(b, 255u) << 16;
}

void far(const Color &color) {
    gte::control<21>(static_cast<u32>(color.r) << 4);
    gte::control<22>(static_cast<u32>(color.g) << 4);
    gte::control<23>(static_cast<u32>(color.b) << 4);
}

void make(u32 level) {
    if (level == 0) {
        for (u32 i = 0; i < 256; ++i)
            state.levels[i] = tinted(state.palette[i], state.hour.tint);
        return;
    }
    far(state.hour.haze);
    gte::set<8>(static_cast<u32>(strength(level)));
    gte::set<6>(0);
    const u32 *from = state.levels;
    u32       *to   = state.levels + level * 256;
    // Two too many: they fall into the next level, which is made after this one.
    for (u32 i = 0; i < 256; i += 3, from += 3, to += 3) {
        gte::load<20>(from);
        gte::load<21>(from + 1);
        gte::load<22>(from + 2);
        gte::run<gte::kDPCT>();
        gte::store<20>(to);
        gte::store<21>(to + 1);
        gte::store<22>(to + 2);
    }
}

Color mix(const Color &a, const Color &b, s32 part) {
    return {static_cast<u8>(::between(a.r, b.r, part)), static_cast<u8>(::between(a.g, b.g, part)), static_cast<u8>(::between(a.b, b.b, part))};
}

} // namespace

void start(const u32 *palette) {
    state         = {};
    state.palette = palette;
    state.levels  = hw::allocate<u32>(kLevels * 256 + 4);
    state.next    = kLevels;
}

void set(const Hour &hour, bool now) {
    state.hour = hour;
    if (state.next == kLevels)
        state.next = 0;
    if (now) {
        for (u32 i = 0; i < kLevels; ++i)
            make(i);
        state.next = kLevels;
    }
}

const Hour &hour() { return state.hour; }

void refresh() {
    for (u32 i = 0; i < 2 && state.next < kLevels; ++i)
        make(state.next++);
}

Hour between(const Hour &a, const Hour &b, s32 part) {
    return {mix(a.tint, b.tint, part), mix(a.haze, b.haze, part), mix(a.sky, b.sky, part), mix(a.zenith, b.zenith, part),
            mix(a.ambient, b.ambient, part), mix(a.sun, b.sun, part),
            static_cast<s16>(a.sunHeading + times(turn(a.sunHeading, b.sunHeading), part)), static_cast<s16>(::between(a.sunHeight, b.sunHeight, part)),
            static_cast<u8>(::between(a.stars, b.stars, part))};
}

const u32 *colors() { return state.levels; }

u32 now(u32 color, u32 level) {
    color = tinted(color, state.hour.tint);
    if (level == 0)
        return color;
    const Color c = mix({static_cast<u8>(color), static_cast<u8>(color >> 8), static_cast<u8>(color >> 16)}, state.hour.haze, strength(level));
    return c.word();
}

} // namespace light
