#pragma once

#include "hardware.hpp"

/// Interrupts, time and the picture on the television.
namespace video {

void start();
void onVBlank();
/// The next picture has begun: only from here on does the GPU know which lines it may draw. The
/// list that is ready goes out now.
void onPicture();
void onDrawn(); ///< the GPU has come to the end of the list

/// Fields since the start.
u32  field();
/// Waits for the next one.
void nextField();

void showNothing();
void showFilm(u32 y);  ///< 320x240 in 24 bits
void showScene();      ///< 640x480, interlaced

/// Hands over a finished list, to be drawn in the coming field.
void submit(u32 list);
/// Waits until that has begun, so that the list before it can be built again.
void waitUntilTaken();
bool drawing();
hw::Load load();   ///< of the last field
u32      missed(); ///< fields that had to show the picture before again
u32      shown();  ///< pictures of the ride so far

/// Pixels from allocated memory to VRAM.
void upload(const void *pixels, u32 x, u32 y, u32 width, u32 height);

} // namespace video
