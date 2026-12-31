/**
 * @file Capture.cpp
 * @brief Pictures and VRAM as images, for PNG files.
 */

#include "system/graphics/Capture.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <string>

namespace {

constexpr Color kBlack{0, 0, 0, 255};
constexpr Color kWhite{255, 255, 255, 255};
constexpr Color kMagenta{255, 0, 255, 255};
constexpr Color kGreen{0, 255, 0, 255};

void put(Image &image, int x, int y, Color colour) {
    const ImageSize size = image.getSize();
    if (x < 0 || y < 0 || x >= size.width || y >= size.height)
        return;
    auto *pixel = static_cast<p_byte *>(image.getRawBuffer()) + 3 * (y * size.width + x);
    pixel[0]    = colour.r;
    pixel[1]    = colour.g;
    pixel[2]    = colour.b;
}

void outline(Image &image, int left, int top, int right, int bottom, Color colour) {
    for (int x = left; x <= right; ++x) {
        put(image, x, top, colour);
        put(image, x, bottom, colour);
    }
    for (int y = top; y <= bottom; ++y) {
        put(image, left, y, colour);
        put(image, right, y, colour);
    }
}

std::string text(const char *format, ...) {
    char    line[160];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);
    return line;
}

} // namespace

Image pictureImage(const Picture &picture) {
    Image image(ImageSize{std::max(picture.width, 1), std::max(picture.height, 1)}, kBlack);
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) {
            const std::uint32_t pixel = picture.pixels[static_cast<std::size_t>(y * picture.width + x)];
            put(image, x, y,
                Color{static_cast<p_byte>(pixel >> 16), static_cast<p_byte>(pixel >> 8), static_cast<p_byte>(pixel), 255});
        }
    return image;
}

Image vramImage(const GPU &gpu) {
    Image      image(ImageSize{VRAM::kWidth, VRAM::kHeight}, kBlack);
    const auto expand = [](unsigned five) { return static_cast<p_byte>(five << 3 | five >> 2); };
    for (unsigned y = 0; y < VRAM::kHeight; ++y)
        for (unsigned x = 0; x < VRAM::kWidth; ++x) {
            const unsigned pixel = gpu.vram().at(x, y);
            put(image, static_cast<int>(x), static_cast<int>(y),
                Color{expand(pixel & 31), expand(pixel >> 5 & 31), expand(pixel >> 10 & 31), 255});
        }

    const DrawSettings    &draw = gpu.drawSettings();
    const GPU::DisplayArea area = gpu.displayArea();
    // A 24-bit dot takes a pixel and a half of VRAM.
    const int width = static_cast<int>(area.trueColor ? area.width * 3 / 2 : area.width);
    outline(image, draw.left, draw.top, draw.right, draw.bottom, kGreen);
    outline(image, static_cast<int>(area.x), static_cast<int>(area.y), static_cast<int>(area.x) + width - 1,
            static_cast<int>(area.y + area.height) - 1, kMagenta);

    for (const std::string &line :
         {text("STATUS %08X  DISPLAY %u,%u %ux%u%s%s", static_cast<unsigned>(gpu.status()), area.x, area.y, area.width,
               area.height, area.trueColor ? " 24-BIT" : "", area.enabled ? "" : " OFF"),
          text("DRAW AREA %d,%d TO %d,%d  OFFSET %d,%d  MASK SET %d CHECK %d", draw.left, draw.top, draw.right, draw.bottom,
               draw.offsetX, draw.offsetY, draw.setMask, draw.checkMask),
          text("TEXTURE PAGE %u,%u DEPTH %u BLEND %d DITHER %d  WINDOW MASK %u,%u OFFSET %u,%u", draw.pageX, draw.pageY,
               draw.textureDepth, static_cast<int>(draw.blend), draw.dither, draw.windowMaskX, draw.windowMaskY,
               draw.windowOffsetX, draw.windowOffsetY)})
        image = Image::joinVertically(image, Image(line, kBlack, kWhite), 4, kBlack);
    return image;
}
