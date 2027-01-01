#include "game.hpp"

#include "engine/draw.hpp"

namespace talk {

namespace {
constexpr u32 kMost = 4;
struct Line {
    const char *text;
    u32         steps;
};
struct State {
    Line lines[kMost];
    u32  first, count, passed;
} state;
} // namespace

void say(const char *text, u32 steps) {
    for (u32 i = 0; i < state.count; ++i)
        if (state.lines[(state.first + i) % kMost].text == text)
            return;
    if (state.count == kMost)
        return;
    state.lines[(state.first + state.count++) % kMost] = {text, steps};
}

void step() {
    if (state.count == 0)
        return;
    if (++state.passed >= state.lines[state.first].steps) {
        state.first  = (state.first + 1) % kMost;
        state.passed = 0;
        --state.count;
    }
}

void clear() { state = {}; }
bool silent() { return state.count == 0; }

void draw() {
    if (state.count == 0)
        return;
    const char *const text = state.lines[state.first].text;
    s32 rows = 1, wide = text::width(text);
    for (const char *at = text; *at != 0; ++at)
        if (*at == '\n') {
            ++rows;
            wide = most(wide, text::width(at + 1));
        }
    const s32 top = 218 - rows * 11;
    s32 y = top;
    for (const char *at = text;; ++at) {
        // Each line by itself, in the middle.
        char  line[64];
        u32   length = 0;
        while (*at != 0 && *at != '\n' && length < sizeof line - 1)
            line[length++] = *at++;
        line[length] = 0;
        text::centred(gpu::kWidth / 2, y, line);
        y += 11;
        if (*at == 0)
            break;
    }
    draw::box(gpu::kWidth / 2 - wide / 2 - 6, top - 5, wide + 12, rows * 11 + 8, 0x201810, true);
}

} // namespace talk
