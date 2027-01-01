#pragma once

#include "maths.hpp"

/// Small things that fly about for a moment: dust, leaves, drops, light.
namespace sparks {

struct Kind {
    u32 color;    ///< 0xBBGGRR
    u8  life;     ///< in steps
    u8  size;     ///< in 128ths of a metre
    s16 weight;   ///< how much faster it falls at each step, in 4096ths of a metre; less than 0 rises
    bool bright;  ///< makes brighter what is behind
};

void start();
/// So many, from a place to all sides, at @p speed a step at most.
void burst(const Vector &at, u32 count, s32 speed, const Kind &kind);
void step();
void draw();

} // namespace sparks
