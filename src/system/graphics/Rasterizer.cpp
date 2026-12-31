/**
 * @file Rasterizer.cpp
 * @brief Triangles, rectangles, lines and block operations.
 */

#include "system/graphics/Rasterizer.hpp"

#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

constexpr int kDither[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};

/// Colours and texture coordinates carry this many bits of fraction.
constexpr int kFraction = 12;

constexpr std::int64_t floorDivide(std::int64_t a, std::int64_t b) { // b > 0
    return a / b - (a % b < 0 ? 1 : 0);
}
constexpr std::int64_t ceilDivide(std::int64_t a, std::int64_t b) { // b > 0
    return a / b + (a % b > 0 ? 1 : 0);
}

/// Eight bits to five, with the dither offset for the pixel already added.
constexpr int toFive(int value) {
    return std::clamp(value, 0, 255) >> 3;
}

/// A value that changes evenly over a triangle.
class Slope {
    public:
    Slope() = default;
    Slope(const std::array<Vertex, 3> &corner, const Vertex &reference, p_byte Vertex::*value, std::int64_t area) {
        const auto [a, b, c] = std::array{int{corner[0].*value}, int{corner[1].*value}, int{corner[2].*value}};
        const auto along     = [area](std::int64_t rise) { return static_cast<std::int32_t>(rise * (1 << kFraction) / area); };
        perX_  = along(std::int64_t{b - a} * (corner[2].y - corner[1].y) - std::int64_t{c - b} * (corner[1].y - corner[0].y));
        perY_  = along(std::int64_t{corner[1].x - corner[0].x} * (c - b) - std::int64_t{corner[2].x - corner[1].x} * (b - a));
        start_ = (int{reference.*value} << kFraction) + (1 << (kFraction - 1));
        x_     = reference.x;
        y_     = reference.y;
    }
    /// The value at a pixel, in eight bits.
    int at(int x, int y) const {
        const std::int64_t value = start_ + std::int64_t{perX_} * (x - x_) + std::int64_t{perY_} * (y - y_);
        return static_cast<int>(value >> kFraction & 0xFF);
    }

    private:
    std::int32_t perX_  = 0;
    std::int32_t perY_  = 0;
    std::int32_t start_ = 0;
    int          x_     = 0;
    int          y_     = 0;
};

} // namespace

p_half Rasterizer::texel(unsigned u, unsigned v, const Fill &fill) const {
    const unsigned y = settings.pageY + v;
    switch (settings.textureDepth) {
        case 0: {
            const unsigned index = vram_.at(settings.pageX + u / 4, y) >> (u % 4 * 4) & 0xF;
            return vram_.at(fill.paletteX + index, fill.paletteY);
        }
        case 1: {
            const unsigned index = vram_.at(settings.pageX + u / 2, y) >> (u % 2 * 8) & 0xFF;
            return vram_.at(fill.paletteX + index, fill.paletteY);
        }
        default: return vram_.at(settings.pageX + u, y);
    }
}

void Rasterizer::pixel(int x, int y, int r, int g, int b, unsigned u, unsigned v, const Fill &fill, bool dither) {
    p_half    &at     = vram_.at(static_cast<unsigned>(x), static_cast<unsigned>(y));
    const int  offset = dither ? kDither[y & 3][x & 3] : 0;
    p_half     mask   = 0;
    bool       blend  = fill.semiTransparent;
    int        red, green, blue;
    if (fill.textured) {
        const p_half colour = texel(u, v, fill);
        if (colour == 0)
            return; // fully transparent
        mask  = colour & 0x8000;
        blend = blend && mask != 0;
        red   = colour & 31;
        green = colour >> 5 & 31;
        blue  = colour >> 10 & 31;
        if (!fill.raw) { // 80h leaves the texture as it is
            red   = toFive((red * r >> 4) + offset);
            green = toFive((green * g >> 4) + offset);
            blue  = toFive((blue * b >> 4) + offset);
        }
    } else {
        red   = toFive(r + offset);
        green = toFive(g + offset);
        blue  = toFive(b + offset);
    }
    if (settings.checkMask && (at & 0x8000) != 0)
        return;
    if (blend) {
        const auto mix = [this](int back, int front) {
            switch (settings.blend) {
                case Blend::Average:  return (back + front) >> 1;
                case Blend::Add:      return std::min(back + front, 31);
                case Blend::Subtract: return std::max(back - front, 0);
                default:              return std::min(back + (front >> 2), 31);
            }
        };
        red   = mix(at & 31, red);
        green = mix(at >> 5 & 31, green);
        blue  = mix(at >> 10 & 31, blue);
    }
    at = static_cast<p_half>(red | green << 5 | blue << 10 | mask | (settings.setMask ? 0x8000 : 0));
}

