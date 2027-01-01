#pragma once

#include <cstdint>
#include <string>
#include <vector>

/// SOUND.BIN: all sounds of game/src/sounds.def, in sets that are loaded one by one, as
/// engine/audio.hpp describes the bank. With a folder in
/// @p listen each is written there as a WAV file too. Empty when one is missing.
std::vector<std::uint8_t> makeSounds(const std::string &listen = {});
