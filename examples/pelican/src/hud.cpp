#include "hud.hpp"

#include "draw.hpp"
#include "system.hpp"
#include "util/font/FontData.hpp" // the library's, which is in the public domain

namespace hud {

namespace {

// Under the picture: 64 letters from the space on, 32 a row, of 8 by 16.
constexpr u32 kFontX = 512, kFontY = 480, kColorX = 512 + 64, kColorY = 480;
constexpr u32 kPage = kFontX / 64 | 1 << 4, kClut = kColorY << 6 | kColorX / 16;

u32 position(s32 x, s32 y) { return static_cast<u32>(y) << 16 | (static_cast<u32>(x) & 0xFFFF); }

} // namespace

void start() {
    const u32  mark   = hw::allocated();
    u16 *const pixels = hw::allocate<u16>(64 * 32);
    for (u32 letter = 0; letter < 64; ++letter)
        for (u32 row = 0; row < 16; ++row)
            for (u32 column = 0; column < 8; ++column) {
                const auto lit = [letter](s32 x, s32 y) {
                    return x >= 0 && x < 8 && y >= 0 && y < 16 && (font8x8_basic[letter][y / 2] >> x & 1) != 0;
                };
                const s32 x = static_cast<s32>(column), y = static_cast<s32>(row);
                const u32 color = lit(x, y) ? 1 : lit(x - 1, y - 1) || lit(x - 1, y - 2) ? 2 : 0; // and a shadow
                pixels[(letter / 32 * 16 + row) * 64 + letter % 32 * 2 + column / 4] |= static_cast<u16>(color << (column % 4 * 4));
            }
    hw::flush(pixels, 64 * 32 * 2);
    video::upload(pixels, kFontX, kFontY, 64, 32);
    u16 *const colors = hw::allocate<u16>(16 * 2);
    colors[1]         = 0x7FFF;
    colors[2]         = 0x8000;
    hw::flush(colors, 64);
    video::upload(colors, kColorX, kColorY, 16, 2);
    hw::release(mark);
}

void text(s32 x, s32 y, const char *text, u32 color) {
    // Within a slot the last one added is drawn first, so the page goes in at the end.
    for (; *text != 0; ++text, x += 8) {
        const u32 letter = static_cast<u32>(*text) - 32;
        if (letter == 0 || letter >= 64)
            continue;
        u32 *const p = draw::add(4, draw::kText);
        p[0]         = 0x64000000 | color;
        p[1]         = position(x, y);
        p[2]         = kClut << 16 | (224 + letter / 32 * 16) << 8 | letter % 32 * 8;
        p[3]         = 16 << 16 | 8;
    }
    *draw::add(1, draw::kText) = 0xE1000000 | kPage;
}

void number(s32 x, s32 y, u32 value, u32 digits, u32 color) {
    char  out[12];
    char *at = out + 11;
    *at      = 0;
    for (u32 i = 0; i < digits; ++i, value /= 10)
        *--at = value != 0 || i == 0 ? static_cast<char>('0' + value % 10) : ' ';
    text(x, y, at, color);
}

void box(s32 x, s32 y, s32 width, s32 height, u32 color, bool seeThrough) {
    u32 *const p = draw::add(3, draw::kText);
    p[0]         = (seeThrough ? 0x62000000 : 0x60000000) | color;
    p[1]         = position(x, y);
    p[2]         = position(width, height);
}

void loading(const char *line) {
    const auto gp0 = [](u32 word) { hw::write32(hw::kGP0, word); };
    hw::write32(hw::kGP1, 0x05000000);
    hw::write32(hw::kGP1, 0x06C60260);
    hw::write32(hw::kGP1, 0x07040010);
    hw::write32(hw::kGP1, 0x08000001); // 320x240
    gp0(0x02281404);
    gp0(0);
    gp0(480 << 16 | 640);
    gp0(0xE1000400 | kPage);
    gp0(0xE3000000);
    gp0(0xE4000000 | 239 << 10 | 319);
    gp0(0xE5000000);
    s32 x = 160 - widthOf(line) / 2;
    for (; *line != 0; ++line, x += 8) {
        const u32 letter = static_cast<u32>(*line) - 32;
        if (letter == 0 || letter >= 64)
            continue;
        gp0(0x64808080);
        gp0(position(x, 112));
        gp0(kClut << 16 | (224 + letter / 32 * 16) << 8 | letter % 32 * 8);
        gp0(16 << 16 | 8);
    }
    hw::write32(hw::kGP1, 0x03000000);
}

} // namespace hud
