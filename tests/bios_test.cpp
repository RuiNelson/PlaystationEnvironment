// The kernel's functions, called as a program would: registers, RAM and code.

#include "support/Check.hpp"
#include "support/Interpreter.hpp"
#include "support/TestDisc.hpp"

#include <initializer_list>
#include <string>
#include <string_view>

namespace {

constexpr p_word kText = 0x80020000;
constexpr p_word kCode = 0x80030000;

// The instructions the callbacks are made of.
constexpr p_word kReturn = 0x03E00008, kNop = 0;
constexpr p_word lui(unsigned rt, p_word value) { return 0x3C000000 | rt << 16 | value; }
constexpr p_word addiu(unsigned rt, unsigned rs, int value) { return 0x24000000 | rs << 21 | rt << 16 | (static_cast<p_word>(value) & 0xFFFF); }
constexpr p_word lw(unsigned rt, int offset, unsigned rs) { return 0x8C000000 | rs << 21 | rt << 16 | (static_cast<p_word>(offset) & 0xFFFF); }
constexpr p_word sw(unsigned rt, int offset, unsigned rs) { return 0xAC000000 | rs << 21 | rt << 16 | (static_cast<p_word>(offset) & 0xFFFF); }
constexpr p_word subu(unsigned rd, unsigned rs, unsigned rt) { return rs << 21 | rt << 16 | rd << 11 | 0x23; }
constexpr p_word jr(unsigned rs) { return rs << 21 | 0x08; }

struct Rig {
    Interpreter   console;
    SystemMemory &memory = console.memory();
    CpuState     &cpu    = console.cpu();

    Rig() {
        cpu.r[CpuState::SP] = 0x801FF000;
        cpu.r[CpuState::RA] = 0x80012344;
        cpu.status          = CpuState::HardwareInterrupt | CpuState::InterruptsEnabled;
    }
    p_word call(p_word table, unsigned number, std::initializer_list<p_word> arguments = {}) {
        unsigned index = 0;
        for (const p_word argument : arguments) {
            if (index < 4)
                cpu.r[CpuState::A0 + index] = argument;
            else
                memory.writeWord(cpu.r[CpuState::SP] + 4 * index, argument);
            ++index;
        }
        cpu.r[CpuState::T1] = number;
        flow                = console.bios().call(table);
        return cpu.r[CpuState::V0];
    }
    p_word text(std::string_view value, p_word address = kText) {
        for (std::size_t i = 0; i <= value.size(); ++i)
            memory.writeByte(address + static_cast<p_word>(i), i < value.size() ? static_cast<p_byte>(value[i]) : p_byte{0});
        return address;
    }
    std::string textAt(p_word address) {
        std::string value;
        for (; memory.readByte(address) != 0; ++address)
            value += static_cast<char>(memory.readByte(address));
        return value;
    }
    p_word code(std::initializer_list<p_word> instructions, p_word address = kCode) {
        for (const p_word instruction : instructions) {
            memory.writeWord(address, instruction);
            address += 4;
        }
        return address - 4 * static_cast<p_word>(instructions.size());
    }

