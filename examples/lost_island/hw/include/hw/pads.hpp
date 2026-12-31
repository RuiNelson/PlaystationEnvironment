#pragma once

#include "machine.hpp"

/// The first player's controller, digital or a DualShock, read at every VBlank.
namespace pads {

enum Button : u16 {
    kSelect = 1 << 0, kL3 = 1 << 1, kR3 = 1 << 2, kStart = 1 << 3, kUp = 1 << 4, kRight = 1 << 5, kDown = 1 << 6, kLeft = 1 << 7,
    kL2 = 1 << 8, kR2 = 1 << 9, kL1 = 1 << 10, kR1 = 1 << 11, kTriangle = 1 << 12, kCircle = 1 << 13, kCross = 1 << 14, kSquare = 1 << 15,
};

struct Pad {
    bool there, analog;
    u16  held, pressed;
    s32  leftX, leftY, rightX, rightY; ///< -128 to 127, 0 around the middle; right and down are positive
};

/// What has been read since the last call.
Pad read();
/// Turns the motors: a strength up to 255, for so many fields.
void shake(u32 strength, u32 fields);

} // namespace pads
