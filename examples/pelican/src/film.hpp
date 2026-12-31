#pragma once

#include "hardware.hpp"

/// Films: read from the disc, unpacked by the CPU, turned into pictures by the MDEC.
namespace film {

void start();
/// Plays the opening until its end, or until Start is pressed.
void playOpening();

} // namespace film