    Bios::Flow flow = Bios::Flow::Return;
};

void strings() {
    Rig          rig;
    const p_word a = rig.text("Hello"), b = rig.text("Help", kText + 0x100);
    CHECK_EQUAL(rig.call(0xA0, 0x1B, {a}), 5u);
    CHECK(static_cast<std::int32_t>(rig.call(0xA0, 0x17, {a, b})) < 0);
    CHECK_EQUAL(rig.call(0xA0, 0x18, {a, b, 3}), 0u);
    CHECK_EQUAL(rig.call(0xA0, 0x17, {a, 0}), 1u);
    CHECK_EQUAL(rig.call(0xA0, 0x15, {a, b}), a);
    CHECK(rig.textAt(a) == "HelloHelp");
    CHECK_EQUAL(rig.call(0xA0, 0x1E, {a, 'l'}), a + 2);
    CHECK_EQUAL(rig.call(0xA0, 0x1F, {a, 'l'}), a + 7);
    CHECK_EQUAL(rig.call(0xA0, 0x1E, {a, 'z'}), 0u);
    CHECK_EQUAL(rig.call(0xA0, 0x24, {rig.text("aaab"), rig.text("aab", kText + 0x100)}), 0u); // the kernel's fault

    CHECK_EQUAL(rig.call(0xA0, 0x0D, {rig.text("  -0x1Fz"), kText + 0x80, 10}), static_cast<p_word>(-31));
    CHECK_EQUAL(rig.memory.readWord(kText + 0x80), kText + 7);
    CHECK_EQUAL(rig.call(0xA0, 0x10, {rig.text("1234")}), 1234u);
    CHECK_EQUAL(rig.call(0xA0, 0x10, {rig.text("017")}), 15u);

    const p_word list = rig.text(",", kText + 0x100);
    CHECK(rig.textAt(rig.call(0xA0, 0x23, {rig.text("one,,two"), list})) == "one");
    CHECK(rig.textAt(rig.call(0xA0, 0x23, {0, list})) == "two");
    CHECK_EQUAL(rig.call(0xA0, 0x23, {0, list}), 0u);
}

void memoryFunctions() {
    Rig rig;
    rig.text("abcdef");
    CHECK_EQUAL(rig.call(0xA0, 0x2A, {kText + 0x40, kText, 7}), kText + 0x40);
    CHECK(rig.textAt(kText + 0x40) == "abcdef");
    rig.call(0xA0, 0x2C, {kText + 2, kText, 5}); // overlapping
    CHECK(rig.textAt(kText) == "ababcde");
    CHECK_EQUAL(rig.call(0xA0, 0x2B, {kText, 'x', 3}), kText);
    CHECK(rig.textAt(kText) == "xxxbcde");

    // malloc fails until there is a heap; blocks are apart, and come back.
    CHECK_EQUAL(rig.call(0xA0, 0x33, {16}), 0u);
    rig.call(0xA0, 0x39, {0x80100000, 0x100});
    const p_word one = rig.call(0xA0, 0x33, {60}), two = rig.call(0xA0, 0x33, {60}), three = rig.call(0xA0, 0x33, {60});
    CHECK(one != 0 && two >= one + 60 && three >= two + 60);
    CHECK_EQUAL(rig.call(0xA0, 0x33, {120}), 0u);
    rig.call(0xA0, 0x34, {one});
    rig.call(0xA0, 0x34, {two});
    CHECK_EQUAL(rig.call(0xA0, 0x33, {120}), one); // the two became one
    rig.memory.writeWord(three, 0x12345678);
    rig.call(0xA0, 0x34, {one});
    const p_word moved = rig.call(0xA0, 0x38, {three, 8});
    CHECK_EQUAL(rig.memory.readWord(moved), 0x12345678u);
}

void printing() {
    Rig rig;
    rig.text("word", kText + 0x100);
    rig.call(0xA0, 0x3F, {rig.text("%d %5u|%-5d|%05x %s%c %%\n"), static_cast<p_word>(-7), 42, 42, 0xBEEF, kText + 0x100, '!'});
    rig.call(0xA0, 0x3E, {rig.text("no newline")});
    CHECK_EQUAL(rig.console.console.size(), std::size_t{1});
    CHECK(rig.console.console[0] == "-7    42|42   |0beef word! %");
    rig.call(0xB0, 0x3D, {'\n'});
    CHECK(rig.console.console.at(1) == "no newline");
}

void sorting() {
    Rig          rig;
    const p_word compare = rig.code({lw(8, 0, 4), lw(9, 0, 5), kNop, kReturn, subu(2, 8, 9)});
    unsigned     random  = 1;
    for (p_word i = 0; i < 100; ++i)
        rig.memory.writeWord(kText + 4 * i, (random = random * 75 % 65537) % 1000);
    rig.memory.writeWord(kText + 4 * 50, 5000);
    const p_word caller = rig.cpu.r[CpuState::RA], stack = rig.cpu.r[CpuState::SP];
    rig.call(0xA0, 0x31, {kText, 100, 4, compare});
    CHECK_EQUAL(rig.cpu.r[CpuState::RA], caller); // although the callback was called
    CHECK_EQUAL(rig.cpu.r[CpuState::SP], stack);
    for (p_word i = 1; i < 100; ++i)
        CHECK(rig.memory.readWord(kText + 4 * i - 4) <= rig.memory.readWord(kText + 4 * i));
    rig.memory.writeWord(kText + 0x800, 5000);
    CHECK_EQUAL(rig.call(0xA0, 0x36, {kText + 0x800, kText, 100, 4, compare}), kText + 4 * 99);
    rig.memory.writeWord(kText + 0x800, 5001);
    CHECK_EQUAL(rig.call(0xA0, 0x36, {kText + 0x800, kText, 100, 4, compare}), 0u);
}

/// Adds one to the word at 80020000h.
p_word counter(Rig &rig, p_word address = kCode) {
    return rig.code({lui(8, 0x8002), lw(9, 0, 8), kNop, addiu(9, 9, 1), kReturn, sw(9, 0, 8)}, address);
}

void events() {
    Rig          rig;
    const p_word quiet = rig.call(0xB0, 0x08, {0xF0000009, 0x20, 0x2000, 0});
    const p_word loud  = rig.call(0xB0, 0x08, {0xF0000009, 0x20, 0x1000, counter(rig)});
    CHECK_EQUAL(quiet >> 24, 0xF1u);
    CHECK(quiet != loud);
    rig.call(0xB0, 0x07, {0xF0000009, 0x20}); // neither is enabled
    CHECK_EQUAL(rig.memory.readWord(kText), 0u);
    rig.call(0xB0, 0x0C, {quiet});
    rig.call(0xB0, 0x0C, {loud});
    rig.call(0xB0, 0x07, {0xF0000009, 0x40}); // another spec
    CHECK_EQUAL(rig.call(0xB0, 0x0B, {quiet}), 0u);
    rig.call(0xB0, 0x07, {0xF0000009, 0x20});
    CHECK_EQUAL(rig.memory.readWord(kText), 1u);
    CHECK_EQUAL(rig.call(0xB0, 0x0B, {quiet}), 1u);
    CHECK_EQUAL(rig.call(0xB0, 0x0B, {quiet}), 0u); // once
    CHECK_EQUAL(rig.call(0xB0, 0x0B, {loud}), 0u);
    rig.call(0xB0, 0x09, {loud});
    rig.call(0xB0, 0x07, {0xF0000009, 0x20});
    CHECK_EQUAL(rig.memory.readWord(kText), 1u);
    for (int i = 0; i < 15; ++i)
        CHECK(rig.call(0xB0, 0x08, {1, 1, 0x2000, 0}) != ~0u);
    CHECK_EQUAL(rig.call(0xB0, 0x08, {1, 1, 0x2000, 0}), ~0u); // no more room
}

/// A root counter's interrupt all the way to an event, while the program waits.
void timerEvent() {
    Rig rig;
    rig.cpu.status &= ~p_word{CpuState::InterruptsEnabled};
    const p_word event = rig.call(0xB0, 0x08, {0xF2000002, 2, 0x2000, 0});
    rig.call(0xB0, 0x0C, {event});
    rig.call(0xB0, 0x02, {2, 5000, 0x1000});
    rig.call(0xB0, 0x04, {2});
    rig.console.scheduler().advance(100'000);
    rig.cpu.r[CpuState::A0] = 2;
    rig.cpu.pc              = 0x80012348;
    rig.console.bios().syscall(); // interrupts on
    CHECK(rig.cpu.interruptsEnabled());
    CHECK_EQUAL(rig.cpu.pc, 0x80012348u);
    rig.cpu.r[CpuState::S0] = 0xCAFE;
    CHECK_EQUAL(rig.call(0xB0, 0x0A, {event}), 1u);
    CHECK_EQUAL(rig.cpu.r[CpuState::S0], 0xCAFEu);
    CHECK(rig.cpu.interruptsEnabled());
    CHECK_EQUAL(rig.memory.readWord(0x1F801070) & 0x40, 0u); // the kernel acknowledged it
}

/// The way Sony's libraries take over interrupts: a setjmp buffer whose code
/// ends with ReturnFromException.
void interruptHook() {
    Rig rig;
    rig.call(0xC0, 0x0A, {3, 0}); // the kernel leaves VBlank alone
    rig.code({
        lui(8, 0x8002), lw(9, 0, 8), kNop, addiu(9, 9, 1), sw(9, 0, 8), // count it
        sw(29, 4, 8), sw(2, 8, 8),                                      // the stack and what setjmp gives
        lui(10, 0x1F80), addiu(11, 0, -2), sw(11, 0x1070, 10),          // acknowledge VBlank
        addiu(10, 0, 0xB0), jr(10), addiu(9, 0, 0x17),                  // ReturnFromException
    });
    const p_word buffer = kText + 0x100;
    rig.memory.writeWord(buffer, kCode);
    rig.memory.writeWord(buffer + 4, 0x801F0000);
    rig.call(0xB0, 0x19, {buffer});
    // The program: an endless loop that counts in S0.
    rig.console.loadCode(0x80010000, {addiu(16, 16, 1), 0x1000FFFE, kNop});
    rig.console.runFrames(5);
    CHECK_EQUAL(rig.memory.readWord(kText), 4u); // the fifth is on its way
    CHECK_EQUAL(rig.memory.readWord(kText + 4), 0x801F0000u);
    CHECK_EQUAL(rig.memory.readWord(kText + 8), 1u);
    CHECK(rig.cpu.r[16] > 100'000);
    CHECK_EQUAL(rig.cpu.r[CpuState::SP], 0x801FFFF0u);
    CHECK(rig.console.fault.empty());

    // Handlers in a chain run first, and one that returns 0 lets the rest run.
    const p_word element = kText + 0x200;
    rig.memory.writeWord(kText + 0x20, 0);
    rig.code({lui(8, 0x8002), lw(9, 0x20, 8), kNop, addiu(9, 9, 1), sw(9, 0x20, 8), kReturn, addiu(2, 0, 0)}, kCode + 0x100);
    rig.memory.writeWord(element + 8, kCode + 0x100);
    const auto registers = rig.cpu;
    rig.call(0xC0, 0x02, {1, element});
    rig.cpu = registers;
    rig.console.runFrames(3);
    CHECK(rig.memory.readWord(kText + 0x20) >= 2);
    CHECK(rig.memory.readWord(kText) >= 6);
}

/// InitPAD2 and StartPAD2, as most programs without Sony's libraries use them.
void pads() {
    Rig          rig;
    const p_word one = kText, two = kText + 0x40;
    PadState     state;
    state.buttons = padBit(PadButton::Cross) | padBit(PadButton::Up);
    rig.console.controllers().setRemoteState(0, state);
    rig.memory.writeByte(one, 0x55);
    rig.call(0xB0, 0x12, {one, 0x22, two, 0x22});
    CHECK_EQUAL(rig.memory.readByte(one), 0);
    rig.call(0xB0, 0x13);
    rig.console.loadCode(0x80010000, {0x1000FFFF, kNop}); // for ever
    rig.console.runFrames(3);
    CHECK_EQUAL(rig.memory.readWord(one), 0xBFEF4100u); // status, kind, buttons
    CHECK_EQUAL(rig.memory.readWord(two), 0xFFFF4100u);
    rig.console.bios().handleInterrupt(); // the one that has just come
    CHECK_EQUAL(rig.memory.readWord(0x1F801070) & 1, 0u);

    rig.call(0xB0, 0x14);
    rig.console.controllers().setRemoteState(0, {});
    rig.console.loadCode(0x80010000, {0x1000FFFF, kNop});
    rig.console.runFrames(2);
    CHECK_EQUAL(rig.memory.readWord(one), 0xBFEF4100u); // stopped

    // With nothing in the ports.
    ControlsConfigStore none = ControlsConfigStore::defaults();
    none.player1.enabled = none.player2.enabled = false;
    rig.console.controllers().setConfiguration(none);
    CHECK_EQUAL(rig.call(0xB0, 0x15, {0x20000001, kText + 0x80, 0, 0}), 2u);
    rig.console.loadCode(0x80010000, {0x1000FFFF, kNop});
    rig.console.runFrames(3);
    CHECK_EQUAL(rig.memory.readWord(kText + 0x80), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.call(0xB0, 0x15, {1, kText + 0x80, 0, 0}), 0u);
}

void criticalSections() {
    Rig rig;
    rig.cpu.r[CpuState::A0] = 1;
    rig.console.bios().syscall();
    CHECK_EQUAL(rig.cpu.r[CpuState::V0], 1u);
    CHECK(!rig.cpu.interruptsEnabled());
    rig.console.bios().syscall();
    CHECK_EQUAL(rig.cpu.r[CpuState::V0], 0u); // they were off already
}

void threads() {
    Rig rig;
    rig.cpu.r[CpuState::S0] = 111;
    const p_word other      = rig.call(0xB0, 0x0E, {0x80040000, 0x80150000, 0x80160000});
    CHECK_EQUAL(other, 0xFF000001u);
    rig.call(0xB0, 0x10, {other});
    CHECK(rig.flow == Bios::Flow::Jump);
    CHECK_EQUAL(rig.cpu.pc, 0x80040000u);
    CHECK_EQUAL(rig.cpu.r[CpuState::SP], 0x80150000u);
    CHECK_EQUAL(rig.cpu.r[CpuState::GP], 0x80160000u);
    rig.cpu.r[CpuState::S0] = 222;
    CHECK_EQUAL(rig.call(0xB0, 0x10, {0xFF000000}), 1u);
    CHECK_EQUAL(rig.cpu.pc, 0x80012344u); // after the call that left
    CHECK_EQUAL(rig.cpu.r[CpuState::S0], 111u);
    CHECK(rig.cpu.interruptsEnabled());
    CHECK_EQUAL(rig.call(0xB0, 0x0E, {0, 0, 0}), 0xFF000002u);
    CHECK_EQUAL(rig.call(0xB0, 0x0E, {0, 0, 0}), 0xFF000003u);
    CHECK_EQUAL(rig.call(0xB0, 0x0E, {0, 0, 0}), ~0u);
    rig.call(0xB0, 0x0F, {other});
    CHECK_EQUAL(rig.call(0xB0, 0x0E, {0, 0, 0}), other);
}

void jumpsAndTables() {
    Rig rig;
    rig.cpu.r[CpuState::S3] = 333;
    CHECK_EQUAL(rig.call(0xA0, 0x13, {kText}), 0u);
    CHECK(rig.flow == Bios::Flow::Return);
    rig.cpu.r[CpuState::S3] = 0;
    rig.cpu.r[CpuState::RA] = 0x80099990;
    CHECK_EQUAL(rig.call(0xA0, 0x14, {kText, 7}), 7u);
    CHECK(rig.flow == Bios::Flow::Jump);
    CHECK_EQUAL(rig.cpu.pc, 0x80012344u);
    CHECK_EQUAL(rig.cpu.r[CpuState::S3], 333u);

    // A program may put its own function in a table, and call the old one.
    const p_word table = rig.call(0xB0, 0x57);
    const p_word old   = rig.memory.readWord(table + 4 * 0x07);
    CHECK(Bios::isEntry(old));
    rig.memory.writeWord(table + 4 * 0x07, kCode);
    rig.call(0xB0, 0x07);
    CHECK(rig.flow == Bios::Flow::Call);
    CHECK_EQUAL(rig.cpu.pc, kCode);
    CHECK(rig.console.bios().call(old) == Bios::Flow::Return);

    CHECK_EQUAL(rig.call(0xA0, 0x32, {0}), 0u); // not there: 0, and no harm done
    CHECK(Bios::nameOf(0xA0, 0x3F) == "A(3Fh) printf");
    CHECK(!Bios::isEntry(0x80010000));
}

void endings() {
    Rig rig;
    rig.console.loadCode(0x80010000, {addiu(4, 0, 42), addiu(10, 0, 0xA0), jr(10), addiu(9, 0, 0x06)});
    rig.console.runToEnd();
    CHECK(rig.console.ended);
    CHECK_EQUAL(rig.console.exitCode, 42);

    Rig other;
    other.console.loadCode(0x80010000, {0x0007000D}); // division by zero
    other.console.runToEnd();
    CHECK(other.console.ended);
    CHECK_EQUAL(other.console.exitCode, -1);
}

const std::filesystem::path kFolder = TestDisc::temporaryFolder();

std::string testDisc(const std::vector<p_byte> &program = {}) {
    return TestDisc::make(kFolder, "test", program);
}

void files() {
    Rig rig;
    CHECK_EQUAL(rig.call(0xB0, 0x32, {rig.text("cdrom:\\NUMBERS.BIN;1"), 1}), 0xFFFFFFFFu); // no disc
    rig.console.loadDisc(testDisc());
    rig.console.powerCycle();
    rig.cpu.r[CpuState::SP] = 0x801FF000;

    const p_word handle = rig.call(0xB0, 0x32, {rig.text("cdrom:\\numbers.bin;1"), 1});
    CHECK_EQUAL(handle, 2u);
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, 0x80100000, 100}), 0xFFFFFFFFu); // not whole sectors
    CHECK_EQUAL(rig.call(0xB0, 0x54), 0x16u);
    CHECK_EQUAL(rig.call(0xB0, 0x55, {handle}), 0x16u);
    const std::uint64_t before = rig.console.scheduler().now();
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, 0x80100000, 0x1000}), 0x1000u);
    // As slow as a console: 2 sectors at 150 a second, and finding them.
    const double took = static_cast<double>(rig.console.scheduler().now() - before) / Scheduler::kClockHz;
    CHECK(took > 0.02 && took < 1.0);
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, 0x80101000, 0x1000}), 5000u - 0x1000);
    for (p_word i = 0; i < 5000; ++i)
        CHECK_EQUAL(rig.memory.readByte(0x80100000 + i), TestDisc::numberAt(i));
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, 0x80101000, 0x800}), 0xFFFFFFFFu); // at the end
    CHECK_EQUAL(rig.call(0xB0, 0x33, {handle, 0x800, 0}), 0x800u);
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, 0x80110000, 0x800}), 0x800u);
    CHECK_EQUAL(rig.memory.readByte(0x80110001), TestDisc::numberAt(0x801));
    CHECK_EQUAL(rig.call(0xB0, 0x35, {handle, 0x80100000, 0x800}), 0u);
    CHECK_EQUAL(rig.call(0xB0, 0x36, {handle}), handle);
    CHECK_EQUAL(rig.call(0xB0, 0x36, {handle}), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.call(0xB0, 0x54), 0x09u);

    CHECK_EQUAL(rig.call(0xB0, 0x32, {rig.text("cdrom:\\NONE.BIN;1"), 1}), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.call(0xB0, 0x54), 0x02u);
    CHECK_EQUAL(rig.call(0xB0, 0x32, {rig.text("disk:\\NONE.BIN;1"), 1}), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.call(0xB0, 0x54), 0x13u);

    // The current directory
    CHECK_EQUAL(rig.call(0xB0, 0x32, {rig.text("cdrom:INNER.DAT;1"), 1}), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.call(0xB0, 0x40, {rig.text("cdrom:\\DATA")}), 1u);
    CHECK_EQUAL(rig.call(0xB0, 0x32, {rig.text("cdrom:INNER.DAT;1"), 1}), 2u);
    CHECK_EQUAL(rig.call(0xB0, 0x40, {rig.text("cdrom:\\")}), 1u);

    // Looking for files
    constexpr p_word kEntry = 0x80040000;
    CHECK_EQUAL(rig.call(0xB0, 0x42, {rig.text("cdrom:\\S*"), kEntry}), kEntry);
    CHECK(rig.textAt(kEntry) == "SOUND.XA;1");
    CHECK_EQUAL(rig.memory.readWord(kEntry + 0x18), static_cast<p_word>(TestDisc::kSoundSectors * 2048));
    CHECK_EQUAL(rig.memory.readWord(kEntry + 0x20), static_cast<p_word>(TestDisc::kSound));
    CHECK_EQUAL(rig.call(0xB0, 0x43, {kEntry}), kEntry);
    CHECK(rig.textAt(kEntry) == "SYSTEM.CNF;1");
    CHECK_EQUAL(rig.call(0xB0, 0x43, {kEntry}), 0u);

    // Sectors
    CHECK_EQUAL(rig.call(0xA0, 0xA4, {rig.text("cdrom:\\DATA\\INNER.DAT;1")}), static_cast<p_word>(TestDisc::kInner));
    rig.cpu.status = 0; // also with interrupts off
    CHECK_EQUAL(rig.call(0xA0, 0xA5, {1, TestDisc::kInner, 0x80120000}), 1u);
    CHECK_EQUAL(rig.memory.readByte(0x80120005), 0xA5u);
    CHECK_EQUAL(rig.call(0xA0, 0xA6) & 0xF3, 0x02u);
}

