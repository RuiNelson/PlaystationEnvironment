#include "engine/draw.hpp"

#include "engine/image.hpp"

namespace draw {

hw::Work work;

namespace {

constexpr u32 kListWords = 36 * 1024; ///< the detailed face takes most of it
constexpr s32 kNear      = 64;         ///< 256ths of a metre
constexpr s32 kTrust     = kLens / 2;  ///< the GTE takes whatever is nearer than this for being just there
constexpr s32 kAcross    = 302, kUp = 283; ///< the length of the lens and half the picture together, for its edges

struct State {
    Camera camera;
    Matrix view;
    Matrix looks[16];     ///< of upright things, by their heading
    u32    known;         ///< which of them have been made
    u32    phase;         ///< of the wind
    s32    wind[8];       ///< how it bends what stands in it now; not everywhere the same
} state;

[[gnu::always_inline]] inline u32 half(u32 a, u32 b) { return ((a & 0x00FEFEFE) >> 1) + ((b & 0x00FEFEFE) >> 1); }

/// Two corners' numbers out of a face's word, as places in a table of words.
[[gnu::always_inline]] inline u32 entry(const u32 *table, u32 word, u32 which) {
    const u32 offset = which == 0 ? word << 2 & 0x3FC : word >> (which * 8 - 2) & 0x3FC;
    return *reinterpret_cast<const u32 *>(reinterpret_cast<const u8 *>(table) + offset);
}

} // namespace

HW_HOT void transform(const Point *points, u32 count, u32 *screen, u32 *depths) {
    const u32 *from = reinterpret_cast<const u32 *>(points);
    for (u32 i = 0; i < count; i += 3) {
        gte::load<0>(from);
        gte::load<1>(from + 1);
        gte::load<2>(from + 2);
        gte::load<3>(from + 3);
        gte::load<4>(from + 4);
        gte::load<5>(from + 5);
        gte::run<gte::kRTPT>();
        from += 6;
        gte::store<12>(screen);
        gte::store<13>(screen + 1);
        gte::store<14>(screen + 2);
        gte::store<17>(depths);
        gte::store<18>(depths + 1);
        gte::store<19>(depths + 2);
        screen += 3;
        depths += 3;
    }
    work.points += count;
}

// ── What comes too near ─────────────────────────────────────────────────────

// The GPU draws nothing larger than 1023 by 511, and the GTE is wrong about what is very near. So
// what comes near is cut in four, and those again, until neither matters.

void project(Node &a, Node &b, Node &c) {
    gte::load<0>(&a.point.x);
    gte::load<1>(&a.point.z);
    gte::load<2>(&b.point.x);
    gte::load<3>(&b.point.z);
    gte::load<4>(&c.point.x);
    gte::load<5>(&c.point.z);
    gte::run<gte::kRTPT>();
    gte::store<12>(&a.screen);
    gte::store<13>(&b.screen);
    gte::store<14>(&c.screen);
    gte::store<17>(&a.depth);
    gte::store<18>(&b.depth);
    gte::store<19>(&c.depth);
}

namespace {

void middle(const Node &a, const Node &b, Node &out) {
    out.point.x = static_cast<s16>((a.point.x + b.point.x) >> 1);
    out.point.y = static_cast<s16>((a.point.y + b.point.y) >> 1);
    out.point.z = static_cast<s16>((a.point.z + b.point.z) >> 1);
    out.color   = half(a.color, b.color);
}

void fill(const Node &a, const Node &b, const Node &c, const Order &order) {
    const auto wide = [](const Node &one, const Node &other) {
        return distance(static_cast<s16>(one.screen) - static_cast<s16>(other.screen)) >= 1023 ||
               distance((static_cast<s32>(one.screen) >> 16) - (static_cast<s32>(other.screen) >> 16)) >= 511;
    };
    if (a.depth <= static_cast<u32>(kTrust) || b.depth <= static_cast<u32>(kTrust) || c.depth <= static_cast<u32>(kTrust) || wide(a, c) || gpu::full(16))
        return;
    u32 *const p    = gpu::list->at;
    u32       &slot = order.table[(a.depth + b.depth * 2 + c.depth) >> order.shift];
    p[0]            = slot | 6u << 24;
    p[1]            = a.color | 0x30000000;
    p[2]            = a.screen;
    p[3]            = b.color;
    p[4]            = b.screen;
    p[5]            = c.color;
    p[6]            = c.screen;
    slot            = hw::address(p);
    gpu::list->at   = p + 7;
}

void cut(const Node &a, const Node &b, const Node &c, const Node &d, u32 code, const Order &order, u32 depth) {
    const s32 ax = static_cast<s16>(a.screen), bx = static_cast<s16>(b.screen), cx = static_cast<s16>(c.screen), dx = static_cast<s16>(d.screen);
    const s32 ay = static_cast<s32>(a.screen) >> 16, by = static_cast<s32>(b.screen) >> 16, cy = static_cast<s32>(c.screen) >> 16,
              dy = static_cast<s32>(d.screen) >> 16;
    const s32 left = least(least(ax, bx), least(cx, dx)), right = most(most(ax, bx), most(cx, dx));
    const s32 top = least(least(ay, by), least(cy, dy)), bottom = most(most(ay, by), most(cy, dy));
    if (right <= 0 || left >= gpu::kWidth || bottom <= 0 || top >= gpu::kHeight)
        return;
    const s32 az = static_cast<s32>(a.depth), bz = static_cast<s32>(b.depth), cz = static_cast<s32>(c.depth), dz = static_cast<s32>(d.depth);
    if (most(most(az, bz), most(cz, dz)) <= kTrust)
        return;
    const bool large = right - left >= 1023 || bottom - top >= 511 || left <= -1023 || right >= 1023 || top <= -1023 || bottom >= 1023;
    if (depth < 4 && (large || least(least(az, bz), least(cz, dz)) <= kTrust)) {
        ++work.careful;
        Node up, down, west, east, centre;
        middle(a, b, up);
        middle(a, c, west);
        middle(b, d, east);
        middle(c, d, down);
        middle(west, east, centre);
        project(up, west, centre);
        project(east, down, down);
        cut(a, up, west, centre, code, order, depth + 1);
        cut(up, b, centre, east, code, order, depth + 1);
        cut(west, centre, c, down, code, order, depth + 1);
        cut(centre, east, down, d, code, order, depth + 1);
        // Beside it there may be somebody whose edge has no corner in the middle. What is between the two edges, a
        // point here and there, is filled.
        if (code == 0x38) {
            fill(a, up, b, order);
            fill(a, west, c, order);
            fill(b, east, d, order);
            fill(c, down, d, order);
        }
        return;
    }
    if (right - left >= 1023 || bottom - top >= 511 || gpu::full(16))
        return;
    u32       *p    = gpu::list->at;
    u32       &slot = order.table[(az + bz + cz + dz) >> order.shift];
    if (code == kAdded) { // the GPU's mode, there and back, goes with it
        p[0]          = slot | 10u << 24;
        slot          = hw::address(p);
        gpu::list->at = p + 11;
        p[1]          = 0xE1000620;
        p[10]         = 0xE1000600;
        ++p;
        code = 0x3A;
    } else {
        p[0]          = slot | 8u << 24;
        slot          = hw::address(p);
        gpu::list->at = p + 9;
    }
    p[1]         = a.color | code << 24;
    p[2]         = a.screen;
    p[3]         = b.color;
    p[4]         = b.screen;
    p[5]         = c.color;
    p[6]         = c.screen;
    p[7]         = d.color;
    p[8]         = d.screen;
}

} // namespace

void careful(Node (&nodes)[4], u32 code, const Order &order) { cut(nodes[0], nodes[1], nodes[2], nodes[3], code, order, 0); }

// ── Models ──────────────────────────────────────────────────────────────────

namespace {

/// A face of a model of which something is too near. The side that shows is told from the corner
/// that is farthest from trouble.
void carefulFace(const Model &model, const Face &face, u32 kind, const u32 *screen, const u32 *depths, const u32 *colors, const Order &order,
                  u32 code) {
    Node nodes[4];
    for (u32 k = 0; k < 4; ++k) {
        const u32 corner = face.corner[k];
        nodes[k] = {model.pointList()[corner], screen[corner], depths[corner], colors[face.color[(kind & kShaded) != 0 ? k : 0]]};
    }
    if ((kind & kBothSides) == 0) {
        // By the way from the camera to the face, and its normal, both as the camera sees them.
        const Point &o = nodes[0].point, &p = nodes[1].point, &q = nodes[2].point;
        const Vector at = gte::rotate<gte::kRotateTranslate>(o.x, o.y, o.z);
        const Vector u = gte::rotate(p.x - o.x, p.y - o.y, p.z - o.z), v = gte::rotate(q.x - o.x, q.y - o.y, q.z - o.z);
        const s32 nx = (u.y * v.z - u.z * v.y) >> 8, ny = (u.z * v.x - u.x * v.z) >> 8, nz = (u.x * v.y - u.y * v.x) >> 8;
        if (nx * (at.x >> 2) + ny * (at.y >> 2) + nz * (at.z >> 2) >= 0)
            return;
    }
    careful(nodes, code, order);
}

} // namespace

HW_HOT void batches(const Model &model, const u32 *screen, const u32 *depths, const u32 *colors, const Order &order, bool near, bool through) {
    const u8  *from  = model.batchList();
    u32       *at    = gpu::list->at;
    u32 *const table = order.table;
    const s32  shift = order.shift;
    for (u32 i = model.batches; i != 0; --i) {
        const Batch &batch = *reinterpret_cast<const Batch *>(from);
        const u32    kind  = batch.kind, code = (0x20u | (kind & kQuad) << 3 | (kind & kShaded) << 2 | (through ? 2u : 0u)) << 24;
        from += sizeof(Batch);
        work.faces += batch.count;
        for (const u8 *const end = from + batch.count * sizeof(Face); from != end; from += sizeof(Face)) {
            const u32 corner = reinterpret_cast<const u32 *>(from)[0], color = reinterpret_cast<const u32 *>(from)[1];
            const u32 a = entry(screen, corner, 0), b = entry(screen, corner, 1), c = entry(screen, corner, 2), d = entry(screen, corner, 3);
            // Outside of the same edge with all corners: x and y are looked at together, by their signs.
            constexpr u32 kLast = 239 << 16 | 319;
            if ((((a & b & c & d) | ((kLast - a) & (kLast - b) & (kLast - c) & (kLast - d))) & 0x80008000) != 0)
                continue;
            const s32 za = static_cast<s32>(entry(depths, corner, 0)), zb = static_cast<s32>(entry(depths, corner, 1)),
                      zc = static_cast<s32>(entry(depths, corner, 2)), zd = static_cast<s32>(entry(depths, corner, 3));
            if (near && (za <= kTrust || zb <= kTrust || zc <= kTrust || zd <= kTrust)) {
                gpu::list->at = at;
                carefulFace(model, *reinterpret_cast<const Face *>(from), kind, screen, depths, colors, order, through ? 0x3A : 0x38);
                at = gpu::list->at;
                continue;
            }
            gte::set<12>(a);
            gte::set<13>(b);
            gte::set<14>(c);
            gte::run<gte::kNCLIP>();
            u32 &slot = table[(za + zb + zc + zd) >> shift];
            const s32 side = static_cast<s32>(gte::get<24>());
            if (side >= 0 && (side == 0 || (kind & kBothSides) == 0))
                continue;
            u32 *p = at + 1;
            *p++   = entry(colors, color, 0) | code;
            *p++   = a;
            if ((kind & kShaded) != 0)
                *p++ = entry(colors, color, 1);
            *p++ = b;
            if ((kind & kShaded) != 0)
                *p++ = entry(colors, color, 2);
            *p++ = c;
            if ((kind & kQuad) != 0) {
                if ((kind & kShaded) != 0)
                    *p++ = entry(colors, color, 3);
                *p++ = d;
            }
            at[0] = slot | static_cast<u32>(p - at - 1) << 24;
            slot  = hw::address(at);
            at    = p;
        }
    }
    gpu::list->at = at;
}

void model(const Model &model, const Vector &place, s32 heading, s32 size, bool through) {
    const Vector middle = seen({place.x, place.y + times(model.middle * 16, size), place.z});
    const s32    radius = times(model.radius, size);
    if (!visible(middle, radius) || gpu::full(model.points * 24u + 512))
        return;
    // Along the common headings the matrix is known already.
    gte::rotation(state.view);
    Matrix turned;
    if (size == kOne && (heading & 255) == 0) {
        const u32 which = static_cast<u32>(heading >> 8) & 15;
        if ((state.known >> which & 1) == 0) {
            state.known |= 1u << which;
            state.looks[which] = gte::product(upright(heading));
        }
        turned = state.looks[which];
    } else {
        turned = gte::product(upright(heading, size));
    }
    if (model.sway != 0) { // the higher, the farther to the side
        const s32 lean = times(state.wind[static_cast<u32>(place.x + place.z) >> 15 & 7], model.sway);
        turned.m[1]    = static_cast<s16>(turned.m[1] + times(state.view.m[0], lean));
        turned.m[4]    = static_cast<s16>(turned.m[4] + times(state.view.m[3], lean));
        turned.m[7]    = static_cast<s16>(turned.m[7] + times(state.view.m[6], lean));
    }
    gte::rotation(turned);
    gte::translation(seen(place));
    u32 *const screen = hw::scratchpad(), *const depths = screen + 126;
    transform(model.pointList(), model.points, screen, depths);
    const u32 *const colors = light::colors() + light::level(middle.z) * 256;
    batches(model, screen, depths, colors, mains(), middle.z - radius < 4 * kTrust, through);
}

// ── The picture ─────────────────────────────────────────────────────────────

s32 row(s32 angle) {
    angle += state.camera.down;
    if (angle > 900)
        return -1000;
    if (angle < -900)
        return 1000;
    return limit(gpu::kHeight / 2 - kLens * ec_sine(angle) / ec_cosine(angle), -1000, 1000);
}

namespace {

void band(s32 top, s32 bottom, u32 above, u32 below, u32 slot) {
    if (bottom <= 0 || top >= gpu::kHeight || bottom <= top)
        return;
    // No taller than what the GPU can draw.
    const s32 from = most(top, -200), to = least(bottom, 300);
    const auto blend = [&](s32 y) {
        u32 color = 0;
        for (u32 shift = 0; shift < 24; shift += 8) {
            const s32 a = static_cast<s32>(above >> shift & 255), b = static_cast<s32>(below >> shift & 255);
            color |= static_cast<u32>(a + (b - a) * (y - top) / (bottom - top)) << shift;
        }
        return color;
    };
    const u32 first = blend(from), last = blend(to);
    u32 *const p = gpu::add(8, slot);
    p[0]         = 0x38000000 | first;
    p[1]         = static_cast<u32>(from) << 16;
    p[2]         = first;
    p[3]         = static_cast<u32>(from) << 16 | gpu::kWidth;
    p[4]         = last;
    p[5]         = static_cast<u32>(to) << 16;
    p[6]         = last;
    p[7]         = static_cast<u32>(to) << 16 | gpu::kWidth;
}

void sky() {
    const light::Hour &hour = light::hour();
    const s32          horizon = row(0);
    band(row(95), horizon, hour.sky.word(), hour.haze.word(), kSky);
    band(row(430), row(95), hour.zenith.word(), hour.sky.word(), kSky);
    band(-1000, row(430), hour.zenith.word(), hour.zenith.word(), kSky);
    // The sea is seen from the camera's height on. It has the colour that the ground under water
    // has at the same distance, so that the two meet without an edge.
    const s32 height = most(-state.camera.at.y >> 4, 64);
    s32       above  = horizon;
    u32       color  = light::colors()[(light::kLevels - 1) * 256];
    for (s32 level = light::kLevels - 1; level >= 0; level -= 3) {
        const s32 depth = light::kClear + (level << light::kStep);
        const s32 y     = row(-ec_angle(height, depth));
        const u32 next  = light::colors()[level * 256];
        band(above, y, color, next, kSea);
        above = y;
        color = next;
    }
    band(above, 1000, color, color, kSea);

    // Sun, or moon at night, and stars.
    const auto direction = [&](s32 heading, s32 height, s32 &x, s32 &y) {
        const s32 c = ec_cosine(height);
        gte::rotation(state.view);
        const Vector to = gte::rotate(times(ec_sine(heading), c), -ec_sine(height), times(ec_cosine(heading), c));
        if (to.z < 1024)
            return false;
        x = 160 + to.x * kLens / to.z;
        y = 120 + to.y * kLens / to.z;
        return x > -40 && x < 360 && y > -40 && y < 280;
    };
    s32 x, y;
    if (direction(hour.sunHeading, hour.sunHeight, x, y)) {
        const s32 size = hour.stars > 128 ? 9 : 12;
        const u32 disc = hour.stars > 128 ? 0xE8F0F0 : 0xC8F4FF;
        const s32 k = size * 7 / 10;
        const s32 px[8] = {0, k, size, k, 0, -k, -size, -k}, py[8] = {-size, -k, 0, k, size, k, 0, -k};
        const auto at = [&](u32 i) { return static_cast<u32>(y + py[i]) << 16 | (static_cast<u32>(x + px[i]) & 0xFFFF); };
        static constexpr u8 kQuads[3][4] = {{0, 1, 7, 2}, {7, 2, 6, 3}, {6, 3, 5, 4}};
        for (const auto &quad : kQuads) {
            u32 *const p = gpu::add(5, kLights);
            p[0]         = 0x28000000 | disc;
            for (u32 i = 0; i < 4; ++i)
                p[1 + i] = at(quad[i]);
        }
    }
    if (hour.stars != 0) { // they are added to the sky, so that they come out little by little
        *gpu::add(1, kLights) = 0xE1000600;
        ec_random dice;
        ec_random_start(&dice, 77);
        for (u32 i = 0; i < 70; ++i) {
            const s32 heading = static_cast<s32>(ec_random_below(&dice, 4096)), up = 60 + static_cast<s32>(ec_random_below(&dice, 800));
            const u32 bright = (100 + ec_random_below(&dice, 156)) * hour.stars >> 8;
            if (direction(heading, up, x, y)) {
                u32 *const p = gpu::add(2, kLights);
                p[0]         = 0x6A000000 | bright * 0x010101;
                p[1]         = static_cast<u32>(y) << 16 | (static_cast<u32>(x) & 0xFFFF);
            }
        }
        *gpu::add(1, kLights) = 0xE1000620;
    }
}

} // namespace

void start() {
    state = {};
    gpu::start(kSlots, kListWords);
}

void begin(const Camera &camera, s32 plain) {
    state.camera = camera;
    state.view   = ::view(camera.heading, camera.down);
    state.known  = 0;
    ++state.phase;
    for (s32 i = 0; i < 8; ++i)
        state.wind[i] = ec_sine(static_cast<s32>(state.phase * 40) + i * 512);
    work = {};
    light::refresh();
    gpu::open(plain >= 0 ? static_cast<u32>(plain) : light::hour().haze.word());
    gte::control<24>(static_cast<u32>(gpu::kWidth / 2) << 16);
    gte::control<25>(static_cast<u32>(gpu::kHeight / 2) << 16);
    gte::control<26>(static_cast<u32>(kLens));
    image::send();
    if (plain < 0)
        sky();
}

void finish() { gpu::submit(); }

const Camera &camera() { return state.camera; }
const Matrix &view() { return state.view; }

Vector seen(const Vector &place) {
    const Vector way = (place - state.camera.at) >> 4;
    gte::rotation(state.view);
    return gte::rotate(way.x, way.y, way.z);
}

bool visible(const Vector &at, s32 radius) {
    if (at.z + radius < kNear)
        return false;
    return distance(at.x) * kLens < gpu::kWidth / 2 * at.z + radius * kAcross && distance(at.y) * kLens < gpu::kHeight / 2 * at.z + radius * kUp;
}

bool project(const Vector &place, s32 &x, s32 &y, s32 &depth) {
    const Vector at = seen(place);
    if (at.z < kNear)
        return false;
    x     = gpu::kWidth / 2 + at.x * kLens / at.z;
    y     = gpu::kHeight / 2 + at.y * kLens / at.z;
    depth = at.z;
    return x > -200 && x < 520 && y > -200 && y < 440;
}

void surface(const Corner (&corners)[4], u32 code, s32 nearer) {
    Node nodes[4];
    for (u32 i = 0; i < 4; ++i) {
        const Vector at = seen(corners[i].place);
        nodes[i].point  = {static_cast<s16>(at.x), static_cast<s16>(at.y), static_cast<s16>(at.z), 0};
        nodes[i].color  = corners[i].color;
    }
    gte::rotation(kStraight); // they are given as the camera sees them
    gte::translation({0, 0, 0});
    project(nodes[0], nodes[1], nodes[2]);
    project(nodes[3], nodes[3], nodes[3]);
    Order order = mains();
    order.table -= least(nearer, static_cast<s32>((nodes[0].depth + nodes[1].depth + nodes[2].depth + nodes[3].depth) >> kNearer));
    careful(nodes, code, order);
}

void box(s32 x, s32 y, s32 width, s32 height, u32 color, bool through, u32 slot) {
    u32 *const p = gpu::add(3, slot);
    p[0]         = (through ? 0x62000000u : 0x60000000u) | color;
    p[1]         = static_cast<u32>(y) << 16 | (static_cast<u32>(x) & 0xFFFF);
    p[2]         = static_cast<u32>(height) << 16 | static_cast<u32>(width);
}

void fade(u32 grey, bool white) {
    if (grey == 0)
        return;
    u32 *const p = gpu::add(5, kFront);
    p[0]         = white ? 0xE1000620 : 0xE1000640;
    p[1]         = 0x62000000 | least(grey, 255u) * 0x010101;
    p[2]         = 0;
    p[3]         = static_cast<u32>(gpu::kHeight) << 16 | gpu::kWidth;
    p[4]         = 0xE1000600;
}

void glow(const Vector &place, s32 radius, u32 color) {
    s32 x, y, depth;
    if (!project(place, x, y, depth) || depth < 128 || gpu::full(64))
        return;
    const s32 size = (radius >> 4) * kLens / depth;
    if (size < 1 || size > 300)
        return;
    const u32  slot = kMain + (static_cast<u32>(depth) * 4 >> kNearer);
    const s32  k = size * 7 / 10;
    const auto at = [&](s32 px, s32 py) { return static_cast<u32>(y + py) << 16 | (static_cast<u32>(x + px) & 0xFFFF); };
    const u32  middle = at(0, 0);
    const u32  edge[8] = {at(0, -size), at(k, -k), at(size, 0), at(k, k), at(0, size), at(-k, k), at(-size, 0), at(-k, -k)};
    // What is added last is drawn first: so the way back to normal goes in at the beginning.
    *gpu::add(1, slot) = 0xE1000600;
    for (u32 i = 0; i < 8; i += 2) { // two eighths at a time
        u32 *const p = gpu::add(8, slot);
        p[0]         = 0x3A000000;
        p[1]         = edge[i];
        p[2]         = 0;
        p[3]         = edge[i + 1];
        p[4]         = color;
        p[5]         = middle;
        p[6]         = 0;
        p[7]         = edge[(i + 2) & 7];
    }
    *gpu::add(1, slot) = 0xE1000620; // the two are added up
}

void shadow(const Vector &place, s32 radius) {
    // Eight corners in three strips, dark in the middle.
    const s32 k = radius * 7 / 10;
    const s32 across[4] = {k, radius, radius, k}, along[4] = {-radius, -k, k, radius};
    if (!visible(seen(place), radius >> 4))
        return;
    // A large one reaches out before whom it belongs to, and still lies under their feet.
    const s32 under = radius > kMetre / 2 ? -3 - (radius >> 2 >> kNearer) : -3;
    for (u32 i = 0; i < 3; ++i) {
        const Vector a = {place.x - across[i], place.y, place.z + along[i]}, b = {place.x + across[i], place.y, place.z + along[i]},
                     c = {place.x - across[i + 1], place.y, place.z + along[i + 1]}, d = {place.x + across[i + 1], place.y, place.z + along[i + 1]};
        surface({{a, 0}, {b, 0}, {c, 0}, {d, 0}}, 0x3A, under);
    }
}

} // namespace draw
