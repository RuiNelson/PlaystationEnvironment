#pragma once

#include "hardware.hpp"

/// Letters and bars over the picture.
namespace hud {

void start();
/// Text at 8 by 16 pixels a letter, capitals only.
void text(s32 x, s32 y, const char *text, u32 color = 0x808080);
void number(s32 x, s32 y, u32 value, u32 digits, u32 color = 0x808080);
void box(s32 x, s32 y, s32 width, s32 height, u32 color, bool seeThrough);
constexpr s32 widthOf(const char *text) {
    s32 width = 0;
    while (*text++ != 0)
        width += 8;
    return width;
}

/// A page with one line, before there is anything else to show.
void loading(const char *line);

} // namespace hud
