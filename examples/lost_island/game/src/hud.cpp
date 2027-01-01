#include "game.hpp"

#include "engine/draw.hpp"

#include "clib/text.h"

namespace hud {

namespace {

const char *asked;

u32 at(s32 x, s32 y) { return static_cast<u32>(y) << 16 | (static_cast<u32>(x) & 0xFFFF); }

void quad(u32 color, u32 a, u32 b, u32 c, u32 d) {
    u32 *const p = gpu::add(5, draw::kFront);
    p[0]         = 0x28000000 | color;
    p[1]         = a;
    p[2]         = b;
    p[3]         = c;
    p[4]         = d;
}

void leaf(s32 x, s32 y, bool full) {
    // What comes last lies lowest.
    quad(full ? 0x60E098 : 0x505848, at(x + 2, y + 8), at(x + 3, y + 3), at(x + 7, y + 6), at(x + 10, y));
    quad(full ? 0x38A050 : 0x384038, at(x + 1, y + 9), at(x + 1, y + 3), at(x + 7, y + 8), at(x + 11, y - 1));
    quad(0x101810, at(x - 1, y + 11), at(x, y + 2), at(x + 8, y + 9), at(x + 13, y - 3));
}

void firefly(s32 x, s32 y, bool full) {
    draw::box(x + 1, y + 1, 4, 4, full ? 0x90F8FF : 0x405048);
    draw::box(x, y, 6, 6, full ? 0x20A0C8 : 0x283028);
    draw::box(x - 1, y - 1, 8, 8, 0x101810);
}

} // namespace

void prompt(const char *text) { asked = text; }

void draw() {
    for (s32 i = 0; i < progress.leaves; ++i)
        leaf(14 + i * 14, 14, i < girl.health);
    if (progress.has(Progress::kLight))
        for (s32 i = 0; i < tuning::kFireflies; ++i)
            firefly(16 + i * 11, 30, i < girl.magic);
    if (asked && talk::silent()) {
        const s32 wide = text::width(asked);
        text::write(gpu::kWidth / 2 - wide / 2, 204, asked);
        draw::box(gpu::kWidth / 2 - wide / 2 - 5, 200, wide + 10, 16, 0x201810, true);
    }
    asked = nullptr;
    // A mark over whom she watches.
    if (girl.target >= 0) {
        const Creature &c = creatures::all[girl.target];
        const s32 top = c.animal == Animal::Jaguar ? kMetre * 2 : c.height + kMetre * 7 / 10;
        s32 x, y, depth;
        if (draw::project({c.place.x, c.place.y - top, c.place.z}, x, y, depth)) {
            y += static_cast<s32>(game::steps >> 2 & 3);
            quad(0x30D0F8, at(x - 5, y - 7), at(x + 5, y - 7), at(x, y), at(x, y));
            quad(0x101010, at(x - 7, y - 8), at(x + 7, y - 8), at(x, y + 2), at(x, y + 2));
        }
    }
    if (const Creature *const beast = creatures::jaguar()) {
        if (jaguarFight::beaten())
            return;
        constexpr s32 kWide = 150, kLeft = gpu::kWidth - 16 - kWide;
        text::centred(kLeft + kWide / 2, 12, "SHADOW JAGUAR", text::kDim);
        for (s32 part = 1; part < 3; ++part) // where the next part of the fight begins
            draw::box(kLeft + part * kWide / 3, 24, 1, 6, 0x181010);
        draw::box(kLeft, 25, most(beast->health, 0) * kWide / tuning::kJaguarHealth, 4, beast->solid != 0 ? 0x40B0F0 : 0xA05080);
        draw::box(kLeft - 2, 23, kWide + 4, 8, 0x181010);
    }
}

} // namespace hud