/// Reading that goes on while the program does something else, and ends with events.
void discEvents() {
    Rig rig;
    rig.console.loadDisc(testDisc());
    rig.console.powerCycle();
    rig.cpu.r[CpuState::SP] = 0x801FF000;
    rig.cpu.status          = CpuState::HardwareInterrupt | CpuState::InterruptsEnabled;
    const auto open = [&rig](p_word spec) {
        const p_word event = rig.call(0xB0, 0x08, {0xF0000003, spec, 0x2000, 0});
        rig.call(0xB0, 0x0C, {event});
        return event;
    };
    const p_word complete = open(0x20), dataEnd = open(0x80), error = open(0x8000);
    const p_word loop = rig.code({0x1000FFFF, kNop}); // a branch to itself
    const auto   wait = [&](p_word event) {
        for (int frame = 0; frame < 200; ++frame) {
            rig.cpu.pc = loop;
            rig.console.runFrames(1);
            if (rig.call(0xB0, 0x0B, {event}) == 1)
                return true;
        }
        return false;
    };
    rig.memory.writeWord(kText, 0x00250200); // 00:02:25 in BCD
    CHECK_EQUAL(rig.call(0xA0, 0x78, {kText}), 1u);
    CHECK_EQUAL(rig.call(0xA0, 0x7C, {kText + 8}), 0u); // still busy
    CHECK(wait(complete));
    CHECK_EQUAL(rig.call(0xA0, 0x7E, {2, 0x80100000, 0x80}), 1u);
    CHECK(wait(dataEnd));
    CHECK_EQUAL(rig.memory.readByte(0x80100000 + 2049), TestDisc::numberAt(2049));
    CHECK(wait(complete));
    CHECK_EQUAL(rig.call(0xA0, 0x7C, {kText + 8}), 1u);
    CHECK(wait(complete));
    CHECK_EQUAL(rig.memory.readByte(kText + 8), 0x02u);
    // An error: no such place
    rig.memory.writeWord(kText, 0x00999999);
    CHECK_EQUAL(rig.call(0xA0, 0x78, {kText}), 1u);
    CHECK(wait(error));
    rig.call(0xA0, 0x94, {kText + 12, kText + 13});
    CHECK_EQUAL(rig.memory.readByte(kText + 13), 0x10u);
}

