// A window to look at: two shaded, textured quads turning over a dithered
// background, sent as a linked list like a real game's.
//
//   playstation_environment_window_demo [--vsync 0-3] [--filter nearest|bilinear|hybrid|metalfx]
//       [--integer] [--fullscreen] [--turbo N] [--frames N] [--capture] [--hires] [--pal]
//   playstation_environment_window_demo --config-controls
//
// Player 1 moves the ball (keys: arrows; the pad's left stick in analog mode), Cross
// and Square try the motors. B, or the gamepad's guide button, is Analog.
//
// Ctrl+F fullscreen, Ctrl+Q quit, Ctrl+R restart, Ctrl+P picture, Ctrl+S VRAM.

#include "config/controls/ControlsConfigUI.hpp"
#include "system/PlaystationEnvironment.hpp"
#include "system/graphics/Capture.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <string_view>

namespace {

class WindowDemo final : public PlaystationEnvironment {
    public:
    using PlaystationEnvironment::PlaystationEnvironment;

    std::uint64_t frames  = 0;
    bool          capture = false;
    bool          hires   = false;
    bool          pal     = false;

    protected:
    static constexpr p_word kGP0  = 0x1F801810;
    static constexpr p_word kGP1  = 0x1F801814;
    static constexpr p_word kList = 0x80100000;

    void run() override {
        const int width = hires ? 640 : 320, height = hires ? 480 : 240;
        auto     &bus = memory();
        bus.writeWord(0x1F8010F0, 0x0FFFFFFF);
        bus.writeWord(kGP1, 0);
        bus.writeWord(kGP1, 0x08000000 | (hires ? 0x27u : 1u) | (pal ? 8u : 0u));
        bus.writeWord(kGP1, 0x06000000 | 0xC60260);
        bus.writeWord(kGP1, pal ? 0x07000000 | (0xA3 + 120) << 10 | (0xA3 - 120) : 0x07000000 | 0x100 << 10 | 0x10);
        bus.writeWord(kGP1, 0x04000002);
        // A 64x64 texture in 15 bits: a chequered ball on nothing.
        bus.writeWord(kGP0, 0xA0000000);
        bus.writeWord(kGP0, 0x000002C0);
        bus.writeWord(kGP0, 0x00400040);
        const auto texel = [](int x, int y) -> p_word {
            if ((x - 32) * (x - 32) + (y - 32) * (y - 32) > 1000)
                return 0;
            return ((x ^ y) & 8) != 0 ? 0x7FFF : 0x001F;
        };
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; x += 2)
                bus.writeWord(kGP0, texel(x, y) | texel(x + 1, y) << 16);

        const auto began = std::chrono::steady_clock::now();
        for (std::uint64_t frame = 0; !shouldQuit() && (frames == 0 || frame < frames); ++frame) {
            const p_word page = hires ? 0 : (frame & 1) * 256;
            readPad();
            build(static_cast<double>(frame) / 60, width, height, page);
            bus.writeWord(0x1F8010A0, kList);
            bus.writeWord(0x1F8010A8, 0x01000401);
            waitForInterrupt();
            bus.writeWord(kGP1, 0x05000000 | page << 10);
            bus.writeWord(kGP1, 0x03000000);
        }
        const std::chrono::duration<double> took = std::chrono::steady_clock::now() - began;
        std::printf("%llu frames in %.2f s: %.2f a second\n", static_cast<unsigned long long>(gameUptimeFrames()),
                    took.count(), static_cast<double>(gameUptimeFrames()) / took.count());
        if (capture) {
            Picture    picture;
            const auto guard = scheduler().lock();
            gpu().compose(picture);
            pictureImage(picture).printToPNG("window_demo_picture.png");
            vramImage(gpu()).printToPNG("window_demo_vram.png");
        }
    }

    /// Talks to the pad as a driver would, byte by byte, and turns the motors on.
    void readPad() {
        auto      &bus      = memory();
        const auto exchange = [&bus](p_byte sent) {
            bus.writeByte(0x1F801040, sent);
            while ((bus.readWord(0x1F801044) & 2) == 0) {
            }
            const p_byte reply = bus.readByte(0x1F801040);
            // It asks for the next byte within some 200 cycles, or not at all.
            for (int i = 0; i < 2000 && (bus.readWord(0x1F801044) & 0x200) == 0; ++i) {
            }
            bus.writeHalf(0x1F80104A, 0x1013);
            return reply;
        };
        bus.writeHalf(0x1F801048, 0x0D);
        bus.writeHalf(0x1F80104E, 0x88);
        const auto command = [&](std::initializer_list<p_byte> bytes) {
            std::array<p_byte, 8> data{};
            std::size_t           i = 0;
            bus.writeHalf(0x1F80104A, 0x1013);
            exchange(0x01);
            for (const p_byte byte : bytes)
                data[i++] = exchange(byte);
            bus.writeHalf(0x1F80104A, 0);
            return data;
        };
        if (!motorsReady_) {
            command({0x43, 0, 1, 0, 0, 0, 0, 0});
            command({0x4D, 0, 0, 1, 0xFF, 0xFF, 0xFF, 0xFF});
            command({0x43, 0, 0, 0, 0, 0, 0, 0});
            motorsReady_ = true;
        }
        const p_word held = ~buttons_;
        const auto   data = command({0x42, 0, static_cast<p_byte>(held >> 15 & 1), static_cast<p_byte>((held >> 14 & 1) * 255),
                                     0, 0, 0, 0});
        buttons_          = data[2] | data[3] << 8 | 0xFFFF0000u;
        const auto down   = [this](unsigned bit) { return (buttons_ >> bit & 1) == 0 ? 1.0 : 0.0; };
        ballX_ += 3 * (down(5) - down(7));
        ballY_ += 3 * (down(6) - down(4));
        if (data[0] == 0x73) {
            ballX_ += (data[6] - 0x80) / 30;
            ballY_ += (data[7] - 0x80) / 30;
        }
    }

