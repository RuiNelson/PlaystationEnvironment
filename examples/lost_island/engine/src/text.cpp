#include "engine/text.hpp"

#include "engine/draw.hpp"
#include "font.hpp"

#include "clib/text.h"

namespace text {

namespace {

// In 4 bits: 32 letters a row, of 8 by 10 with their outline.
constexpr u32 kFontX = gpu::kFreeX, kFontY = 0, kColorX = gpu::kFreeX, kColorY = 32;
constexpr u32 kPage = kFontX / 64, kClut = kColorY << 6 | kColorX / 16;

constexpr s32 kLayers[] = {0, 2}; ///< of large letters: how far to the side

u8 first[95], wide[95]; ///< of each letter: its leftmost column, and how many it has

} // namespace

void start() {
    const u32  mark   = hw::allocated();
    u16 *const pixels = hw::allocate<u16>(64 * 32);
    for (u32 letter = 0; letter < 95; ++letter) {
        u32 used = 0;
        for (const u8 row : kFont[letter])
            used |= row;
        u32 from = 0, to = 8;
        while (from < 7 && (used >> from & 1) == 0)
            ++from;
        while (to > from + 1 && (used >> (to - 1) & 1) == 0)
            --to;
        first[letter] = static_cast<u8>(used == 0 ? 0 : from);
        wide[letter]  = static_cast<u8>(used == 0 ? 3 : to - from);
        const auto lit = [&](s32 x, s32 y) {
            return x >= 0 && x < wide[letter] && y >= 0 && y < 8 && used != 0 && (kFont[letter][y] >> (static_cast<u32>(x) + from) & 1) != 0;
        };
        for (s32 y = 0; y < 10; ++y)
            for (s32 x = 0; x < 8; ++x) {
                bool edge = false;
                for (s32 dy = -1; dy <= 1; ++dy)
                    for (s32 dx = -1; dx <= 1; ++dx)
                        edge |= lit(x + dx, y - 1 + dy);
                const u32 color = lit(x, y - 1) ? 1 : edge ? 2 : 0;
                pixels[(letter / 32 * 10 + static_cast<u32>(y)) * 64 + letter % 32 * 2 + static_cast<u32>(x) / 4] |= static_cast<u16>(color << (x % 4 * 4));
            }
    }
    gpu::upload(pixels, kFontX, kFontY, 64, 32);
    u16 *const colors = hw::allocate<u16>(16 * 2);
    colors[1]         = 0x7FFF;
    colors[2]         = 0x0421;
    gpu::upload(colors, kColorX, kColorY, 16, 2);
    hw::release(mark);
}

s32 write(s32 x, s32 y, const char *text, u32 color) {
    const s32 left = x;
    // Within a slot the last one added is drawn first, so the page goes in at the end.
    for (; *text != 0; ++text) {
        if (*text == '\n') {
            x = left;
            y += 11;
            continue;
        }
        const u32 letter = static_cast<u32>(*text) - 32;
        if (letter >= 95 || gpu::full(64))
            continue;
        if (letter != 0) {
            u32 *const p = gpu::add(4, draw::kText);
            p[0]         = 0x64000000 | color;
            p[1]         = static_cast<u32>(y - 1) << 16 | (static_cast<u32>(x) & 0xFFFF);
            p[2]         = kClut << 16 | letter / 32 * 10 << 8 | letter % 32 * 8;
            p[3]         = 10 << 16 | least(wide[letter] + 1, 8);
        }
        x += wide[letter] + 1;
    }
    *gpu::add(1, draw::kText) = 0xE1000400 | kPage;
    return x;
}

s32 width(const char *text) {
    s32 sum = 0;
    for (; *text != 0 && *text != '\n'; ++text) {
        const u32 letter = static_cast<u32>(*text) - 32;
        sum += letter < 95 ? wide[letter] + 1 : 0;
    }
    return sum;
}

void centred(s32 x, s32 y, const char *text, u32 color) { write(x - width(text) / 2, y, text, color); }

void large(s32 x, s32 y, const char *text, s32 size, u32 color) {
    x -= width(text) * size / 2;
    // The shadow first: what comes last lies lowest.
    for (const s32 off : kLayers) {
        s32 at = x + off;
        for (const char *one = text; *one != 0; ++one) {
            const u32 letter = static_cast<u32>(*one) - 32;
            if (letter >= 95)
                continue;
            for (s32 row = 0; row < 8; ++row) {
                // Points beside each other make one box.
                u32 points = kFont[letter][row] >> first[letter];
                for (s32 column = 0; points != 0;) {
                    while ((points & 1) == 0) {
                        points >>= 1;
                        ++column;
                    }
                    s32 run = 0;
                    while ((points & 1) != 0) {
                        points >>= 1;
                        ++run;
                    }
                    if (!gpu::full(8))
                        draw::box(at + column * size, y + off + row * size, run * size, size, off != 0 ? 0x302010 : color, false, draw::kText);
                    column += run;
                }
            }
            at += (wide[letter] + 1) * size;
        }
    }
}

void meters() {
    static u32     late, lateBefore, ticks;
    const hw::Load load = gpu::load(draw::work);
    if (ticks++ % 30 == 0) {
        late       = gpu::late() - lateBefore;
        lateBefore = gpu::late();
    }
    char line[64];
    const auto percent = [](u32 lines) { return static_cast<s32>(lines * 100 / (2 * hw::kLinesPerField)); };
    ec_format(line, sizeof line, "cpu %3d%%  gpu %3d%%  late %d", percent(load.cpu), percent(load.gpu), static_cast<s32>(late));
    write(8, 44, line, load.cpu > 2 * hw::kLinesPerField || load.gpu > 2 * hw::kLinesPerField ? 0x4050A0 : kWhite);
    ec_format(line, sizeof line, "%d points  %d faces  %d cut  %d KB left", static_cast<s32>(draw::work.points), static_cast<s32>(draw::work.faces),
              static_cast<s32>(draw::work.careful), static_cast<s32>(hw::unallocated() / 1024));
    write(8, 55, line, kDim);
}

} // namespace text
