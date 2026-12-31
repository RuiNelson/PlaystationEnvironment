/**
 * @file Bios.cpp
 * @brief Kernel calls: dispatch, events, threads, interrupts, timers and GPU helpers.
 */

#include "system/bios/Bios.hpp"

#include "BiosNames.hpp"
#include "system/RecompiledEnvironment.hpp"
#include "util/Logger.hpp"

#include <algorithm>
#include <cstdio>

namespace {

// Kernel memory. The tables are where the retail kernel has them.
constexpr p_word kTableOfTables = 0x100;
constexpr p_word kTableA        = 0x200;
constexpr p_word kTableB        = 0x874;
constexpr p_word kTableC        = 0x674;
constexpr p_word kKernelHeap    = 0xA000E000;
constexpr p_word kKernelSize    = 0x2000;
/// One word for each function: what the tables point to, and jumping there is
/// the function itself.
constexpr p_word kEntries  = 0x1000;
constexpr p_word kEntriesB = kEntries + 0xC0 * 4;
constexpr p_word kEntriesC = kEntriesB + 0x60 * 4;
constexpr p_word kEntryEnd = kEntriesC + 0x20 * 4;

constexpr unsigned kEventCount  = 16;
constexpr unsigned kThreadCount = 4;

// Event blocks
constexpr p_word kEventSize = 0x1C;
enum : p_word { EventClass = 0x00, EventStatus = 0x04, EventSpec = 0x08, EventMode = 0x0C, EventFunction = 0x10 };
enum : p_word { EventFree = 0, EventDisabled = 0x1000, EventBusy = 0x2000, EventReady = 0x4000 };
constexpr p_word kCallback = 0x1000; ///< mode: run the function instead of getting ready

// Thread blocks
constexpr p_word kThreadSize = 0xC0;
enum : p_word {
    ThreadStatus    = 0x00,
    ThreadRegisters = 0x08,
    ThreadPC        = 0x88,
    ThreadHi        = 0x8C,
    ThreadLo        = 0x90,
    ThreadSR        = 0x94,
    ThreadCause     = 0x98,
};
enum : p_word { ThreadFree = 0x1000, ThreadUsed = 0x4000 };

// Event classes and specs the kernel delivers
constexpr p_word kClassException   = 0xF0000010;
constexpr p_word kClassTimer       = 0xF2000000;
constexpr p_word kSpecInterrupted  = 0x0002;
constexpr p_word kSpecGeneral      = 0x1000;
constexpr p_word kSpecSyscall      = 0x4000;
/// By interrupt number. Counter 2 shares counter 1's: a mistake of the kernel's.
constexpr std::array<p_word, 11> kInterruptClass = {0xF0000001, 0xF0000002, 0xF0000003, 0xF0000004,
                                                    0xF0000005, 0xF0000006, 0xF0000006, 0xF0000008,
                                                    0xF000000B, 0xF0000009, 0xF000000A};

constexpr p_word kInterruptStatus = 0x1F801070;
constexpr p_word kInterruptMask   = 0x1F801074;
/// PAD_init2's own buffers, in kernel memory.
constexpr p_word kPadBuffers = 0x8000C100;
constexpr p_word kPadSize    = 0x22;

constexpr p_word kTimerBase       = 0x1F801100;
constexpr p_word kGP0             = 0x1F801810;
constexpr p_word kGP1             = 0x1F801814;
constexpr p_word kDMAControl      = 0x1F8010F0;
constexpr p_word kDMAInterrupt    = 0x1F8010F4;
constexpr p_word kDMAGPU          = 0x1F8010A0;

constexpr p_word tableOf(p_word vector) {
    return vector == 0xA0 ? kTableA : vector == 0xB0 ? kTableB : kTableC;
}

} // namespace

Bios::Bios(RecompiledEnvironment &environment)
    : environment_(environment), cpu_(environment.cpu_), memory_(environment.memory()) {
}

void Bios::reset() {
    line_.clear();
    reported_.clear();
    heap_      = {};
    random_    = 0;
    hook_      = 0;
    nextToken_ = 0;
    clearTimer_.fill(true);
    clearPad_    = true;
    padsStarted_ = false;
    padBuffer_.fill(0);
    padWordAt_ = 0;
    autoAcknowledge_.fill(false);
    files_.fill({});
    fileError_ = 0;
    directory_.clear();
    search_.clear();
    searchAt_ = 0;
    discWork_.reset();
    discError_.fill(0);
    reportedNames_.clear();
    resetCards();

    for (unsigned i = 0; i < 0xC0; ++i)
        memory_.writeWord(kTableA + 4 * i, kEntries + 4 * i);
    for (unsigned i = 0; i < 0x60; ++i)
        memory_.writeWord(kTableB + 4 * i, kEntriesB + 4 * i);
    for (unsigned i = 0; i < 0x20; ++i)
        memory_.writeWord(kTableC + 4 * i, kEntriesC + 4 * i);
    memory_.writeWord(0x60, 2); // megabytes of RAM
    memory_.writeWord(0x68, 0xFF);
    // What is at address 0, which some games read through null pointers.
    memory_.writeWord(0x00, 0x00000003);
    memory_.writeWord(0x04, 0x275A0C80);
    memory_.writeWord(0x08, 0x03400008);

    heapInit(kernelHeap_, kKernelHeap, kKernelSize);
    const auto block = [this](p_word entry, p_word size) {
        const p_word address = heapAllocate(kernelHeap_, size);
        fill(address, 0, size);
        memory_.writeWord(kTableOfTables + entry, address);
        memory_.writeWord(kTableOfTables + entry + 4, size);
        return address;
    };
    block(0x00, 4 * 8); // the exception chains
    const p_word process = block(0x08, 4);
    const p_word threads = block(0x10, kThreadCount * kThreadSize);
    block(0x20, kEventCount * kEventSize);
    for (unsigned i = 0; i < kThreadCount; ++i)
        memory_.writeWord(threads + i * kThreadSize + ThreadStatus, i == 0 ? ThreadUsed : ThreadFree);
    memory_.writeWord(process, threads);
}

