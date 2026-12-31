#pragma once

#include "maths.hpp"

/// The controller and the memory card, which share a serial line.
namespace ports {

enum Button : u16 {
    kSelect = 1 << 0, kL3 = 1 << 1, kR3 = 1 << 2, kStart = 1 << 3, kUp = 1 << 4, kRight = 1 << 5, kDown = 1 << 6, kLeft = 1 << 7,
    kL2 = 1 << 8, kR2 = 1 << 9, kL1 = 1 << 10, kR1 = 1 << 11, kTriangle = 1 << 12, kCircle = 1 << 13, kCross = 1 << 14, kSquare = 1 << 15,
};

struct Pad {
    bool there, analog;
    u16  held, pressed;
    s32  leftX, leftY, rightX, rightY; ///< -128 to 127, 0 in the middle
};

void start();
void onVBlank();
void onInterrupt();

/// What has been read since the last call.
Pad  read();
/// Turns the motors, for so many fields.
void shake(u32 strength, u32 fields);

/// What is kept on the memory card: where the camera was.
struct Saved {
    s32 yaw, pitch, distance, view, height, mode;
};
enum class Card : u8 { None, Idle, Busy, Saved, Loaded, Full, Unformatted, Failed };

void saveCamera(const Saved &what);
void loadCamera();
/// How that is going. Saved, Loaded and the failures are told once.
Card card(Saved *loaded = nullptr);

} // namespace ports
