#pragma once

#include "hardware.hpp"

/// The drive: files, films that are read while they play, and sound from the disc.
namespace disc {

void start();
void onInterrupt();

/// Loads a whole file into new memory. Null when it is not there.
void *load(const char *name, u32 *size = nullptr);

/// Starts reading a film. Its pictures arrive one by one; its sound plays by itself.
bool beginFilm(const char *name);
/// The compressed picture that is next, once all of it has come. Give it back with nextPicture().
const u8 *picture(u32 *number = nullptr);
void      nextPicture();
bool      ended();
void      stop();

/// Plays an audio track, over and over. The drive can do nothing else meanwhile.
void playTrack(u32 track);

} // namespace disc
