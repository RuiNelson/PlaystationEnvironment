#pragma once

#include "maths.hpp"

/**
 * Sound as the game thinks of it: effects that come from a place, the island's own noises, and
 * short phrases of notes. A bank is one file, made by tools/make_disc.cpp; its sounds are numbers,
 * which the game names in sounds.hpp.
 *
 *     audio::start("SOUND.BIN");
 *     audio::want(1u << kNightSet | 1u << kJaguarSet);   // once a step
 *     audio::listen(camera.at, camera.heading);      // once a picture
 *     audio::playAt(kHiss, snake.place, 12 * kMetre);
 *     audio::ambience(0, kSurf, 3000, 60);
 *     audio::cue(kFound);
 *
 * Of the 24 voices 8 are for the island, 4 for phrases and 12 for effects. When all of those are
 * busy, a sound takes the place of a less important one, or else is not heard. Fading and phrases go on by themselves
 * at every VBlank.
 *
 * The sounds are in sets. The first is always in sound memory; two others are at a time, and come from the disc
 * when they are wanted. A sound whose set is not there is not heard, and nobody is told: so nothing in the game may
 * depend on it.
 */
namespace audio {

using Sound  = u8;
using Handle = u32; ///< 0 is none; one of a sound that has ended does no harm

struct Mix {
    s32 volume = kOne; ///< of the sound's own
    s32 pitch  = kOne;
    s32 pan    = 0;    ///< -4096 is left, 4096 right
    u8  priority = 1;
};

/// How a sound is kept in the bank. Its first sector has the number of sounds and of sets, for each set the
/// sector where it begins and its size in bytes, and then these.
struct Entry {
    u32 offset, size;    ///< in its set
    u16 pitch;           ///< for the hardware, at its own height
    u16 volume;          ///< of 4096
    u16 attack, release; ///< the envelope
    u8  echo, set, unused[2];
};

/// Loads the first set; the game goes on in silence without it.
bool start(const char *file);
/// Which sets are to be there, a bit for each, the first not counted: two at most.
void want(u32 sets);

/// Where the ears are.
void listen(const Vector &at, s32 heading);

Handle play(Sound sound, const Mix &mix = {});
/// From a place: softer farther away, and not heard from @p reach on.
Handle playAt(Sound sound, const Vector &at, s32 reach, const Mix &mix = {});
/// Lets it fade within so many fields.
void stop(Handle handle, u32 fade = 8);
/// Changes one that is playing.
void change(Handle handle, const Mix &mix);
bool playing(Handle handle);

constexpr u32 kLayers = 8;
/// One of the island's noises, which is to be so loud within so many fields. It has to be a sound that repeats itself.
void ambience(u32 layer, Sound sound, s32 level, u32 fade);

/// A phrase: notes one after the other or together. A sound's own height is the note 60.
struct Note {
    u8 wait;   ///< fields after the one before; 255 ends the phrase
    Sound sound;
    u8 height;
    u8 volume; ///< of 128
};
void cue(const Note *notes);
bool cueing();
/// One that is played over and over between the others, until it is null. The last note's @p sound says after how
/// many fields it begins again.
void music(const Note *notes);

/// Everything but phrases becomes so loud (of 4096) within so many fields: while somebody speaks.
void duck(s32 level, u32 fade);
/// Holds all but phrases, for a menu.
void pause(bool on);

} // namespace audio
