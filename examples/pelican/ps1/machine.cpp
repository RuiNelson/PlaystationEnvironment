// The game's machine when it is a real one.

#include "../src/hardware.hpp"

#ifdef PELICAN_PROFILE
namespace hw {
u32 marks[16], stage, samples[4096], sampled;
}
#endif

extern "C" {
extern u8  __bss_end[];
extern u32 exceptionJump[4];
void       flushCache();

void *memcpy(void *to, const void *from, std::size_t size) {
    u8       *t = static_cast<u8 *>(to);
    const u8 *f = static_cast<const u8 *>(from);
    if (((reinterpret_cast<u32>(t) | reinterpret_cast<u32>(f)) & 3) == 0)
        for (; size >= 4; size -= 4, t += 4, f += 4)
            *reinterpret_cast<u32 *>(t) = *reinterpret_cast<const u32 *>(f);
    while (size-- != 0)
        *t++ = *f++;
    return to;
}
void *memset(void *to, int value, std::size_t size) {
    u8       *t    = static_cast<u8 *>(to);
    const u32 word = (value & 255) * 0x01010101u;
    for (; size != 0 && (reinterpret_cast<u32>(t) & 3) != 0; --size)
        *t++ = static_cast<u8>(value);
    for (; size >= 4; size -= 4, t += 4)
        *reinterpret_cast<u32 *>(t) = word;
    while (size-- != 0)
        *t++ = static_cast<u8>(value);
    return to;
}

/// Where everything that interrupts the program ends up. Returns where to go on.
u32 handleException(u32 cause, u32 from) {
    if ((cause >> 2 & 31) != 0) { // a mistake: leave word of it, and stop
        hw::write32(0x801FFF80, cause);
        hw::write32(0x801FFF84, from);
        hw::write32(hw::kGP1, 0);
        for (;;) {
        }
    }
#ifdef PELICAN_PROFILE
    if ((hw::read32(hw::kIStat) & 1u << hw::kTimer0) != 0) // where the program was, again and again
        hw::samples[hw::sampled++ & 4095] = (from & 0x0FFFFFFF) | hw::stage << 28;
#endif
    const u32 pending = hw::read32(hw::kIStat) & hw::read32(hw::kIMask);
    hw::write32(hw::kIStat, ~pending);
    for (unsigned source = 0; source < 11; ++source)
        if ((pending >> source & 1) != 0)
            game::onInterrupt(source);
    // A command for the GTE that was about to run has run all the same.
    if ((*reinterpret_cast<const u32 *>(from) & 0xFE000000) == 0x4A000000 && (cause >> 31) == 0)
        return from + 4;
    return from;
}

void startMachine() {
    asm volatile("mtc0 $0, $12\n\tnop\n\tnop");
    hw::write32(hw::kIMask, 0);
    for (u32 i = 0; i < 4; ++i)
        hw::write32(0x80000080 + i * 4, exceptionJump[i]);
    flushCache();
    asm volatile("mtc0 $0, $12\n\tnop\n\tnop");
    // Coprocessors 0 and 2, and interrupts
    asm volatile("mtc0 %0, $12\n\tnop\n\tnop" :: "r"(0x50000401));
#ifdef PELICAN_PROFILE
    hw::write16(hw::kTimerBase + 8, 5003);
    hw::write16(hw::kTimerBase + 4, 0x0058);
#endif
    game::run();
}
}

namespace hw {

namespace {
u8 *next = __bss_end;
}

void *allocate(u32 size) {
    u8 *const at = next;
    next += (size + 15) & ~15u;
    if (reinterpret_cast<u32>(next) > 0x801FF000) // out of memory
        asm volatile("break 7");
    memset(at, 0, size);
    return at;
}
u32  allocated() { return reinterpret_cast<u32>(next); }
void release(u32 mark) { next = reinterpret_cast<u8 *>(mark); }

Load load(const Load &measured) { return measured; }

} // namespace hw
