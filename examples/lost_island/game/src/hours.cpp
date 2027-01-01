#include "game.hpp"

#include "engine/light.hpp"

namespace hours {

namespace {

constexpr light::Hour kAll[kHours] = {
    // what colours are multiplied with, haze, sky, zenith, on whoever moves: all around, and the sun; where that is; stars
    {{54, 62, 80}, {62, 72, 86}, {46, 54, 68}, {24, 30, 42}, {50, 54, 66}, {40, 44, 54}, 2600, 700, 0},          // the storm
    {{128, 128, 128}, {196, 214, 206}, {128, 190, 220}, {52, 116, 190}, {80, 76, 78}, {98, 90, 74}, 2600, 600, 0}, // morning
    {{136, 124, 104}, {230, 206, 160}, {172, 192, 194}, {76, 124, 178}, {82, 72, 66}, {106, 88, 58}, 3000, 380, 0}, // afternoon
    {{118, 86, 90}, {236, 146, 100}, {180, 104, 120}, {64, 54, 108}, {66, 54, 66}, {100, 60, 38}, 3080, 90, 30},   // dusk
    {{62, 80, 114}, {42, 62, 98}, {24, 40, 78}, {8, 14, 42}, {46, 56, 82}, {46, 58, 82}, 500, 420, 255},           // night
    {{124, 112, 110}, {250, 200, 160}, {184, 184, 208}, {86, 118, 182}, {76, 70, 78}, {104, 82, 62}, 900, 70, 20},  // dawn
};

struct State {
    light::Hour from, to, now;
    u32         hour, steps, passed;
} state;

} // namespace

void turn(u32 hour, u32 steps) {
    state.hour   = hour;
    state.from   = state.now;
    state.to     = kAll[hour];
    state.steps  = steps;
    state.passed = 0;
    if (steps == 0) {
        state.now = state.to;
        light::set(state.now, true);
    }
}

void step() {
    if (state.passed >= state.steps)
        return;
    ++state.passed;
    // The colours take eight pictures to follow.
    if (state.passed % 8 != 0 && state.passed != state.steps)
        return;
    state.now = light::between(state.from, state.to, static_cast<s32>(state.passed * 4096 / state.steps));
    if (state.passed == state.steps)
        state.now = state.to;
    light::set(state.now);
}

bool dark() { return (state.hour == kNight || state.hour == kDusk) && state.passed * 2 >= state.steps; }
u32  now() { return state.hour; }

} // namespace hours