/// A disc that starts a program, which starts another one from the disc.
void discPrograms() {
    // Counts at 80050000, then LoadExec("cdrom:\\PSX.EXE;1"), until it has run twice.
    constexpr p_word                    kOut = 0x20; ///< the instruction where it ends
    const std::initializer_list<p_word> code = {
        lui(8, 0x8005), lw(9, 0, 8), kNop, addiu(9, 9, 1), sw(9, 0, 8), addiu(10, 0, 2), 0x112A0000 | (kOut - 7), kNop,
        lui(4, 0x8001), addiu(4, 4, 0x60), lui(5, 0x801F), addiu(6, 0, 0), addiu(10, 0, 0xA0), jr(10), addiu(9, 0, 0x51)};
    std::vector<p_byte> program(0x800 + 0x800);
    const auto          word = [&program](std::size_t at, p_word value) { std::memcpy(&program[at], &value, 4); };
    std::memcpy(program.data(), "PS-X EXE", 8);
    word(0x10, 0x80010000);
    word(0x18, 0x80010000);
    word(0x1C, 0x800);
    std::size_t at = 0x800;
    for (const p_word instruction : code) {
        word(at, instruction);
        at += 4;
    }
    std::memcpy(&program[0x800 + 0x60], "cdrom:\\PSX.EXE;1", 17);
    const p_word out[] = {addiu(4, 0, 9), addiu(10, 0, 0xA0), jr(10), addiu(9, 0, 0x06)}; // exit(9)
    for (std::size_t i = 0; i < 4; ++i)
        word(0x800 + kOut * 4 + 4 * i, out[i]);

    Interpreter console;
    CHECK(!console.loadFromDisc()); // no disc
    CHECK(console.loadDisc(testDisc(program)));
    console.powerCycle();
    CHECK(console.loadFromDisc());
    CHECK_EQUAL(console.cpu().pc, 0x80010000u);
    CHECK_EQUAL(console.cpu().r[CpuState::SP], 0x801FFF00u); // from SYSTEM.CNF
    console.runFrames(600);
    CHECK(console.ended);
    CHECK_EQUAL(console.exitCode, 9);
    CHECK_EQUAL(console.memory().readWord(0x80050000), 2u);
}

