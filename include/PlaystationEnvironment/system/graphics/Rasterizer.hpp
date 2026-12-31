#pragma once

#include "data_types.hpp"

#include <algorithm>
#include <array>
#include <memory>

/**
 * @brief The GPU's 1 MiB of video memory: 1024 × 512 pixels of 16 bits.
 *
 * A pixel is red, green and blue in 5 bits each from the lowest, then the mask
 * bit. Coordinates wrap round at the edges.
 */
class VRAM {
    public:
    static constexpr unsigned kWidth  = 1024;
    static constexpr unsigned kHeight = 512;

    p_half &at(unsigned x, unsigned y) {
        return pixels_[(y & (kHeight - 1)) * kWidth + (x & (kWidth - 1))];
    }
    p_half at(unsigned x, unsigned y) const {
        return pixels_[(y & (kHeight - 1)) * kWidth + (x & (kWidth - 1))];
    }
    const p_half *data() const {
        return pixels_.get();
    }
    void clear() {
        std::fill_n(pixels_.get(), kWidth * kHeight, p_half{0});
    }

    private:
    std::unique_ptr<p_half[]> pixels_ = std::make_unique<p_half[]>(kWidth * kHeight);
};

/// How two colours mix where a primitive is semi-transparent: B is what is
/// there, F what is drawn.
enum class Blend : p_byte { Average, Add, Subtract, AddQuarter };

/// What GP0(E1h) to GP0(E6h) set, and everything drawn depends on.
struct DrawSettings {
    // GP0(E1h), partly also a textured polygon's page
    unsigned pageX         = 0; ///< in pixels
    unsigned pageY         = 0;
    Blend    blend         = Blend::Average;
    unsigned textureDepth  = 0; ///< 0: 4 bits, 1: 8 bits, 2 and 3: 15 bits
    bool     dither        = false;
    bool     drawToDisplay = false;
    bool     flipX         = false; ///< rectangles only
    bool     flipY         = false;
    // GP0(E2h): which bits of a coordinate are replaced, and with what
    unsigned windowMaskX   = 0;
    unsigned windowMaskY   = 0;
    unsigned windowOffsetX = 0;
    unsigned windowOffsetY = 0;
    // GP0(E3h), GP0(E4h): inclusive
    int left   = 0;
    int top    = 0;
    int right  = 0;
    int bottom = 0;
    // GP0(E5h)
    int offsetX = 0;
    int offsetY = 0;
    // GP0(E6h)
    bool setMask   = false;
    bool checkMask = false;

    /// In 480-line interlace, the lines of the field on screen are not drawn
    /// unless drawToDisplay is set: -1 for none, else the parity left out.
    int skippedLines = -1;
};

/// A corner of a primitive, in VRAM coordinates (the drawing offset added).
struct Vertex {
    int    x = 0;
    int    y = 0;
    p_byte r = 0;
    p_byte g = 0;
    p_byte b = 0;
    p_byte u = 0;
    p_byte v = 0;
};

/// What a primitive's command and palette say about filling it.
struct Fill {
    bool     shaded          = false; ///< each corner has its own colour
    bool     textured        = false;
    bool     raw             = false; ///< the texture as it is, not times the colour
    bool     semiTransparent = false;
    unsigned paletteX        = 0;
    unsigned paletteY        = 0;
};

/**
 * @brief Draws primitives into VRAM, pixel for pixel as the console does.
 *
 * Coordinates, colours and texture coordinates are interpolated with the
 * console's precision: see tests/vectors/gpu_*.regs.
 */
class Rasterizer {
    public:
    explicit Rasterizer(VRAM &vram) : vram_(vram) {
    }

    DrawSettings settings;

    void triangle(const std::array<Vertex, 3> &corners, const Fill &fill);
    void rectangle(const Vertex &corner, int width, int height, const Fill &fill);
    void line(const Vertex &from, const Vertex &to, const Fill &fill);

    /// GP0(02h): plain 16-bit colour, blind to every setting but interlace.
    void clear(unsigned x, unsigned y, unsigned width, unsigned height, p_half colour);
    /// GP0(80h).
    void copy(unsigned fromX, unsigned fromY, unsigned toX, unsigned toY, unsigned width, unsigned height);
    /// Writes one pixel of GP0(80h) and GP0(A0h), which obey the mask settings only.
    void store(unsigned x, unsigned y, p_half pixel) {
        p_half &at = vram_.at(x, y);
        if (!settings.checkMask || (at & 0x8000) == 0)
            at = static_cast<p_half>(pixel | (settings.setMask ? 0x8000 : 0));
    }

    private:
    bool lineSkipped(int y) const {
        return settings.skippedLines >= 0 && (y & 1) == settings.skippedLines;
    }
    /// Texture coordinates through the texture window.
    unsigned windowX(unsigned u) const {
        return (u & 0xFF & ~settings.windowMaskX) | settings.windowOffsetX;
    }
    unsigned windowY(unsigned v) const {
        return (v & 0xFF & ~settings.windowMaskY) | settings.windowOffsetY;
    }
    p_half texel(unsigned u, unsigned v, const Fill &fill) const;
    /// @p r, @p g, @p b are 8 bits each; @p u and @p v have been through the window.
    void pixel(int x, int y, int r, int g, int b, unsigned u, unsigned v, const Fill &fill, bool dither);

    VRAM &vram_;
};
