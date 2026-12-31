#pragma once

#include "hardware.hpp"

/// Music and effects by the SPU.
namespace sound {

enum class Music : u8 { Disc, Waltz, None };

/// Loads the samples into sound RAM.
void start();
void onTick();

void play(Music music);
void bell();
void croak();
void gull(s32 pan);  ///< -4096 to 4096
void click();
/// How loud the tyres and the fountain are; 0 to 4096.
void around(s32 tyres, s32 fountain);
void quiet(bool enabled); ///< while the game stands still
bool croaking();

} // namespace sound