// ── Calls ────────────────────────────────────────────────────────────────────

bool Bios::isEntry(p_word address) {
    const p_word physical = address & 0x1FFFFFFF;
    return physical == 0xA0 || physical == 0xB0 || physical == 0xC0 ||
           (physical >= kEntries && physical < kEntryEnd && (physical & 3) == 0);
}

Bios::Flow Bios::call(p_word address) {
    // Functions of the program's called on the way have a return address too.
    const p_word caller = cpu_.r[CpuState::RA];
    const Flow   flow   = callEntry(address);
    if (flow == Flow::Return) {
        cpu_.r[CpuState::RA] = caller;
        cpu_.pc              = caller;
    }
    return flow;
}

Bios::Flow Bios::callEntry(p_word address) {
    p_word physical = address & 0x1FFFFFFF;
    if (physical < kEntries) { // by number, through the table
        p_word   vector = physical;
        unsigned number = cpu_.r[CpuState::T1] & 0xFF;
        if (vector == 0xC0 && number >= 0x80) { // C(80h) and up repeat B(00h) and up
            vector = 0xB0;
            number -= 0x80;
        }
        const unsigned count = vector == 0xA0 ? 0xC0 : vector == 0xB0 ? 0x60 : 0x20;
        if (number >= count)
            return unknown(vector, number);
        const p_word entry = memory_.readWord(tableOf(vector) + 4 * number);
        if (!isEntry(entry)) { // the program put its own function there
            cpu_.pc = entry;
            return Flow::Call;
        }
        physical = entry & 0x1FFFFFFF;
    }
    if (physical >= kEntriesC)
        return callC((physical - kEntriesC) / 4);
    if (physical >= kEntriesB)
        return callB((physical - kEntriesB) / 4);
    return callA((physical - kEntries) / 4);
}

std::string Bios::nameOf(p_word table, unsigned number) {
    const char *name = nullptr;
    if (table == 0xA0 && number < BiosNames::kA.size())
        name = BiosNames::kA[number];
    else if (table == 0xB0 && number < BiosNames::kB.size())
        name = BiosNames::kB[number];
    else if (table == 0xC0 && number < BiosNames::kC.size())
        name = BiosNames::kC[number];
    char text[96];
    std::snprintf(text, sizeof text, "%c(%02Xh) %s", static_cast<char>('A' + (table - 0xA0) / 0x10), number,
                  name ? name : "unnamed");
    return text;
}

Bios::Flow Bios::unknown(p_word table, unsigned number) {
    if (reported_.insert(table << 16 | number).second)
        Logger::log("[bios] %s is not there, called from %08X", nameOf(table, number).c_str(),
                    static_cast<unsigned>(cpu_.r[CpuState::RA]));
    give(0);
    return Flow::Return;
}

p_word Bios::argument(unsigned index) const {
    return index < 4 ? cpu_.r[CpuState::A0 + index] : memory_.readWord(cpu_.r[CpuState::SP] + 4 * index);
}

void Bios::give(p_word value) {
    cpu_.r[CpuState::V0] = value;
}

/// Calls a function of the program's from inside the kernel. As for any call,
/// it may leave the scratch registers changed.
p_word Bios::callProgram(p_word address, p_word a0, p_word a1) {
    cpu_.r[CpuState::A0] = a0;
    cpu_.r[CpuState::A1] = a1;
    cpu_.r[CpuState::SP] -= 0x18; // room for its arguments
    environment_.callProgram(address);
    cpu_.r[CpuState::SP] += 0x18;
    return cpu_.r[CpuState::V0];
}

