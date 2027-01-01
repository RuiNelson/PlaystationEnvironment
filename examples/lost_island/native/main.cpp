// The game on a PC, inside PlaystationEnvironment.
//
//   lost_island [--disc FILE.cue] [--card FILE.mcr] [--vsync 0-3] [--filter nearest|bilinear|hybrid|metalfx]
//               [--fullscreen] [--turbo N] [--port N] [--set N=VALUE]... [--frames N] [--steps N]
//               [--picture FILE.png] [--expect-end] [--trace]
//
// --frames ends it after so many fields, 60 a second, and --steps after so many steps of the game, 30 a
// second. --picture then saves what is on the screen.
// --expect-end is for a game that plays itself (--set 11=1): it fails when that did not come to the end.
// --set gives the game a number to look at something in particular; game/src/main.cpp lists them.

#include "hw/gte.hpp"
#include "hw/machine.hpp"
#include "system/graphics/Capture.hpp"

#include "clib/memory.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

GTE *gte::unit = nullptr;

namespace hw {

PlaystationEnvironment *environment = nullptr;

} // namespace hw

namespace {

/// What the game allocates, at its place in the console's memory: the lower 64 KiB belong to the
/// kernel, and the program itself takes about 200 KB. The stack is above.
constexpr u32                   kFrom = 0x42000, kSize = 0x200000 - kFrom - 0x4000;
std::unique_ptr<u32[]>          room;
ec_arena                        arena;
alignas(4) std::array<u32, 256> scratch;
std::array<s32, hw::kSettings>  settings{};

struct Leave {};

class LostIsland final : public PlaystationEnvironment {
    public:
    using PlaystationEnvironment::PlaystationEnvironment;

    std::uint64_t frames = 0;
    std::uint32_t steps  = 0;
    std::string   picture;
    bool          ended = false, trace = false;

    void letIn() {
        leaveIfWanted();
        pace();
    }
    void waitForOne() {
        leaveIfWanted();
        waitForInterrupt();
    }

    protected:
    void onPowerOn() override { ec_arena_start(&arena, room.get(), kSize); }
    void run() override {
        hw::environment = this;
        gte::unit       = &gte();
        hw::setSettings(settings.data());
        try {
            program::run();
        } catch (const Leave &) {
        }
        if (picture.empty())
            return;
        Picture seen;
        {
            const auto guard = scheduler().lock();
            gpu().compose(seen);
        }
        pictureImage(seen).printToPNG(picture);
    }
    void vSync() override { hw::onInterrupt(hw::kVBlank); }
    void onInterrupt(Interrupt source) override { hw::onInterrupt(static_cast<unsigned>(source)); }

    private:
    void leaveIfWanted() const {
        if (shouldQuit() || (frames != 0 && gameUptimeFrames() >= frames))
            throw Leave{};
    }
};

LostIsland *island = nullptr;

} // namespace

namespace hw {

u32  address(const void *p) { return kFrom + static_cast<u32>(static_cast<const u8 *>(p) - reinterpret_cast<const u8 *>(room.get())); }
void flush(const void *p, u32 size) { environment->memory().writeFromBuffer(address(p), {static_cast<const u8 *>(p), size}); }
void refresh(void *p, u32 size) { environment->memory().copyToBuffer(address(p), {static_cast<u8 *>(p), size}); }
void breathe() { island->letIn(); }
void sleep() { island->waitForOne(); }
void finished(u32 checksum, u32, u32) {
    std::printf("the end after %llu fields, checksum %08x\n", static_cast<unsigned long long>(environment->gameUptimeFrames()), checksum);
    island->ended = true;
    throw Leave{};
}
void note(s32 a, s32 b, s32 c, s32 d, s32 e, s32 f) {
    if (island->trace)
        std::printf("%d %d %d %d %x %d\n", a, b, c, d, static_cast<u32>(e), f);
}
void leave(const void *) {}
void stepped(u32 step) {
    if (island->steps != 0 && step >= island->steps)
        throw Leave{};
}
u32 *scratchpad() { return scratch.data(); }

void *allocate(u32 size) {
    void *const at = ec_arena_take(&arena, size);
    if (!at) {
        std::fprintf(stderr, "the console's memory is full: %u bytes more than the %u that are left\n", size, ec_arena_left(&arena));
        std::abort();
    }
    return at;
}
u32  allocated() { return ec_arena_mark(&arena); }
void release(u32 mark) { ec_arena_release(&arena, mark); }
u32  unallocated() { return ec_arena_left(&arena); }

} // namespace hw

int main(int argc, char **argv) {
    // The disc is where the build puts it, and the card stays next to the game too.
    const std::filesystem::path here = std::filesystem::path(argv[0]).parent_path();
    std::string            disc = (here / "lost-island-disc" / "lost_island.cue").string(), card = (here / "lost_island.mcr").string(), picture;
    int                    sync       = 0;
    Display::ScalingFilter filter     = Display::Hybrid;
    bool                   fullscreen = false, expectEnd = false, trace = false;
    int                    turbo      = 1;
    std::uint64_t          frames     = 0;
    std::uint32_t          steps      = 0;
    int                    port       = -1;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        const char *const      value  = i + 1 < argc ? argv[i + 1] : "";
        if (option == "--fullscreen") {
            fullscreen = true;
            continue;
        }
        if (option == "--expect-end" || option == "--trace") {
            (option == "--trace" ? trace : expectEnd) = true;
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
        else if (option == "--steps")
            steps = static_cast<std::uint32_t>(std::atoi(value));
        else if (option == "--picture")
            picture = value;
        else if (option == "--set") {
            unsigned which = 0;
            int      number = 0;
            if (std::sscanf(value, "%u=%d", &which, &number) == 2 && which < settings.size())
                settings[which] = number;
        } else if (option == "--filter") {
            const std::string_view name = value;
            filter = name == "nearest" ? Display::Nearest : name == "bilinear" ? Display::Bilinear : name == "metalfx" ? Display::MetalFX : Display::Hybrid;
        } else {
            std::fprintf(stderr, "unknown option %s\n", argv[i - 1]);
            return 2;
        }
    }
    room = std::make_unique<u32[]>(kSize / 4);
    LostIsland game(static_cast<Display::Synchronization>(sync));
    island       = &game;
    game.frames  = frames;
    game.steps   = steps;
    game.picture = picture;
    game.trace   = trace;
    game.setTurboMultiplier(static_cast<std::uint32_t>(turbo));
    if (!game.loadDisc(disc)) {
        std::fprintf(stderr, "no disc at %s\n", disc.c_str());
        return 1;
    }
    game.insertMemoryCard(0, card);
    game.setWindowTitle("Lost Island");
    game.setStartFullscreen(fullscreen);
    if (port >= 0)
        game.setRemotePort(static_cast<std::uint16_t>(port));
    game.display().setScalingFilter(filter);
    game.boot();
    return expectEnd && !game.ended ? 1 : 0;
}
