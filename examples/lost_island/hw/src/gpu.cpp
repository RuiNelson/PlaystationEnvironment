#include "hw/gpu.hpp"

namespace gpu {

List *list = nullptr;

namespace {

constexpr s32 kNone   = -1;
constexpr u32 kFields = 2; ///< that a picture is seen for

/// A list belongs to the picture with the same number. It goes from being made to ready, drawing and
/// drawn, and its picture is then seen until the other one is.
struct State {
    List         lists[2];
    u32         *words[2];
    u32          slots, size;
    u32          which; ///< that is being made
    volatile s32 ready, drawing, drawn, seen;
    volatile u32 fields, flipped; ///< the field in which the picture last changed
    volatile u32 shown, late;
    bool         on;

    u32          began, waited; ///< lines: when the CPU's work on this picture began, and what of it was waiting
    volatile u32 gpuBegan, gpuTook;
    u32          cpuTook;
} state;

void drawNext() {
    const s32 next = state.ready;
    if (next == kNone || state.drawing != kNone || state.drawn != kNone || state.seen == next)
        return;
    state.ready    = kNone;
    state.drawing  = next;
    state.gpuBegan = hw::lines();
    const u32 at   = hw::address(state.lists[next].table + state.slots + 1);
    hw::write32(hw::kGP1, 0x04000002);
    hw::startDMA(hw::kToGPU, at, 0, 0x01000401);
    hw::drawn(at);
}

} // namespace

void start(u32 slots, u32 words) {
    state       = {};
    state.slots = slots;
    state.size  = words;
    state.ready   = kNone;
    state.drawing = kNone;
    state.drawn   = kNone;
    for (u32 i = 0; i < 2; ++i) {
        // Two slots more: the last thing to do, and the first.
        state.lists[i].table = hw::allocate<u32>(slots + 2);
        state.words[i]       = hw::allocate<u32>(words);
    }
    hw::write32(hw::kGP1, 0x00000000);
    hw::write32(hw::kGP1, 0x08000001);
    hw::write32(hw::kGP1, 0x06C60260);
    hw::write32(hw::kGP1, 0x07040010);
    // Both pictures begin black.
    hw::write32(hw::kGP0, 0x02000000);
    hw::write32(hw::kGP0, 0);
    hw::write32(hw::kGP0, 480 << 16 | 320);
}

List &open(u32 color) {
    state.which ^= 1;
    const s32 which = static_cast<s32>(state.which);
    const u32 before = hw::lines();
    while (state.ready == which || state.drawing == which)
        hw::sleep();
    state.waited = (hw::lines() - before) & 0xFFFF;
    list         = &state.lists[which];
    list->at     = state.words[which];
    list->end    = state.words[which] + state.size;
    const u32 count = state.slots + 2, last = hw::address(list->table + count - 1);
    hw::startDMA(hw::kClear, last, count, 0x11000002);
    hw::waitDMA(hw::kClear);
    hw::refresh(list->table, count * 4);
    ++list->table; // slot 0 is after the end

    const u32  top = state.which * kHeight;
    u32 *const p   = add(8, state.slots);
    p[0]           = 0xE1000600; // dithered
    p[1]           = 0xE2000000;
    p[2]           = 0xE3000000 | top << 10;
    p[3]           = 0xE4000000 | (top + kHeight - 1) << 10 | (kWidth - 1);
    p[4]           = 0xE5000000 | top << 11;
    p[5]           = 0x02000000 | color;
    p[6]           = top << 16;
    p[7]           = kHeight << 16 | kWidth;
    return *list;
}

void submit() {
    --list->table;
    u32 *const last = list->at; // the GPU tells when it gets here
    last[0]         = list->table[0] | 1u << 24;
    last[1]         = 0x1F000000;
    list->table[0]  = hw::address(last);
    list->at += 2;
    hw::flush(state.words[state.which], static_cast<u32>(list->at - state.words[state.which]) * 4);
    hw::flush(list->table, (state.slots + 2) * 4);
    state.cpuTook = ((hw::lines() - state.began) & 0xFFFF) - state.waited;
    while (state.ready != kNone)
        hw::sleep();
    {
        const hw::Quiet quiet;
        state.ready = static_cast<s32>(state.which);
        drawNext();
    }
    state.began = hw::lines(); // whatever comes now is for the next one
}

u32 *nest(u32 slots, u32 slot) {
    // Each slot points to the one before it, and the first to what was in the large table's slot.
    u32 *const table = list->at;
    list->at += slots;
    u32 at = list->table[slot];
    for (u32 i = 0; i < slots; ++i) {
        table[i] = at;
        at       = hw::address(table + i);
    }
    list->table[slot] = at;
    return table;
}

void onVBlank() {
    state.fields = state.fields + 1;
    const u32 seen = state.fields - state.flipped;
    if (seen < kFields)
        return;
    if (state.drawn == kNone) {
        if (state.shown != 0)
            state.late = state.late + 1;
        return;
    }
    state.seen    = state.drawn;
    state.drawn   = kNone;
    state.flipped = state.fields;
    state.shown   = state.shown + 1;
    hw::write32(hw::kGP1, 0x05000000 | static_cast<u32>(state.seen) * kHeight << 10);
    if (!state.on) {
        state.on = true;
        hw::write32(hw::kGP1, 0x03000000);
    }
    drawNext();
}

void onDrawn() {
    hw::write32(hw::kGP1, 0x02000000);
    state.gpuTook = (hw::lines() - state.gpuBegan) & 0xFFFF;
    state.drawn   = state.drawing;
    state.drawing = kNone;
}

void show(bool on) {
    state.on = on;
    hw::write32(hw::kGP1, on ? 0x03000000 : 0x03000001);
}

u32  field() { return state.fields; }
void nextField() {
    for (const u32 now = state.fields; state.fields == now;)
        hw::sleep();
}
u32      shown() { return state.shown; }
u32      late() { return state.late; }
hw::Load load(const hw::Work &work) { return hw::load({state.cpuTook, state.gpuTook}, work); }

void upload(const void *pixels, u32 x, u32 y, u32 width, u32 height) {
    while (state.drawing != kNone || state.ready != kNone)
        hw::sleep();
    const u32 words = width * height / 2;
    hw::flush(pixels, words * 4);
    while ((hw::read32(hw::kGP1) & 1u << 26) == 0)
        hw::breathe();
    hw::write32(hw::kGP1, 0x04000002);
    hw::write32(hw::kGP0, 0xA0000000);
    hw::write32(hw::kGP0, y << 16 | x);
    hw::write32(hw::kGP0, height << 16 | width);
    hw::startDMA(hw::kToGPU, hw::address(pixels), (words / 16) << 16 | 16, 0x01000201);
    hw::waitDMA(hw::kToGPU);
}

} // namespace gpu
