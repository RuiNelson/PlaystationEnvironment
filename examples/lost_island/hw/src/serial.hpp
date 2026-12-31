#pragma once

#include "hw/machine.hpp"

/// The line that the pad and the memory card share; see pads.hpp and card.hpp.
namespace serial {

void start();
void onVBlank();
void onInterrupt();

} // namespace serial
