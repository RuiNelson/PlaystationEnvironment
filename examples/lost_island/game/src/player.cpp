#include "game.hpp"

#include "hw/pads.hpp"

namespace player {

Input input;

namespace {
bool automatic;
}

void start() { automatic = hw::setting(11) != 0; }
bool robot() { return automatic; }

void read() {
    const pads::Pad pad = pads::read();
    input               = {pad.leftX, -pad.leftY, pad.rightX / 3, pad.rightY / 6, pad.held, pad.pressed};
    if (automatic) {
        input = {};
        think(input);
        return;
    }
    if ((pad.held & (pads::kLeft | pads::kRight | pads::kUp | pads::kDown)) != 0) {
        input.x = ((pad.held & pads::kRight) != 0 ? 127 : 0) - ((pad.held & pads::kLeft) != 0 ? 127 : 0);
        input.z = ((pad.held & pads::kUp) != 0 ? 127 : 0) - ((pad.held & pads::kDown) != 0 ? 127 : 0);
    }
    input.around += ((pad.held & pads::kR1) != 0 ? 42 : 0) - ((pad.held & pads::kL1) != 0 ? 42 : 0);
}

} // namespace player
