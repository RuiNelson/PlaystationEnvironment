// Works out what a picture would cost a console. The library draws at once and a PC's CPU is a
// thousand times faster, so nothing can be measured here. The figures for drawing are the ones
// that Beetle PSX goes by, and those for the CPU come from the pelican example, whose loops these are.

#include "hw/machine.hpp"

#include <algorithm>
#include <array>

namespace {

constexpr double kPerLine = 2 * 33868800.0 / 59.826 / 263; ///< the GPU's units: two in each of the CPU's cycles

struct Spot {
    int x, y;
};

/// Pixels inside the picture.
double pixels(const Spot &a, const Spot &b, const Spot &c) {
    std::array<Spot, 3> p = {a, b, c};
    std::ranges::sort(p, {}, &Spot::y);
    if (p[2].y - p[0].y >= 512 || std::max({a.x, b.x, c.x}) - std::min({a.x, b.x, c.x}) >= 1024 || p[2].y == p[0].y)
        return 0;
    double     sum = 0;
    const auto at  = [](const Spot &from, const Spot &to, int y) {
        return to.y == from.y ? from.x : from.x + static_cast<double>(to.x - from.x) * (y - from.y) / (to.y - from.y);
    };
    for (int y = std::max(p[0].y, 0); y < std::min(p[2].y, 240); ++y) {
        const double one = at(p[0], p[2], y), other = y < p[1].y ? at(p[0], p[1], y) : at(p[1], p[2], y);
        sum += std::max(0.0, std::min(std::max(one, other), 320.0) - std::max(std::min(one, other), 0.0));
    }
    return sum;
}

} // namespace

namespace {

u32 lastLines = 0; ///< of the list that was drawn last

u32 gpuLines(u32 list) {
    double     cost = 0;
    auto      &bus  = hw::environment->memory();
    const auto spot = [](p_word word) { return Spot{static_cast<std::int16_t>(word << 5) >> 5, static_cast<std::int16_t>(word >> 16 << 5) >> 5}; };
    for (unsigned nodes = 0; nodes < 40000; ++nodes) {
        const p_word head = bus.loadRAMWord(list);
        const auto   word = [&](u32 i) { return bus.loadRAMWord(list + 4 + 4 * i); };
        const u32    size = head >> 24;
        cost += 2 * (1 + size); // to read it
        if (size != 0) {
            const u32  command = word(0) >> 24;
            const bool textured = (command & 4) != 0, blended = (command & 2) != 0;
            if (command >> 5 == 1) {
                const bool   four = (command & 8) != 0, shaded = (command & 16) != 0;
                const u32    stride = 1u + textured + shaded;
                const double setup  = shaded && textured ? 450 : shaded ? 288 : textured ? 180 : 0;
                const double each   = textured ? 2.5 : shaded ? 2 : blended ? 1.5 : 1; // some of the texture is not in the cache
                std::array<Spot, 4> p{};
                for (u32 i = 0; i < (four ? 4u : 3u); ++i)
                    p[i] = spot(word(1 + i * stride));
                cost += 82 + setup + each * pixels(p[0], p[1], p[2]);
                if (four)
                    cost += 46 + setup + each * pixels(p[1], p[2], p[3]);
            } else if (command >> 5 == 3) {
                const u32 area = (command >> 3 & 3) == 0 ? (word(textured ? 3 : 2) & 0x3FF) * (word(textured ? 3 : 2) >> 16 & 0x1FF) : 0;
                cost += 16 + area * (blended ? 1.5 : 1.0);
            } else if (command == 2) {
                cost += 46 + (word(2) >> 16) * 48.0; // sixteen pixels at once
            }
        }
        if ((head & 0x800000) != 0)
            break;
        list = head & 0x1FFFFC;
    }
    return static_cast<u32>(cost / kPerLine);
}

} // namespace

hw::Load hw::load(const Load &, const Work &work) {
    const double cycles = 46000 + work.points * 47.0 + work.faces * 290.0 + work.careful * 2000.0 + work.other;
    return {static_cast<u32>(cycles / (33868800.0 / 59.826 / 263)), lastLines};
}

// Now, because the list may be made anew before anybody asks.
void hw::drawn(u32 list) { lastLines = gpuLines(list); }