// ── Memory cards ─────────────────────────────────────────────────────────────

struct CardRig : Rig {
    static constexpr p_word kData = 0x80100000, kBack = 0x80110000;

    CardRig() {
        insert();
        for (p_word i = 0; i < 0x8000; i += 4)
            memory.writeWord(kData + i, i * 0x01010101 + 1);
        call(0xB0, 0x4A, {1});
        call(0xB0, 0x4B);
    }
    MemoryCard &card() {
        return console.memoryCard(0);
    }
    void insert(MemoryCard::Image image = MemoryCard::formatted()) {
        const auto guard = console.scheduler().lock();
        card().insert(std::move(image));
    }
    p_word open(std::string_view name, p_word mode) {
        return call(0xB0, 0x32, {text(name), mode});
    }
    p_word create(std::string_view name, p_word blocks) {
        const p_word handle = open(name, 0x200 | blocks << 16);
        return handle == 0xFFFFFFFF ? handle : call(0xB0, 0x36, {handle});
    }
    p_word error() {
        return call(0xB0, 0x54);
    }
    p_word event(p_word eventClass, p_word spec) {
        const p_word handle = call(0xB0, 0x08, {eventClass, spec, 0x2000, 0});
        call(0xB0, 0x0C, {handle});
        return handle;
    }
    /// Lets the program loop until an event has come, or for four seconds.
    bool wait(p_word event) {
        const p_word loop = code({0x1000FFFF, kNop});
        for (int frame = 0; frame < 240; ++frame) {
            cpu.pc = loop;
            console.runFrames(1);
            if (call(0xB0, 0x0B, {event}) == 1)
                return true;
        }
        return false;
    }
    std::string names(std::string_view pattern) {
        constexpr p_word kEntry = 0x80040000;
        std::string      all;
        for (p_word found = call(0xB0, 0x42, {text(pattern), kEntry}); found != 0; found = call(0xB0, 0x43, {kEntry}))
            all += textAt(kEntry) + ' ';
        return all;
    }
};

