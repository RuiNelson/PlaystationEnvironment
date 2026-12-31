#pragma once

#include "maths.hpp"

/// The colours of the hour: how the island's own colours look now, near and in the haze.
namespace light {

struct Color {
    u8 r, g, b;
    constexpr u32 word() const { return static_cast<u32>(r | g << 8 | b << 16); }
};

struct Hour {
    Color tint;              ///< what the island's colours are multiplied with; 128 leaves them
    Color haze;              ///< and the sky at the horizon
    Color sky, zenith;       ///< above it, and at the top
    Color ambient, sun;      ///< on whoever moves; 128 is their own colour
    s16   sunHeading, sunHeight; ///< angles
    u8    stars;             ///< 0 to 255
};

constexpr u32 kLevels = 16; ///< of haze
constexpr s32 kClear  = 36 * 256; ///< nothing is hazy up to here
constexpr u32 kStep   = 11; ///< each level is so many bits of distance farther

/// @p palette: 256 words 0x00BBGGRR, which stay where they are.
void start(const u32 *palette);
/// Changes little by little over the next pictures, or at once.
void set(const Hour &hour, bool now = false);
/// The hour between two.
Hour between(const Hour &a, const Hour &b, s32 part);
const Hour &hour();
/// Once a picture: brings a part of the colours up to date.
void refresh();

/// 256 colours for each level, one level after the other.
const u32 *colors();
/// The level for something so far away, in 256ths of a metre.
[[gnu::always_inline]] inline u32 level(s32 depth) {
    const s32 l = (depth - kClear) >> kStep;
    return l < 0 ? 0 : l > static_cast<s32>(kLevels) - 1 ? kLevels - 1 : static_cast<u32>(l);
}
/// Some colour as it looks now.
u32 now(u32 color, u32 level);

} // namespace light