Bios::Flow Bios::callA(unsigned number) {
    const p_word a0 = argument(0), a1 = argument(1), a2 = argument(2);
    switch (number) {
        // The first ones are in table B too.
        case 0x00: give(openFile(a0, a1)); break;
        case 0x01: give(seekFile(a0, a1, a2)); break;
        case 0x02:
            if (a0 < 2)
                return unknown(0xA0, number);
            give(readFile(a0, a1, a2));
            break;
        case 0x04: give(closeFile(a0)); break;
        case 0x05:
            if (a0 < 2)
                return unknown(0xA0, number);
            give(failFile(0x16));
            break;
        case 0x08: // one byte is never a whole sector
            if (a0 < 2)
                return unknown(0xA0, number);
            give(readFile(a0, 0, 1));
            break;
        case 0x03:
            if (a0 != 1) { // nothing can be written to a disc
                const OpenFile *const open = file(a0);
                give(!open                                       ? failFile(0x09)
                     : open->device == OpenFile::Device::Card ? transferCardFile(a0, a1, a2, true)
                                                              : 0);
                break;
            }
            for (p_word i = 0; i < a2; ++i)
                write(static_cast<char>(memory_.readByte(a1 + i)));
            give(a2);
            break;
        case 0x06:
        case 0x3A: environment_.exitProgram(static_cast<int>(a0));
        case 0x07: give(a0 < 2 ? 1 : 0); break;
        case 0x09:
            if (a1 != 1) {
                const OpenFile *const open = file(a1);
                give(!open                                       ? failFile(0x09)
                     : open->device == OpenFile::Device::Card ? failFile(0x16) // not a whole sector
                                                              : 0);
                break;
            }
            write(static_cast<char>(a0));
            give(1);
            break;
        case 0x3C: write(static_cast<char>(a0)); break;
        case 0x3E:
            if (a0 == 0) {
                for (const char c : std::string_view("<NULL>"))
                    write(c);
                break;
            }
            for (p_word at = a0; memory_.readByte(at) != 0; ++at)
                write(static_cast<char>(memory_.readByte(at)));
            break;
        case 0x3F: print(a0); break;

        case 0x0A: {
            const p_word c = a0 & 0xFF;
            give(c >= '0' && c <= '9'   ? c - '0'
                 : c >= 'A' && c <= 'Z' ? c - 'A' + 10
                 : c >= 'a' && c <= 'z' ? c - 'a' + 10
                                        : 9'999'999);
            break;
        }
        case 0x0C: give(this->number(a0, a1, a2, false, false)); break;
        case 0x0D: give(this->number(a0, a1, a2, true, false)); break;
        case 0x0E:
        case 0x0F: give((a0 >> 31) != 0 ? 0 - a0 : a0); break;
        case 0x10:
        case 0x11: give(this->number(a0, 0, 10, true, true)); break;
        case 0x12: { // the two results of strtol the other way round
            const p_word value = this->number(a0, a1, 10, true, false);
            give(memory_.readWord(a1));
            memory_.writeWord(a1, value);
            break;
        }
        case 0x13:
            saveJump(a0);
            give(0);
            break;
        case 0x14:
            loadJump(a0);
            give(a1);
            return Flow::Jump;

        case 0x15:
            if (a0 != 0 && a1 != 0)
                copyText(a0 + length(a0), a1, ~p_word{0}, false);
            give(a0 != 0 && a1 != 0 ? a0 : 0);
            break;
        case 0x16: {
            if (a0 == 0 || a1 == 0) {
                give(0);
                break;
            }
            const p_word at   = a0 + length(a0);
            const p_word most = static_cast<std::int32_t>(a2) > 0 ? a2 : 0;
            copyText(at, a1, most, false);
            if (length(a1) >= most)
                memory_.writeByte(at + most, 0);
            give(a0);
            break;
        }
        case 0x17: give(compareText(a0, a1, ~p_word{0})); break;
        case 0x18: give(compareText(a0, a1, a2)); break;
        case 0x19: give(copyText(a0, a1, ~p_word{0}, false)); break;
        case 0x1A: give(copyText(a0, a1, a2, true)); break;
        case 0x1B: give(length(a0)); break;
        case 0x1C:
        case 0x1E: give(findCharacter(a0, static_cast<p_byte>(a1), false)); break;
        case 0x1D:
        case 0x1F: give(findCharacter(a0, static_cast<p_byte>(a1), true)); break;
        case 0x20: { // gives the text itself when nothing is found and it is not empty
            const p_word at = a0 + span(a0, a1, false);
            give(memory_.readByte(at) != 0 ? at : memory_.readByte(a0) != 0 ? a0 : 0);
            break;
        }
        case 0x21: give(span(a0, a1, true)); break;
        case 0x22: give(span(a0, a1, false)); break;
        case 0x23: give(nextToken(a0, a1)); break;
        case 0x24: give(findText(a0, a1)); break;
        case 0x25: give((a0 & 0xFF) >= 'a' && (a0 & 0xFF) <= 'z' ? (a0 & 0xFF) - 0x20 : a0 & 0xFF); break;
        case 0x26: give((a0 & 0xFF) >= 'A' && (a0 & 0xFF) <= 'Z' ? (a0 & 0xFF) + 0x20 : a0 & 0xFF); break;

        case 0x27:
            if (a0 != 0)
                copy(a1, a0, a2);
            give(a0);
            break;
        case 0x28: give(fill(a0, 0, a1)); break;
        case 0x29:
        case 0x2D: give(compare(a0, a1, a2)); break;
        case 0x2A: give(copy(a0, a1, a2)); break;
        case 0x2B: give(fill(a0, static_cast<p_byte>(a1), a2)); break;
        case 0x2C: give(move(a0, a1, a2)); break;
        case 0x2E: {
            p_word found = 0;
            for (p_word i = 0; a0 != 0 && i < std::min(a2, SystemMemory::kRAMSize) && found == 0; ++i)
                if (memory_.readByte(a0 + i) == (a1 & 0xFF))
                    found = a0 + i;
            give(found);
            break;
        }
        case 0x2F:
            random_ = random_ * 0x41C64E6D + 0x3039;
            give(random_ >> 16 & 0x7FFF);
            break;
        case 0x30: random_ = a0; break;
        case 0x31: sort(a0, a1, a2, argument(3)); break;
        case 0x35: give(search(false)); break;
        case 0x36: give(search(true)); break;

        case 0x33: give(heapAllocate(heap_, a0)); break;
        case 0x34: heapFree(a0); break;
        case 0x37: {
            const p_word block = heapAllocate(heap_, a0 * a1);
            if (block != 0)
                fill(block, 0, a0 * a1);
            give(block);
            break;
        }
        case 0x38: {
            if (a0 != 0 && a1 == 0) {
                heapFree(a0);
                give(0);
                break;
            }
            const p_word block = heapAllocate(heap_, a1);
            if (a0 != 0 && block != 0) {
                copy(block, a0, std::min(a1, memory_.readWord(a0 - 4) & ~3u));
                heapFree(a0);
            }
            give(block);
            break;
        }
        case 0x39: heapInit(heap_, a0, a1); break;

        case 0x40: systemError("unresolved exception"); break;
        case 0xA1: systemError("SystemError called"); break;
        case 0x41: give(loadProgram(a0, a1, false) ? 1 : 0); break;
        case 0x42: give(loadProgram(a0, a1, true) ? 1 : 0); break;
        case 0x43:
            execute(a0, a1, a2);
            give(1);
            break;
        case 0x51: loadAndExecute(a0, a1, a2); break;
        case 0x44: environment_.flushCache(); break;

        case 0x46: { // GPU_dw
            const p_word count = a2 * argument(3) / 2, source = argument(4);
            memory_.writeWord(kGP0, 0xA0000000);
            memory_.writeWord(kGP0, a1 << 16 | (a0 & 0xFFFF));
            memory_.writeWord(kGP0, argument(3) << 16 | (a2 & 0xFFFF));
            for (p_word i = 0; i < count; ++i)
                memory_.writeWord(kGP0, memory_.readWord(source + 4 * i));
            give(source + 4 * count);
            break;
        }
        case 0x47: { // gpu_send_dma
            const p_word blocks = a2 * argument(3) / 32, source = argument(4);
            gpuSync();
            memory_.writeWord(kGP0, 0xA0000000);
            memory_.writeWord(kGP0, a1 << 16 | (a0 & 0xFFFF));
            memory_.writeWord(kGP0, argument(3) << 16 | (a2 & 0xFFFF));
            memory_.writeWord(kGP1, 0x04000002);
            memory_.writeWord(kDMAControl, memory_.readWord(kDMAControl) | 0x800);
            memory_.writeWord(kDMAGPU, source);
            memory_.writeWord(kDMAGPU + 4, blocks << 16 | 0x10);
            memory_.writeWord(kDMAGPU + 8, 0x01000201);
            give(kGP0);
            break;
        }
        case 0x48: memory_.writeWord(kGP1, a0); break;
        case 0x49:
            give(gpuSync());
            memory_.writeWord(kGP0, a0);
            break;
        case 0x4A:
            gpuSync();
            for (p_word i = 0; i < a1; ++i)
                memory_.writeWord(kGP0, memory_.readWord(a0 + 4 * i));
            give(0);
            break;
        case 0x4B:
            gpuSync();
            memory_.writeWord(kGP1, 0x04000002);
            memory_.writeWord(kDMAInterrupt, 0);
            memory_.writeWord(kDMAControl, memory_.readWord(kDMAControl) | 0x800);
            memory_.writeWord(kDMAGPU, a0);
            memory_.writeWord(kDMAGPU + 4, 0);
            memory_.writeWord(kDMAGPU + 8, 0x01000401);
            break;
        case 0x4C:
            memory_.writeWord(kDMAGPU + 8, 0x401);
            memory_.writeWord(kGP1, 0x04000000);
            memory_.writeWord(kGP1, 0x02000000);
            memory_.writeWord(kGP1, 0x01000000);
            give(kGP1);
            break;
        case 0x4D: give(memory_.readWord(kGP1)); break;
        case 0x4E: give(gpuSync()); break;

        case 0x55:
        case 0x70:
            initCards();
            give(0);
            break;
        // Taking the disc drive in and out of use: there is nothing to do.
        case 0x54:
        case 0x56:
        case 0x71:
        case 0x72: give(0); break;

        case 0x78:
        case 0x7C:
        case 0x7E:
        case 0x81:
        case 0x94:
        case 0xA4:
        case 0xA5:
        case 0xA6: give(discFunction(number, a0, a1, a2)); break;
        // The drive's handlers are always there (runHandlers()).
        case 0x90:
        case 0x91:
        case 0x92:
        case 0x93:
        case 0x95:
        case 0x96:
        case 0x9E:
        case 0xA2:
        case 0xA3: give(0); break;

        // What the kernel does by itself after each sector.
        case 0xA7:
        case 0xA8:
        case 0xA9:
        case 0xAA:
        case 0xAE: give(0); break;
        case 0xAB: give(lookAtCard(a0) ? 1 : 0); break;
        case 0xAC: give(loadCard(a0) ? 1 : 0); break;
        case 0xAD:
            give(cardFormat_ ? 1 : 0);
            cardFormat_ = a0 != 0;
            break;
        case 0xAF: give(testCard(a0)); break;

        case 0x9C: break; // SetConf: the blocks stay as they are
        case 0x9D:
            memory_.writeWord(a0, kEventCount);
            memory_.writeWord(a1, kThreadCount);
            memory_.writeWord(a2, 0x801FFF00);
            break;
        case 0x9F: memory_.writeWord(0x60, a0); break;
        case 0xB4: give(a0 == 0 ? 0x19951204 : a0 == 1 ? 3 : a0 == 5 ? 2048 : 0); break;

        default:
            if ((number >= 0x57 && number <= 0x5A) || (number >= 0x73 && number <= 0x77) ||
                (number >= 0x82 && number <= 0x8F)) { // empty in the kernel as well
                give(0);
                break;
            }
            return unknown(0xA0, number);
    }
    return Flow::Return;
}

