// What the register scripts do not cover: the picture, interlace and scaling.

#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"

#include <cmath>

namespace {

constexpr p_word kGP0 = 0x1F801810;
constexpr p_word kGP1 = 0x1F801814;

struct Rig {
    HeadlessConsole console;
    SystemMemory   &memory = console.memory();

    explicit Rig(VideoStandard standard = VideoStandard::NTSC) : console(standard) {
    }
    void gp0(std::initializer_list<p_word> words) {
        for (const p_word word : words)
            memory.writeWord(kGP0, word);
    }
    void gp1(p_word word) {
        memory.writeWord(kGP1, word);
    }
    Picture picture() {
        const auto guard = console.scheduler().lock();
        Picture    picture;
        console.gpu().compose(picture);
        CHECK_EQUAL(picture.pixels.size(), static_cast<std::size_t>(picture.width * picture.height));
        return picture;
    }
    p_half pixel(unsigned x, unsigned y) {
        return console.gpu().vram().at(x, y);
    }
    void standardDisplay(p_word mode) {
        gp1(0x08000000 | mode);
        gp1(0x06C60260);
        gp1(0x07040010);
        gp1(0x03000000);
    }
};

std::uint32_t at(const Picture &picture, int x, int y) {
    return picture.pixels[static_cast<std::size_t>(y * picture.width + x)];
}

void pictureOfDisplayArea() {
    Rig rig;
    rig.gp0({0x02F80000, 0x00100040, 0x00F00140}); // blue at 64,16, 320 x 240
    rig.gp0({0xA0000000, 0x00100040, 0x00010001, 0x0000001F});
    CHECK_EQUAL(at(rig.picture(), 0, 0), 0xFF000000u); // off after reset
    rig.standardDisplay(1);
    rig.gp1(0x05000000 | 16 << 10 | 64);
    Picture picture = rig.picture();
    CHECK_EQUAL(picture.width, 320);
    CHECK_EQUAL(picture.height, 240);
    CHECK(std::abs(picture.aspect - 4.0f / 3) < 0.001f);
    CHECK_EQUAL(at(picture, 0, 0), 0xFFFF0000u);
    CHECK_EQUAL(at(picture, 319, 239), 0xFF0000FFu);

    // Fewer lines, from further down: black above and below.
    rig.gp1(0x07000000 | (0x10 + 200) << 10 | (0x10 + 20));
    picture = rig.picture();
    CHECK_EQUAL(picture.height, 240);
    CHECK_EQUAL(at(picture, 0, 19), 0xFF000000u);
    CHECK_EQUAL(at(picture, 0, 20), 0xFFFF0000u);
    CHECK_EQUAL(at(picture, 5, 199), 0xFF0000FFu);
    CHECK_EQUAL(at(picture, 5, 200), 0xFF000000u);

    // Moved off the top of the screen, as in a shake.
    rig.gp1(0x07000000 | (0x10 + 230) << 10 | 0x06);
    CHECK_EQUAL(at(rig.picture(), 0, 0), 0xFF0000FFu);
}

void everyWidth() {
    for (const auto &[mode, width] : {std::pair{0u, 256}, {1u, 320}, {2u, 512}, {3u, 640}, {0x40u, 368}}) {
        Rig rig;
        rig.standardDisplay(mode);
        const Picture picture = rig.picture();
        CHECK_EQUAL(picture.width, width);
        CHECK(std::abs(picture.aspect - 4.0f / 3) < 0.02f);
    }
    Rig pal(VideoStandard::PAL);
    CHECK_EQUAL(pal.memory.readWord(kGP1) >> 20 & 1, 1u);
    CHECK_EQUAL(pal.picture().height, 288);
}

void trueColour() {
    Rig rig;
    rig.standardDisplay(0x11);
    rig.gp0({0xA0000000, 0, 0x00010004, 0x44332211, 0x88776655}); // 11 22 33, 44 55 66
    const Picture picture = rig.picture();
    CHECK_EQUAL(at(picture, 0, 0), 0xFF112233u);
    CHECK_EQUAL(at(picture, 1, 0), 0xFF445566u);
}

/// With 480 lines, the field on screen is not drawn unless allowed. In VBlank
/// that is always the first one, whichever comes next.
void interlace() {
    Rig rig;
    rig.standardDisplay(0x27);
    CHECK_EQUAL(rig.picture().height, 480);
    rig.gp0({0xE4000000 | 511 << 10 | 1023});
    const auto drawnLines = [&rig] {
        const p_word settings = rig.memory.readWord(kGP1) & 0x7FF;
        rig.gp0({0xE1000400, 0x02000000, 0, 0x01000100, 0xE1000000 | settings}); // a fill skips lines as well
        rig.gp0({0x60FFFFFF, 0, 0x00100010});
        unsigned lines = 0;
        for (unsigned y = 0; y < 16; ++y)
            lines |= (rig.pixel(3, y) != 0 ? 1u : 0u) << y;
        return lines;
    };
    const auto toLine = [&rig](unsigned line) {
        const auto guard = rig.console.scheduler().lock();
        while (rig.console.videoTiming().line() == line)
            rig.console.advance(1000);
        while (rig.console.videoTiming().line() != line)
            rig.console.advance(1000);
    };
    const auto bit = [&rig](unsigned number) { return rig.memory.readWord(kGP1) >> number & 1; };
    for (const unsigned odd : {0u, 1u, 0u}) {
        toLine(100);
        CHECK_EQUAL(bit(13), 1 - odd);
        CHECK_EQUAL(bit(31), odd);
        CHECK_EQUAL(drawnLines(), odd != 0 ? 0x5555u : 0xAAAAu);
        toLine(258);
        CHECK_EQUAL(bit(31), 0u);
        CHECK_EQUAL(drawnLines(), 0xAAAAu);
    }
    rig.gp0({0xE1000400}); // drawing on the display allowed
    CHECK_EQUAL(drawnLines(), 0xFFFFu);
}

void oddLineBit() {
    Rig      rig;
    unsigned odd = 0, even = 0;
    for (int i = 0; i < 3000; ++i) {
        rig.console.advance(500);
        const auto  guard = rig.console.scheduler().lock();
        const auto &video = rig.console.videoTiming();
        const bool  bit   = rig.console.gpu().status() >> 31 != 0;
        CHECK_EQUAL(bit, !video.inVBlank() && (video.line() & 1) != 0);
        ++(bit ? odd : even);
    }
    CHECK(odd > 1000 && even > 1000);
}

void placement() {
    Picture picture;
    picture.width  = 256;
    picture.height = 240;
    const auto is  = [](SDL_FRect r, float x, float y, float w, float h) {
        return r.x == x && r.y == y && r.w == w && r.h == h;
    };
    CHECK(is(Display::place(1920, 1080, picture, false), 240, 0, 1440, 1080)); // 4:3, whatever its dots
    CHECK(is(Display::place(1920, 1080, picture, true), 320, 60, 1280, 960));
    CHECK(is(Display::place(800, 1000, picture, false), 0, 200, 800, 600));
    CHECK(is(Display::place(160, 120, picture, true), 0, 0, 160, 120)); // too small for a whole multiple
    CHECK_EQUAL(Display::hybridFactor(1080, 240), 5);
    CHECK_EQUAL(Display::hybridFactor(960, 240), 4);
    CHECK_EQUAL(Display::hybridFactor(100, 240), 1);
}

/// Pictures reach the window, and its settings can change while running.
class Shown final : public PlaystationEnvironment {
    public:
    using PlaystationEnvironment::PlaystationEnvironment;
    int overlays = 0;

    protected:
    void run() override {
        CHECK(display().isOpen());
        CHECK(!display().scalingFilterSupported(Display::MetalFX));
        for (int i = 0; i < 20; ++i)
            waitForInterrupt();
        CHECK(overlays > 0);
        display().applyLive({.synchronization = Display::VSync, .scalingFilter = Display::Nearest});
        for (int i = 0; i < 20; ++i)
            waitForInterrupt();
        display().applyLive({.integerScaling = true, .scalingFilter = Display::Bilinear});
        for (int i = 0; i < 5; ++i)
            waitForInterrupt();
    }
};

void window() {
    for (const auto mode : {Display::InternalTimer, Display::VSync, Display::VSync2}) {
        Shown game(mode, Display::Scale2x);
        game.display().setOverlay([&game](Picture &picture) {
            ++game.overlays;
            CHECK(!picture.pixels.empty());
        });
        game.boot();
        CHECK(!game.display().isOpen());
        game.boot(); // and again
    }
}

} // namespace

int main() {
    pictureOfDisplayArea();
    everyWidth();
    trueColour();
    interlace();
    oddLineBit();
    placement();
    window();
}
