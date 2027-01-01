#include "engine/world.hpp"

#include "engine/draw.hpp"
#include "engine/packs.hpp"

namespace world {

namespace {

constexpr s32 kFine = 60 * 256, kCoarse = 108 * 256; ///< how far chunks are drawn in cells of 4 m, and at all: to their middles
/// Chunks reach a little under each other, or a dark point would show here and there between two: the same
/// corner comes out a point farther to the side when it is reached from another chunk, and the edges of
/// coarse cells have fewer corners. So their outermost corners are a little farther out, and lower.
constexpr s32 kOver = 64, kOverCoarse = 384, kUnder = 16, kUnderCoarse = 100; ///< 256ths of a metre
constexpr s32 kClose = 2 * draw::kLens; ///< nearer cells may reach farther than the GPU can draw
constexpr u32 kGroundBehind = 20; ///< slots: 2.5 m, so that what stands on a cell comes before all of it

constexpr s16 kSizes[4] = {4096, 3400, 5000, 6200}; ///< that things come in

constexpr s32 kRing = 2, kNeeded = 1;       ///< regions to each side that are kept, and that have to be there
constexpr s32 kStay = 10 * kMetre;           ///< so far out of the middle region before the next one is that
constexpr u32 kPlaces = 27;                  ///< regions that there is room for: two more than the ring has
constexpr u32 kPlaceSize = 2 * disc::kSector;
constexpr u32 kNowhere = 255;
constexpr s32 kRow = Region::kSide;          ///< corners of a region's ground from one row to the next

struct State {
    const Island *island;
    const Ground *far;      ///< a corner every 32 m
    const Island::Bounds *bounds;
    const Island::Entry  *entries;
    const Island::Kind   *kinds;
    const Model  *models[64]; ///< null while they are not there
    u32           version;  ///< of the packs, when these were looked up