    double ballX_ = 0, ballY_ = 0;
    p_word buttons_     = 0xFFFFFFFF;
    bool   motorsReady_ = false;

    void build(double time, int width, int height, p_word page) {
        p_word     at    = kList + 4;
        p_word     count = 0;
        const auto put   = [&](p_word word) {
            memory().writeWord(at, word);
            at += 4;
            ++count;
        };
        const auto point = [](double x, double y) {
            return (static_cast<p_word>(std::lround(y)) & 0xFFFF) << 16 | (static_cast<p_word>(std::lround(x)) & 0xFFFF);
        };
        const p_word right = static_cast<p_word>(width - 1), bottom = page + static_cast<p_word>(height - 1);
        put(0xE3000000 | page << 10);
        put(0xE4000000 | bottom << 10 | right);
        put(0xE5000000 | page << 11);
        put(0xE1000600); // dithered, drawing on the display allowed
        put(0x38402000), put(point(0, 0)), put(0x00004040), put(point(width, 0));
        put(0x00000040), put(point(0, height)), put(0x00200020), put(point(width, height));
        for (int quad = 0; quad < 2; ++quad) {
            const double angle = time * (quad == 0 ? 1 : -1.7), size = height * (quad == 0 ? 0.42 : 0.22);
            const double x = width * (quad == 0 ? 0.42 : 0.72) + (quad == 0 ? 0 : ballX_);
            const double y = height * 0.5 + (quad == 0 ? 0 : ballY_);
            const auto   corner = [&](double dx, double dy) {
                return point(x + size * (dx * std::cos(angle) - dy * std::sin(angle)),
                             y + size * (dx * std::sin(angle) + dy * std::cos(angle)));
            };
            put(quad == 0 ? 0x3C80C080 : 0x3EC08040), put(corner(-1, -1)), put(0x00000000);
            put(0x00C08080), put(corner(1, -1)), put((0x010B | (quad == 0 ? 0u : 0x20u)) << 16 | 0x003F);
            put(0x008080C0), put(corner(-1, 1)), put(0x00003F00);
            put(0x00FFFFFF), put(corner(1, 1)), put(0x00003F3F);
        }
        put(0x60FFFFFF), put(point(8, 8)), put(0x00040000 | static_cast<p_word>(time * 60) % static_cast<p_word>(width - 16));
        memory().writeWord(kList, count << 24 | 0xFFFFFF);
    }
};

} // namespace

int main(int argc, char **argv) {
    int                    sync = 0, turbo = 1;
    Display::ScalingFilter filter     = Display::Hybrid;
    bool                   integer    = false;
    bool                   fullscreen = false, capture = false, hires = false, pal = false;
    std::uint64_t          frames     = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        const char            *value  = i + 1 < argc ? argv[i + 1] : "0";
        if (option == "--vsync")
            sync = std::atoi(value), ++i;
        else if (option == "--turbo")
            turbo = std::atoi(value), ++i;
        else if (option == "--frames")
            frames = std::strtoull(value, nullptr, 10), ++i;
        else if (option == "--filter") {
            const std::string_view name = value;
            filter = name == "nearest" ? Display::Nearest : name == "bilinear" ? Display::Bilinear
                   : name == "metalfx" ? Display::MetalFX : Display::Hybrid;
            ++i;
        } else if (option == "--integer")
            integer = true;
        else if (option == "--fullscreen")
            fullscreen = true;
        else if (option == "--capture")
            capture = true;
        else if (option == "--hires")
            hires = true;
        else if (option == "--pal")
            pal = true;
        else if (option == "--config-controls")
            return runControlsConfig() ? 0 : 1;
        else {
            std::fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    WindowDemo demo(static_cast<Display::Synchronization>(sync));
    demo.frames  = frames;
    demo.capture = capture;
    demo.hires   = hires;
    demo.pal     = pal;
    demo.setVideoStandard(pal ? VideoStandard::PAL : VideoStandard::NTSC);
    demo.setWindowTitle("PlaystationEnvironment window demo");
    demo.setTurboMultiplier(static_cast<std::uint32_t>(turbo));
    demo.setStartFullscreen(fullscreen);
    demo.setDebugLog(true);
    demo.display().setIntegerScaling(integer);
    demo.display().setScalingFilter(filter);
    demo.boot();
}