Bios::Flow Bios::callB(unsigned number) {
    const p_word a0 = argument(0), a1 = argument(1);
    if (number >= 0x32 && number <= 0x3B)
        return callA(number - 0x32);
    if (number >= 0x3C && number <= 0x3F)
        return callA(number - 0x3C + 0x3B);
    switch (number) {
        case 0x00: give(heapAllocate(kernelHeap_, a0)); break;
        case 0x01: heapFree(a0); break;
        case 0x02: give(initTimer(a0, a1, argument(2))); break;
        case 0x03: give(a0 < 3 ? memory_.readHalf(kTimerBase + 0x10 * a0) : 0); break;
        case 0x04:
        case 0x05: {
            const p_word bit  = a0 == 3 ? 1 : a0 < 3 ? 0x10u << a0 : 0;
            const p_word mask = memory_.readWord(kInterruptMask);
            memory_.writeWord(kInterruptMask, number == 0x04 ? mask | bit : mask & ~bit);
            give(number == 0x05 || a0 < 3 ? 1 : 0);
            break;
        }
        case 0x06:
            if (a0 < 3)
                memory_.writeHalf(kTimerBase + 0x10 * a0, 0);
            give(a0 < 3 ? 1 : 0);
            break;
        case 0x07: deliverEvent(a0, a1); break;
        case 0x08: give(openEvent(a0, a1, argument(2), argument(3))); break;
        case 0x09:
        case 0x0C:
        case 0x0D:
            if (const p_word event = eventBlock(a0); event != 0) {
                p_word status = memory_.readWord(event + EventStatus);
                if (number == 0x09)
                    status = EventFree;
                else if (status != EventFree)
                    status = number == 0x0C ? EventBusy : EventDisabled;
                memory_.writeWord(event + EventStatus, status);
            }
            give(1);
            break;
        case 0x0A: give(waitEvent(a0)); break;
        case 0x0B: give(testEvent(a0)); break;
        case 0x0E: give(openThread(a0, a1, argument(2))); break;
        case 0x0F:
            if ((a0 & 0xFFFF) < kThreadCount)
                memory_.writeWord(memory_.readWord(kTableOfTables + 0x10) + (a0 & 0xFFFF) * kThreadSize, ThreadFree);
            give(1);
            break;
        case 0x10:
            if ((a0 & 0xFFFF) >= kThreadCount) {
                give(0);
                break;
            }
            return changeThread(memory_.readWord(kTableOfTables + 0x10) + (a0 & 0xFFFF) * kThreadSize,
                                cpu_.r[CpuState::RA]);
        case 0x12:
            initPads(a0, a1, argument(2), argument(3));
            give(1);
            break;
        case 0x13:
            // The pads are read in the VBlank handler after the timers', which
            // would otherwise acknowledge it and leave.
            padsStarted_   = true;
            clearTimer_[3] = false;
            memory_.writeWord(kInterruptStatus, ~1u);
            memory_.writeWord(kInterruptMask, memory_.readWord(kInterruptMask) | 1);
            give(1);
            break;
        case 0x14:
            padsStarted_ = false;
            give(1);
            break;
        case 0x15:
            if ((a0 & ~1u) != 0x20000000) {
                give(0);
                break;
            }
            initPads(kPadBuffers, kPadSize, kPadBuffers + kPadSize + 2, kPadSize);
            padWordAt_ = a1;
            callB(0x13);
            give(2);
            break;
        case 0x16: {
            const p_word word = padWord();
            if (padWordAt_ != 0)
                memory_.writeWord(padWordAt_, word);
            give(word);
            break;
        }
        case 0x17: throw ReturnFromException{};
        case 0x18:
            hook_ = 0;
            give(0);
            break;
        case 0x19: hook_ = a0; break;
        case 0x20: undeliverEvent(a0, a1); break;
        case 0x40:
            if (const auto path = discPath(text(a0))) {
                directory_ = *path;
                give(1);
            } else {
                failFile(0x13);
                give(0);
            }
            break;
        case 0x41: give(formatDevice(a0)); break;
        case 0x42: give(firstFile(a0, a1)); break;
        case 0x43: give(nextFile(a0)); break;
        case 0x44: give(changeCardFile(CardChange::Rename, a0, a1)); break;
        case 0x45: give(changeCardFile(CardChange::Erase, a0)); break;
        case 0x46: give(changeCardFile(CardChange::Undelete, a0)); break;
        case 0x4A:
            cardPads_ = a0 != 0;
            give(1);
            break;
        case 0x4B:
            startCards();
            memory_.writeWord(kInterruptStatus, ~1u);
            memory_.writeWord(kInterruptMask, memory_.readWord(kInterruptMask) | 1);
            give(1);
            break;
        case 0x4C:
            cardsStarted_ = false;
            padsStarted_  = padsStarted_ && !cardPads_;
            give(1);
            break;
        case 0x4D:
        case 0x4E:
        case 0x4F:
        case 0x50:
        case 0x58:
        case 0x5C:
        case 0x5D: give(cardFunction(number, a0, a1, argument(2))); break;
        case 0x54: give(fileError_); break;
        case 0x55: give(file(a0) ? file(a0)->error : 0xFFFFFFFF); break;
        case 0x56: give(kTableC); break;
        case 0x57: give(kTableB); break;
        case 0x5B:
            give(clearPad_ ? 1 : 0);
            clearPad_ = a0 != 0;
            break;
        default: return unknown(0xB0, number);
    }
    return Flow::Return;
}

