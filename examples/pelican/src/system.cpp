#include "system.hpp"

#include "disc.hpp"
#include "ports.hpp"
#include "sound.hpp"

namespace video {

namespace {

struct State {
    volatile u32  fields;
    volatile u32  ready;  ///< the address of a list, or 0
    volatile bool drawing;
    volatile bool scene;
    volatile u32  gpuStart, gpuTook, cpuTook;
    u32           cpuStart;
    volatile u32  shown;
    volatile u32  missed;
} state;

constexpr u32 kPictureStarts = 2;  ///< the counter stands still between two pictures, but for one line at most
constexpr u32 kBlank         = 23; ///< lines of a field without one

/// In lines, going on from field to field.
u32 now() {
    u32 fields, lines;
    do {
        fields = state.fields;
        lines  = hw::lines();
        lines  = lines <= 1 ? 0 : lines + kBlank;
    } while (fields != state.fields);
    return fields * 263 + lines;
}

} // namespace

void start() {
    state = {};
    hw::write32(hw::kDPCR, 0x0FEDCBA8 & 0x0FFFFFFF);
    hw::write32(hw::kDICR, 0);
    hw::write32(hw::kGP1, 0x00000000);
    hw::write32(hw::kGP1, 0x04000002);
    // Counter 1 counts the picture's lines, and calls when it has begun.
    hw::write16(hw::kTimerBase + 0x18, kPictureStarts);
    hw::write16(hw::kTimerBase + 0x14, 0x0151);
    hw::write32(hw::kIStat, 0);
    hw::write32(hw::kIMask, hw::kSampling | 1u << hw::kVBlank | 1u << hw::kGPU | 1u << hw::kDisc | 1u << hw::kTimer1 | 1u << hw::kTimer2 | 1u << hw::kPads);
}

void onVBlank() {
    state.fields = state.fields + 1;
    // Mode 1 of the counter would do this by itself, but opinions differ on whether at the
    // beginning of the blank or at its end.
    hw::write16(hw::kTimerBase + 0x10, 0);
}

void onPicture() {
    if (!state.scene)
        return;
    if (state.ready == 0 || state.drawing) {
        if (state.fields > 2)
            state.missed = state.missed + 1;
        return;
    }
    const u32 list = state.ready;
    state.ready    = 0;
    state.drawing  = true;
    state.gpuStart = now();
    state.shown    = state.shown + 1;
    hw::write32(hw::kGP1, 0x04000002);
    hw::startDMA(2, list, 0, 0x01000401);
    hw::drawn(list);
}

void onDrawn() {
    hw::write32(hw::kGP1, 0x02000000);
    state.gpuTook = now() - state.gpuStart;
    state.drawing = false;
}

u32  field() { return state.fields; }
void nextField() {
    for (const u32 now = state.fields; state.fields == now;)
        hw::sleep();
}

void showNothing() {
    hw::write32(hw::kGP1, 0x03000001);
    state.scene = false;
}

void showFilm(u32 y) {
    state.scene = false;
    hw::write32(hw::kGP1, 0x05000000 | y << 10);
    hw::write32(hw::kGP1, 0x06C60260);
    hw::write32(hw::kGP1, 0x07040010);
    hw::write32(hw::kGP1, 0x08000011);
    hw::write32(hw::kGP1, 0x03000000);
}

void showScene() {
    hw::write32(hw::kGP1, 0x05000000);
    hw::write32(hw::kGP1, 0x06C60260);
    hw::write32(hw::kGP1, 0x07040010);
    hw::write32(hw::kGP1, 0x08000027);
    hw::write32(hw::kGP1, 0x03000000);
    state.missed = 0;
    state.scene  = true;
}

void submit(u32 list) {
    state.cpuTook = now() - state.cpuStart;
    state.ready   = list;
}

void waitUntilTaken() {
    while (state.ready != 0)
        hw::sleep();
    state.cpuStart = now();
}

bool     drawing() { return state.drawing; }
hw::Load load() { return hw::load({state.cpuTook, state.gpuTook}); }
u32      missed() { return state.missed; }
u32      shown() { return state.shown; }

void upload(const void *pixels, u32 x, u32 y, u32 width, u32 height) {
    const u32 words = width * height / 2;
    while ((hw::read32(0x1F801814) & 1u << 26) == 0)
        hw::breathe();
    hw::write32(hw::kGP1, 0x04000002);
    hw::write32(hw::kGP0, 0xA0000000);
    hw::write32(hw::kGP0, y << 16 | x);
    hw::write32(hw::kGP0, height << 16 | width);
    hw::startDMA(2, hw::address(pixels), (words / 16) << 16 | 16, 0x01000201);
    while (hw::dmaBusy(2)) {
    }
}

} // namespace video

void game::onInterrupt(unsigned source) {
    switch (source) {
        case hw::kVBlank:
            video::onVBlank();
            ports::onVBlank();
            break;
        case hw::kTimer1: video::onPicture(); break;
        case hw::kGPU:    video::onDrawn(); break;
        case hw::kDisc:   disc::onInterrupt(); break;
        case hw::kPads:   ports::onInterrupt(); break;
        case hw::kTimer2: sound::onTick(); break;
        default:          break;
    }
}
