// The SPU: what Beetle PSX's recordings do not show.

#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdlib>
#include <vector>

namespace {

constexpr p_word kSPU = SPU::kBase;

struct Rig {
    HeadlessConsole           console;
    SystemMemory             &memory = console.memory();
    std::vector<StereoSample> heard;

    Rig() {
        console.spu().setOutput([this](std::span<const StereoSample> samples) {
            heard.insert(heard.end(), samples.begin(), samples.end());
        });
        set(0x1AA, 0xC000);
        set(0x180, 0x3FFF);
        set(0x182, 0x3FFF);
    }
    void set(p_word offset, unsigned value) {
        memory.writeHalf(kSPU + offset, static_cast<p_half>(value));
    }
    unsigned get(p_word offset) {
        return memory.readHalf(kSPU + offset);
    }
    void samples(unsigned count) {
        console.advance(count * SPU::kCyclesPerSample);
    }
    void put(p_word address, std::initializer_list<unsigned> halves) {
        set(0x1AA, get(0x1AA) & ~0x30u);
        set(0x1A6, address / 8);
        for (const unsigned half : halves)
            set(0x1A8, half);
        set(0x1AA, get(0x1AA) | 0x10);
        set(0x1AA, get(0x1AA) & ~0x30u);
    }
    /// A block that repeats itself: a loud square wave.
    void square(unsigned voice) {
        put(0x1000, {0x0700, 0x7777, 0x7777, 0x7777, 0x9999, 0x9999, 0x9999, 0x9999});
        const p_word at = voice * 16;
        set(at, 0x1000);
        set(at + 2, 0x0800);
        set(at + 4, 0x1000);
        set(at + 6, 0x1000 / 8);
        set(at + 8, 0x00FF);
        set(at + 10, 0x1FC0);
    }
};

/// A sample every 768 cycles, whoever asks and however often.
void pace() {
    Rig rig;
    rig.samples(1000);
    rig.get(0x1AE);
    CHECK_EQUAL(rig.heard.size(), 1000u);
    for (int i = 0; i < 768; ++i) {
        rig.console.advance(1);
        rig.get(0x1AE);
    }
    CHECK_EQUAL(rig.heard.size(), 1001u);
    rig.samples(44100);
    CHECK(rig.heard.size() > 1001 + 44100 - 300); // without being asked
}

/// Keys written within one sample add up.
void keysTogether() {
    Rig rig;
    rig.square(0);
    rig.square(5);
    rig.square(17);
    rig.set(0x188, 1u << 0);
    rig.set(0x188, 1u << 5);
    rig.set(0x18A, 1u << 1);
    rig.samples(100);
    for (const p_word voice : {0, 5, 17})
        CHECK(rig.get(voice * 16 + 0xC) > 0x7F00);
    CHECK_EQUAL(rig.get(1 * 16 + 0xC), 0u);
    // Off and on again at once starts it again
    rig.set(0x18C, 1);
    rig.set(0x188, 1);
    rig.samples(2);
    CHECK_EQUAL(rig.get(0xC), 0u);
    rig.samples(100);
    CHECK(rig.get(0xC) > 0x7F00);
}

/// Left is twice as loud as right; muted, nothing.
void sides() {
    Rig rig;
    rig.square(2);
    rig.set(0x188, 1u << 2);
    rig.samples(200);
    rig.get(0x1AE);
    const StereoSample last = rig.heard.back();
    CHECK(last.left != 0);
    CHECK(std::abs(last.left - 2 * last.right) <= 2);
    rig.set(0x1AA, 0x8000);
    rig.samples(2);
    rig.get(0x1AE);
    CHECK(rig.heard.back() == StereoSample{});
}

/// The disc's sound: at its own volume, heard while muted, and always captured.
void disc() {
    Rig rig;
    int asked = 0;
    rig.console.spu().setDiscInput([&asked] {
        ++asked;
        return StereoSample{0x4000, -0x2000};
    });
    rig.samples(512);
    rig.get(0x1AE);
    CHECK_EQUAL(asked, 512);
    CHECK(rig.heard.back() == StereoSample{});
    CHECK_EQUAL(rig.console.spu().ram()[0x10], 0x4000u);
    CHECK_EQUAL(rig.console.spu().ram()[0x210], 0xE000u);
    rig.set(0x1B0, 0x4000);
    rig.set(0x1B2, 0x7FFF);
    rig.set(0x1AA, 0x8001);
    rig.samples(2);
    rig.get(0x1AE);
    CHECK(std::abs(rig.heard.back().left - 0x2000) <= 2);
    CHECK(std::abs(rig.heard.back().right + 0x2000) <= 2);
}

/// Data written before a transfer is chosen waits; 32 halfwords at most.
void fifo() {
    Rig rig;
    rig.set(0x1A6, 0x200);
    for (unsigned i = 1; i <= 40; ++i)
        rig.set(0x1A8, i);
    CHECK_EQUAL(rig.console.spu().ram()[0x800], 0u);
    rig.set(0x1AA, 0xC010);
    CHECK_EQUAL(rig.get(0x1AE) & 0x400, 0x400u);
    CHECK_EQUAL(rig.console.spu().ram()[0x800], 1u);
    CHECK_EQUAL(rig.console.spu().ram()[0x81F], 32u);
    CHECK_EQUAL(rig.console.spu().ram()[0x820], 0u);
    rig.samples(1);
    CHECK_EQUAL(rig.get(0x1AE) & 0x43F, 0x10u);
    // The requests of the DMA modes
    rig.set(0x1AA, 0xC020);
    rig.samples(1);
    CHECK_EQUAL(rig.get(0x1AE) & 0x3BF, 0x1A0u);
    rig.set(0x1AA, 0xC030);
    rig.samples(1);
    CHECK_EQUAL(rig.get(0x1AE) & 0x3BF, 0x2B0u);
}

/// The interrupt comes by itself, soon after its time, and not with the SPU off.
void interrupt() {
    Rig        rig;
    const auto pending = [&rig] { return (rig.memory.readWord(0x1F801070) & 0x200) != 0; };
    rig.square(4);
    rig.set(0x1A4, 0x1000 / 8);
    rig.set(0x1A6, 0x4000 / 8);
    rig.set(0x1AA, 0x4040);
    rig.set(0x188, 1u << 4);
    rig.samples(100);
    CHECK(!pending());
    rig.set(0x1AA, 0xC040);
    rig.samples(1);
    rig.memory.writeWord(0x1F801070, 0);
    rig.set(0x1AA, 0xC000);
    rig.set(0x1AA, 0xC040);
    rig.set(0x188, 1u << 4);
    rig.samples(40);
    CHECK(pending());
}

/// Bytes are read anywhere, and written only at even addresses.
void bytes() {
    Rig rig;
    rig.set(4, 0x1234);
    CHECK_EQUAL(rig.memory.readByte(kSPU + 4), 0x34u);
    CHECK_EQUAL(rig.memory.readByte(kSPU + 5), 0x12u);
    rig.memory.writeByte(kSPU + 5, 0x77);
    CHECK_EQUAL(rig.get(4), 0x1234u);
}

/// A restart leaves nothing behind.
void reset() {
    Rig rig;
    rig.square(0);
    rig.set(0x188, 1);
    rig.samples(1000);
    rig.console.powerCycle();
    CHECK_EQUAL(rig.get(0xC), 0u);
    CHECK_EQUAL(rig.get(0x1AA), 0u);
    CHECK_EQUAL(rig.console.spu().ram()[0x800], 0u);
    rig.heard.clear();
    rig.samples(1000);
    rig.get(0x1AE);
    CHECK_EQUAL(rig.heard.size(), 1000u);
    CHECK(rig.heard.back() == StereoSample{});
}

/// The way to the host's device, with SDL's silent one.
void output() {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SoundOutput output;
    output.play({}, 1); // closed: nothing happens
    output.open();
    const std::vector<StereoSample> batch(256, StereoSample{100, 100});
    const std::uint64_t             start = SDL_GetTicksNS();
    for (std::uint64_t i = 1; i <= 172; ++i) { // a second
        output.play(batch, 1);
        const std::uint64_t due = start + i * 256 * SDL_NS_PER_SECOND / SPU::kSampleRate;
        if (const std::uint64_t now = SDL_GetTicksNS(); now < due)
            SDL_DelayNS(due - now);
    }
    CHECK_EQUAL(output.gaps(), 0u);
    output.setVolume(0.5F);
    output.play(batch, 2);
    output.close();
    output.open();
    output.close();
}

} // namespace

int main() {
    pace();
    keysTogether();
    sides();
    disc();
    fifo();
    interrupt();
    bytes();
    reset();
    output();
}