    disc::File    file;
    const Region *regions[kRegions * kRegions]; ///< null while they are not there
    u8           *room;
    u8            owners[kPlaces];              ///< the region that a place has, or kNowhere
    u8            places[kRegions * kRegions];  ///< where each is, or will be
    s32           middleX, middleZ;             ///< the region in the middle of those that are kept
    s32           whoX, whoZ;                   ///< the one that somebody is in
    u32           wanted, needed;               ///< packs
    bool          all;                          ///< wait for the whole ring
    Missing       missing;
    u32           hiddenCount;
    u32           ticks;
    Vector        shown; ///< what nothing may hide
    Vector        way;   ///< from the camera to there, 64 a metre
    s32           whole; ///< its length, or 0 when it is too far away to matter
    const Deck   *decks;
    u32           deckCount;
    u32           hidden[8]; ///< numbers of things and one, 0 for none
} state;

/// A corner of the whole grid. Where there is no region, the nearest one of those that are always there.
const Ground &corner(s32 i, s32 j) {
    i = limit(i, 0, kCells);
    j = limit(j, 0, kCells);
    const s32 rx = least(i >> 4, kRegions - 1), rz = least(j >> 4, kRegions - 1);
    if (const Region *const region = state.regions[rz * kRegions + rx])
        return region->ground[(j - rz * 16) * kRow + i - rx * 16];
    return state.far[((j + 4) >> 3) * (kChunks + 1) + ((i + 4) >> 3)];
}

/// The colours' table, for a corner so far away.
[[gnu::always_inline]] inline u32 shade(const u32 *colors, u32 number, s32 depth) { return colors[light::level(depth) * 256 + number]; }

/// Whether a chunk's side toward another chunk has fewer corners there.
struct Coarser {
    bool west, east, south, north;
};

/// The ground of a chunk, in 8 by 8 cells or 4 by 4.
HW_HOT void drawGround(const Ground *const ground, u32 step, const Coarser &coarser, bool near) {
    u32 *const screen = hw::scratchpad(), *const depths = screen + 81, *const shades = depths + 81;
    const u32  side = 8 / step + 1;
    const u32 *const colors = light::colors();
    // The corners, a row to the north at a time.
    const Ground *from = ground;
    const s32     apart = static_cast<s32>(step) * 1024, over = step == 1 ? kOver : kOverCoarse, under = step == 1 ? kUnder : kUnderCoarse;
    u32 spot[9]; // where a row or a column of corners is
    for (u32 i = 0; i < side; ++i)
        spot[i] = static_cast<u32>(static_cast<s32>(i) * apart);
    spot[0] = static_cast<u32>(-over);
    spot[side - 1] += static_cast<u32>(over);
    u32           at = 0;
    for (u32 j = 0; j < side; ++j, from += static_cast<u32>(kRow) * step) {
        const u32 z = spot[j];
        s32       y[9];
        for (u32 i = 0; i < side; ++i)
            y[i] = from[i * step].y;
        if (step == 1) { // along a coarser one the corners in between lie on its edges
            if ((j == 0 && coarser.south) || (j == 8 && coarser.north))
                for (u32 i = 1; i < 8; i += 2)
                    y[i] = (y[i - 1] + y[i + 1]) >> 1;
            if ((j & 1) != 0) {
                if (coarser.west)
                    y[0] = (from[-kRow].y + from[kRow].y) >> 1;
                if (coarser.east)
                    y[8] = (from[8 - kRow].y + from[8 + kRow].y) >> 1;
            }
        }
        if (j == 0 || j == side - 1)
            for (u32 i = 0; i < side; ++i)
                y[i] += under;
        y[0] += under;
        y[side - 1] += under;
        for (u32 i = 0; i < side; i += 3) {
            const u32 more = i + 2 < side ? 2 : side - 1 - i, x = spot[i];
            gte::set<0>((x & 0xFFFF) | static_cast<u32>(y[i]) << 16);
            gte::set<1>(z);
            gte::set<2>((spot[i + (more > 0)] & 0xFFFF) | static_cast<u32>(y[i + (more > 0)]) << 16);
            gte::set<3>(z);
            gte::set<4>((spot[i + more] & 0xFFFF) | static_cast<u32>(y[i + more]) << 16);
            gte::set<5>(z);
            gte::run<gte::kRTPT>();
            screen[at] = gte::get<12>();
            const u32 d0 = gte::get<17>();
            depths[at] = d0;
            shades[at] = shade(colors, from[i * step].color, static_cast<s32>(d0));
            if (more > 0) {
                const u32 d1   = gte::get<18>();
                screen[at + 1] = gte::get<13>();
                depths[at + 1] = d1;
                shades[at + 1] = shade(colors, from[(i + 1) * step].color, static_cast<s32>(d1));
            }
            if (more > 1) {
                const u32 d2   = gte::get<19>();
                screen[at + 2] = gte::get<14>();
                depths[at + 2] = d2;
                shades[at + 2] = shade(colors, from[(i + 2) * step].color, static_cast<s32>(d2));
            }
            at += more + 1;
        }
    }
    draw::work.points += at;
    draw::work.faces += (side - 1) * (side - 1);
    const draw::Order order = draw::mains(step == 1 ? kGroundBehind : kGroundBehind * 2);
    u32              *out   = gpu::list->at;
    at                      = 0;
    from                    = ground;
    for (u32 j = 0; j + 1 < side; ++j, ++at, from += static_cast<u32>(kRow) * step)
        for (u32 i = 0; i + 1 < side; ++i, ++at) {
            const u32 a = screen[at + side], b = screen[at + side + 1], c = screen[at], d = screen[at + 1];
            constexpr u32 kLast = 239 << 16 | 319;
            if ((((a & b & c & d) | ((kLast - a) & (kLast - b) & (kLast - c) & (kLast - d))) & 0x80008000) != 0)
                continue;
            const s32 za = static_cast<s32>(depths[at + side]), zb = static_cast<s32>(depths[at + side + 1]), zc = static_cast<s32>(depths[at]),
                      zd = static_cast<s32>(depths[at + 1]);
            // Deep under water there is only the sea, whose colour is number 0.
            const Ground *const cell = from + i * step, *const next = cell + static_cast<u32>(kRow) * step;
            if ((cell[0].color | cell[step].color | next[0].color | next[step].color) == 0)
                continue;
            if (near && (za <= kClose || zb <= kClose || zc <= kClose || zd <= kClose)) {
                draw::Node nodes[4];
                const auto lower = [&](s32 y, bool edge) { return static_cast<s16>(edge ? y + under : y); };
                const s16  x = static_cast<s16>(spot[i]), z = static_cast<s16>(spot[j]), east = static_cast<s16>(spot[i + 1]), north = static_cast<s16>(spot[j + 1]);
                nodes[0] = {{x, lower(next[0].y, i == 0 || j + 2 == side), north, 0}, a, depths[at + side], shades[at + side]};
                nodes[1] = {{east, lower(next[step].y, i + 2 == side || j + 2 == side), north, 0}, b, depths[at + side + 1], shades[at + side + 1]};
                nodes[2] = {{x, lower(cell[0].y, i == 0 || j == 0), z, 0}, c, depths[at], shades[at]};
                nodes[3] = {{east, lower(cell[step].y, i + 2 == side || j == 0), z, 0}, d, depths[at + 1], shades[at + 1]};
                gpu::list->at = out;
                draw::careful(nodes, 0x38, order);
                out = gpu::list->at;
                continue;
            }
            // Seen from behind? Both halves have to be.
            gte::set<12>(a);
            gte::set<13>(b);
            gte::set<14>(c);
            gte::run<gte::kNCLIP>();
            u32 &slot = order.table[(za + zb + zc + zd) >> order.shift];
            if (static_cast<s32>(gte::get<24>()) <= 0) {
                gte::set<12>(d);
                gte::run<gte::kNCLIP>();
                if (static_cast<s32>(gte::get<24>()) >= 0)
                    continue;
            }
            out[0] = slot | 8u << 24;
            out[1] = shades[at + side] | 0x38000000;
            out[2] = a;
            out[3] = shades[at + side + 1];
            out[4] = b;
            out[5] = shades[at];
            out[6] = c;
            out[7] = shades[at + 1];
            out[8] = d;
            slot   = hw::address(out);
            out += 9;
        }
    gpu::list->at = out;
}

/// All of the island in cells of 32 m, for what is beyond. A quarter of the size, to fit into the GTE's numbers.
[[gnu::noinline]] void drawFar() {
    const draw::Camera &camera = draw::camera();
    const Vector        eye    = camera.at >> 6; // 64 a metre
    gte::rotation(draw::view());
    // From the camera, in two steps for the sake of the numbers' size.
    const Vector way = gte::rotate(-eye.x, -eye.y, -eye.z);
    gte::translation(way);
    constexpr u32 kSide = kChunks + 1;
    static u32 screen[kSide * kSide + 2], depths[kSide * kSide + 2], shades[kSide * kSide + 2];
    const u32 *const colors = light::colors();
    u32              at     = 0;
    // Three corners of a row at a time; the last ones stand in for those that a row lacks, and are written over.
    for (u32 j = 0; j < kSide; ++j, at += kSide) {
        const Ground *const row = state.far + j * kSide;
        const u32           z   = j * 2048 - 16384;
        for (u32 i = 0; i < kSide; i += 3) {
            const Ground &a = row[i], &b = row[i + 1], &c = row[least(i + 2, kSide - 1)];
            gte::set<0>(((i * 2048 - 16384) & 0xFFFF) | static_cast<u32>(a.y >> 2) << 16);
            gte::set<1>(z);
            gte::set<2>(((i * 2048 - 14336) & 0xFFFF) | static_cast<u32>(b.y >> 2) << 16);
            gte::set<3>(z);
            gte::set<4>(((i * 2048 - 12288) & 0xFFFF) | static_cast<u32>(c.y >> 2) << 16);
            gte::set<5>(z);
            gte::run<gte::kRTPT>();
            const u32 k = at + i, za = gte::get<17>(), zb = gte::get<18>(), zc = gte::get<19>();
            screen[k]     = gte::get<12>();
            screen[k + 1] = gte::get<13>();
            screen[k + 2] = gte::get<14>();
            depths[k]     = za;
            depths[k + 1] = zb;
            depths[k + 2] = zc;
            shades[k]     = shade(colors, a.color, static_cast<s32>(za) << 2);
            shades[k + 1] = shade(colors, b.color, static_cast<s32>(zb) << 2);
            shades[k + 2] = shade(colors, c.color, static_cast<s32>(zc) << 2);
        }
    }
    draw::work.points += at;
    at = 0;
    for (u32 j = 0; j < kChunks; ++j, ++at)
        for (u32 i = 0; i < kChunks; ++i, ++at) {
            const u32 a = screen[at + kSide], b = screen[at + kSide + 1], c = screen[at], d = screen[at + 1];
            const u32 za = depths[at + kSide], zb = depths[at + kSide + 1], zc = depths[at], zd = depths[at + 1];
            constexpr u32 kLast = 239 << 16 | 319, kTooNear = 8 * 64, kDetailed = 84 * 64;
            if ((((a & b & c & d) | ((kLast - a) & (kLast - b) & (kLast - c) & (kLast - d))) & 0x80008000) != 0 || za < kTooNear || zb < kTooNear ||
                zc < kTooNear || zd < kTooNear || most(most(za, zb), most(zc, zd)) < kDetailed)
                continue;
            if (state.bounds[j * kChunks + i].high > -128) // only sea, or hardly more
                continue;
            u32 *const p = gpu::add(8, draw::kFar + least((za + zb + zc + zd) >> 12, draw::kFars - 1));
            p[0]         = shades[at + kSide] | 0x38000000;
            p[1]         = a;
            p[2]         = shades[at + kSide + 1];
            p[3]         = b;
            p[4]         = shades[at];
            p[5]         = c;
            p[6]         = shades[at + 1];
            p[7]         = d;
            ++draw::work.faces;
        }
}

/// The edge of the water: a light line where the ground comes out of it, which moves. Its foam reaches as far
/// into the sea everywhere, so that it goes on from cell to cell without a break.
[[gnu::noinline]] void drawShore(const Ground *const ground, s32 cx, s32 cz) {
    const s32 level = -(tide() >> 4); // 256 a metre
    const u32 foam  = light::now(0x707470, 0);
    // The way into the sea at a corner: down the slope.
    const auto down = [](s32 i, s32 j) { return Vector{corner(i + 1, j).y - corner(i - 1, j).y, 0, corner(i, j + 1).y - corner(i, j - 1).y}; };
    for (s32 j = cz * 8; j < cz * 8 + 8; ++j)
        for (s32 i = cx * 8; i < cx * 8 + 8; ++i) {
            // Most cells are all above the water or all below it.
            const Ground *const g = ground + (j - cz * 8) * kRow + i - cx * 8;
            const bool wet = g[0].y >= level;
            if ((g[1].y >= level) == wet && (g[kRow].y >= level) == wet && (g[kRow + 1].y >= level) == wet)
                continue;
            static constexpr s8 kX[5] = {0, 1, 1, 0, 0}, kZ[5] = {0, 0, 1, 1, 0}; // around the cell
            Vector edge[2], out[2];
            u32    found = 0;
            for (u32 k = 0; k < 4 && found < 2; ++k) {
                const s32 ai = i + kX[k], aj = j + kZ[k], bi = i + kX[k + 1], bj = j + kZ[k + 1], from = corner(ai, aj).y, to = corner(bi, bj).y;
                if ((from < level) == (to < level))
                    continue;
                const s32 part = (level - from) * 4096 / (to - from);
                edge[found]    = {(ai << kCellShift) - kHalf + (bi - ai) * part * 4, (level - 6) * 16, (aj << kCellShift) - kHalf + (bj - aj) * part * 4};
                const Vector a = down(ai, aj), b = down(bi, bj), way = {between(a.x, b.x, part), 0, between(a.z, b.z, part)};
                const s32    steep = most(length(way.x, way.z), 1);
                out[found] = {edge[found].x + way.x * 5000 / steep, edge[found].y + 400, edge[found].z + way.z * 5000 / steep};
                ++found;
            }
            if (found != 2)
                continue;
            const Vector at = draw::seen(edge[0]);
            if (at.z > 60 * 256 || !draw::visible(at, 1500))
                continue;
            draw::surface({{edge[0], foam}, {edge[1], foam}, {out[0], 0}, {out[1], 0}}, draw::kAdded, 6 - static_cast<s32>(kGroundBehind));
        }
}

bool isHidden(u32 thing) {
    for (const u32 hidden : state.hidden)
        if (hidden == thing + 1)
            return true;
    return false;
}

/// Whether something so wide (16 a metre) stands between the camera and what is not to be hidden.
bool hides(const Vector &place, u32 wide) {
    if (state.whole == 0)
        return false;
    const Vector &way = state.way, to = (place - draw::camera().at) >> 6; // 64 a metre
    const s32     along = to.x * way.x + to.z * way.z;
    return along > -48 * state.whole && along < (state.whole - 24) * state.whole &&
           distance(to.z * way.x - to.x * way.z) < (static_cast<s32>(wide) * 4 + 28) * state.whole;
}

/// A chunk's things have to be compared with this, once for each picture. On the map, 16 to a metre and from the
/// region's corner; and the ways ahead and to the right are 256 long.
struct Outlook {
    s32 x, z, aheadX, aheadZ, rightX, rightZ;
    s32 regionX, regionZ; ///< its corner, 4096 a metre
    u32 first;            ///< the number of its first thing
};

[[gnu::noinline]] void drawThing(const Thing &thing, u32 number, const Outlook &from, bool simple, s32 away) {
    const Model *const model = state.models[thing.model + (simple ? 1u : 0u)];
    if (!model) {
        ++state.missing.drawn;
        return;
    }
    if (state.hiddenCount != 0 && isHidden(number))
        return;
    const Vector place = {from.regionX + (thing.x() << 3), thing.y * 16, from.regionZ + (thing.z() << 3)}, &eye = draw::camera().at;
    // Leaves right before the camera would hide everything, and so would a trunk between it and whom it follows:
    // one can see through them.
    const bool before = away < 90 && (model->sway >= 100 && away < 44 ? distance(place.y - eye.y) < 4 * kMetre : hides(place, model->solid));
    // Right at the camera there would be nothing but it.
    if (before && away < 18)
        return;
    draw::model(*model, place, (thing.look & 15) << 8, kSizes[thing.look >> 6], before);
}

HW_HOT void drawThings(const Thing *const things, const Region::Chunk &chunk, const Outlook &from) {
    const Thing *thing = things + chunk.first;
    for (const Thing *const end = thing + chunk.count; thing != end; ++thing) {
        const u32 place = thing->at;
        const s32 dx = static_cast<s32>(place >> 5 & 0x7FF) - from.x, dz = static_cast<s32>(place >> 21) - from.z;
        // Most are not in view, and that has to show quickly: how far away roughly (the larger side, and half of the
        // smaller one), then whether ahead, then whether too far to a side. Nothing is wider than 5 m.
        const s32 ax = distance(dx), az = distance(dz), away = ax > az ? ax + (az >> 1) : az + (ax >> 1);
        const Island::Kind &kind = state.kinds[thing->model];
        if (away > kind.gone)
            continue;
        const s32 ahead = dx * from.aheadX + dz * from.aheadZ;
        if (ahead < -80 * 256)
            continue;
        const s32 aside = distance(dx * from.rightX + dz * from.rightZ);
        if (aside - (ahead >> 1) - (ahead >> 2) > 110 * 256)
            continue;
        drawThing(*thing, from.first + static_cast<u32>(thing - things), from, away > kind.fine, away);
    }
}

// ── What comes from the disc ────────────────────────────────────────────────

/// Looks up where the models are that come and go.
void findModels() {
    if (state.version == packs::version())
        return;
    state.version = packs::version();
    for (u32 i = 0; i < state.island->modelCount; ++i)
        if (state.kinds[i].pack != 255)
            state.models[i] = static_cast<const Model *>(packs::item(state.kinds[i].pack, state.kinds[i].number));
}

void arrived(u32 number) { arrive(number, reinterpret_cast<const Region *>(state.room + state.places[number] * kPlaceSize)); }

/// Goes through the regions so far around one.
template <typename What>
void each(s32 x, s32 z, s32 far, const What &what) {
    for (s32 rz = most(z - far, 0); rz <= least(z + far, kRegions - 1); ++rz)
        for (s32 rx = most(x - far, 0); rx <= least(x + far, kRegions - 1); ++rx)
            what(static_cast<u32>(rz * kRegions + rx), rx, rz);
}

void askFor(u32 number, stream::Haste haste);

/// Whether all is there that has to be. What is not is asked for once more: there may have been no room before.
bool ready() {
    bool there = packs::has(state.needed);
    each(state.all ? state.middleX : state.whoX, state.all ? state.middleZ : state.whoZ, state.all ? kRing : kNeeded, [&](u32 number, s32, s32) {
        if (!state.regions[number]) {
            askFor(number, stream::Haste::Now);
            there = false;
        }
        there = there && packs::has(state.entries[number].packs);
    });
    if (!there)
        packs::want(state.wanted, stream::Haste::Now);
    return there;
}

void askFor(u32 number, stream::Haste haste) {
    if (state.regions[number])
        return;
    if (state.places[number] != kNowhere) {
        stream::hasten(arrived, number, haste);
        return;
    }
    // A place that is empty, or whose region is not one of those around. What is still on its way is left alone.
    u32 place = kNowhere;
    for (u32 i = 0; i < kPlaces && place == kNowhere; ++i) {
        const u32 owner = state.owners[i];
        if (owner == kNowhere || (state.regions[owner] && (distance(static_cast<s32>(owner % kRegions) - state.middleX) > kRing ||
                                                           distance(static_cast<s32>(owner / kRegions) - state.middleZ) > kRing)))
            place = i;
    }
    const Island::Entry &entry = state.entries[number];
    if (place == kNowhere || !stream::read(state.file, entry.from, entry.sectors, state.room + place * kPlaceSize, haste, arrived, number))
        return; // again at the next step
    if (state.owners[place] != kNowhere) {
        state.regions[state.owners[place]] = nullptr;
        state.places[state.owners[place]]  = kNowhere;
    }
    state.owners[place]  = static_cast<u8>(number);
    state.places[number] = static_cast<u8>(place);
}

s32 regionOf(s32 x) { return limit((x + kHalf) >> kRegionShift, 0, kRegions - 1); }

/// The region in the middle changes only once somebody is well out of it, or who walks along an edge would have
/// the same ones come and go.
s32 middleOf(s32 middle, s32 x) {
    const s32 from = (middle << kRegionShift) - kHalf;
    return x < from - kStay || x > from + (1 << kRegionShift) + kStay ? regionOf(x) : middle;
}

} // namespace

void start(const Island *island, const disc::File &regions) {
    state         = {};
    state.island  = island;
    state.file    = regions;
    state.far     = island->at<Ground>(island->far);
    state.bounds  = island->at<Island::Bounds>(island->bounds);
    state.entries = island->at<Island::Entry>(island->regions);
    state.kinds   = island->at<Island::Kind>(island->kinds);
    state.version = ~0u;
    const u32 *const offsets = island->at<u32>(island->models);
    for (u32 i = 0; i < island->modelCount; ++i)
        if (state.kinds[i].pack == 255)
            state.models[i] = island->at<Model>(offsets[state.kinds[i].number]);
    for (u8 &owner : state.owners)
        owner = kNowhere;
    for (u8 &place : state.places)
        place = kNowhere;
    state.room = hw::allocate<u8>(kPlaces * kPlaceSize);
    light::start(island->at<u32>(island->palette));
}

void arrive(u32 number, const Region *region) { state.regions[number] = region; }

void around(const Vector &who, u32 packs, u32 needed) {
    state.whoX    = regionOf(who.x);
    state.whoZ    = regionOf(who.z);
    state.middleX = middleOf(state.middleX, who.x);
    state.middleZ = middleOf(state.middleZ, who.z);
    state.needed  = needed;
    state.wanted  = packs | needed;
    each(state.middleX, state.middleZ, kRing, [&](u32 number, s32 rx, s32 rz) {
        const bool near = distance(rx - state.whoX) <= kNeeded && distance(rz - state.whoZ) <= kNeeded;
        askFor(number, near ? stream::Haste::Now : stream::Haste::Soon);
        state.wanted |= state.entries[number].packs;
    });
    packs::want(state.wanted);
    stream::step();
    stream::wait(ready);
    findModels();
}

void settle(const Vector &who, u32 packs) {
    state.middleX = regionOf(who.x);
    state.middleZ = regionOf(who.z);
    state.all     = true;
    around(who, packs, packs);
    state.all = false;
}

const Missing &missing() { return state.missing; }

/// What is near below is painted like the ground at the camera: else the sea would show through the
/// hairlines between polygons. Only as far as no sea can be seen there, however low it lies.
void drawUnder(const Vector &eye) {
    const Ground &below = corner((eye.x + kHalf + (1 << (kCellShift - 1))) >> kCellShift, (eye.z + kHalf + (1 << (kCellShift - 1))) >> kCellShift);
    const s32 top = draw::row(-ec_angle(most(-eye.y >> 4, 256), 10 * 256));
    if (top < gpu::kHeight)
        draw::box(0, most(top, 0), gpu::kWidth, gpu::kHeight - most(top, 0), light::colors()[below.color], false, draw::kSea - 1);
}

void draw() {
    ++state.ticks;
    findModels();
    const Vector eye = draw::camera().at;
    drawUnder(eye);
    state.way   = (state.shown - eye) >> 6;
    state.whole = distance(state.way.x) + distance(state.way.z) < 16 * 64 ? length(state.way.x, state.way.z) : 0;
    drawFar();
    const s32    reach = (kCoarse >> 13) + 1, ex = (eye.x + kHalf) >> kChunkShift, ez = (eye.z + kHalf) >> kChunkShift;
    const s32 sine = ec_sine(draw::camera().heading) >> 4, cosine = ec_cosine(draw::camera().heading) >> 4;
    // Where a chunk's middle is, from the camera's place on the map; 256 a metre.
    const auto away = [&](s32 cx, s32 cz) {
        const s32 dx = distance((cx << 13) + 4096 - ((eye.x + kHalf) >> 4)), dz = distance((cz << 13) + 4096 - ((eye.z + kHalf) >> 4));
        return most(dx, dz) + (least(dx, dz) * 3 >> 3);
    };
    for (s32 cz = most(ez - reach, 0); cz <= least(ez + reach, kChunks - 1); ++cz)
        for (s32 cx = most(ex - reach, 0); cx <= least(ex + reach, kChunks - 1); ++cx) {
            const s32 distant = away(cx, cz);
            if (distant > kCoarse || gpu::full(4096))
                continue;
            const Island::Bounds &bounds = state.bounds[cz * kChunks + cx];
            const Vector place = {(cx << kChunkShift) - kHalf, 0, (cz << kChunkShift) - kHalf};
            const Vector middle = draw::seen({place.x + (1 << (kChunkShift - 1)), (bounds.low + bounds.high) * 8, place.z + (1 << (kChunkShift - 1))});
            const s32    tall   = (bounds.low - bounds.high) >> 1;
            // Trees reach out of it.
            if (!draw::visible(middle, 5800 + most(tall, 1800)))
                continue;
            const s32           rx = cx >> 1, rz = cz >> 1;
            const Region *const region = state.regions[rz * kRegions + rx];
            if (!region) {
                ++state.missing.drawn;
                continue;
            }
            const Ground *const ground = region->ground + (cz & 1) * 8 * kRow + (cx & 1) * 8;
            if (draw::visible(middle, 5800 + tall) && bounds.high < 512) {
                const bool fine = distant <= kFine;
                Coarser    coarser{};
                if (fine)
                    coarser = {cx > 0 && away(cx - 1, cz) > kFine, cx < kChunks - 1 && away(cx + 1, cz) > kFine, cz > 0 && away(cx, cz - 1) > kFine,
                               cz < kChunks - 1 && away(cx, cz + 1) > kFine};
                const Vector origin = draw::seen(place);
                gte::rotation(draw::view());
                gte::translation(origin);
                drawGround(ground, fine ? 1 : 2, coarser, middle.z - 5800 - tall < 1024);
                if (fine && bounds.high < 0 && bounds.low > 0)
                    drawShore(ground, cx, cz);
            }
            const s32     cornerX = (rx << kRegionShift) - kHalf, cornerZ = (rz << kRegionShift) - kHalf;
            const Outlook outlook = {(eye.x - cornerX) >> 8, (eye.z - cornerZ) >> 8, sine, cosine, cosine, -sine, cornerX, cornerZ, region->first};
            drawThings(region->things(), region->chunks[(cz & 1) * 2 + (cx & 1)], outlook);
        }
}

Floor floor(s32 x, s32 z) {
    const s32 gx = limit(x + kHalf, 0, (kCells << kCellShift) - 1), gz = limit(z + kHalf, 0, (kCells << kCellShift) - 1);
    const s32 i = gx >> kCellShift, j = gz >> kCellShift, fx = (gx & 16383) >> 2, fz = (gz & 16383) >> 2;
    const Region *const region = state.regions[(j >> 4) * kRegions + (i >> 4)];
    if (!region) {
        ++state.missing.asked;
        const Ground &guess = corner(i, j);
        return {guess.y * 16, 0, 0, static_cast<Surface>(guess.kind)};
    }
    const Ground *const g = &region->ground[(j & 15) * kRow + (i & 15)], *const n = g + kRow;
    // Cut as the GPU cuts it: from the south-western corner to the north-eastern one.
    const s32 a = g[0].y, b = n[1].y;
    s32       dx, dz;
    if (fx > fz) {
        dx = g[1].y - a;
        dz = b - g[1].y;
    } else {
        dz = n[0].y - a;
        dx = b - n[0].y;
    }
    Floor floor;
    floor.y    = a * 16 + ((dx * fx + dz * fz) >> 8);
    floor.dx   = dx * 4; // 256 a metre over 4 m
    floor.dz   = dz * 4;
    floor.kind = static_cast<Surface>((fz < 2048 ? g : n)[fx >= 2048].kind);
    return floor;
}
s32 height(s32 x, s32 z) { return floor(x, z).y; }

void show(const Vector &place) { state.shown = place; }

void decks(const Deck *decks, u32 count) {
    state.decks     = decks;
    state.deckCount = count;
}

s32 stand(const Vector &place) {
    s32 y = height(place.x, place.z);
    for (u32 i = 0; i < state.deckCount; ++i) {
        const Deck  &deck = state.decks[i];
        const Vector way = (deck.to - deck.from) >> 4, to = (place - deck.from) >> 4; // 256 a metre
        const s32    whole = length(way.x, way.z);
        const s32    along = (to.x * way.x + to.z * way.z) / whole, aside = (to.z * way.x - to.x * way.z) / whole;
        if (along < 0 || along > whole || distance(aside) > deck.half >> 4)
            continue;
        const s32 top = deck.from.y + (deck.to.y - deck.from.y) / 256 * (along * 256 / whole);
        if (top < y && top > place.y - kMetre * 6 / 10)
            y = top;
    }
    return y;
}

bool push(Vector &place, s32 radius) {
    bool      touched = false;
    const s32 gx = place.x + kHalf, gz = place.z + kHalf;
    constexpr s32 kWidest = 3 * kMetre;
    const s32 reach = radius + kWidest;
    for (s32 cz = most((gz - reach) >> kChunkShift, 0); cz <= least((gz + reach) >> kChunkShift, kChunks - 1); ++cz)
        for (s32 cx = most((gx - reach) >> kChunkShift, 0); cx <= least((gx + reach) >> kChunkShift, kChunks - 1); ++cx) {
            const Region *const region = state.regions[(cz >> 1) * kRegions + (cx >> 1)];
            if (!region) {
                ++state.missing.asked;
                continue;
            }
            const Region::Chunk &chunk = region->chunks[(cz & 1) * 2 + (cx & 1)];
            const s32            cornerX = ((cx >> 1) << kRegionShift) - kHalf, cornerZ = ((cz >> 1) << kRegionShift) - kHalf;
            for (u32 i = chunk.first; i < u32{chunk.first} + chunk.solid; ++i) {
                const Thing &thing = region->things()[i];
                const Model &model = *state.models[thing.model];
                const s32    room = radius + times(model.solid * 256, kSizes[thing.look >> 6]), dx = place.x - cornerX - (thing.x() << 3),
                             dz = place.z - cornerZ - (thing.z() << 3);
                if (distance(dx) >= room || distance(dz) >= room || place.y < (thing.y + model.top) * 16 || isHidden(region->first + i))
                    continue;
                const s32 away = length(dx, dz);
                if (away >= room || away == 0)
                    continue;
                place.x += dx * ((room - away) >> 4) / (away >> 4 | 1);
                place.z += dz * ((room - away) >> 4) / (away >> 4 | 1);
                touched = true;
            }
        }
    return touched;
}

s32 clear(const Vector &from, const Vector &to) {
    // In eight steps: enough for a camera a few metres away.
    for (s32 i = 1; i <= 8; ++i) {
        const s32 part = i * 512;
        Vector    at   = {between(from.x, to.x, part), between(from.y, to.y, part), between(from.z, to.z, part)};
        if (at.y > height(at.x, at.z) - kMetre / 4)
            return part - 512;
    }
    return 4096;
}

const Model *model(u32 number) { return state.models[number]; }
u32          models() { return state.island->modelCount; }

void hide(u32 thing, bool hidden) {
    for (u32 &one : state.hidden)
        if (one == (hidden ? 0 : thing + 1)) {
            one = hidden ? thing + 1 : 0;
            state.hiddenCount += hidden ? 1 : ~0u;
            return;
        }
}

s32 tide() { return 400 + times(ec_sine(static_cast<s32>(state.ticks * 22)), 500) + times(ec_sine(static_cast<s32>(state.ticks * 9)), 250); }

} // namespace world
