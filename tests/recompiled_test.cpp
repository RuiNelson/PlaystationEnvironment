// What recompiled programs use besides the kernel, and the interpreter itself.

#include "support/Check.hpp"
#include "support/Interpreter.hpp"
#include "support/Offline.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/types.h>
#include <vector>

#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

/// Runs instructions to their end (a jump to RA, which is 0) and gives the CPU.
CpuState runCode(std::vector<p_word> code, const std::vector<std::pair<unsigned, p_word>> &registers = {},
                 Interpreter *console = nullptr) {
    Interpreter own;
    Interpreter &used = console ? *console : own;
    code.push_back(0x03E00008); // jr ra
    code.push_back(0);
    used.loadCode(0x80010000, code);
    for (const auto &[index, value] : registers)
        used.cpu().r[index] = value;
    used.runToEnd();
    CHECK(used.fault.empty());
    return used.cpu();
}

void instructions() {
    // A load is seen by the instruction after next, and lost if overwritten.
    Interpreter console;
    console.memory().writeWord(0x80020000, 77);
    CpuState cpu = runCode({0x8C880000 /* lw t0,0(a0) */, 0x01004821 /* move t1,t0 */, 0x01005021 /* move t2,t0 */},
                           {{4, 0x80020000}, {8, 5}}, &console);
    CHECK_EQUAL(cpu.r[9], 5u);
    CHECK_EQUAL(cpu.r[10], 77u);
    cpu = runCode({0x8C880000, 0x24080003 /* li t0,3 */, 0, 0}, {{4, 0x80020000}}, &console);
    CHECK_EQUAL(cpu.r[8], 3u);

    // The slot after a branch runs either way.
    cpu = runCode({0x10000002 /* b +2 */, 0x24080001 /* li t0,1 */, 0x24090001 /* li t1,1: skipped */, 0x240A0001});
    CHECK_EQUAL(cpu.r[8], 1u);
    CHECK_EQUAL(cpu.r[9], 0u);
    CHECK_EQUAL(cpu.r[10], 1u);

    cpu = runCode({0x0085001A /* div a0,a1 */, 0x00004012 /* mflo t0 */, 0x00004810 /* mfhi t1 */},
                  {{4, static_cast<p_word>(-7)}, {5, 2}});
    CHECK_EQUAL(cpu.r[8], static_cast<p_word>(-3));
    CHECK_EQUAL(cpu.r[9], static_cast<p_word>(-1));
    cpu = runCode({0x0085001A, 0x00004012, 0x00004810}, {{4, 9}, {5, 0}});
    CHECK_EQUAL(cpu.r[8], ~0u);
    CHECK_EQUAL(cpu.r[9], 9u);
    cpu = runCode({0x00850018 /* mult */, 0x00004012, 0x00004810}, {{4, static_cast<p_word>(-3)}, {5, 5}});
    CHECK_EQUAL(cpu.r[8], static_cast<p_word>(-15));
    CHECK_EQUAL(cpu.r[9], ~0u);
}

/// The pairs of instructions for words that are not aligned, at every offset.
void unalignedWords() {
    for (p_word offset = 0; offset < 4; ++offset) {
        Interpreter console;
        for (p_word i = 0; i < 12; ++i)
            console.memory().writeByte(0x80020000 + i, static_cast<p_byte>(0x10 + i));
        const p_word address = 0x80020000 + offset, first = 0x10 + offset;
        CpuState     cpu     = runCode({0x98880000 /* lwr t0,0(a0) */, 0x88880003 /* lwl t0,3(a0) */, 0}, {{4, address}}, &console);
        CHECK_EQUAL(cpu.r[8], first | (first + 1) << 8 | (first + 2) << 16 | (first + 3) << 24);
        runCode({0xB8880000 /* swr t0,0(a0) */, 0xA8880003 /* swl t0,3(a0) */}, {{4, address}, {8, 0xDDCCBBAA}}, &console);
        for (p_word i = 0; i < 12; ++i)
            CHECK_EQUAL(console.memory().readByte(0x80020000 + i),
                        i - offset < 4 ? static_cast<p_byte>(0xAA + 0x11 * (i - offset)) : static_cast<p_byte>(0x10 + i));
    }
}

void crashes() {
    Interpreter console;
    console.loadCode(0x80010000, {0x3C081234 /* lui t0,1234h */, 0x01000008 /* jr t0 */, 0});
    console.runFrames(2);
    CHECK(console.ended);
    CHECK(console.fault.starts_with("no code at 12340000"));
}

struct Watched final : RecompiledEnvironment {
    int changes = 0;

    Watched() {
        resetHardware();
        onPowerOn();
    }
    void runProgram() override {
    }
    void callProgram(p_word) override {
    }
    void onOverlaysChanged() override {
        ++changes;
    }
    void flush() {
        cpu().r[CpuState::T1] = 0x44;
        bios().call(0xA0);
    }
    using RecompiledEnvironment::confirmSpeculative;
    using RecompiledEnvironment::reportUnhandledDispatch;
    using RecompiledEnvironment::traceEnter;
};

void loadOverlay(SystemMemory &memory, p_word seed) {
    for (p_word i = 0; i < 64; ++i)
        memory.writeWord(0x80050000 + 4 * i, seed * (i + 1));
}