Bios::Flow Bios::callC(unsigned number) {
    const p_word a0 = argument(0), a1 = argument(1);
    const p_word chain = memory_.readWord(kTableOfTables) + (a0 & 3) * 8;
    switch (number) {
        case 0x1A:
            give(findDeleted_ ? 1 : 0);
            findDeleted_ = a0 != 0;
            break;
        case 0x1D: give(findDeleted_ ? 1 : 0); break;
        // The kernel's own handlers are always there (runHandlers()).
        case 0x00:
        case 0x01:
        case 0x07:
        case 0x0C:
        case 0x12:
        case 0x1C: give(0); break;
        case 0x02:
            memory_.writeWord(a1, memory_.readWord(chain));
            memory_.writeWord(chain, a1);
            give(0);
            break;
        case 0x03: {
            // The real one only finds the first element. Nothing can rely on it
            // failing, so this one finds them all.
            p_word link = chain;
            for (unsigned i = 0; i < 256 && memory_.readWord(link) != 0; ++i) {
                if (memory_.readWord(link) == a1) {
                    memory_.writeWord(link, memory_.readWord(a1));
                    give(a1);
                    return Flow::Return;
                }
                link = memory_.readWord(link);
            }
            give(0);
            break;
        }
        case 0x08: heapInit(kernelHeap_, a0, a1); break;
        case 0x0A:
            if (a0 < 4) {
                give(clearTimer_[a0] ? 1 : 0);
                clearTimer_[a0] = a1 != 0;
            } else {
                give(0);
            }
            break;
        case 0x0D:
            if (a0 < autoAcknowledge_.size())
                autoAcknowledge_[a0] = a1 != 0;
            break;
        case 0x0E:
        case 0x0F:
        case 0x10:
        case 0x11:
        case 0x13:
        case 0x14:
        case 0x1B: give(0); break;
        default: return unknown(0xC0, number);
    }
    return Flow::Return;
}

