// The game on a PC, inside PlaystationEnvironment.
//
//   pelican [--disc FILE.cue] [--card FILE.mcr] [--vsync 0-3] [--filter nearest|bilinear|hybrid|metalfx]
//           [--fullscreen] [--turbo N] [--port N] [--frames N] [--picture FILE.png] [--check]
//
// --frames ends it after so many fields, and --picture then saves what is on the screen. --check is
// for tests: it ends after 300 pictures of the ride, and fails unless the last one looks like it.

#include "../src/hardware.hpp"
#include "../src/system.hpp"
#include "system/graphics/Capture.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <string_view>

GTE *gte::unit = nullptr;

namespace hw {

PlaystationEnvironment *environment = nullptr;
u32                     lastList    = 0;

} // namespace hw

namespace {

/// What the game allocates, at its place in the console's memory: the lower 64 KiB belong to the
/// kernel, and the program itself would take about as much again.
constexpr u32              kFrom = 0x20000, kSize = 0x200000 - kFrom - 0x1000;
std::unique_ptr<u32[]>     memory;
u32                        used = 0;
alignas(4) std::array<u32, 256> scratch;

struct Leave {};

class Pelican final : public PlaystationEnvironment {
    public:
    using PlaystationEnvironment::PlaystationEnvironment;

    std::uint64_t frames = 0;
    std::string   picture;
    bool          check = false, passed = true;

    void letIn() {
        leaveIfWanted();
        pace();
    }
    void waitForOne() {
        leaveIfWanted();
        waitForInterrupt();
    }

    protected:
    void onPowerOn() override { used = 0; }
    void run() override {
        hw::environment = this;
        gte::unit       = &gte();
        try {
            game::run();
        } catch (const Leave &) {
        }
        if (picture.empty() && !check)
            return;
        Picture seen;
        {
            const auto guard = scheduler().lock();
            gpu().compose(seen);
        }
        if (!picture.empty())
            pictureImage(seen).printToPNG(picture);
        if (check) {
            const std::set<std::uint32_t> colors(seen.pixels.begin(), seen.pixels.end());
            // Were only one field's lines drawn, neighbours would differ much more than lines two apart.
            std::uint64_t next = 0, second = 0;
            for (std::size_t i = 0; i + 1280 < seen.pixels.size(); ++i) {
                const auto green = [&](std::size_t at) { return static_cast<int>(seen.pixels[at] >> 8 & 0xFF); };
                next += static_cast<std::uint64_t>(std::abs(green(i) - green(i + 640)));
                second += static_cast<std::uint64_t>(std::abs(green(i) - green(i + 1280)));
            }
            passed = seen.width == 640 && seen.height == 480 && colors.size() > 300 && next < 2 * second;
            std::printf("%dx%d, %zu colours, %u fields without a new picture\n", static_cast<int>(seen.width), static_cast<int>(seen.height),
                        colors.size(), video::missed());
        }
    }
    void vSync() override { game::onInterrupt(hw::kVBlank); }
    void onInterrupt(Interrupt source) override { game::onInterrupt(static_cast<unsigned>(source)); }

    private:
    void leaveIfWanted() const {
        if (shouldQuit() || (frames != 0 && gameUptimeFrames() >= frames) || (check && video::shown() >= 300))
            throw Leave{};
    }
};

Pelican *pelican = nullptr;

} // namespace

namespace hw {

u32  address(const void *p) { return kFrom + static_cast<u32>(static_cast<const u8 *>(p) - reinterpret_cast<const u8 *>(memory.get())); }
void flush(const void *p, u32 size) { environment->memory().writeFromBuffer(address(p), {static_cast<const u8 *>(p), size}); }
void refresh(void *p, u32 size) { environment->memory().copyToBuffer(address(p), {static_cast<u8 *>(p), size}); }
void breathe() { pelican->letIn(); }
void sleep() { pelican->waitForOne(); }
void drawn(u32 list) { lastList = list; }
u32 *scratchpad() { return scratch.data(); }

void *allocate(u32 size) {
    u8 *const at = reinterpret_cast<u8 *>(memory.get()) + used;
    used += (size + 15) & ~15u;
    if (used > kSize) {
        std::fprintf(stderr, "the console's memory is full\n");
        std::abort();
    }
    std::memset(at, 0, size);
    return at;
}
u32  allocated() { return used; }
void release(u32 mark) { used = mark; }

} // namespace hw

int main(int argc, char **argv) {
    // The disc is where the build puts it, and the card stays next to the game too.
    const std::filesystem::path here = std::filesystem::path(argv[0]).parent_path();
    std::string            disc = (here / "pelican-disc" / "pelican.cue").string(), card = (here / "pelican.mcr").string(), picture;
    int                    sync   = 0;
    Display::ScalingFilter filter = Display::Hybrid;
    bool                   fullscreen = false, check = false;
    int                    turbo = 1;
    std::uint64_t          frames = 0;
    int                    port = -1;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        const char *const      value  = i + 1 < argc ? argv[i + 1] : "";
        if (option == "--fullscreen") {
            fullscreen = true;
            continue;
        }
        if (option == "--check") {
            check = true;
            continue;
        }
        ++i;
        if (option == "--disc")
            disc = value;
        else if (option == "--card")
            card = value;
        else if (option == "--vsync")
            sync = std::atoi(value);
        else if (option == "--turbo")
            turbo = std::atoi(value);
        else if (option == "--port")
            port = std::atoi(value);
        else if (option == "--frames")
            frames = std::strtoull(value, nullptr, 10);
        else if (option == "--picture")
            picture = value;
        else if (option == "--filter") {
            const std::string_view name = value;
            filter = name == "nearest" ? Display::Nearest : name == "bilinear" ? Display::Bilinear : name == "metalfx" ? Display::MetalFX : Display::Hybrid;
        } else {
            std::fprintf(stderr, "unknown option %s\n", argv[i - 1]);
            return 2;
        }
    }
    memory = std::make_unique<u32[]>(kSize / 4);
    Pelican game(static_cast<Display::Synchronization>(sync));
    pelican      = &game;
    game.frames  = frames;
    game.picture = picture;
    game.check   = check;
    game.setTurboMultiplier(static_cast<std::uint32_t>(turbo));
    if (!game.loadDisc(disc)) {
        std::fprintf(stderr, "no disc at %s\n", disc.c_str());
        return 1;
    }
    game.insertMemoryCard(0, card);
    game.setWindowTitle("Pelican");
    game.setStartFullscreen(fullscreen);
    if (port >= 0)
        game.setRemotePort(static_cast<std::uint16_t>(port));
    game.display().setScalingFilter(filter);
    game.boot();
    return game.passed ? 0 : 1;
}