void cardFiles() {
    CardRig rig;
    const std::uint64_t before = rig.console.gameUptimeFrames();
    CHECK_EQUAL(rig.create("bu00:A", 1), 2u);
    const std::uint64_t took = rig.console.gameUptimeFrames() - before;
    CHECK(took >= 70 && took <= 90); // the directory of a new card, at a sector every 2 frames
    CHECK_EQUAL(rig.create("bu00:B", 2), 2u);
    CHECK_EQUAL(rig.create("bu00:C", 1), 2u);
    CHECK_EQUAL(rig.create("bu00:B", 1), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.error(), 0x11u);
    CHECK_EQUAL(rig.create("bu00:D", 12), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.error(), 0x1Cu);
    CHECK_EQUAL(rig.open("bu00:E", 1), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.error(), 0x02u);
    CHECK_EQUAL(rig.open("bu10:A", 1), 0xFFFFFFFFu); // no card
    CHECK_EQUAL(rig.error(), 0x10u);
    CHECK_EQUAL(rig.open("bu01:A", 1), 0xFFFFFFFFu); // no multitap

    // In pieces: D gets B's blocks and the ones after C.
    CHECK_EQUAL(rig.call(0xB0, 0x45, {rig.text("bu00:B")}), 1u);
    CHECK_EQUAL(rig.create("bu00:D", 4), 2u);
    const auto directory = [&rig](unsigned block) { return rig.card().readSector(block); };
    CHECK((directory(2)[0] == 0x51 && directory(2)[5] == 0x80 && directory(2)[8] == 2 && directory(2)[0x0A] == 'D'));
    CHECK((directory(3)[0] == 0x52 && directory(3)[8] == 4 && directory(3)[0x0A] == 0));
    CHECK((directory(5)[0] == 0x52 && directory(5)[8] == 5));
    CHECK((directory(6)[0] == 0x53 && directory(6)[8] == 0xFF && directory(6)[9] == 0xFF));
    for (unsigned i = 0; i < 16; ++i)
        CHECK(MemoryCard::sealed(directory(i)));
    const p_word handle = rig.open("bu00:D", 3);
    CHECK_EQUAL(rig.call(0xB0, 0x35, {handle, CardRig::kData, 0x8000}), 0x8000u);
    CHECK_EQUAL(rig.card().readSector(5 * 64)[4], rig.memory.readByte(CardRig::kData + 0x4004));
    CHECK_EQUAL(rig.card().readSector(4 * 64)[4], 0); // C's
    CHECK_EQUAL(rig.call(0xB0, 0x33, {handle, 0x3F80, 0}), 0x3F80u);
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, CardRig::kBack, 0x100}), 0x100u);
    for (p_word i = 0; i < 0x100; ++i)
        CHECK_EQUAL(rig.memory.readByte(CardRig::kBack + i), rig.memory.readByte(CardRig::kData + 0x3F80 + i));

    // Whole sectors only, and not past the end
    CHECK_EQUAL(rig.call(0xB0, 0x35, {handle, CardRig::kData, 0x81}), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.call(0xB0, 0x55, {handle}), 0x16u);
    CHECK_EQUAL(rig.call(0xB0, 0x3B, {'x', handle}), 0xFFFFFFFFu);
    rig.call(0xB0, 0x33, {handle, 0x7F80, 0});
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, CardRig::kBack, 0x100}), 0x80u);
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, CardRig::kBack, 0x80}), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.call(0xB0, 0x36, {handle}), handle);

    // Also with the CPU's interrupts off
    rig.cpu.status = 0;
    CHECK_EQUAL(rig.create("bu00:F", 1), 2u);
    CHECK(rig.names("bu00:*") == "A D C F ");
}

