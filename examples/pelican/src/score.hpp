#pragma once

#include <cstdint>

/// A waltz for the ride, made for this. The game plays it with the sound chip; the disc's maker
/// plays it once more for the film and for the disc's audio track. Notes are MIDI's numbers.
namespace score {

struct Note {
    std::uint8_t pitch, eighths; ///< pitch 0 is a rest
};
struct Bar {
    std::uint8_t bass, chord[3];
};

constexpr int kBars = 32, kEighths = kBars * 6;
constexpr int kTicksPerEighth = 12;
/// Of the second counter, at an eighth of the CPU's clock: 176 quarter notes a minute.
constexpr int    kTickTarget       = 60136;
constexpr double kSecondsPerEighth = kTicksPerEighth * kTickTarget * 8 / 33868800.0;

constexpr Note kMelody[] = {
    {76, 2}, {81, 2}, {84, 2}, {83, 4}, {81, 2}, {77, 2}, {81, 2}, {86, 2}, {84, 4}, {81, 2},
    {83, 2}, {80, 2}, {76, 2}, {86, 3}, {84, 1}, {83, 2}, {81, 2}, {84, 1}, {83, 1}, {81, 1}, {80, 1}, {81, 4}, {76, 2},
    {76, 2}, {81, 2}, {84, 2}, {88, 4}, {84, 2}, {86, 2}, {89, 2}, {88, 1}, {86, 1}, {84, 4}, {81, 2},
    {83, 1}, {84, 1}, {86, 2}, {80, 2}, {83, 3}, {81, 1}, {80, 2}, {81, 6}, {81, 2}, {83, 2}, {84, 2},
    {88, 4}, {84, 2}, {79, 2}, {84, 2}, {88, 2}, {86, 4}, {83, 2}, {79, 2}, {83, 2}, {86, 2},
    {89, 3}, {88, 1}, {86, 2}, {83, 2}, {86, 2}, {89, 2}, {88, 6}, {84, 2}, {86, 2}, {87, 2},
    {88, 4}, {84, 2}, {81, 2}, {85, 2}, {88, 2}, {89, 4}, {86, 2}, {81, 2}, {86, 2}, {89, 2},
    {88, 2}, {86, 1}, {84, 1}, {83, 2}, {80, 2}, {83, 2}, {88, 2}, {81, 4}, {76, 2}, {81, 6},
};
consteval int length() {
    int sum = 0;
    for (const Note &note : kMelody)
        sum += note.eighths;
    return sum;
}
static_assert(length() == kEighths);

constexpr Bar kAm = {45, {57, 60, 64}}, kDm = {50, {57, 62, 65}}, kE = {40, {56, 59, 62}}, kC = {48, {55, 60, 64}}, kG = {43, {55, 59, 65}},
              kA = {45, {57, 61, 64}};
constexpr Bar kChords[kBars] = {kAm, kAm, kDm, kAm, kE, kE, kAm, kAm, kAm, kAm, kDm, kAm, kE, kE, kAm, kG,
                                kC,  kC,  kG,  kG,  kG, kG, kC,  kC,  kC,  kA,  kDm, kDm, kE, kE, kAm, kAm};
/// Every other bar the bass takes the fifth.
constexpr int bassOf(int bar) { return kChords[bar].bass + (bar % 2 != 0 && kChords[bar].bass == kChords[bar - 1].bass ? 7 : 0); }

/// What SOUND.BIN holds, in this order: for each one where it is, its size, and its pitch.
enum Sample : std::uint32_t { kReed, kLowReed, kBass, kBell, kCroak, kTick, kSamples };
struct SampleInfo {
    std::uint32_t offset, size, pitch; ///< pitch: for A at 440 Hz, or as it was made
};

} // namespace score
