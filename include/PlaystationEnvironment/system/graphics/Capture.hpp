#pragma once

#include "system/graphics/GPU.hpp"
#include "util/image/Image.hpp"

/// A finished picture, dot for dot (so 4:3 is not kept).
Image pictureImage(const Picture &picture);

/// All of VRAM as 15-bit colour, the display area outlined in magenta and the
/// drawing area in green, with the GPU's settings written underneath. Needs the
/// scheduler's lock.
Image vramImage(const GPU &gpu);
