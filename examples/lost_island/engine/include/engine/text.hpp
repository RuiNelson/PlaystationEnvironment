#pragma once

#include "maths.hpp"

/// Letters over the picture: from the space to the tilde, each as wide as it needs, 8 high.
namespace text {

/// Puts the letters into VRAM.
void start();

constexpr u32 kWhite = 0x808080, kGold = 0x4090A0, kDim = 0x505050; ///< 0x80 is full

/// Returns where the next letter would go. Lines are 11 apart after a '\n'.
s32 write(s32 x, s32 y, const char *text, u32 color = kWhite);
void centred(s32 x, s32 y, const char *text, u32 color = kWhite);
s32  width(const char *text); ///< of its first line
/// Made of squares of so many points, for a title; the middle of its first line is at x.
void large(s32 x, s32 y, const char *text, s32 size, u32 color);

/// The cost of the picture before, and what was drawn, in a corner.
void meters();

} // namespace text
