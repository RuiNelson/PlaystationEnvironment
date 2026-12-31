// A shaded triangle that the D-pad moves: the smallest program with a picture.

#include "system/PlaystationEnvironment.hpp"

class Triangle final : public PlaystationEnvironment {
    void gp0(p_word word) {
        memory().writeWord(0x1F801810, word);
    }
    void gp1(p_word word) {
        memory().writeWord(0x1F801814, word);
    }

    void run() override {
        gp1(0x00000000); // reset the GPU
        gp1(0x08000001); // 320 by 240, NTSC
        gp1(0x06C60260); // where the picture lies on the television
        gp1(0x07040010);
        gp1(0x03000000); // display on

        p_word x = 160, y = 120;
        for (p_word top = 240; !shouldQuit(); top ^= 240) { // two pictures, one under the other
            const PadState pad = controllers().state(0);
            x += pad.held(PadButton::Right) - pad.held(PadButton::Left);
            y += pad.held(PadButton::Down) - pad.held(PadButton::Up);

            gp0(0xE3000000 | top << 10); // draw only inside this one,
            gp0(0xE4000000 | (top + 239) << 10 | 319);
            gp0(0xE5000000 | top << 11); // from its corner on

            const auto position = [&](int across, int down) { return ((y + down) & 0xFFFF) << 16 | ((x + across) & 0xFFFF); };
            gp0(0x02401010); // clear it
            gp0(top << 16);
            gp0(240 << 16 | 320);
            gp0(0x300000FF); // red, green and blue corners
            gp0(position(0, -50));
            gp0(0x0000FF00);
            gp0(position(-60, 50));
            gp0(0x00FF0000);
            gp0(position(60, 50));

            waitForInterrupt();      // until VBlank
            gp1(0x05000000 | top << 10); // show it
        }
    }
};

int main() {
    Triangle game;
    game.setWindowTitle("Triangle");
    game.boot();
}
