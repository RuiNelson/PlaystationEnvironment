// A small game for the Python client's tests (python/tests/test_console.py) to play:
// remote_host PORT. It does the same things every time, and says in RAM what it sees.
//
//   80010000h  VBlanks handled
//   80010004h  the last key pressed with Option; Q ends the program
//   80010008h  0: it waits for interrupts; 1: it turns round in a loop that calls pace()
//   8001000Ch  bit 0 stops it, as a breakpoint would
//   80010010h  the console's frame in which it read the pad last
//   80011000h  what pad 1 sent in each of the last 512 frames of the console: 8 bytes, the
//              frame's number, and nothing. On a busy host the game can be late for one,
//              or miss it, as on a console
//
// The picture is one colour, whose red is the number of VBlanks. What the client puts
// in the execution data comes back in the game data, backwards.

#include "system/PlaystationEnvironment.hpp"

#include <algorithm>
#include <cstdlib>
#include <thread>

namespace {

class Host final : public PlaystationEnvironment {
    public:
    static constexpr p_word kGP0 = 0x1F801810, kGP1 = 0x1F801814, kSPU = 0x1F801C00;

    protected:
    void run() override {
        memory().writeWord(kGP1, 0x05000000 | 16 << 10 | 64); // the picture is at 64,16
        memory().writeWord(kGP1, 0x08000001);                 // 320 by 240
        memory().writeWord(kGP1, 0x06C60260);
        memory().writeWord(kGP1, 0x07040010);
        memory().writeWord(kGP1, 0x03000000);
        memory().writeWord(kGP0, 0xE3000000 | 16 << 10 | 64);
        memory().writeWord(kGP0, 0xE4000000 | 255 << 10 | 383);
        memory().writeWord(kGP0, 0xE5000000 | (static_cast<p_word>(-3) & 0x7FF) << 11 | 100);
        memory().writeWord(kGP0, 0x02102030); // a block that stays
        memory().writeWord(kGP0, 500 << 16 | 512);
        memory().writeWord(kGP0, 4 << 16 | 16);

        for (unsigned i = 0; i < 32; ++i)
            gte().writeControl(i, i * 0x01010101);
        gte().writeData(0, 0x12345678);

        memory().writeHalf(kSPU + 0x1A6, 0x1000 / 8);
        memory().writeHalf(kSPU + 0x1A8, 0xBEEF);
        memory().writeHalf(kSPU + 0x1A8, 0x1234);
        memory().writeHalf(kSPU + 0x1AA, 0xC010);
        memory().writeHalf(kSPU + 0x36, 0x0200); // voice 3
        memory().writeHalf(kSPU + 0x34, 0x0800);

        remoteAccess().setFlag(0, true);
        remoteAccess().setFlag(1023, true);
        while (!shouldQuit()) {
            if (memory().readWord(0x80010008) != 0)
                pace();
            else
                waitForInterrupt();
            while ((memory().readWord(0x8001000C) & 1) != 0 && !shouldQuit())
                std::this_thread::yield();
        }
    }
    void vSync() override {
        const p_word frame = memory().readWord(0x80010000) + 1;
        std::vector<p_byte> sent;
        p_word              console = 0;
        {
            const auto lock = scheduler().lock(); // so that the two belong together
            sent            = pad(0).readAll();
            console         = static_cast<p_word>(gameUptimeFrames());
        }
        sent.resize(8);
        const p_word entry = 0x80011000 + console % 512 * 16;
        memory().writeFromBuffer(entry, sent);
        memory().writeWord(entry + 8, console);
        memory().writeWord(0x80010010, console);
        memory().writeWord(kGP0, 0x02000000 | (frame & 0xFF));
        memory().writeWord(kGP0, 16 << 16 | 64);
        memory().writeWord(kGP0, 240 << 16 | 320);
        std::vector<p_byte> data = remoteAccess().executionData();
        std::ranges::reverse(data);
        remoteAccess().setGameData(data);
        memory().writeWord(0x80010000, frame);
    }
    void handleOptionHotkey(OptionHotkeyCode code) override {
        memory().writeWord(0x80010004, code.keyboardKey);
        if (code.keyboardKey == SDLK_Q)
            quit();
    }
};

} // namespace

int main(int argc, char **argv) {
    Host host;
    host.setRemotePort(static_cast<std::uint16_t>(argc > 1 ? std::atoi(argv[1]) : RemoteAccess::kDefaultPort));
    host.controllers().setConfiguration(ControlsConfigStore::defaults()); // whatever controls.yaml says
    host.boot();
}