Bios::Flow Bios::syscall() {
    constexpr p_word kInterrupts = CpuState::InterruptsEnabled | CpuState::HardwareInterrupt;
    const p_word     next        = cpu_.pc;
    const auto       before      = cpu_.r;
    switch (cpu_.r[CpuState::A0]) {
        case 0: break;
        case 1:
            give(cpu_.interruptsEnabled() ? 1 : 0);
            cpu_.status &= ~kInterrupts;
            break;
        case 2:
            cpu_.status |= kInterrupts;
            environment_.wakeCPU(); // one may have been waiting
            break;
        case 3: return changeThread(cpu_.r[CpuState::A1], next);
        default:
            deliverEvent(kClassException, kSpecSyscall);
            cpu_.r = before;
            break;
    }
    cpu_.pc = next;
    return Flow::Return;
}

void Bios::breakpoint(p_word code) {
    deliverEvent(kClassException, kSpecGeneral);
    char what[64];
    std::snprintf(what, sizeof what, "break %05Xh%s", static_cast<unsigned>(code),
                  code == 0x1C00 ? " (division by zero)" : code == 0x1800 ? " (division overflow)" : "");
    systemError(what);
}

void Bios::systemError(const char *what) {
    Logger::log("[bios] the program crashed: %s, called from %08X", what, static_cast<unsigned>(cpu_.r[CpuState::RA]));
    environment_.exitProgram(-1);
}

// ── Events ───────────────────────────────────────────────────────────────────

p_word Bios::eventBlock(p_word handle) const {
    const p_word index = handle & 0xFFFF;
    return handle >> 24 == 0xF1 && index < kEventCount ? memory_.readWord(kTableOfTables + 0x20) + index * kEventSize : 0;
}

p_word Bios::openEvent(p_word eventClass, p_word spec, p_word mode, p_word function) {
    for (p_word index = 0; index < kEventCount; ++index) {
        const p_word event = eventBlock(0xF1000000 | index);
        if (memory_.readWord(event + EventStatus) != EventFree)
            continue;
        memory_.writeWord(event + EventClass, eventClass);
        memory_.writeWord(event + EventStatus, EventDisabled);
        memory_.writeWord(event + EventSpec, spec);
        memory_.writeWord(event + EventMode, mode);
        memory_.writeWord(event + EventFunction, function);
        return 0xF1000000 | index;
    }
    return 0xFFFFFFFF;
}

void Bios::deliverEvent(p_word eventClass, p_word spec) {
    for (p_word index = 0; index < kEventCount; ++index) {
        const p_word event = eventBlock(0xF1000000 | index);
        if (memory_.readWord(event + EventStatus) != EventBusy || memory_.readWord(event + EventClass) != eventClass ||
            memory_.readWord(event + EventSpec) != spec)
            continue;
        if (memory_.readWord(event + EventMode) != kCallback)
            memory_.writeWord(event + EventStatus, EventReady);
        else if (const p_word function = memory_.readWord(event + EventFunction); function != 0)
            callProgram(function);
    }
}

