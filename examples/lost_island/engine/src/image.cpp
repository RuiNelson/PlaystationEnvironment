#include "engine/image.hpp"

#include "engine/draw.hpp"

namespace image {

namespace {

// Beside the letters; the colours are under it.
constexpr u32 kX = gpu::kFreeX + 64, kY = 0, kColorY = 128;
constexpr u32 kAtOnce = 24; ///< lines in one picture: 3 KB

struct State {
    const Image *image;
    u32          sent; ///< lines; the colours come first
    bool         ready;
} state;

/// A piece of VRAM, as a command with all its points: 255 words at most.
void copy(const u16 *points, u32 x, u32 y, u32 wide, u32 high) {
    const u32  words = wide * high / 2;
    u32 *const p     = gpu::add(3 + words, draw::kSlots - 1);
    p[0]             = 0xA0000000;
    p[1]             = y << 16 | x;
    p[2]             = high << 16 | wide;
    const u32 *const from = reinterpret_cast<const u32 *>(points);
    for (u32 i = 0; i < words; ++i)
        p[3 + i] = from[i];
}

} // namespace

void start() { state = {}; }

void show(const Image *image) {
    if (state.image == image)
        return;
    state = {image, 0, false};
}
bool ready() { return state.ready; }
u32  look(u32 set) { return (kX / 64) << 16 | (kColorY + set) << 6 | kX / 16; }

void send() {
    if (!state.image || state.ready)
        return;
    const Image &image = *state.image;
    if (state.sent == 0)
        for (u32 i = 0; i < image.sets; ++i)
            copy(image.colors() + i * 16, kX, kColorY + i, 16, 1);
    const u32 rows = 480 / image.wide; // that fit into one command
    for (u32 left = kAtOnce; left != 0 && state.sent < image.high;) {
        const u32 high = least(least(rows & ~1u, left), image.high - state.sent);
        copy(image.points() + state.sent * image.wide, kX, kY + state.sent, image.wide, high);
        state.sent += high;
        left -= high;
    }
    state.ready = state.sent == image.high;
}

} // namespace image
