#pragma once

#include "system/RecompiledEnvironment.hpp"

#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

/**
 * Runs PS1 programs on the library's hardware and kernel, for tests: a plain
 * R3000A interpreter in the place of recompiled code. Not part of the library.
 *
 * It needs no thread or window. The console's clock moves with the instructions,
 * so a run is the same every time. Load and branch delay slots are kept; the
 * caches and the time memory takes are not modelled.
 */
class Interpreter final : public RecompiledEnvironment {
    public:
    /// About what an instruction takes on average, waiting for memory included.
    static constexpr unsigned kCyclesPerInstruction = 2;

    explicit Interpreter(VideoStandard standard = VideoStandard::NTSC) {
        setVideoStandard(standard);
        controllers().setConfiguration(ControlsConfigStore::defaults()); // whatever controls.yaml says
        resetHardware();
        onPowerOn();
        bios().setConsole([this](std::string_view line) { console.emplace_back(line); });
    }

    std::vector<std::string> console;       ///< what the program printed
    std::function<void()>    onFrame;       ///< called at each VBlank
    bool                     ended = false; ///< by itself, or crashed
    int                      exitCode = 0;
    std::string              fault; ///< why it cannot go on; empty while it can

    void powerCycle() {
        resetHardware();
        onPowerOn();
    }
    bool load(const std::string &path) {
        return start(path);
    }
    /// The program on the disc in the drive.
    bool loadFromDisc() {
        return startDisc();
    }
    /// Puts code at @p address and makes it the program.
    void loadCode(p_word address, const std::vector<p_word> &code) {
        for (std::size_t i = 0; i < code.size(); ++i)
            memory().writeWord(address + 4 * static_cast<p_word>(i), code[i]);
        cpu().pc              = address;
        cpu().r[CpuState::SP] = 0x801FFFF0;
        cpu().status          = CpuState::Coprocessor2 | CpuState::HardwareInterrupt | CpuState::InterruptsEnabled;
    }

    /// Runs until @p frames more VBlanks have come or the program ended.
    void runFrames(std::uint64_t frames) {
        const std::uint64_t until = gameUptimeFrames() + frames;
        stop_                     = [this, until] { return gameUptimeFrames() >= until; };
        run();
    }
    /// Runs until the program jumps to address 0 or ended.
    void runToEnd() {
        stop_                 = nullptr;
        cpu().r[CpuState::RA] = 0;
        run();
    }

    protected:
    void runProgram() override {
        execute(0);
    }

    void callProgram(p_word address) override {
        // A return address of its own for each level, where no code can be.
        const p_word marker   = 0xFFFF0000 | ++depth_ << 2;
        cpu().r[CpuState::RA] = marker;
        cpu().pc              = address;
        const Resume resume{*this}; // also when ReturnFromException leaves
        execute(marker);
    }

    void idle() override {
        tick(100);
        pace();
    }

    void onExit(int code) override {
        ended    = true;
        exitCode = code;
    }

    private:
    /// Puts the interpreter's own state back after a nested call.
    struct Resume {
        Interpreter &self;
        p_word       next, loadValue;
        unsigned     loadRegister;

        explicit Resume(Interpreter &interpreter)
            : self(interpreter), next(interpreter.next_), loadValue(interpreter.loadValue_),
              loadRegister(interpreter.loadRegister_) {
            self.loadRegister_ = 0;
        }
        ~Resume() {
            --self.depth_;
            self.next_         = next;
            self.loadValue_    = loadValue;
            self.loadRegister_ = loadRegister;
        }
    };

    void tick(unsigned cycles) {
        const std::uint64_t before = gameUptimeFrames();
        {
            const auto guard = scheduler().lock();
            scheduler().advance(cycles);
        }
        if (onFrame && gameUptimeFrames() != before)
            onFrame();
    }

    void crash(const std::string &why, p_word at) {
        char text[160];
        std::snprintf(text, sizeof text, "%s at %08X (ra %08X)", why.c_str(), static_cast<unsigned>(at),
                      static_cast<unsigned>(cpu().r[CpuState::RA]));
        fault    = text;
        ended    = true;
        exitCode = -1;
    }

    /// Runs from cpu().pc until it reaches @p marker, or there is a reason to stop.
    void execute(p_word marker);

    void set(unsigned index, p_word value) {
        if (index == loadRegister_) // written before the load arrives: the load is lost
            loadRegister_ = 0;
        cpu().r[index] = value;
        cpu().r[0]     = 0;
    }
    /// A value from memory or a coprocessor, seen by the instruction after next.
    void setLater(unsigned index, p_word value) {
        nextLoadRegister_ = index;
        nextLoadValue_    = value;
    }

    std::function<bool()> stop_;
    p_word                next_ = 0; ///< the instruction after this one: the delay slot of a branch
    p_word                depth_        = 0;
    unsigned              loadRegister_ = 0, nextLoadRegister_ = 0;
    p_word                loadValue_ = 0, nextLoadValue_ = 0;
};