void Rasterizer::triangle(const std::array<Vertex, 3> &corners, const Fill &fill) {
    const auto [minX, maxX] = std::minmax({corners[0].x, corners[1].x, corners[2].x});
    const auto [minY, maxY] = std::minmax({corners[0].y, corners[1].y, corners[2].y});
    if (maxX - minX >= 1024 || maxY - minY >= 512)
        return;
    const auto [a, b, c]    = corners;
    const std::int64_t area = std::int64_t{b.x - a.x} * (c.y - b.y) - std::int64_t{c.x - b.x} * (b.y - a.y);
    if (area == 0)
        return;

    // Values are worked out from the leftmost corner. Which one matters,
    // because the slopes are rounded. Of two neighbours in a column it is the
    // later; of the first and the third, the first.
    const Vertex *reference = &a;
    if (b.x <= reference->x)
        reference = &b;
    if (c.x < reference->x || (c.x == reference->x && reference == &b))
        reference = &c;

    const bool coloured = !(fill.textured && fill.raw);
    Slope      red, green, blue, u, v;
    if (fill.shaded && coloured) {
        red   = Slope(corners, *reference, &Vertex::r, area);
        green = Slope(corners, *reference, &Vertex::g, area);
        blue  = Slope(corners, *reference, &Vertex::b, area);
    }
    if (fill.textured) {
        u = Slope(corners, *reference, &Vertex::u, area);
        v = Slope(corners, *reference, &Vertex::v, area);
    }
    const bool dither = settings.dither && coloured && (fill.shaded || fill.textured);

    std::array<Vertex, 3> down = corners; // from the top down
    std::ranges::stable_sort(down, {}, &Vertex::y);
    /// The first pixel at or right of an edge on line y.
    const auto edge = [](const Vertex &from, const Vertex &to, int y) {
        return static_cast<int>(from.x + ceilDivide(std::int64_t{to.x - from.x} * (y - from.y), to.y - from.y));
    };
    const int last = std::min(down[2].y - 1, settings.bottom);
    for (int y = std::max(down[0].y, settings.top); y <= last; ++y) {
        if (lineSkipped(y))
            continue;
        const int  one   = edge(down[0], down[2], y);
        const int  other = y < down[1].y ? edge(down[0], down[1], y) : edge(down[1], down[2], y);
        const int  first = std::max(std::min(one, other), settings.left);
        const int  end   = std::min(std::max(one, other), settings.right + 1);
        for (int x = first; x < end; ++x) {
            const bool shade = fill.shaded && coloured;
            pixel(x, y, shade ? red.at(x, y) : a.r, shade ? green.at(x, y) : a.g, shade ? blue.at(x, y) : a.b,
                  windowX(static_cast<unsigned>(u.at(x, y))), windowY(static_cast<unsigned>(v.at(x, y))), fill,
                  dither);
        }
    }
}

