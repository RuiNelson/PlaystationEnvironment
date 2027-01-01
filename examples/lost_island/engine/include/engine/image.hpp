#pragma once

#include "maths.hpp"

/**
 * A texture for a body, in 16 colours, of which there may be several sets: the same coat by day and as a
 * shadow. It goes to VRAM little by little within the lists that the GPU draws, so nobody has to wait for it.
 *
 *     image::show(picture);                       // once a step, from when it is in memory
 *     if (image::ready()) body.look(image::look(1));
 *
 * There is one place for such a texture, of 256 by 128 points.
 */
struct Image {
    u16 wide, high; ///< in units of four points, and in lines
    u16 sets, unused;
    /// The colours of all sets, 16 each, and then the points.
    const u16 *colors() const { return reinterpret_cast<const u16 *>(this + 1); }
    const u16 *points() const { return colors() + sets * 16; }
};

namespace image {

void start();
/// This one is to be in VRAM; null when it is not needed any longer. It has to stay in memory until it is ready().
void show(const Image *image);
bool ready();
/// For the GPU: the page in the upper half, and in the lower half one of its sets of colours.
u32 look(u32 set);
/// Sends a part with the picture that is being made. draw::begin() does it.
void send();

} // namespace image
