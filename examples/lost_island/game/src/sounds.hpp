#pragma once

#include "engine/audio.hpp"

/// The sounds of the bank, in its order. tools/make_sounds.cpp makes them by the same names.
enum GameSound : u8 {
#define SOUND(name, set) k##name##Sound,
#include "sounds.def"
#undef SOUND
    kSounds
};

/// Those that are loaded together. The first is always there, and of the others two at a time.
enum GameSoundSet : u8 { kAlwaysSet, kCoastSet, kDaySet, kNightSet, kStormSet, kJaguarSet };

/// Short phrases.
namespace phrases {
extern const audio::Note kFound[], kDanger[], kMagic[], kRest[], kEnding[], kFallen[], kTitle[], kFree[];
/// These repeat themselves: for the fight, and for its last part.
extern const audio::Note kFight[], kFightFaster[];
}
