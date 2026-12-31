// What the register scripts cannot pin down to the cycle.

#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"

namespace {

constexpr p_word kTimer0 = 0x1F801100;
constexpr p_word kTimer1 = 0x1F801110;
constexpr p_word kTimer2 = 0x1F801120;
constexpr p_word kStatus = 0x1F801070;

/// Counts a repeating interrupt over a stretch of time.
unsigned interruptsIn(HeadlessConsole &console, p_word bit, Scheduler::Cycles cycles) {
    unsigned count = 0;
    console.memory().writeWord(kStatus, 0);
    for (Scheduler::Cycles i = 0; i < cycles; i += 10) {
        console.advance(10);
        if ((console.memory().readWord(kStatus) & bit) != 0) {
            ++count;
            console.memory().writeWord(kStatus, 0);
        }
    }
    return count;
}

void exactPeriods() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    memory.writeWord(kTimer2 + 8, 1000);
    memory.writeWord(kTimer2 + 4, 0x58);
    CHECK_EQUAL(interruptsIn(console, 0x40, 100'000), 100u);
    memory.writeWord(kTimer2 + 4, 0xD8); // toggled: every other time
    CHECK_EQUAL(interruptsIn(console, 0x40, 100'000), 50u);
    memory.writeWord(kTimer2 + 4, 0x18); // once
    CHECK_EQUAL(interruptsIn(console, 0x40, 100'000), 1u);
    memory.writeWord(kTimer2 + 4, 0x60); // at FFFF, every 65536
    CHECK_EQUAL(interruptsIn(console, 0x40, 655'360), 10u);
    memory.writeWord(kTimer2 + 4, 0x50); // at the target without going back to 0
    CHECK_EQUAL(interruptsIn(console, 0x40, 655'360), 10u);
}

void valueAtAnyTime() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    memory.writeWord(kTimer2 + 8, 7);
    memory.writeWord(kTimer2 + 4, 8);
    for (unsigned i = 0; i < 100; ++i) {
        CHECK_EQUAL(memory.readWord(kTimer2), i % 7);
        console.advance(1);
    }
    console.advance(7'000'000);
    CHECK_EQUAL(memory.readWord(kTimer2), 100u % 7);
}

void dots() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    {
        const auto guard = console.scheduler().lock();
        auto       mode  = console.videoTiming().mode();
        mode.clocksPerDot = 8; // 320 dots wide
        console.videoTiming().setMode(mode);
    }
    memory.writeWord(kTimer0 + 4, 0x100);
    console.advance(1'000'000);
    // 53.693175 MHz / 8 against 33.8688 MHz, and over a frame's end.
    const unsigned expected = static_cast<unsigned>(1'000'000 * 53.693175 / 8 / 33.8688) & 0xFFFF;
    const int      off      = static_cast<int>(memory.readWord(kTimer0)) - static_cast<int>(expected);
    CHECK(off >= -4 && off <= 4);
}

void blankSynchronisation() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    const auto      lineAt = [&console] {
        const auto guard = console.scheduler().lock();
        return console.videoTiming().line();
    };
    // Lines, starting again at each VBlank (line 256).
    memory.writeWord(kTimer1 + 4, 0x103);
    while (lineAt() != 255)
        console.advance(2000);
    while (lineAt() != 100)
        console.advance(2000);
    const p_word lines = memory.readWord(kTimer1);
    CHECK(lines >= 106 && lines <= 108); // 263 - 256 + 100

    // Counting only inside VBlank: 16 + 7 lines.
    memory.writeWord(kTimer1 + 4, 0x105);
    while (lineAt() != 250)
        console.advance(2000);
    while (lineAt() != 100)
        console.advance(2000);
    const p_word inside = memory.readWord(kTimer1);
    CHECK(inside >= 22 && inside <= 24);

    // Waiting for VBlank once, then running freely.
    memory.writeWord(kTimer1 + 4, 0x107);
    CHECK_EQUAL(memory.readWord(kTimer1), 0u);
    console.advance(10'000);
    CHECK_EQUAL(memory.readWord(kTimer1), 0u);
    console.advance(Scheduler::kClockHz / 30);
    CHECK(memory.readWord(kTimer1) > 263);
}

/// A counter in lines interrupts at the right line although nothing reads it.
void lineInterrupt() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    memory.writeWord(kTimer1 + 8, 50);
    memory.writeWord(kTimer1 + 4, 0x158);
    // 263 lines a frame, 50 lines each: over ten frames.
    const unsigned count = interruptsIn(console, 0x20, 10 * 566'200);
    CHECK(count == 52 || count == 53);
}

} // namespace

int main() {
    exactPeriods();
    valueAtAnyTime();
    dots();
    blankSynchronisation();
    lineInterrupt();
}