void cardDirectory() {
    CardRig rig;
    for (const char *name : {"bu00:GAME1", "bu00:GAME22", "bu00:OTHER"})
        rig.create(name, 2);
    CHECK(rig.names("bu00:GAME*") == "GAME1 GAME22 ");
    CHECK(rig.names("bu00:?????") == "GAME1 OTHER ");
    CHECK(rig.names("bu00:") == "GAME1 GAME22 OTHER ");
    CHECK(rig.names("bu10:*").empty());

    const auto change = [&rig](unsigned number, std::string_view name) { return rig.call(0xB0, number, {rig.text(name)}); };
    CHECK_EQUAL(change(0x45, "bu00:GAME22"), 1u);
    CHECK_EQUAL(rig.card().readSector(3)[0], 0xA1);
    CHECK_EQUAL(rig.card().readSector(4)[0], 0xA3);
    CHECK_EQUAL(change(0x45, "bu00:GAME22"), 0u);
    CHECK_EQUAL(rig.error(), 0x02u);
    CHECK(rig.names("bu00:*") == "GAME1 OTHER ");
    rig.call(0xC0, 0x1A, {1});
    CHECK_EQUAL(rig.call(0xC0, 0x1D), 1u);
    CHECK(rig.names("bu00:*") == "GAME22 "); // the deleted ones
    rig.call(0xC0, 0x1A, {0});
    CHECK_EQUAL(change(0x46, "bu00:GAME22"), 1u);
    CHECK_EQUAL(change(0x46, "bu00:GAME22"), 0u);
    CHECK_EQUAL(rig.card().readSector(4)[0], 0x53);
    // Not when a new file has taken a part of it.
    change(0x45, "bu00:GAME22");
    rig.create("bu00:SMALL", 1);
    CHECK_EQUAL(change(0x46, "bu00:GAME22"), 0u);
    CHECK(rig.names("bu00:*") == "GAME1 SMALL OTHER ");

    const auto rename = [&rig](std::string_view from, std::string_view to) {
        return rig.call(0xB0, 0x44, {rig.text(from), rig.text(to, kText + 0x40)});
    };
    CHECK_EQUAL(rename("bu00:GAME1", "bu00:SMALL"), 0u);
    CHECK_EQUAL(rig.error(), 0x11u);
    CHECK_EQUAL(rename("bu00:GAME1", "bu10:NEW"), 0u);
    CHECK_EQUAL(rig.error(), 0x12u);
    CHECK_EQUAL(rename("bu00:GAME1", "bu00:NEW"), 1u);
    CHECK(rig.names("bu00:*") == "NEW SMALL OTHER ");

    CHECK_EQUAL(change(0x41, "bu00:"), 1u);
    CHECK(rig.names("bu00:*").empty());
    CHECK_EQUAL(change(0x41, "bu10:"), 0u);
    CHECK_EQUAL(change(0x41, "cdrom:"), 0u);
}

