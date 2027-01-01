#include "engine/audio.hpp"

#include "engine/stream.hpp"

#include "hw/spu.hpp"

#include "clib/memory.h"

namespace audio {

namespace {

constexpr u32 kMost = 64, kMostSets = 8;  ///< of a bank
constexpr u32 kPlaces = 2;                ///< in sound memory for sets that come and go
constexpr u32 kAtOnce = 8 * 1024;         ///< bytes that go into sound memory in one step
constexpr u32 kNowhere = 255;
constexpr u32 kFirstPhrase = 8, kFirstEffect = 12;
constexpr s32 kLoudest = 0x3000; ///< a voice at 4096: some of them together must not clip

/// The two heights of a note: parts of an octave, 4096 for the first.
constexpr u16 kSemitones[12] = {4096, 4340, 4598, 4871, 5161, 5468, 5793, 6137, 6502, 6889, 7298, 7732};

struct Voice {
    u32   serial;   ///< 0 when nobody owns it
    Sound sound;
    u8    priority;
    s32   volume, pan;
    s32   fade, left; ///< of 4096: a field less each time; what is left
};
struct Bed {
    Sound sound;
    bool  on;
    s32   level, goal, step; ///< 256ths
};

struct Set {
    u32 from, size; ///< in sectors of the file, and in bytes
};
/// Room for a set in sound memory. A set comes from the disc into main memory, and then little by little here.
struct Place {
    spu::Sample at;
    u8          set;   ///< the one that is here, or kNowhere
};

struct State {
    bool        ready;
    Entry       entries[kMost];
    spu::Sample samples[kMost];
    u32         count;
    Vector      ears;
    s32         heading;
    Voice       voices[spu::kVoices];
    Bed         beds[kLayers];
    u32         serial, echoes;
    const Note *phrase, *music, *musicAt; ///< the one that is played once, and the one that repeats itself
    u32         musicWait;
    u32         wait, nextPhrase;
    s32         ducked, duckGoal, duckStep; ///< 256ths
    disc::File  file;
    Set         sets[kMostSets];
    u32         setCount;
    Place       places[kPlaces];
    u8         *arriving;     ///< main memory for the set that is on its way
    u32         coming;       ///< which that is, or kNowhere
    u32         comingTo, copied;
    bool        arrived;      ///< it is in main memory
    bool        paused;
    s32         heard; ///< how loud everything was at the last VBlank
} state;

void sides(s32 volume, s32 pan, u32 &left, u32 &right) {
    volume = limit(volume, 0, kOne) * kLoudest >> 12;
    left   = static_cast<u32>(volume * least(kOne, kOne - pan) >> 12);
    right  = static_cast<u32>(volume * least(kOne, kOne + pan) >> 12);
}

s32 general() { return state.paused ? 0 : state.ducked >> 8; }

void apply(u32 number) {
    const Voice &voice = state.voices[number];
    u32          left, right;
    sides(times(times(voice.volume, voice.left), general()), voice.pan, left, right);
    spu::volume(number, left, right);
}

/// Begins a sound on a voice.
void begin(u32 number, Sound sound, s32 volume, s32 pan, u32 pitch, bool loud) {
    const Entry &entry = state.entries[sound];
    u32          left, right;
    sides(loud ? volume : times(volume, general()), pan, left, right);
    spu::set(number, state.samples[sound], pitch, left, right, {entry.attack, entry.release});
    state.echoes = (state.echoes & ~(1u << number)) | (entry.echo != 0 ? 1u << number : 0);
    spu::echo(state.echoes, 0x2000);
    spu::keyOn(1u << number);
}

/// Goes on with notes by a field: null once they are over.
void playNotes(const Note *&notes, u32 &wait) {
    while (notes && wait == 0) {
        const Note &note   = *notes++;
        const u32   number = kFirstPhrase + state.nextPhrase;
        state.nextPhrase   = (state.nextPhrase + 1) & 3;
        if (note.sound < state.count && state.samples[note.sound] != 0) {
            const u32 up = note.height + 60u; // from ten octaves below the sound's own height
            begin(number, note.sound, times(state.entries[note.sound].volume, note.volume * 32), (static_cast<s32>(number & 3) - 1) * 700,
                  (state.entries[note.sound].pitch * u32{kSemitones[up % 12]} >> 12) * 1024 >> (20 - up / 12), true);
        }
        if (notes->wait == 255) {
            wait  = notes->sound;
            notes = nullptr;
        } else {
            wait = notes->wait;
        }
    }
    if (wait != 0)
        --wait;
}

void onVBlank() {
    if (!state.ready)
        return;
    state.ducked   = approach(state.ducked, state.duckGoal, state.duckStep);
    const bool all = general() != state.heard;
    state.heard    = general();
    for (u32 i = 0; i < kLayers; ++i) {
        Bed      &bed = state.beds[i];
        const s32 old = bed.level;
        if (!bed.on)
            continue;
        bed.level = approach(bed.level, bed.goal, bed.step);
        if (old != bed.level || all) {
            u32 left, right;
            // Not all from the same side.
            sides(times(times(bed.level >> 8, state.entries[bed.sound].volume), general()), (i & 1) != 0 ? 900 : -900, left, right);
            spu::volume(i, left, right);
        }
        if (bed.level == 0 && bed.goal == 0) {
            bed.on = false;
            spu::keyOff(1u << i);
        }
    }
    for (u32 i = kFirstEffect; i < spu::kVoices; ++i) {
        Voice &voice = state.voices[i];
        if (voice.serial == 0)
            continue;
        if (voice.fade != 0) {
            voice.left -= voice.fade;
            if (voice.left <= 0) {
                voice.left   = 0;
                voice.serial = 0;
                spu::keyOff(1u << i);
            }
        }
        if (voice.fade != 0 || all)
            apply(i);
        if (spu::silent(i))
            voice.serial = 0;
    }
    if (state.phrase)
        playNotes(state.phrase, state.wait);
    if (state.music && !state.paused) {
        if (!state.musicAt && state.musicWait == 0) {
            state.musicAt   = state.music;
            state.musicWait = state.music->wait;
        }
        if (state.musicAt)
            playNotes(state.musicAt, state.musicWait);
        else
            --state.musicWait;
    }
    spu::flush();
}

Voice *owner(Handle handle) {
    for (u32 i = kFirstEffect; i < spu::kVoices; ++i)
        if (handle != 0 && state.voices[i].serial == handle)
            return &state.voices[i];
    return nullptr;
}

/// Its sounds can be played from now on, or no longer.
void show(u32 set, spu::Sample at) {
    for (u32 i = 0; i < state.count; ++i)
        if (state.entries[i].set == set)
            state.samples[i] = at != 0 ? static_cast<spu::Sample>(at + state.entries[i].offset / 8) : spu::Sample{0};
}

/// Before others take its place, whoever plays them has to be silent.
void drop(Place &place) {
    if (place.set == kNowhere)
        return;
    const hw::Quiet quiet;
    show(place.set, 0);
    const auto from = [&](Sound sound) { return state.entries[sound].set == place.set; };
    for (u32 i = 0; i < kLayers; ++i)
        if (state.beds[i].on && from(state.beds[i].sound)) {
            state.beds[i].on = false;
            spu::volume(i, 0, 0);
            spu::keyOff(1u << i);
        }
    for (u32 i = kFirstEffect; i < spu::kVoices; ++i)
        if (state.voices[i].serial != 0 && from(state.voices[i].sound)) {
            state.voices[i].serial = 0;
            spu::volume(i, 0, 0);
            spu::keyOff(1u << i);
        }
    place.set = kNowhere;
}

void arrived(u32) { state.arrived = true; }

} // namespace

bool start(const char *file) {
    state          = {};
    state.ducked   = state.duckGoal = kOne << 8;
    state.duckStep = 1;
    spu::start();
    state.coming = kNowhere;
    if (disc::find(file, state.file)) {
        const auto read = [](u32 from, u32 bytes, void *to) {
            const disc::Part part = {to, (bytes + disc::kSector - 1) / disc::kSector};
            disc::begin(state.file.sector + from, &part, 1);
            while (disc::busy())
                hw::breathe();
        };
        u32  mark = hw::allocated();
        u32 *head = hw::allocate<u32>(disc::kSector / 4);
        read(0, disc::kSector, head);
        state.count    = least(head[0], kMost);
        state.setCount = least(head[1], kMostSets);
        memcpy(state.sets, head + 2, state.setCount * sizeof(Set));
        memcpy(state.entries, head + 2 + 2 * head[1], state.count * sizeof(Entry));
        hw::release(mark);
        // The first set, for good.
        mark                 = hw::allocated();
        u8 *const         data   = hw::allocate<u8>((state.sets[0].size + disc::kSector - 1) / disc::kSector * disc::kSector);
        const spu::Sample always = spu::reserve(state.sets[0].size);
        read(state.sets[0].from, state.sets[0].size, data);
        spu::upload(always, data, state.sets[0].size);
        show(0, always);
        hw::release(mark);
        // And places that are as large as the largest of the others.
        u32 largest = 0;
        for (u32 i = 1; i < state.setCount; ++i)
            largest = most(largest, state.sets[i].size);
        for (Place &place : state.places)
            place = {spu::reserve(largest), kNowhere};
        state.arriving = hw::allocate<u8>((largest + disc::kSector - 1) / disc::kSector * disc::kSector);
        state.ready    = true;
    }
    spu::loudness(0x3FFF);
    hw::atVBlank(onVBlank);
    return state.ready;
}

void want(u32 sets) {
    if (!state.ready)
        return;
    if (state.coming != kNowhere) {
        // On its way: in pieces, for the CPU waits while they are copied.
        if (state.arrived) {
            Place    &place = state.places[state.comingTo];
            const u32 size  = least(state.sets[state.coming].size - state.copied, kAtOnce);
            spu::upload(static_cast<spu::Sample>(place.at + state.copied / 8), state.arriving + state.copied, size);
            state.copied += size;
            if (state.copied == state.sets[state.coming].size) {
                place.set = static_cast<u8>(state.coming);
                show(state.coming, place.at);
                state.coming = kNowhere;
            }
        }
        return;
    }
    for (u32 set = 1; set < state.setCount; ++set) {
        bool there = (sets >> set & 1) == 0;
        for (const Place &place : state.places)
            there |= place.set == set;
        if (there)
            continue;
        for (u32 i = 0; i < kPlaces; ++i) {
            Place &place = state.places[i];
            if (place.at == 0 || (place.set != kNowhere && (sets >> place.set & 1) != 0))
                continue;
            const Set &one = state.sets[set];
            if (!stream::read(state.file, one.from, (one.size + disc::kSector - 1) / disc::kSector, state.arriving, stream::Haste::Later, arrived, set))
                return;
            drop(place);
            state.coming   = set;
            state.comingTo = i;
            state.copied   = 0;
            state.arrived  = false;
            return;
        }
        return;
    }
}

void listen(const Vector &at, s32 heading) {
    state.ears    = at;
    state.heading = heading;
}

Handle play(Sound sound, const Mix &mix) {
    if (!state.ready || sound >= state.count || state.samples[sound] == 0 || mix.volume <= 0)
        return 0;
    const hw::Quiet quiet;
    u32             chosen = spu::kVoices;
    for (u32 i = kFirstEffect; i < spu::kVoices; ++i) {
        const Voice &voice = state.voices[i];
        if (voice.serial == 0) {
            chosen = i;
            break;
        }
        // The least important, and of those the oldest.
        if (voice.priority <= mix.priority && (chosen == spu::kVoices || voice.priority < state.voices[chosen].priority ||
                                               (voice.priority == state.voices[chosen].priority && voice.serial < state.voices[chosen].serial)))
            chosen = i;
    }
    if (chosen == spu::kVoices)
        return 0;
    const Entry &entry = state.entries[sound];
    Voice       &voice = state.voices[chosen];
    voice              = {++state.serial, sound, mix.priority, times(entry.volume, mix.volume), mix.pan, 0, kOne};
    begin(chosen, sound, voice.volume, mix.pan, static_cast<u32>(times(entry.pitch, mix.pitch)), false);
    return voice.serial;
}

Handle playAt(Sound sound, const Vector &at, s32 reach, const Mix &mix) {
    const s32 dx = at.x - state.ears.x, dz = at.z - state.ears.z, away = length(dx, dz);
    if (away >= reach)
        return 0;
    // As loud as it is up to an eighth of the reach.
    const s32 near = most(reach >> 3, kMetre), part = away <= near ? kOne : kOne - ((away - near) >> 4) * 256 / most((reach - near) >> 8, 1);
    Mix       here = mix;
    here.volume    = times(mix.volume, times(part, part));
    here.pan       = away < kMetre ? 0 : ec_sine(ec_angle(dx, dz) - state.heading) * 3 / 4;
    return play(sound, here);
}

void stop(Handle handle, u32 fade) {
    const hw::Quiet quiet;
    if (Voice *const voice = owner(handle))
        voice->fade = kOne / static_cast<s32>(most(fade, 1u));
}

void change(Handle handle, const Mix &mix) {
    const hw::Quiet quiet;
    if (Voice *const voice = owner(handle)) {
        const Entry &entry = state.entries[voice->sound];
        voice->volume      = times(entry.volume, mix.volume);
        voice->pan         = mix.pan;
        const u32 number   = static_cast<u32>(voice - state.voices);
        apply(number);
        spu::pitch(number, static_cast<u32>(times(entry.pitch, mix.pitch)));
    }
}

bool playing(Handle handle) { return owner(handle) != nullptr; }

void ambience(u32 layer, Sound sound, s32 level, u32 fade) {
    if (!state.ready || sound >= state.count || state.samples[sound] == 0)
        return;
    const hw::Quiet quiet;
    Bed            &bed = state.beds[layer & (kLayers - 1)];
    if (!bed.on && level == 0)
        return;
    if (!bed.on || bed.sound != sound) {
        bed = {sound, true, 0, 0, 0};
        begin(layer & (kLayers - 1), sound, 0, 0, state.entries[sound].pitch, false);
    }
    bed.goal = level << 8;
    bed.step = most(distance(bed.goal - bed.level) / static_cast<s32>(most(fade, 1u)), 1);
}

void cue(const Note *notes) {
    if (!state.ready)
        return;
    const hw::Quiet quiet;
    state.phrase = notes;
    state.wait   = notes->wait;
}
bool cueing() { return state.phrase != nullptr; }

void music(const Note *notes) {
    const hw::Quiet quiet;
    if (state.music == notes)
        return;
    state.music     = notes;
    state.musicAt   = nullptr;
    state.musicWait = 0;
}

void duck(s32 level, u32 fade) {
    const hw::Quiet quiet;
    state.duckGoal = level << 8;
    state.duckStep = most(distance(state.duckGoal - state.ducked) / static_cast<s32>(most(fade, 1u)), 1);
}

void pause(bool on) { state.paused = on; }

} // namespace audio