void Bios::undeliverEvent(p_word eventClass, p_word spec) {
    for (p_word index = 0; index < kEventCount; ++index) {
        const p_word event = eventBlock(0xF1000000 | index);
        if (memory_.readWord(event + EventStatus) == EventReady && memory_.readWord(event + EventClass) == eventClass &&
            memory_.readWord(event + EventSpec) == spec)
            memory_.writeWord(event + EventStatus, EventBusy);
    }
}

p_word Bios::testEvent(p_word handle) {
    const p_word event = eventBlock(handle);
    if (event == 0 || memory_.readWord(event + EventStatus) != EventReady)
        return 0;
    memory_.writeWord(event + EventStatus, EventBusy);
    return 1;
}

p_word Bios::waitEvent(p_word handle) {
    const p_word event = eventBlock(handle);
    if (event == 0)
        return 0;
    while (testEvent(handle) == 0) {
        if (memory_.readWord(event + EventStatus) != EventBusy)
            return 0;
        environment_.idle();
        if (environment_.shouldQuit())
            return 0;
    }
    return 1;
}

// ── Threads ──────────────────────────────────────────────────────────────────

p_word Bios::currentThread() const {
    return memory_.readWord(memory_.readWord(kTableOfTables + 0x08));
}

/// Puts the registers in the current thread's block; it will go on at @p pc.
void Bios::saveThread(p_word pc) {
    const p_word thread = currentThread();
    for (unsigned i = 0; i < 32; ++i)
        memory_.writeWord(thread + ThreadRegisters + 4 * i, cpu_.r[i]);
    memory_.writeWord(thread + ThreadPC, pc);
    memory_.writeWord(thread + ThreadHi, cpu_.hi);
    memory_.writeWord(thread + ThreadLo, cpu_.lo);
    // As the exception left it, with the interrupt switch pushed one level up.
    memory_.writeWord(thread + ThreadSR, (cpu_.status & ~0x3Fu) | (cpu_.status << 2 & 0x3F));
    memory_.writeWord(thread + ThreadCause, cpu_.cause);
}

/// Takes the registers of the current thread, which need not be the one saved.
void Bios::loadThread() {
    const p_word thread = currentThread();
    for (unsigned i = 1; i < 32; ++i)
        cpu_.r[i] = memory_.readWord(thread + ThreadRegisters + 4 * i);
    cpu_.pc           = memory_.readWord(thread + ThreadPC);
    cpu_.epc          = cpu_.pc;
    cpu_.hi           = memory_.readWord(thread + ThreadHi);
    cpu_.lo           = memory_.readWord(thread + ThreadLo);
    const p_word saved = memory_.readWord(thread + ThreadSR);
    cpu_.status       = (saved & ~0xFu) | (saved >> 2 & 0xF);
}

p_word Bios::openThread(p_word pc, p_word sp, p_word gp) {
    for (p_word index = 0; index < kThreadCount; ++index) {
        const p_word thread = memory_.readWord(kTableOfTables + 0x10) + index * kThreadSize;
        if (memory_.readWord(thread + ThreadStatus) != ThreadFree)
            continue;
        memory_.writeWord(thread + ThreadStatus, ThreadUsed);
        memory_.writeWord(thread + ThreadPC, pc);
        memory_.writeWord(thread + ThreadRegisters + 4 * CpuState::GP, gp);
        memory_.writeWord(thread + ThreadRegisters + 4 * CpuState::SP, sp);
        memory_.writeWord(thread + ThreadRegisters + 4 * CpuState::FP, sp);
        return 0xFF000000 | index;
    }
    return 0xFFFFFFFF;
}

Bios::Flow Bios::changeThread(p_word block, p_word returnTo) {
    give(1); // what this thread sees when it is back
    if (block == currentThread())
        return Flow::Return;
    saveThread(returnTo);
    memory_.writeWord(memory_.readWord(kTableOfTables + 0x08), block);
    loadThread();
    return Flow::Jump;
}

// ── Interrupts ───────────────────────────────────────────────────────────────

void Bios::handleInterrupt() {
    saveThread(cpu_.pc);
    cpu_.status = (cpu_.status & ~0x3Fu) | (cpu_.status << 2 & 0x3F);
    cpu_.cause  = CpuState::HardwareInterrupt;
    cpu_.epc    = cpu_.pc;
    try {
        runHandlers();
    } catch (const ReturnFromException &) {
        // Whichever handler dealt with it wants no more of them run.
    }
    loadThread();
}

