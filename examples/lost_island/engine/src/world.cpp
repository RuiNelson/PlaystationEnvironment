#include "engine/world.hpp"

#include "engine/draw.hpp"

namespace world {

namespace {

constexpr s32 kFine = 60 * 256, kCoarse = 108 * 256; ///< how far chunks are drawn in cells of 4 m, and at all: to their middles
constexpr u32 kGroundBehind = 20; ///< slots: 2.5 m, so that what stands on a cell comes before all of it

constexpr s16 kSizes[4] = {4096, 3400, 5000, 6200}; ///< that things come in

struct State {
    const Island *island;
    const Ground *ground;
    const Chunk  *chunks;
    const Thing  *things;
    const Model  *models[256];
    u32           ticks;
    u32           hidden[8]; ///< numbers of things and one, 0 for none
} state;

const Ground &corner(s32 i, s32 j) { return state.ground[limit(j, 0, kCells) * (kCells + 1) + limit(i, 0, kCells)]; }

/// The colours' table, for a corner so far away.
[[gnu::always_inline]] inline u32 shade(const u32 *colors, u32 number, s32 depth) { return colors[light::level(depth) * 256 + number]; }

/// Whether a chunk's side toward another chunk has fewer corners there.
struct Coarser {
    bool west, east, south, north;
};

/// The ground of a chunk, in 8 by 8 cells or 4 by 4.
HW_HOT void drawGround(s32 cx, s32 cz, u32 step, const Coarser &coarser, bool near) {
    u32 *const screen = hw::scratchpad(), *const depths = screen + 81, *const shades = depths + 81;
    const u32  side = 8 / step + 1;
    const u32 *const colors = light::colors();
    // The corners, a row to the north at a time.
    const Ground *from = state.ground + cz * 8 * (kCells + 1) + cx * 8;
    const s32     apart = static_cast<s32>(step) * 1024;
    u32           at = 0;
    for (u32 j = 0; j < side; ++j, from += (kCells + 1) * step) {
        const u32 z = j * static_cast<u32>(apart);
        s32       y[9];
        for (u32 i = 0; i < side; ++i)
            y[i] = from[i * step].y;
        if (step == 1) { // along a coarser one the corners in between lie on its edges
            if ((j == 0 && coarser.south) || (j == 8 && coarser.north))
                for (u32 i = 1; i < 8; i += 2)
                    y[i] = (y[i - 1] + y[i + 1]) >> 1;
            if ((j & 1) != 0) {
                if (coarser.west)
                    y[0] = (from[-(kCells + 1)].y + from[kCells + 1].y) >> 1;
                if (coarser.east)
                    y[8] = (from[8 - (kCells + 1)].y + from[8 + kCells + 1].y) >> 1;
            }
        }
        for (u32 i = 0; i < side; i += 3) {
            const u32 more = i + 2 < side ? 2 : side - 1 - i, x = i * static_cast<u32>(apart);
            gte::set<0>(x | static_cast<u32>(y[i]) << 16);
            gte::set<1>(z);
            gte::set<2>((x + static_cast<u32>(apart)) | static_cast<u32>(y[i + (more > 0)]) << 16);
            gte::set<3>(z);
            gte::set<4>((x + 2 * static_cast<u32>(apart)) | static_cast<u32>(y[i + more]) << 16);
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
    from                    = state.ground + cz * 8 * (kCells + 1) + cx * 8;
    for (u32 j = 0; j + 1 < side; ++j, ++at, from += (kCells + 1) * step)
        for (u32 i = 0; i + 1 < side; ++i, ++at) {
            const u32 a = screen[at + side], b = screen[at + side + 1], c = screen[at], d = screen[at + 1];
            constexpr u32 kLast = 239 << 16 | 319;
            if ((((a & b & c & d) | ((kLast - a) & (kLast - b) & (kLast - c) & (kLast - d))) & 0x80008000) != 0)
                continue;
            const s32 za = static_cast<s32>(depths[at + side]), zb = static_cast<s32>(depths[at + side + 1]), zc = static_cast<s32>(depths[at]),
                      zd = static_cast<s32>(depths[at + 1]);
            // Deep under water there is only the sea, whose colour is number 0.
            const Ground *const cell = from + i * step, *const next = cell + (kCells + 1) * step;
            if ((cell[0].color | cell[step].color | next[0].color | next[step].color) == 0)
                continue;
            if (near && (za <= draw::kLens || zb <= draw::kLens || zc <= draw::kLens || zd <= draw::kLens)) {
                draw::Node nodes[4];
                const s16  x = static_cast<s16>(i * static_cast<u32>(apart)), z = static_cast<s16>(j * static_cast<u32>(apart)), one = static_cast<s16>(apart);
                nodes[0] = {{x, next[0].y, static_cast<s16>(z + one), 0}, a, depths[at + side], shades[at + side]};
                nodes[1] = {{static_cast<s16>(x + one), next[step].y, static_cast<s16>(z + one), 0}, b, depths[at + side + 1], shades[at + side + 1]};
                nodes[2] = {{x, cell[0].y, z, 0}, c, depths[at], shades[at]};
                nodes[3] = {{static_cast<s16>(x + one), cell[step].y, z, 0}, d, depths[at + 1], shades[at + 1]};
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
void drawFar() {
    const draw::Camera &camera = draw::camera();
    const Vector        eye    = camera.at >> 6; // 64 a metre
    gte::rotation(draw::view());
    // From the camera, in two steps for the sake of the numbers' size.
    const Vector way = gte::rotate(-eye.x, -eye.y, -eye.z);
    gte::translation(way);
    constexpr u32 kSide = kChunks + 1;
    static u32 screen[kSide * kSide + 2], depths[kSide * kSide + 2], shades[kSide * kSide];
    static constexpr u32 kEvery = kCells / kChunks;
    const u32 *const colors = light::colors();
    u32              at     = 0;
    for (u32 j = 0; j < kSide; ++j)
        for (u32 i = 0; i < kSide; ++i, ++at) {
            const Ground &g = state.ground[j * kEvery * (kCells + 1) + i * kEvery];
            gte::set<0>(((i * 2048 - 16384) & 0xFFFF) | static_cast<u32>(g.y >> 2) << 16);
            gte::set<1>(j * 2048 - 16384);
            gte::run<gte::kRTPS>();
            const u32 depth = gte::get<19>();
            screen[at]      = gte::get<14>();
            depths[at]      = depth;
            shades[at]      = shade(colors, g.color, static_cast<s32>(depth) << 2);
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
            const Chunk &chunk = state.chunks[j * kChunks + i];
            if (chunk.high > -128) // only sea, or hardly more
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

/// The edge of the water: a light line where the ground comes out of it, which moves.
void drawShore(s32 cx, s32 cz) {
    const s32 level = -(tide() >> 4), below = level + 22; // 256 a metre
    const u32 foam = light::now(0x707470, 0);
    for (s32 j = cz * 8; j < cz * 8 + 8; ++j)
        for (s32 i = cx * 8; i < cx * 8 + 8; ++i) {
            const Ground *const g = &corner(i, j);
            const s32 y[4] = {g[0].y, g[1].y, g[kCells + 2].y, g[kCells + 1].y}; // around the cell
            const auto crossing = [&](s32 at, Vector (&ends)[2]) {
                u32 found = 0;
                for (u32 k = 0; k < 4 && found < 2; ++k) {
                    const s32 from = y[k], to = y[(k + 1) & 3];
                    if ((from < at) == (to < at))
                        continue;
                    static constexpr s8 kX[5] = {0, 1, 1, 0, 0}, kZ[5] = {0, 0, 1, 1, 0};
                    const s32 part = (at - from) * 16384 / (to - from);
                    ends[found++]  = {(i << kCellShift) - kHalf + kX[k] * 16384 + (kX[k + 1] - kX[k]) * part, (at - 6) * 16,
                                      (j << kCellShift) - kHalf + kZ[k] * 16384 + (kZ[k + 1] - kZ[k]) * part};
                }
                return found == 2;
            };
            Vector high[2], low[2];
            if (!crossing(level, high) || !crossing(below, low))
                continue;
            if (length(high[0].x - low[0].x, high[0].z - low[0].z) > length(high[0].x - low[1].x, high[0].z - low[1].z)) {
                const Vector other = low[0];
                low[0]             = low[1];
                low[1]             = other;
            }
            const Vector at = draw::seen(high[0]);
            if (at.z > 60 * 256 || !draw::visible(at, 1500))
                continue;
            draw::surface({{high[0], foam}, {high[1], foam}, {low[0], 0}, {low[1], 0}}, draw::kAdded, 6 - static_cast<s32>(kGroundBehind));
        }
}

bool isHidden(u32 thing) {
    for (const u32 hidden : state.hidden)
        if (hidden == thing + 1)
            return true;
    return false;
}

void drawThings(const Chunk &chunk) {
    const Vector &eye = draw::camera().at;
    for (u32 i = chunk.first; i < u32{chunk.first} + chunk.count; ++i) {
        const Thing &thing = state.things[i];
        const Vector place = {(thing.x << 5) - kHalf, thing.y * 16, (thing.z << 5) - kHalf};
        const Model *model = state.models[thing.model];
        // On the map, and roughly: the larger side, and half of the smaller one.
        const s32 dx = distance(place.x - eye.x) >> 8, dz = distance(place.z - eye.z) >> 8;
        const s32 away = most(dx, dz) + (least(dx, dz) >> 1); // 16 a metre
        if (model->farAt != 0 && away > model->farAt)
            model = state.models[thing.model + 1u];
        if ((model->goneAt != 0 && away > model->goneAt) || isHidden(i))
            continue;
        draw::model(*model, place, (thing.look & 15) << 8, kSizes[thing.look >> 6]);
    }
}

} // namespace

void start(const Island *island) {
    state        = {};
    state.island = island;
    state.ground = island->at<Ground>(island->ground);
    state.chunks = island->at<Chunk>(island->chunks);
    state.things = island->at<Thing>(island->things);
    const u32 *const offsets = island->at<u32>(island->models);
    for (u32 i = 0; i < island->modelCount; ++i)
        state.models[i] = island->at<Model>(offsets[i]);
    light::start(island->at<u32>(island->palette));
}

/// What is near below is painted like the ground at the camera: else the sea would show through the
/// hairlines between polygons.
void drawUnder(const Vector &eye) {
    const Ground &below = corner((eye.x + kHalf + (1 << (kCellShift - 1))) >> kCellShift, (eye.z + kHalf + (1 << (kCellShift - 1))) >> kCellShift);
    const s32 top = draw::row(-ec_angle(most((-eye.y >> 4) + least(s32{below.y}, 0), 256), 14 * 256));
    if (top < gpu::kHeight)
        draw::box(0, most(top, 0), gpu::kWidth, gpu::kHeight - most(top, 0), light::colors()[below.color], false, draw::kSea - 1);
}

void draw() {
    ++state.ticks;
    const Vector eye = draw::camera().at;
    drawUnder(eye);
    drawFar();
    const s32    reach = (kCoarse >> 13) + 1, ex = (eye.x + kHalf) >> kChunkShift, ez = (eye.z + kHalf) >> kChunkShift;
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
            const Chunk &chunk = state.chunks[cz * kChunks + cx];
            const Vector place = {(cx << kChunkShift) - kHalf, 0, (cz << kChunkShift) - kHalf};
            const Vector middle = draw::seen({place.x + (1 << (kChunkShift - 1)), (chunk.low + chunk.high) * 8, place.z + (1 << (kChunkShift - 1))});
            const s32    tall   = (chunk.low - chunk.high) >> 1;
            // Trees reach out of it.
            if (!draw::visible(middle, 5800 + most(tall, 1800)))
                continue;
            if (draw::visible(middle, 5800 + tall) && chunk.high < 512) {
                const bool fine = distant <= kFine;
                Coarser    coarser{};
                if (fine)
                    coarser = {cx > 0 && away(cx - 1, cz) > kFine, cx < kChunks - 1 && away(cx + 1, cz) > kFine, cz > 0 && away(cx, cz - 1) > kFine,
                               cz < kChunks - 1 && away(cx, cz + 1) > kFine};
                const Vector origin = draw::seen(place);
                gte::rotation(draw::view());
                gte::translation(origin);
                drawGround(cx, cz, fine ? 1 : 2, coarser, middle.z - 5800 - tall < 1024);
                if (fine && chunk.high < 0 && chunk.low > 0)
                    drawShore(cx, cz);
            }
            drawThings(chunk);
        }
}

Floor floor(s32 x, s32 z) {
    const s32 gx = limit(x + kHalf, 0, (kCells << kCellShift) - 1), gz = limit(z + kHalf, 0, (kCells << kCellShift) - 1);
    const s32 i = gx >> kCellShift, j = gz >> kCellShift, fx = (gx & 16383) >> 2, fz = (gz & 16383) >> 2;
    const Ground *const g = &state.ground[j * (kCells + 1) + i], *const n = g + kCells + 1;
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

bool push(Vector &place, s32 radius) {
    bool      touched = false;
    const s32 gx = place.x + kHalf, gz = place.z + kHalf;
    constexpr s32 kWidest = 3 * kMetre;
    const s32 reach = radius + kWidest;
    for (s32 cz = most((gz - reach) >> kChunkShift, 0); cz <= least((gz + reach) >> kChunkShift, kChunks - 1); ++cz)
        for (s32 cx = most((gx - reach) >> kChunkShift, 0); cx <= least((gx + reach) >> kChunkShift, kChunks - 1); ++cx) {
            const Chunk &chunk = state.chunks[cz * kChunks + cx];
            for (u32 i = chunk.first; i < u32{chunk.first} + chunk.solid; ++i) {
                const Thing &thing = state.things[i];
                const Model &model = *state.models[thing.model];
                const s32    room = radius + times(model.solid * 256, kSizes[thing.look >> 6]), dx = place.x + kHalf - (thing.x << 5), dz = place.z + kHalf - (thing.z << 5);
                if (distance(dx) >= room || distance(dz) >= room || place.y < (thing.y + model.top) * 16 || isHidden(i))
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

const Model &model(u32 number) { return *state.models[number]; }
u32          models() { return state.island->modelCount; }

void hide(u32 thing, bool hidden) {
    for (u32 &one : state.hidden)
        if (one == (hidden ? 0 : thing + 1)) {
            one = hidden ? thing + 1 : 0;
            return;
        }
}

s32 tide() { return 400 + times(ec_sine(static_cast<s32>(state.ticks * 22)), 500) + times(ec_sine(static_cast<s32>(state.ticks * 9)), 250); }

} // namespace world