inline void Interpreter::execute(p_word marker) {
    CpuState     &state  = cpu();
    auto         &r      = state.r;
    SystemMemory &ram    = memory();
    unsigned      cycles = 0;
    next_                = state.pc + 4;
    bool inDelaySlot     = false;

    while (!ended && !shouldQuit()) {
        if (!inDelaySlot) {
            if (state.pc == marker)
                return;
            if (Bios::isEntry(state.pc)) {
                if (loadRegister_ != 0)
                    r[std::exchange(loadRegister_, 0)] = loadValue_;
                bios().call(state.pc); // whatever it says, the program goes on at PC
                next_ = state.pc + 4;
                cycles += 50;
                continue;
            }
            if (cycles >= 64) {
                tick(std::exchange(cycles, 0));
                if (depth_ == 0 && stop_ && stop_())
                    return;
                if (loadRegister_ == 0) { // not between a load and its arrival
                    pace();
                    next_ = state.pc + 4;
                }
            }
        }
        const p_word pc = state.pc;
        if ((pc & 3) != 0 || (pc & 0x1FFFFFFF) >= SystemMemory::kRAMWindow)
            return crash("no code", pc);
        const p_word op = ram.readWord(pc);
        state.pc        = next_;
        next_ += 4;
        cycles += kCyclesPerInstruction;
        inDelaySlot       = false;
        nextLoadRegister_ = 0;

        const unsigned rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31, amount = op >> 6 & 31;
        const p_word   a = r[rs], b = r[rt];
        const p_word   signedImmediate = static_cast<p_word>(static_cast<std::int32_t>(static_cast<std::int16_t>(op)));
        const p_word   immediate       = op & 0xFFFF;
        const auto     branch          = [&](bool taken, p_word target) {
            inDelaySlot = true;
            if (taken)
                next_ = target;
        };
        const p_word near    = pc + 4 + (signedImmediate << 2);
        const p_word address = a + signedImmediate;
        const auto   less    = [](p_word x, p_word y) { return static_cast<std::int32_t>(x) < static_cast<std::int32_t>(y); };
        const auto   aligned = [&](p_word mask) {
            if ((address & mask) != 0)
                crash("misaligned access", pc);
            return (address & mask) == 0;
        };

        switch (op >> 26) {
            case 0x00:
                switch (op & 63) {
                    case 0x00: set(rd, b << amount); break;
                    case 0x02: set(rd, b >> amount); break;
                    case 0x03: set(rd, static_cast<p_word>(static_cast<std::int32_t>(b) >> amount)); break;
                    case 0x04: set(rd, b << (a & 31)); break;
                    case 0x06: set(rd, b >> (a & 31)); break;
                    case 0x07: set(rd, static_cast<p_word>(static_cast<std::int32_t>(b) >> (a & 31))); break;
                    case 0x08: branch(true, a); break;
                    case 0x09:
                        branch(true, a);
                        set(rd, pc + 8);
                        break;
                    case 0x0C:
                        if (loadRegister_ != 0)
                            r[std::exchange(loadRegister_, 0)] = loadValue_;
                        bios().syscall();
                        next_ = state.pc + 4;
                        break;
                    case 0x0D: bios().breakpoint(op >> 6 & 0xFFFFF); break;
                    case 0x10: set(rd, state.hi); break;
                    case 0x11: state.hi = a; break;
                    case 0x12: set(rd, state.lo); break;
                    case 0x13: state.lo = a; break;
                    case 0x18: {
                        const auto product = static_cast<std::uint64_t>(std::int64_t{static_cast<std::int32_t>(a)} *
                                                                        static_cast<std::int32_t>(b));
                        state.lo           = static_cast<p_word>(product);
                        state.hi           = static_cast<p_word>(product >> 32);
                        break;
                    }
                    case 0x19: {
                        const std::uint64_t product = std::uint64_t{a} * b;
                        state.lo                    = static_cast<p_word>(product);
                        state.hi                    = static_cast<p_word>(product >> 32);
                        break;
                    }
                    case 0x1A:
                        if (b == 0) {
                            state.lo = less(a, 0) ? 1 : 0xFFFFFFFF;
                            state.hi = a;
                        } else if (a == 0x80000000 && b == 0xFFFFFFFF) {
                            state.lo = a;
                            state.hi = 0;
                        } else {
                            state.lo = static_cast<p_word>(static_cast<std::int32_t>(a) / static_cast<std::int32_t>(b));
                            state.hi = static_cast<p_word>(static_cast<std::int32_t>(a) % static_cast<std::int32_t>(b));
                        }
                        break;
                    case 0x1B:
                        state.lo = b == 0 ? 0xFFFFFFFF : a / b;
                        state.hi = b == 0 ? a : a % b;
                        break;
                    case 0x20: // the overflow exception is not modelled
                    case 0x21: set(rd, a + b); break;
                    case 0x22:
                    case 0x23: set(rd, a - b); break;
                    case 0x24: set(rd, a & b); break;
                    case 0x25: set(rd, a | b); break;
                    case 0x26: set(rd, a ^ b); break;
                    case 0x27: set(rd, ~(a | b)); break;
                    case 0x2A: set(rd, less(a, b) ? 1 : 0); break;
                    case 0x2B: set(rd, a < b ? 1 : 0); break;
                    default:   crash("unknown instruction", pc); break;
                }
                break;
            case 0x01: {
                const bool taken = less(a, 0) != ((rt & 1) != 0);
                if ((rt & 0x1E) == 0x10)
                    set(31, pc + 8);
                branch(taken, near);
                break;
            }
            case 0x03: set(31, pc + 8); [[fallthrough]];
            case 0x02: branch(true, ((pc + 4) & 0xF0000000) | (op & 0x03FFFFFF) << 2); break;
            case 0x04: branch(a == b, near); break;
            case 0x05: branch(a != b, near); break;
            case 0x06: branch(less(a, 0) || a == 0, near); break;
            case 0x07: branch(!less(a, 0) && a != 0, near); break;
            case 0x08:
            case 0x09: set(rt, a + signedImmediate); break;
            case 0x0A: set(rt, less(a, signedImmediate) ? 1 : 0); break;
            case 0x0B: set(rt, a < signedImmediate ? 1 : 0); break;
            case 0x0C: set(rt, a & immediate); break;
            case 0x0D: set(rt, a | immediate); break;
            case 0x0E: set(rt, a ^ immediate); break;
            case 0x0F: set(rt, immediate << 16); break;
            case 0x10:
                if (rs == 0x00)
                    setLater(rt, rd == 12 ? state.status : rd == 13 ? state.cause : rd == 14 ? state.epc : 0);
                else if (rs == 0x04 && rd == 12) {
                    state.status = b;
                    wakeCPU();
                } else if (rs == 0x04 && rd == 13)
                    state.cause = b;
                else if (rs == 0x10) // rfe
                    state.status = (state.status & ~0xFu) | (state.status >> 2 & 0xF);
                break;
            case 0x12:
                if ((rs & 0x10) != 0)
                    gte().execute(op);
                else if (rs == 0x00)
                    setLater(rt, gte().readData(rd));
                else if (rs == 0x02)
                    setLater(rt, gte().readControl(rd));
                else if (rs == 0x04)
                    gte().writeData(rd, b);
                else if (rs == 0x06)
                    gte().writeControl(rd, b);
                else
                    crash("unknown GTE instruction", pc);
                break;
            case 0x20: setLater(rt, static_cast<p_word>(static_cast<std::int32_t>(static_cast<std::int8_t>(ram.readByte(address))))); break;
            case 0x21:
                if (aligned(1))
                    setLater(rt, static_cast<p_word>(static_cast<std::int32_t>(static_cast<std::int16_t>(ram.readHalf(address)))));
                break;
            case 0x23:
                if (aligned(3))
                    setLater(rt, ram.readWord(address));
                break;
            case 0x24: setLater(rt, ram.readByte(address)); break;
            case 0x25:
                if (aligned(1))
                    setLater(rt, ram.readHalf(address));
                break;
            case 0x22:
            case 0x26: {
                // The pair sees the register as the other one leaves it.
                const p_word   now   = rt == loadRegister_ ? loadValue_ : b;
                const p_word   word  = ram.readWord(address & ~3u);
                const unsigned shift = (address & 3) * 8;
                setLater(rt, op >> 26 == 0x22 ? (now & (0x00FFFFFFu >> shift)) | word << (24 - shift)
                                              : (now & ~(0xFFFFFFFFu >> shift)) | word >> shift);
                break;
            }
            case 0x28: ram.writeByte(address, static_cast<p_byte>(b)); break;
            case 0x29:
                if (aligned(1))
                    ram.writeHalf(address, static_cast<p_half>(b));
                break;
            case 0x2B:
                if (aligned(3))
                    ram.writeWord(address, b);
                break;
            case 0x2A:
            case 0x2E: {
                const p_word   word  = ram.readWord(address & ~3u);
                const unsigned shift = (address & 3) * 8;
                ram.writeWord(address & ~3u, op >> 26 == 0x2A ? (word & ~(0xFFFFFFFFu >> (24 - shift))) | b >> (24 - shift)
                                                              : (word & ~(0xFFFFFFFFu << shift)) | b << shift);
                break;
            }
            case 0x32:
                if (aligned(3))
                    gte().writeData(rt, ram.readWord(address));
                break;
            case 0x3A:
                if (aligned(3))
                    ram.writeWord(address, gte().readData(rt));
                break;
            default: crash("unknown instruction", pc); break;
        }
        // The load before this instruction arrives now, unless overwritten.
        if (loadRegister_ != 0 && loadRegister_ != nextLoadRegister_)
            r[loadRegister_] = loadValue_;
        loadRegister_ = nextLoadRegister_;
        loadValue_    = nextLoadValue_;
    }
}
