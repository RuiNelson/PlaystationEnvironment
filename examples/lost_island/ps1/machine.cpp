// The game's machine when it is a real one.

#include "hw/machine.hpp"

#include "clib/memory.h"

#ifdef LOST_ISLAND_PROFILE
/// Where the program was, 5,700 times a second: a count for every 32 bytes of it. See tools/profiler.py.
namespace {
u32 profile[4096];
}
#endif

extern "C" {
extern u8  __bss_end[];
extern u32 exceptionJump[4];
void       flushCache();

/// Where everything that interrupts the program ends up. Returns where to go on.
u32 handleException(u32 cause, u32 from) {
    if ((cause >> 2 & 31) != 0) { // a mistake: leave word of it, and stop
        hw::write32(0x801FFF80, cause);
        hw::write32(0x801FFF84, from);
        hw::write32(hw::kGP1, 0);
        for (;;) {
        }
    }
    const u32 pending = hw::read32(hw::kIStat) & hw::read32(hw::kIMask);
#ifdef LOST_ISLAND_PROFILE
    if ((pending & 1u << hw::kTimer0) != 0)
        ++profile[(from & 0x1FFFFF) - 0x10000 < 0x20000 ? ((from & 0x1FFFFF) - 0x10000) >> 5 : 4095];
#endif
    hw::write32(hw::kIStat, ~pending);
    for (unsigned source = 0; source < 11; ++source)
        if ((pending >> source & 1) != 0)
            hw::onInterrupt(source);
    // A command for the GTE that was about to run has run all the same.
    if ((*reinterpret_cast<const u32 *>(from) & 0xFE000000) == 0x4A000000 && (cause >> 31) == 0)
        return from + 4;
    return from;
}

void startMachine();
}

namespace hw {

namespace {
ec_arena memory;
constexpr u32 kStack = 16 * 1024;
} // namespace

void *allocate(u32 size) {
    void *const at = ec_arena_take(&memory, size);
    if (!at)
        asm volatile("break 7");
    return at;
}
u32  allocated() { return ec_arena_mark(&memory); }
void release(u32 mark) { ec_arena_release(&memory, mark); }
u32  unallocated() { return ec_arena_left(&memory); }

} // namespace hw

void startMachine() {
    asm volatile("mtc0 $0, $12\n\tnop\n\tnop");
    hw::write32(hw::kIMask, 0);
    for (u32 i = 0; i < 4; ++i)
        hw::write32(0x80000080 + i * 4, exceptionJump[i]);
    flushCache();
    ec_arena_start(&hw::memory, __bss_end, 0x80200000u - hw::kStack - reinterpret_cast<u32>(__bss_end));
    asm volatile("mtc0 $0, $12\n\tnop\n\tnop");
    // Coprocessors 0 and 2, and interrupts
    asm volatile("mtc0 %0, $12\n\tnop\n\tnop" :: "r"(0x50000401));
#ifdef LOST_ISLAND_PROFILE
    hw::write16(hw::kTimerBase + 8, 5903);
    hw::write16(hw::kTimerBase + 4, 0x0058);
    hw::write32(0x801FFF9C, reinterpret_cast<u32>(profile) & 0x1FFFFF);
#endif
    program::run();
}
