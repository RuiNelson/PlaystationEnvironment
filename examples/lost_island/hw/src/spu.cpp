#include "hw/spu.hpp"

namespace spu {

namespace {

constexpr u32 kFirst = 0x1010;           ///< of sound RAM that is free
constexpr u32 kEcho  = 0x6FE0;           ///< bytes at its end, for the echo of the settings below
constexpr u32 kEnd   = 0x80000 - kEcho;
constexpr u32 kControl = 0x1AA, kStatus = 0x1AE;

struct State {
    u32          next;
    volatile u32 on, off;
} state;

void put(u32 offset, u32 value) { hw::write16(hw::kSoundBase + offset, value); }
u32  get(u32 offset) { return hw::read16(hw::kSoundBase + offset); }

void both(u32 offset, u32 voices) {
    put(offset, voices & 0xFFFF);
    put(offset + 2, voices >> 16);
}

} // namespace

void start() {
    state      = {};
    state.next = kFirst;
    put(kControl, 0);
    put(0x180, 0);
    put(0x182, 0);
    both(0x18C, 0xFFFFFF);
    both(0x190, 0); // no voice changes another's pitch, or is noise
    both(0x194, 0);
    both(0x198, 0);
    put(0x184, 0);
    put(0x186, 0);
    put(0x1B0, 0);
    put(0x1B2, 0);
    // The settings that psx-spx lists as "studio large": near walls, for a valley's soft answer.
    static constexpr u16 kStudio[] = {0x00E3, 0x00A9, 0x6F60, 0x4FA8, 0xBCE0, 0x4510, 0xBEF0, 0xA680, 0x5680, 0x52C0, 0x0DFB,
                                      0x0B58, 0x0D09, 0x0A3C, 0x0BD9, 0x0973, 0x0B59, 0x08DA, 0x08D9, 0x05E9, 0x07EC, 0x04B0,
                                      0x06EF, 0x03D2, 0x05EA, 0x031D, 0x031C, 0x0238, 0x0154, 0x00AA, 0x8000, 0x8000};
    for (u32 i = 0; i < 32; ++i)
        put(0x1C0 + 2 * i, kStudio[i]);
    put(0x1A2, kEnd / 8);
    put(kControl, 0xC080);
}

Sample reserve(u32 size) {
    const u32 whole = (size + 63) & ~63u;
    if (size == 0 || state.next + whole > kEnd)
        return 0;
    const u32 at = state.next;
    state.next += whole;
    return static_cast<Sample>(at / 8);
}

void upload(Sample to, const void *adpcm, u32 size) {
    const u32 whole = (size + 63) & ~63u;
    put(0x1AC, 4);
    put(0x1A6, to);
    put(kControl, (get(kControl) & ~0x30u) | 0x20);
    while ((get(kStatus) & 0x30) != 0x20)
        hw::breathe();
    hw::flush(adpcm, whole);
    hw::startDMA(hw::kToSPU, hw::address(adpcm), (whole / 64) << 16 | 16, 0x01000201);
    hw::waitDMA(hw::kToSPU);
    while ((get(kStatus) & 0x400) != 0)
        hw::breathe();
    put(kControl, get(kControl) & ~0x30u);
}
u32 left() { return kEnd - state.next; }

void set(u32 voice, Sample sample, u32 pitch, u32 left, u32 right, const Envelope &envelope) {
    const u32 at = voice * 16;
    put(at, left);
    put(at + 2, right);
    put(at + 4, pitch < 0x3FFF ? pitch : 0x3FFF);
    put(at + 6, sample);
    put(at + 8, envelope.attack);
    put(at + 10, envelope.release);
}
void volume(u32 voice, u32 left, u32 right) {
    put(voice * 16, left);
    put(voice * 16 + 2, right);
}
void pitch(u32 voice, u32 pitch) { put(voice * 16 + 4, pitch < 0x3FFF ? pitch : 0x3FFF); }

void keyOn(u32 voices) { state.on = state.on | voices; }
void keyOff(u32 voices) { state.off = state.off | voices; }
void flush() {
    if (state.off != 0)
        both(0x18C, state.off);
    if (state.on != 0)
        both(0x188, state.on);
    state.off = 0;
    state.on  = 0;
}
bool silent(u32 voice) { return (state.on >> voice & 1) == 0 && get(voice * 16 + 12) == 0; }

void echo(u32 voices, u32 volume) {
    both(0x198, voices);
    put(0x184, volume);
    put(0x186, volume);
}
void loudness(u32 volume) {
    put(0x180, volume);
    put(0x182, volume);
}

} // namespace spu
