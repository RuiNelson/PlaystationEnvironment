#include "engine/packs.hpp"

namespace packs {

namespace {

constexpr u32 kMost = 32, kMostPlaces = 12, kNowhere = 255;

struct Pack {
    disc::File file;
    u16        from, sectors;
    u8         place;  ///< where it is, or will be
    bool       there;
};
struct Place {
    u8 *at;
    u8  sectors;
    u8  owner; ///< the pack that has it, or kNowhere
};
struct State {
    Pack  all[kMost];
    Place places[kMostPlaces];
    u32   count, placeCount;
    u32   wanted, version;
} state;

void arrived(u32 pack) {
    state.all[pack].there = true;
    ++state.version;
}

} // namespace

void start(const char *const *files, u32 count, const u8 *places, u32 placeCount) {
    state            = {};
    state.placeCount = placeCount;
    for (u32 i = 0; i < placeCount; ++i)
        state.places[i] = {hw::allocate<u8>(places[i] * disc::kSector), places[i], kNowhere};
    for (u32 i = 0; i < count; ++i) {
        const u32  mark = hw::allocated();
        disc::File file{};
        disc::find(files[i], file);
        // Its first sector tells what is in it: a number, and for each pack where it begins and its size, in sectors.
        u32 *const       head = hw::allocate<u32>(disc::kSector / 4);
        const disc::Part part = {head, 1};
        disc::begin(file.sector, &part, 1);
        while (disc::busy())
            hw::breathe();
        for (u32 k = 0; k < head[0] && state.count < kMost; ++k) {
            Pack &pack = state.all[state.count++];
            pack       = {file, static_cast<u16>(head[1 + k] & 0xFFFF), static_cast<u16>(head[1 + k] >> 16), kNowhere, false};
        }
        hw::release(mark);
    }
}

void want(u32 packs, stream::Haste haste) {
    state.wanted = packs;
    for (u32 i = 0; i < state.count; ++i) {
        Pack &pack = state.all[i];
        if ((packs >> i & 1) == 0 || pack.there)
            continue;
        if (pack.place != kNowhere) {
            stream::hasten(arrived, i, haste);
            continue;
        }
        // The smallest place that it fits into and that is empty, or whose pack nobody wants; rather an empty one.
        // What is still being read is left alone.
        Place *best = nullptr;
        const auto worth = [](const Place &place) { return place.sectors * 2 + (place.owner != kNowhere ? 1 : 0); };
        for (u32 k = 0; k < state.placeCount; ++k) {
            Place &place = state.places[k];
            if (place.sectors >= pack.sectors && (place.owner == kNowhere || ((packs >> place.owner & 1) == 0 && state.all[place.owner].there)) &&
                (!best || worth(place) < worth(*best)))
                best = &place;
        }
        if (!best || !stream::read(pack.file, pack.from, pack.sectors, best->at, haste, arrived, i))
            continue;
        if (best->owner != kNowhere) {
            Pack &old = state.all[best->owner];
            old.there = false;
            old.place = kNowhere;
            ++state.version;
        }
        best->owner = static_cast<u8>(i);
        pack.place  = static_cast<u8>(best - state.places);
    }
}

bool has(u32 packs) {
    for (u32 i = 0; i < state.count; ++i)
        if ((packs >> i & 1) != 0 && !state.all[i].there)
            return false;
    return true;
}

const void *item(u32 pack, u32 number) {
    if (pack >= state.count || !state.all[pack].there)
        return nullptr;
    const u8 *const at = state.places[state.all[pack].place].at;
    const u32 *const offsets = reinterpret_cast<const u32 *>(at); // their number, and where each is
    return number < offsets[0] ? at + offsets[1 + number] : nullptr;
}

u32 version() { return state.version; }

} // namespace packs
