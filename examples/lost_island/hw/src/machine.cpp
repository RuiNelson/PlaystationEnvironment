#include "hw/machine.hpp"

#include "hw/disc.hpp"
#include "hw/gpu.hpp"
#include "serial.hpp"

namespace hw {

namespace {
constexpr u32 kHooks = 4;
void (*volatile hooks[kHooks])();
} // namespace

void start() {
    for (auto &hook : hooks)
        hook = nullptr;
    write32(kDPCR, 0x0FEDCBA8);
    write32(kDICR, 0);
    write16(kTimerBase + 0x14, 0x0100); // counter 1 counts lines, round and round
    serial::start();
    write32(kIStat, 0);
    write32(kIMask, 1u << kVBlank | 1u << kGPU | 1u << kDisc | 1u << kPads);
}

void atVBlank(void (*what)()) {
    for (auto &hook : hooks)
        if (!hook) {
            hook = what;
            return;
        }
}

void onInterrupt(unsigned source) {
    switch (source) {
        case kVBlank:
            gpu::onVBlank();
            serial::onVBlank();
            for (const auto &hook : hooks)
                if (void (*const what)() = hook)
                    what();
            break;
        case kGPU:  gpu::onDrawn(); break;
        case kDisc: disc::onInterrupt(); break;
        case kPads: serial::onInterrupt(); break;
        default:    break;
    }
}

} // namespace hw
