#include "sound.hpp"

#include "disc.hpp"
#include "maths.hpp"
#include "score.hpp"

#include <initializer_list>

namespace sound {

namespace {

enum VoiceNumber : u32 { kMelodyA, kMelodyB, kChordA, kChordB, kChordC, kBassVoice, kBellVoice, kBellEcho, kCroakVoice, kClickVoice, kTyres, kWater, kWarble, kGull };

constexpr u32 kSampleRAM = 0x1010;
constexpr u32 kControl   = 0x1AA;

struct State {
    bool ready;
    u32  address[score::kSamples], pitch[score::kSamples];
    u32  on, off; ///< keys for the next tick

    bool playing;
    u32  tick;
    u32  eighth, note, noteLeft, bar;
    u32  chordOff, melodyOff;

    u32  gullLeft;
    u32  croakLeft;
} state;

void set(u32 offset, u32 value) { hw::write16(hw::kSoundBase + offset, value); }

/// Parts of an octave, 4096 for the first.
constexpr u16 kSemitones[12] = {4096, 4340, 4598, 4871, 5161, 5468, 5793, 6137, 6502, 6889, 7298, 7732};

u32 pitchOf(score::Sample sample, u32 note) {
    const u32 up = note + 12 * 4 - 69 + 12; // from five octaves below A
    return state.pitch[sample] * kSemitones[up % 12] >> (12 + 5 - up / 12);
}

void voice(u32 number, score::Sample sample, u32 pitch, u32 left, u32 right) {
    const u32 at = number * 16;
    set(at, left);
    set(at + 2, right);
    set(at + 4, least(pitch, 0x3FFFu));
    set(at + 6, state.address[sample] / 8);
}
void envelope(u32 number, u32 attack, u32 release) {
    set(number * 16 + 8, attack);
    set(number * 16 + 10, release);
}
void key(u32 voices) { state.on |= voices; }
void let(u32 voices) { state.off |= voices; }

void playNotes() {
    using namespace score;
    if (state.noteLeft == 0) {
        const Note &note = kMelody[state.note];
        state.note       = state.note + 1 == sizeof(kMelody) / sizeof(kMelody[0]) ? 0 : state.note + 1;
        state.noteLeft   = note.eighths;
        if (note.pitch != 0) {
            const u32 pitch = pitchOf(kReed, note.pitch);
            voice(kMelodyA, kReed, pitch + pitch / 220, 0x1100, 0x0A00); // not quite in tune with each other
            voice(kMelodyB, kReed, pitch - pitch / 260, 0x0A00, 0x1100);
            key(1u << kMelodyA | 1u << kMelodyB);
        }
    }
    --state.noteLeft;
    const u32 beat = state.eighth % 6;
    const Bar &bar = kChords[state.bar];
    if (beat == 0) {
        voice(kBassVoice, kBass, pitchOf(kBass, static_cast<u32>(bassOf(static_cast<int>(state.bar)))), 0x1C00, 0x1C00);
        key(1u << kBassVoice);
    } else if (beat == 2 || beat == 4) {
        for (u32 i = 0; i < 3; ++i)
            voice(kChordA + i, kLowReed, pitchOf(kLowReed, bar.chord[i]), 0x0700 + i * 0x80, 0x0800 - i * 0x80);
        key(7u << kChordA);
        state.chordOff = 9;
    }
    // Some sparkle in the second half.
    if (state.bar >= 16 && beat == 0 && state.bar % 2 == 0) {
        voice(kBellEcho, kBell, state.pitch[kBell] * kSemitones[(bar.chord[2] + 3) % 12] >> 12, 0x0300, 0x0600);
        key(1u << kBellEcho);
    }
    if (++state.eighth % 6 == 0 && ++state.bar == static_cast<u32>(kBars))
        state.bar = 0;
}

} // namespace

void start() {
    state = {};
    set(kControl, 0);
    set(0x180, 0);
    set(0x182, 0);
    set(0x18C, 0xFFFF);
    set(0x18E, 0x00FF);
    set(0x190, 1u << kGull);  // the gull's pitch follows the voice before it
    set(0x192, 0);
    set(0x194, 1u << kTyres | 1u << kWater); // noise
    set(0x196, 0);
    set(0x198, 1u << kMelodyA | 1u << kMelodyB | 7u << kChordA | 1u << kBellVoice | 1u << kBellEcho | 1u << kCroakVoice | 1u << kGull);
    set(0x19A, 0);
    set(kControl, 0xC000);

    const u32 mark = hw::allocated();
    if (const u8 *const file = static_cast<const u8 *>(disc::load("SOUND.BIN"))) {
        const auto *const info = reinterpret_cast<const score::SampleInfo *>(file);
        const auto       &last = info[score::kSamples - 1];
        const u32         size = (last.offset + last.size - info[0].offset + 63) & ~63u;
        for (u32 i = 0; i < score::kSamples; ++i) {
            state.address[i] = kSampleRAM + info[i].offset - info[0].offset;
            state.pitch[i]   = info[i].pitch;
        }
        set(0x1AC, 4);
        set(0x1A6, kSampleRAM / 8);
        set(kControl, 0xC020);
        while ((hw::read16(hw::kSoundBase + 0x1AE) & 0x3F) != 0x20)
            hw::breathe();
        hw::flush(file, info[0].offset + size);
        hw::startDMA(4, hw::address(file + info[0].offset), (size / 64) << 16 | 16, 0x01000201);
        hw::waitDMA(4);
        while ((hw::read16(hw::kSoundBase + 0x1AE) & 0x400) != 0)
            hw::breathe();
        state.ready = true;
    }
    hw::release(mark);

    // An echo between houses: the settings that psx-spx lists as "hall".
    static constexpr u16 kHall[] = {0x01A5, 0x0139, 0x6000, 0x5000, 0x4C00, 0xB800, 0xBC00, 0xC000, 0x6000, 0x5C00, 0x15BA,
                                    0x11BB, 0x14C2, 0x10BD, 0x11BC, 0x0DC1, 0x11C0, 0x0DC3, 0x0DC0, 0x09C1, 0x0BC4, 0x07C1,
                                    0x0A00, 0x06CD, 0x09C2, 0x05C1, 0x05C0, 0x041A, 0x0274, 0x013A, 0x8000, 0x8000};
    for (u32 i = 0; i < 32; ++i)
        set(0x1C0 + 2 * i, kHall[i]);
    set(0x1A2, (0x80000 - 0xADE0) / 8);
    set(0x184, 0x1400);
    set(0x186, 0x1400);
    set(0x1B0, 0x7000); // the disc's sound
    set(0x1B2, 0x7000);

    for (const u32 number : {kMelodyA, kMelodyB, kChordA, kChordB, kChordC})
        envelope(number, 0x24FF, 0x1F2A);
    envelope(kBassVoice, 0x14FF, 0xCC2A);
    for (const u32 number : {kBellVoice, kBellEcho, kCroakVoice, kClickVoice})
        envelope(number, 0x00FF, 0x1F2C);
    for (const u32 number : {kTyres, kWater, kWarble})
        envelope(number, 0x00FF, 0x1F2C);
    envelope(kGull, 0x28FF, 0x1F2C);
    set(0x180, 0x3FFF);
    set(0x182, 0x3FFF);
    set(kControl, 0xC081 | 0x1C00); // on, echo, noise at a middling pitch, disc

    if (state.ready) {
        voice(kTyres, score::kReed, 0x1000, 0, 0);
        voice(kWater, score::kReed, 0x1000, 0, 0);
        voice(kWarble, score::kLowReed, 60, 0, 0);
        key(1u << kTyres | 1u << kWater | 1u << kWarble);
    }
    hw::write16(hw::kTimerBase + 0x28, score::kTickTarget);
    hw::write16(hw::kTimerBase + 0x24, 0x0258); // an eighth of the clock, again and again
}

void onTick() {
    if (!state.ready)
        return;
    if (state.playing) {
        if (state.chordOff != 0 && --state.chordOff == 0)
            let(7u << kChordA);
        if (state.tick == score::kTicksPerEighth - 2 && state.noteLeft == 0)
            let(1u << kMelodyA | 1u << kMelodyB);
        if (++state.tick >= score::kTicksPerEighth) {
            state.tick = 0;
            playNotes();
        }
    }
    if (state.gullLeft != 0) {
        --state.gullLeft;
        const u32 part = state.gullLeft % 26;
        if (part == 25)
            key(1u << kGull);
        else if (part == 8)
            let(1u << kGull);
        set(kGull * 16 + 4, 0x1500 + part * 0x40); // each cry falls
    }
    if (state.croakLeft != 0)
        --state.croakLeft;
    if (state.off != 0) {
        set(0x18C, state.off & 0xFFFF);
        state.off = 0;
    }
    if (state.on != 0) {
        set(0x188, state.on & 0xFFFF);
        state.on = 0;
    }
}

void play(Music music) {
    {
        const hw::Quiet quiet;
        state.playing = music == Music::Waltz;
        state.tick = score::kTicksPerEighth - 1;
        state.eighth = state.note = state.noteLeft = state.bar = state.chordOff = 0;
        let(0x3F);
    }
    if (music == Music::Disc)
        disc::playTrack(2);
}

void bell() {
    const hw::Quiet quiet;
    voice(kBellVoice, score::kBell, state.pitch[score::kBell], 0x2800, 0x2800);
    key(1u << kBellVoice);
}
void croak() {
    const hw::Quiet quiet;
    voice(kCroakVoice, score::kCroak, state.pitch[score::kCroak], 0x3000, 0x3000);
    key(1u << kCroakVoice);
    state.croakLeft = 60;
}
bool croaking() { return state.croakLeft != 0; }
void gull(s32 pan) {
    const hw::Quiet quiet;
    voice(kGull, score::kReed, 0x1C00, static_cast<u32>(0x500 - pan / 5), static_cast<u32>(0x500 + pan / 5));
    state.gullLeft = 26 * 3;
}
void click() {
    const hw::Quiet quiet;
    voice(kClickVoice, score::kTick, state.pitch[score::kTick], 0x0500, 0x0500);
    key(1u << kClickVoice);
}
void around(s32 tyres, s32 fountain) {
    const u32 low = static_cast<u32>(tyres / 5), high = static_cast<u32>(fountain / 3);
    set(kTyres * 16, low);
    set(kTyres * 16 + 2, low);
    set(kWater * 16, high);
    set(kWater * 16 + 2, high);
}
void quiet(bool enabled) {
    set(0x180, enabled ? 0x1400 : 0x3FFF);
    set(0x182, enabled ? 0x1400 : 0x3FFF);
}

} // namespace sound