void Bios::runHandlers() {
    // The kernel handles exceptions on a stack of its own.
    constexpr p_word kExceptionStack = 0x8000CFF0;
    const auto       pending         = [this] { return memory_.readWord(kInterruptStatus) & memory_.readWord(kInterruptMask); };
    cpu_.r[CpuState::SP]             = kExceptionStack;
    for (unsigned priority = 0; priority < 4; ++priority) {
        // The program's handlers are in front of the kernel's.
        p_word element = memory_.readWord(memory_.readWord(kTableOfTables) + priority * 8);
        for (unsigned i = 0; element != 0 && i < 256; ++i) {
            const p_word next = memory_.readWord(element), second = memory_.readWord(element + 4);
            const p_word first = memory_.readWord(element + 8);
            if (first != 0) {
                const p_word wants = callProgram(first);
                if (wants != 0 && second != 0)
                    callProgram(second, wants);
            }
            element = next;
        }
        if (priority == 0) {
            if ((pending() & interruptBit(Interrupt::CDROM)) != 0)
                stepDiscWork();
        } else if (priority == 1) {
            if ((pending() & interruptBit(Interrupt::VBlank)) != 0) {
                stepCards();
                timerInterrupt(3);
            }
            for (const unsigned timer : {2u, 1u, 0u})
                if ((pending() & 0x10u << timer) != 0)
                    timerInterrupt(timer);
        } else if (priority == 2) {
            if ((padsStarted_ || cardsStarted_) && (pending() & interruptBit(Interrupt::VBlank)) != 0) {
                if (padsStarted_)
                    readPads();
                if (clearPad_)
                    memory_.writeWord(kInterruptStatus, ~1u);
            }
        } else if (priority == 3) {
            for (unsigned source = 0; source < kInterruptClass.size(); ++source) {
                if ((pending() >> source & 1) == 0)
                    continue;
                deliverEvent(kInterruptClass[source], kSpecGeneral);
                if (autoAcknowledge_[source])
                    memory_.writeWord(kInterruptStatus, ~(1u << source));
            }
        }
    }
    if (hook_ != 0) { // the program's own exit from the handler, by a setjmp buffer
        loadJump(hook_);
        give(1);
        environment_.callProgram(cpu_.pc);
    }
}

/// Timers 0-2, or VBlank as 3.
void Bios::timerInterrupt(unsigned timer) {
    deliverEvent(kClassTimer | timer, kSpecInterrupted);
    if (!clearTimer_[timer])
        return;
    memory_.writeWord(kInterruptStatus, ~(timer == 3 ? 1u : 0x10u << timer));
    throw ReturnFromException{};
}

void Bios::saveJump(p_word buffer) {
    memory_.writeWord(buffer, cpu_.r[CpuState::RA]);
    memory_.writeWord(buffer + 4, cpu_.r[CpuState::SP]);
    memory_.writeWord(buffer + 8, cpu_.r[CpuState::FP]);
    for (unsigned i = 0; i < 8; ++i)
        memory_.writeWord(buffer + 0x0C + 4 * i, cpu_.r[CpuState::S0 + i]);
    memory_.writeWord(buffer + 0x2C, cpu_.r[CpuState::GP]);
}

void Bios::loadJump(p_word buffer) {
    cpu_.pc              = memory_.readWord(buffer);
    cpu_.r[CpuState::RA] = cpu_.pc;
    cpu_.r[CpuState::SP] = memory_.readWord(buffer + 4);
    cpu_.r[CpuState::FP] = memory_.readWord(buffer + 8);
    for (unsigned i = 0; i < 8; ++i)
        cpu_.r[CpuState::S0 + i] = memory_.readWord(buffer + 0x0C + 4 * i);
    cpu_.r[CpuState::GP] = memory_.readWord(buffer + 0x2C);
}

// ── Pads ─────────────────────────────────────────────────────────────────────

void Bios::initPads(p_word first, p_word firstSize, p_word second, p_word secondSize) {
    padBuffer_ = {first, second};
    padWordAt_ = 0;
    fill(first, 0, firstSize);
    fill(second, 0, secondSize);
}

/// A status byte, 0 or FFh for no answer, then what the pad sent without 5Ah.
void Bios::readPads() {
    for (unsigned port = 0; port < 2; ++port) {
        const p_word buffer = padBuffer_[port];
        if (buffer == 0)
            continue;
        std::vector<p_byte> data;
        {
            const auto guard = environment_.scheduler().lock();
            data             = environment_.pad(port).readAll();
        }
        const bool there = data.size() >= 2;
        memory_.writeByte(buffer, there ? 0x00 : 0xFF);
        if (!there)
            continue;
        memory_.writeByte(buffer + 1, data[0]);
        for (std::size_t i = 2; i < data.size(); ++i)
            memory_.writeByte(buffer + static_cast<p_word>(i), data[i]);
    }
    if (padWordAt_ != 0)
        memory_.writeWord(padWordAt_, padWord());
}

/// Both pads' buttons in one word, for PAD_dr: only digital pads count.
p_word Bios::padWord() const {
    p_word word = 0;
    for (unsigned port = 0; port < 2; ++port) {
        const p_word buffer = padBuffer_[port];
        const bool   good   = buffer != 0 && memory_.readByte(buffer) == 0 && memory_.readByte(buffer + 1) == 0x41;
        const p_word half   = good ? p_word{memory_.readByte(buffer + 2)} << 8 | memory_.readByte(buffer + 3) : 0xFFFF;
        word |= half << (16 * port);
    }
    return word;
}

// ── Timers and GPU ───────────────────────────────────────────────────────────

p_word Bios::initTimer(unsigned timer, p_word reload, p_word flags) {
    if (timer > 2)
        return 0;
    const p_word base = kTimerBase + 0x10 * timer;
    memory_.writeWord(base + 4, 0);
    memory_.writeWord(base + 8, reload);
    memory_.writeWord(base + 4, 0x48 | ((flags & 0x10) != 0 ? 1u : 0u) | ((flags & 1) == 0 ? 0x100u : 0u) |
                                    ((flags & 0x1000) != 0 ? 0x10u : 0u));
    return 1;
}

p_word Bios::gpuSync() {
    if ((memory_.readWord(kGP1) >> 29 & 3) == 0)
        return 0;
    while ((memory_.readWord(kDMAGPU + 8) >> 24 & 1) != 0 && !environment_.shouldQuit())
        environment_.idle();
    memory_.writeWord(kGP1, 0x04000000);
    return 0;
}
