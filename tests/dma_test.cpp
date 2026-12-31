#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"

#include <vector>

namespace {

constexpr p_word kGPU = 0x1F8010A0;

struct Recorder final : DMADevice {
    std::vector<p_word> received;
    p_word              next  = 100;
    unsigned            ready = ~0u; ///< blocks it still takes

    bool dmaReady(bool) override {
        return ready != 0;
    }
    void dmaWrite(std::span<const p_word> words) override {
        received.insert(received.end(), words.begin(), words.end());
        --ready;
    }
    void dmaRead(std::span<p_word> words) override {
        for (p_word &word : words)
            word = next++;
        --ready;
    }
};

struct Rig {
    HeadlessConsole console;
    Recorder        device;
    SystemMemory   &memory = console.memory();

    Rig() {
        console.dma().setDevice(DMA::Channel::GPU, &device);
        memory.writeWord(0x1F8010F0, 0x0FFFFFFF);
        memory.writeWord(0x1F8010F4, 0x00840000); // GPU channel's interrupt
        memory.writeWord(0x1F801074, 0x7FF);
    }
    bool interrupted() {
        return (memory.readWord(0x1F801070) & 8) != 0;
    }
};

void linkedList() {
    Rig rig;
    rig.memory.writeWord(0x80001000, 0x02002000);
    rig.memory.writeWord(0x80001004, 11);
    rig.memory.writeWord(0x80001008, 12);
    rig.memory.writeWord(0x80002000, 0x00003000); // an empty node
    rig.memory.writeWord(0x80003000, 0x01FFFFFF);
    rig.memory.writeWord(0x80003004, 13);
    rig.memory.writeWord(kGPU, 0x80001000);
    rig.memory.writeWord(kGPU + 8, 0x01000401);
    CHECK((rig.device.received == std::vector<p_word>{11, 12, 13}));

    // The end is not seen before the console would have got there.
    CHECK(rig.console.dma().busy(DMA::Channel::GPU));
    CHECK(!rig.interrupted());
    rig.console.advance(100);
    CHECK(!rig.console.dma().busy(DMA::Channel::GPU));
    CHECK(rig.interrupted());
    CHECK_EQUAL(rig.memory.readWord(kGPU), 0x00FFFFFFu);
}

void endlessList() {
    Rig rig;
    rig.memory.writeWord(0x80001000, 0x00001000);
    rig.memory.writeWord(kGPU, 0x1000);
    rig.memory.writeWord(kGPU + 8, 0x01000401);
    rig.console.advance(SystemMemory::kRAMSize);
    CHECK(!rig.console.dma().busy(DMA::Channel::GPU));
}

void blocks() {
    Rig rig;
    for (p_word i = 0; i < 6; ++i)
        rig.memory.writeWord(0x80001000 + 4 * i, i);
    rig.memory.writeWord(kGPU, 0x1000);
    rig.memory.writeWord(kGPU + 4, 0x00030002); // three blocks of two
    rig.device.ready = 1;
    rig.memory.writeWord(kGPU + 8, 0x01000201);
    rig.console.advance(1000);
    CHECK((rig.device.received == std::vector<p_word>{0, 1}));
    CHECK(rig.console.dma().busy(DMA::Channel::GPU));
    CHECK_EQUAL(rig.memory.readWord(kGPU), 0x1008u);
    CHECK_EQUAL(rig.memory.readWord(kGPU + 4), 0x00020002u);

    rig.device.ready = 10;
    rig.console.dma().resume(DMA::Channel::GPU);
    rig.console.advance(1000);
    CHECK((rig.device.received == std::vector<p_word>{0, 1, 2, 3, 4, 5}));
    CHECK(!rig.console.dma().busy(DMA::Channel::GPU));
    CHECK_EQUAL(rig.memory.readWord(kGPU), 0x1018u);
    CHECK_EQUAL(rig.memory.readWord(kGPU + 4), 2u);
}

void fromDevice() {
    Rig rig;
    rig.memory.writeWord(kGPU, 0x1008);
    rig.memory.writeWord(kGPU + 4, 3);
    rig.memory.writeWord(kGPU + 8, 0x11000002); // all at once, backwards
    CHECK_EQUAL(rig.memory.readWord(0x80001008), 100u);
    CHECK_EQUAL(rig.memory.readWord(0x80001004), 101u);
    CHECK_EQUAL(rig.memory.readWord(0x80001000), 102u);
    CHECK_EQUAL(rig.memory.readWord(0x80000FFC), 0u);
}

/// The device can be done before the time of the transfer is over, since the data moves
/// at once. Software that looks at the device alone starts the next one then.
void oneAfterTheOther() {
    Rig rig;
    for (p_word i = 0; i < 4; ++i)
        rig.memory.writeWord(0x80001000 + 4 * i, i);
    for (const p_word start : {0x1000u, 0x1008u}) {
        rig.memory.writeWord(kGPU, start);
        rig.memory.writeWord(kGPU + 4, 0x00010002);
        rig.memory.writeWord(kGPU + 8, 0x01000201);
    }
    CHECK((rig.device.received == std::vector<p_word>{0, 1, 2, 3}));
    CHECK(rig.interrupted()); // the first one's
    CHECK(rig.console.dma().busy(DMA::Channel::GPU));
    rig.memory.writeWord(0x1F801070, 0);
    rig.memory.writeWord(0x1F8010F4, 0x04840000);
    rig.console.advance(100);
    CHECK(!rig.console.dma().busy(DMA::Channel::GPU));
    CHECK(rig.interrupted());
}

void stopping() {
    Rig rig;
    rig.device.ready = 0;
    rig.memory.writeWord(kGPU + 4, 0x00010001);
    rig.memory.writeWord(kGPU + 8, 0x01000201);
    CHECK(rig.console.dma().busy(DMA::Channel::GPU));
    rig.memory.writeWord(kGPU + 8, 0);
    rig.device.ready = 1;
    rig.console.dma().resume(DMA::Channel::GPU);
    CHECK(rig.device.received.empty());
    CHECK(!rig.interrupted());
}

} // namespace

int main() {
    linkedList();
    endlessList();
    blocks();
    fromDevice();
    oneAfterTheOther();
    stopping();
}