void overlays() {
    Watched game;
    p_word  hashes[2];
    for (p_word i = 0; i < 2; ++i) {
        loadOverlay(game.memory(), i + 1);
        hashes[i] = Overlays::hashOf(game.memory(), 0x80050000, 256);
    }
    game.overlays().add("menu", 0x80050000, 256, hashes[0]);
    game.overlays().add("level", 0x80050000, 256, hashes[1]);
    CHECK(game.overlays().at(0x80050010) == nullptr); // nothing has looked yet
    game.flush();
    CHECK(game.overlays().at(0x80050010)->name == "level");
    CHECK_EQUAL(game.changes, 1);
    loadOverlay(game.memory(), 1);
    CHECK(game.overlays().at(0x80050010)->name == "level"); // until the cache is flushed
    game.flush();
    CHECK(game.overlays().at(0x000500FC)->name == "menu"); // by any segment
    CHECK(game.overlays().at(0x80050100) == nullptr);
    game.flush();
    CHECK_EQUAL(game.changes, 2);
}

std::string contents(const std::string &path) {
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), {}};
}

#if !defined(_WIN32)
/// The status with which a process that reports an unknown address ends.
int dispatchStatus(p_word address, const std::string &file) {
    const pid_t child = fork();
    if (child == 0) {
        std::fclose(stderr);
        Watched game;
        loadOverlay(game.memory(), 1);
        game.overlays().add("menu", 0x80050000, 256, Overlays::hashOf(game.memory(), 0x80050000, 256));
        game.flush();
        game.setAuxAddrFile(file);
        game.traceEnter(0x80010000);
        game.reportUnhandledDispatch(address);
    }
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

void unknownAddresses() {
    const std::string file = "found.txt";
    std::filesystem::remove(file);
    CHECK_EQUAL(dispatchStatus(0x80012340, file), 42);
    CHECK_EQUAL(dispatchStatus(0x80050020, file), 42);
    CHECK(contents(file) == "80012340\n80050020 menu\n");
    CHECK_EQUAL(dispatchStatus(0x80012340, file), 43); // feeding it back did not help
    CHECK_EQUAL(dispatchStatus(0x80012342, file), 44); // not an address of code
    CHECK_EQUAL(dispatchStatus(0x00000000, file), 44);
}
#endif

void speculativeCode() {
    const std::string file = "confirmed.txt";
    std::filesystem::remove(file);
    {
        Watched game;
        game.confirmSpeculative(0x80010000); // no file: nothing happens
        game.setConfirmedFile(file);
        game.confirmSpeculative(0x80010000);
        game.confirmSpeculative(0x80010000);
        game.confirmSpeculative(0x80010040);
    }
    Watched again;
    again.setConfirmedFile(file);
    again.confirmSpeculative(0x80010040);
    CHECK(contents(file) == "80010000\n80010040\n");
}

/// A host as a recompiler's output would be, under boot() and its threads: a
/// VBlank event calls one "recompiled" function, and the program waits for another.
class Booted final : public Offline<RecompiledEnvironment> {
    public:
    int callbacks = 0;
    int waits     = 0;

    protected:
    static constexpr p_word kCallback = 0x80011000;

    p_word kernel(p_word table, p_word number, p_word a0 = 0, p_word a1 = 0, p_word a2 = 0, p_word a3 = 0) {
        cpu().r[CpuState::A0] = a0;
        cpu().r[CpuState::A1] = a1;
        cpu().r[CpuState::A2] = a2;
        cpu().r[CpuState::A3] = a3;
        cpu().r[CpuState::T1] = number;
        CHECK(bios().call(table) == Bios::Flow::Return);
        return cpu().r[CpuState::V0];
    }
    void runProgram() override {
        cpu().r[CpuState::SP] = 0x801FFFF0;
        cpu().r[CpuState::S1] = 0x5151;
        const p_word called   = kernel(0xB0, 0x08, 0xF2000003, 2, 0x1000, kCallback);
        const p_word ready    = kernel(0xB0, 0x08, 0xF2000003, 2, 0x2000);
        kernel(0xB0, 0x0C, called);
        kernel(0xB0, 0x0C, ready);
        cpu().r[CpuState::A0] = 2; // interrupts on
        bios().syscall();
        for (; waits < 10; ++waits)
            CHECK_EQUAL(kernel(0xB0, 0x0A, ready), 1u);
        CHECK_EQUAL(cpu().r[CpuState::S1], 0x5151u);
        kernel(0xA0, 0x06, 9);
        CHECK(false); // exit does not come back
    }
    void callProgram(p_word address) override {
        CHECK_EQUAL(address, kCallback);
        CHECK(!cpu().interruptsEnabled());
        cpu().r[CpuState::S1] = 0; // the kernel puts it back
        ++callbacks;
    }
    void onExit(int code) override {
        CHECK_EQUAL(code, 9);
    }
};

void booted() {
    Booted game;
    game.boot();
    CHECK_EQUAL(game.waits, 10);
    CHECK(game.callbacks >= 10);
}

} // namespace

int main() {
#if !defined(_WIN32)
    unknownAddresses(); // first: it forks, and nothing has started a thread yet
#endif
    instructions();
    unalignedWords();
    crashes();
    overlays();
    speculativeCode();
    booted();
}