void Rasterizer::rectangle(const Vertex &corner, int width, int height, const Fill &fill) {
    const bool flipX = fill.textured && settings.flipX;
    const bool flipY = fill.textured && settings.flipY;
    // Flipped, it starts at the odd texel of a pair.
    const int firstU = flipX ? corner.u | 1 : corner.u;
    // The texture cache holds lines of 8 bytes.
    const unsigned cacheLine = 16u >> std::min(settings.textureDepth, 2u);
    const auto     columnU   = [&](int column) {
        if (flipX || (column & 1) == 0)
            return windowX(static_cast<unsigned>(flipX ? firstU - column : firstU + column));
        // Pixels are drawn in pairs. The second takes the texel after the
        // first one's, or the same when that is in the next cache line. Both
        // only differ from what one expects when the first texel is odd.
        const unsigned before = windowX(static_cast<unsigned>(firstU + column - 1));
        return (before + 1) % cacheLine == 0 ? before : before + 1;
    };
    const int  endX  = std::min(corner.x + width, settings.right + 1);
    const int  endY  = std::min(corner.y + height, settings.bottom + 1);
    for (int y = std::max(corner.y, settings.top); y < endY; ++y) {
        if (lineSkipped(y))
            continue;
        const unsigned v = windowY(static_cast<unsigned>(flipY ? corner.v - (y - corner.y) : corner.v + (y - corner.y)));
        for (int x = std::max(corner.x, settings.left); x < endX; ++x)
            pixel(x, y, corner.r, corner.g, corner.b, fill.textured ? columnU(x - corner.x) : 0, v, fill, false);
    }
}

void Rasterizer::line(const Vertex &from, const Vertex &to, const Fill &fill) {
    const int length = std::max(std::abs(to.x - from.x), std::abs(to.y - from.y));
    if (std::abs(to.x - from.x) >= 1024 || std::abs(to.y - from.y) >= 512)
        return;
    // Always drawn left to right.
    const bool    swap  = length != 0 && from.x >= to.x;
    const Vertex &a     = swap ? to : from;
    const Vertex &b     = swap ? from : to;
    const int     steps = std::max(length, 1);
    const auto colour = [&](p_byte Vertex::*channel, int i) {
        const int per = (int{b.*channel} - int{a.*channel}) * (1 << kFraction) / steps;
        return ((int{a.*channel} << kFraction) + (1 << (kFraction - 1)) + per * i) >> kFraction & 0xFF;
    };
    for (int i = 0; i <= length; ++i) {
        // To the nearest pixel. Halfway goes left; and down, or up on a line going up.
        const std::int64_t twice = 2 * std::int64_t{steps};
        const int x = static_cast<int>(floorDivide(twice * a.x + 2 * std::int64_t{i} * (b.x - a.x) + steps - 1, twice));
        const int y = static_cast<int>(
            floorDivide(twice * a.y + 2 * std::int64_t{i} * (b.y - a.y) + steps - (b.y < a.y ? 1 : 0), twice));
        if (x < settings.left || x > settings.right || y < settings.top || y > settings.bottom || lineSkipped(y))
            continue;
        if (fill.shaded)
            pixel(x, y, colour(&Vertex::r, i), colour(&Vertex::g, i), colour(&Vertex::b, i), 0, 0, fill, settings.dither);
        else
            pixel(x, y, a.r, a.g, a.b, 0, 0, fill, settings.dither);
    }
}

void Rasterizer::clear(unsigned x, unsigned y, unsigned width, unsigned height, p_half colour) {
    for (unsigned row = 0; row < height; ++row) {
        if (lineSkipped(static_cast<int>(y + row)))
            continue;
        for (unsigned column = 0; column < width; ++column)
            vram_.at(x + column, y + row) = colour;
    }
}

void Rasterizer::copy(unsigned fromX, unsigned fromY, unsigned toX, unsigned toY, unsigned width, unsigned height) {
    // In runs of 128 pixels, each read before it is written.
    std::array<p_half, 128> run;
    for (unsigned row = 0; row < height; ++row) {
        for (unsigned start = 0; start < width; start += 128) {
            const unsigned size = std::min(width - start, 128u);
            for (unsigned i = 0; i < size; ++i)
                run[i] = vram_.at(fromX + start + i, fromY + row);
            for (unsigned i = 0; i < size; ++i)
                store(toX + start + i, toY + row, run[i]);
        }
    }
}
