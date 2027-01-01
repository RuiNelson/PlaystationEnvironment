#pragma once

#include "machine.hpp"

/**
 * The sound processor: 24 voices that play samples out of its own 512 KB.
 *
 *     const spu::Sample step = spu::reserve(size);
 *     spu::upload(step, adpcm, size);
 *     spu::set(5, step, 0x0800, 0x2000, 0x2000, {});
 *     spu::keyOn(1u << 5);
 *
 * Keys are gathered and sent by flush(), so that voices that belong together begin together.
 */
namespace spu {

constexpr u32 kVoices = 24;

/// Where a sample is, in units of 8 bytes; 0 is none.
using Sample = u16;

/// How a voice's loudness goes by itself, as psx-spx describes the two registers. At first: at once
/// loud, stays, and fades within a few hundredths of a second when its key is let go.
struct Envelope {
    u16 attack = 0x00FF, release = 0x1FC8;
};

/// Turns it on, silent and empty.
void start();
/// Room in sound RAM, which is given out in order and for good. 0 when there is not enough.
Sample reserve(u32 size);
/// Copies samples there, from memory that was allocated: 16 bytes for each 28 samples, and 64 bytes at a time.
/// The CPU waits meanwhile, for about a line of the picture for each 2 KB.
void   upload(Sample to, const void *adpcm, u32 size);
u32    left(); ///< bytes of sound RAM

/// A pitch of 0x1000 is 44100 samples a second. Loudness goes up to 0x3FFF.
void set(u32 voice, Sample sample, u32 pitch, u32 left, u32 right, const Envelope &envelope);
void volume(u32 voice, u32 left, u32 right);
void pitch(u32 voice, u32 pitch);

/// One bit for each voice. flush() sends them, the letting go first.
void keyOn(u32 voices);
void keyOff(u32 voices);
void flush();
/// Whether a voice has come to its end, or has faded away.
bool silent(u32 voice);

/// Which voices are heard in the echo, and how loud that is, up to 0x7FFF.
void echo(u32 voices, u32 volume);
/// How loud everything is, up to 0x3FFF.
void loudness(u32 volume);

} // namespace spu