void cardEvents() {
    CardRig      rig;
    const p_word done = rig.event(0xF4000001, 4), isNew = rig.event(0xF4000001, 0x2000), none = rig.event(0xF4000001, 0x100);
    const p_word sector = rig.event(0xF0000011, 4);
    CHECK_EQUAL(rig.call(0xA0, 0xAB, {0}), 1u);
    CHECK_EQUAL(rig.call(0xA0, 0xAB, {0}), 0u); // busy
    CHECK_EQUAL(rig.call(0xB0, 0x5C, {0}), 0x08u);
    CHECK(rig.wait(isNew));
    CHECK_EQUAL(rig.call(0xA0, 0xAF, {0}), 1u); // _card_clear
    CHECK(rig.wait(sector));
    CHECK_EQUAL(rig.call(0xA0, 0xAB, {0}), 1u);
    CHECK(rig.wait(done));
    CHECK_EQUAL(rig.call(0xA0, 0xAB, {0x10}), 1u);
    CHECK(rig.wait(none));
    CHECK_EQUAL(rig.call(0xB0, 0x5D, {1}), 0x11u);

    // Writing a file without waiting for it
    rig.create("bu00:FILE", 1);
    const p_word handle = rig.open("bu00:FILE", 0x8002);
    const p_word file   = rig.event(handle, 4);
    rig.call(0xB0, 0x0B, {done});
    CHECK_EQUAL(rig.call(0xB0, 0x35, {handle, CardRig::kData, 0x200}), 0u);
    CHECK_EQUAL(rig.call(0xB0, 0x35, {handle, CardRig::kData, 0x200}), 0xFFFFFFFFu); // one at a time
    CHECK_EQUAL(rig.call(0xB0, 0x36, {handle}), 0xFFFFFFFFu);
    CHECK(rig.wait(done));
    CHECK_EQUAL(rig.call(0xB0, 0x0B, {file}), 1u);
    CHECK_EQUAL(rig.card().readSector(67)[4], rig.memory.readByte(CardRig::kData + 0x184));
    // Taken out in between
    rig.call(0xB0, 0x35, {handle, CardRig::kData, 0x200});
    {
        const auto guard = rig.console.scheduler().lock();
        rig.card().remove();
    }
    CHECK(rig.wait(none));
    CHECK_EQUAL(rig.call(0xB0, 0x36, {handle}), handle);

    // Another one: not formatted, unless the kernel is told to do that
    rig.insert(MemoryCard::Image(MemoryCard::kSize, 0xFF));
    CHECK_EQUAL(rig.open("bu00:FILE", 1), 0xFFFFFFFFu);
    CHECK_EQUAL(rig.error(), 0x10u);
    rig.call(0xA0, 0xAF, {0});
    rig.call(0xB0, 0x5D, {0});
    CHECK_EQUAL(rig.call(0xA0, 0xAC, {0}), 1u);
    CHECK(rig.wait(isNew));
    rig.call(0xA0, 0xAD, {1});
    CHECK_EQUAL(rig.call(0xA0, 0xAC, {0}), 1u);
    CHECK(rig.wait(done));
    CHECK_EQUAL(rig.card().readSector(0)[0], 'M');
    CHECK_EQUAL(rig.create("bu00:FILE", 15), 2u);
}

/// A sector that the card says is broken is in another place.
void brokenSector() {
    CardRig rig;
    rig.create("bu00:FILE", 1);
    MemoryCard::Sector entry{0x42, 0, 0, 0}, spare;
    MemoryCard::seal(entry);
    spare.fill(0x77);
    rig.card().writeSector(18, entry);
    rig.card().writeSector(38, spare);
    const p_word handle = rig.open("bu00:FILE", 3);
    CHECK_EQUAL(rig.call(0xB0, 0x34, {handle, CardRig::kBack, 0x200}), 0x200u);
    CHECK_EQUAL(rig.memory.readByte(CardRig::kBack + 0x100), 0x77);
    CHECK_EQUAL(rig.memory.readByte(CardRig::kBack + 0x180), 0);
    rig.call(0xB0, 0x33, {handle, 0x100, 0});
    CHECK_EQUAL(rig.call(0xB0, 0x35, {handle, CardRig::kData, 0x80}), 0x80u);
    CHECK_EQUAL(rig.card().readSector(38)[0], 1);
    CHECK_EQUAL(rig.card().readSector(0x42)[0], 0);
}

} // namespace

int main() {
    cardFiles();
    cardDirectory();
    cardEvents();
    brokenSector();
    files();
    discEvents();
    discPrograms();
    std::filesystem::remove_all(kFolder);
    strings();
    memoryFunctions();
    printing();
    sorting();
    events();
    timerEvent();
    interruptHook();
    pads();
    criticalSections();
    threads();
    jumpsAndTables();
    endings();
}
