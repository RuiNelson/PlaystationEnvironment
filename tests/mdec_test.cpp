// The MDEC beyond the scripts recorded on Beetle PSX (mdec*.regs): the current
// block, which Beetle does not have, waiting, and what psx-spx says otherwise.

#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"

#include <vector>

namespace {

constexpr p_word kData   = 0x1F801820;
constexpr p_word kStatus = 0x1F801824;
constexpr p_word kIn     = 0x1F801080;
constexpr p_word kOut    = 0x1F801090;
constexpr p_word kBusy   = 1u << 24;

constexpr p_word kSource = 0x80100000;
constexpr p_word kPixels = 0x80140000;

/// A flat block without quantisation: a quarter of this value is its brightness, from
/// -128 to 127.
constexpr p_word flat(int value) {
    return 0xFE000000 | (static_cast<p_word>(value) & 0x3FF);
}

struct Rig {
    HeadlessConsole console;
    SystemMemory   &memory = console.memory();

    Rig() {
        memory.writeWord(0x1F8010F0, 0x00000088);
        memory.writeWord(kStatus, 0x60000000);
        // All that counts for flat blocks is the first row: 1/sqrt(2), or 5A82h.
        memory.writeWord(kData, 0x60000000);
        for (int i = 0; i < 32; ++i)
            memory.writeWord(kData, i < 4 ? 0x5A825A82 : 0);
    }
    p_word status(p_word mask) {
        return memory.readWord(kStatus) & mask;
    }
    p_word currentBlock() {
        return status(7u << 16) >> 16;
    }
    void send(p_word command, const std::vector<p_word> &words) {
        memory.writeWord(kData, command | static_cast<p_word>(words.size()));
        for (const p_word word : words)
            memory.writeWord(kData, word);
    }
    void startInput(const std::vector<p_word> &words, p_word blockSize) {
        for (std::size_t i = 0; i < words.size(); ++i)
            memory.writeWord(kSource + static_cast<p_word>(4 * i), words[i]);
        memory.writeWord(kIn, kSource);
        memory.writeWord(kIn + 4, static_cast<p_word>(words.size()) / blockSize << 16 | blockSize);
        memory.writeWord(kIn + 8, 0x01000201);
    }
    void startOutput(p_word blocks, p_word blockSize) {
        memory.writeWord(kOut, kPixels);
        memory.writeWord(kOut + 4, blocks << 16 | blockSize);
        memory.writeWord(kOut + 8, 0x01000200);
    }
    bool busy(p_word channel) {
        return (memory.readWord(channel + 8) & kBusy) != 0;
    }
};

void currentBlock() {
    Rig rig;
    rig.memory.writeWord(kStatus, 0x80000000);
    CHECK_EQUAL(rig.memory.readWord(kStatus), 0x80040000u);

    // Being read: Cr, Cb, Y1 to Y4 are 4, 5, 0 to 3
    rig.memory.writeWord(kData, 0x38000006);
    CHECK_EQUAL(rig.currentBlock(), 4u);
    rig.memory.writeWord(kData, flat(0));
    rig.console.advance(600);
    CHECK_EQUAL(rig.currentBlock(), 5u);
    rig.memory.writeWord(kData, flat(0));
    rig.console.advance(600);
    CHECK_EQUAL(rig.currentBlock(), 0u);

    // Waiting to be taken: the block they belong to
    for (int i = 0; i < 4; ++i)
        rig.memory.writeWord(kData, flat(0));
    for (p_word block = 0; block < 4; ++block) {
        rig.console.advance(600);
        CHECK_EQUAL(rig.currentBlock(), block);
        for (int i = 0; i < 32; ++i)
            rig.memory.readWord(kData);
    }
    rig.memory.writeWord(kData, 0x28000001);
    CHECK_EQUAL(rig.currentBlock(), 4u);
}

/// Reading before the pixels are there waits for them, and does not hang without.
void impatientReader() {
    Rig rig;
    rig.send(0x28000000, {flat(100), flat(-100)});
    for (int i = 0; i < 16; ++i)
        CHECK_EQUAL(rig.memory.readWord(kData), 0x99999999u); // 128 + 25
    for (int i = 0; i < 16; ++i)
        CHECK_EQUAL(rig.memory.readWord(kData), 0x67676767u);
    CHECK_EQUAL(rig.memory.readWord(kData), 0u);
}

/// More input than fits is not lost.
void moreInputThanFits() {
    Rig rig;
    std::vector<p_word> words(100, flat(20));
    words.back() = flat(-20);
    rig.send(0x28000000, words);
    CHECK_EQUAL(rig.status(1u << 30), 1u << 30);
    p_word last = 0;
    for (int i = 0; i < 1600; ++i)
        last = rig.memory.readWord(kData);
    CHECK_EQUAL(last, 0x7B7B7B7Bu);
    rig.console.advance(60000);
    CHECK_EQUAL(rig.status(0xE0000000), 0x80000000u);
}

/// The channels can be started in any order, and wait for each other.
void channels() {
    for (const bool outputFirst : {true, false}) {
        Rig                       rig;
        const std::vector<p_word> words(64, flat(40));
        rig.memory.writeWord(kData, 0x28000040);
        if (outputFirst)
            rig.startOutput(32, 32);
        rig.startInput(words, 32);
        rig.console.advance(100'000);
        CHECK_EQUAL(rig.busy(kIn), !outputFirst);
        if (!outputFirst) {
            CHECK_EQUAL(rig.memory.readWord(kPixels), 0u);
            rig.startOutput(32, 32);
            rig.console.advance(100'000);
            CHECK(!rig.busy(kIn));
        }
        CHECK(!rig.busy(kOut));
        CHECK_EQUAL(rig.memory.readWord(kPixels), 0x8A8A8A8Au);
        CHECK_EQUAL(rig.memory.readWord(kPixels + 4 * 1023), 0x8A8A8A8Au);
        CHECK_EQUAL(rig.memory.readWord(kPixels + 4 * 1024), 0u);
    }
}

/// The output channel tells software about each part of a picture by interrupt.
void interrupt() {
    Rig rig;
    rig.memory.writeWord(0x1F801074, 0x7FF);
    rig.memory.writeWord(0x1F8010F4, 0x00820000);
    rig.memory.writeWord(kData, 0x28000040);
    rig.startInput(std::vector<p_word>(64, flat(40)), 32);
    for (int part = 0; part < 2; ++part) {
        rig.memory.writeWord(0x1F801070, 0);
        rig.memory.writeWord(0x1F8010F4, 0x02820000);
        rig.startOutput(16, 32);
        rig.console.advance(12'000);
        CHECK_EQUAL(rig.memory.readWord(0x1F801070) & 8, 0u); // 32 blocks take 16384
        rig.console.advance(6'000);
        CHECK_EQUAL(rig.memory.readWord(0x1F801070) & 8, 8u);
    }
}

/// A picture without colour may end with less than 32 words.
void smallPicture() {
    Rig rig;
    rig.startOutput(1, 16);
    rig.send(0x28000000, {flat(40)});
    CHECK(rig.busy(kOut));
    rig.console.advance(2000);
    CHECK(!rig.busy(kOut));
    CHECK_EQUAL(rig.memory.readWord(kPixels + 4 * 15), 0x8A8A8A8Au);
}

/// A 0 in the quantisation table makes a 0, whatever Beetle does.
void zeroInTable() {
    Rig rig;
    rig.send(0x28000000, {flat(100) | 1 << 10}); // the tables start out as zeros
    CHECK_EQUAL(rig.memory.readWord(kData), 0x80808080u);
}

void reset() {
    Rig rig;
    rig.startOutput(4, 32);
    rig.send(0x28000000, std::vector<p_word>(8, flat(40)));
    rig.console.advance(1500);
    rig.memory.writeWord(kStatus, 0x80000000);
    CHECK_EQUAL(rig.memory.readWord(kStatus), 0x80040000u);
    rig.console.advance(100'000);
    CHECK(rig.busy(kOut));
    // The tables stay
    rig.memory.writeWord(kStatus, 0x60000000);
    rig.send(0x28000000, std::vector<p_word>(8, flat(40)));
    rig.console.advance(100'000);
    CHECK(!rig.busy(kOut));
    CHECK_EQUAL(rig.memory.readWord(kPixels + 4 * 127), 0x8A8A8A8Au);

    rig.console.powerCycle();
    CHECK_EQUAL(rig.memory.readWord(kStatus), 0x80040000u);
}

} // namespace

int main() {
    currentBlock();
    impatientReader();
    moreInputThanFits();
    channels();
    interrupt();
    smallPicture();
    zeroInTable();
    reset();
}
