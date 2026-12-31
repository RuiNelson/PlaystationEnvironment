#include "draw.hpp"

namespace draw {

namespace {

constexpr u32 kListWords = 26 * 1024;
constexpr s32 kNear      = 40; ///< of what is cut by hand, in 256ths of a metre

struct List {
    u32 *table, *words;
};

struct State {
    List        lists[2];
    u32         which;
    u32        *at, *end;
    const Look *looks;
    Camera      camera;
    Vector      eye;   ///< 256 a metre
    Vector      pivot; ///< of the part being drawn
    s32         smallest, fineness, blur;
    Counters    counters;
    u32        *screen, *depths; ///< of the points of a part, in the scratchpad
    const Point *points;
    u32        *colors;
} state;

[[gnu::always_inline]] inline u32 textureWords(u32 pair, const Look &look) { return ((pair >> look.shift) & look.mask) + look.base; }

/// Puts a part's points on the screen, three at a time.
PELICAN_HOT void transform(const Part &part) {
    const u32 *from = reinterpret_cast<const u32 *>(part.pointList());
    u32       *screen = state.screen, *depth = state.depths;
    for (u32 i = 0; i < part.points; i += 3) {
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
        gte::store<17>(depth);
        gte::store<18>(depth + 1);
        gte::store<19>(depth + 2);
        screen += 3;
        depth += 3;
    }
    state.counters.points += part.points;
}

void carefully(const Face &face, const Batch &batch, const u32 *colors, const Order &order, const Look &look);

/// Two corners' numbers out of a face's word, as places in a table of words.
[[gnu::always_inline]] inline u32 entry(const u32 *table, u32 word, u32 which) {
    const u32 offset = which == 0 ? word << 2 & 0x3FC : word >> (which * 8 - 2) & 0x3FC;
    return *reinterpret_cast<const u32 *>(reinterpret_cast<const u8 *>(table) + offset);
}

/// All faces of a batch. This has to be small more than anything else: all of it stays in the
/// CPU's 4 KiB of cache, together with what calls it. @p near is the depth up to which the GTE
/// cannot be trusted, or 0 when none of the part is near.
template <bool kTexture>
PELICAN_HOT const u8 *faces(const Batch &batch, const u8 *from, const u32 *colors, const Order &order, const Look &look, s32 near) {
    const u32 *const screen = state.screen, *const depths = state.depths;
    const u32        kind = batch.kind, clut = static_cast<u32>(look.clut) << 16, page = static_cast<u32>(look.page) << 16;
    const u32        code = (0x20u | (kind & kQuad) << 3 | (kind & kShaded) << 2 | (kTexture ? 4 : 0)) << 24;
    u32             *at   = state.at;
    u32 *const       table = order.table;
    const s32        shift = order.shift;
    for (const u8 *const end = from + batch.count * (kTexture ? 16u : 8u); from != end; from += kTexture ? 16 : 8) {
        const u32 *const face = reinterpret_cast<const u32 *>(from);
        const u32        corner = face[0];
        const u32        a = entry(screen, corner, 0), b = entry(screen, corner, 1), c = entry(screen, corner, 2), d = entry(screen, corner, 3);
        // Outside of the same edge with all corners: x and y are looked at together, by their signs.
        constexpr u32 kLast = 479 << 16 | 639;
        if ((((a & b & c & d) | ((kLast - a) & (kLast - b) & (kLast - c) & (kLast - d))) & 0x80008000) != 0)
            continue;
        const s32 za = static_cast<s32>(entry(depths, corner, 0)), zb = static_cast<s32>(entry(depths, corner, 1)),
                  zc = static_cast<s32>(entry(depths, corner, 2)), zd = static_cast<s32>(entry(depths, corner, 3));
        if (near != 0) {
            // Too near, or large enough on the screen to look further into?
            const auto apart = [](u32 one, u32 other) {
                return static_cast<u32>(distance(static_cast<s16>(one) - static_cast<s16>(other))) |
                       static_cast<u32>(distance((static_cast<s32>(one) >> 16) - (static_cast<s32>(other) >> 16)));
            };
            if ((apart(a, d) | apart(b, c)) >= 256 || za <= near || zb <= near || zc <= near || zd <= near) {
                state.at = at;
                carefully(*reinterpret_cast<const Face *>(from), batch, colors, order, look);
                at = state.at;
                continue;
            }
        }
        gte::set<12>(a);
        gte::set<13>(b);
        gte::set<14>(c);
        gte::run<gte::kNCLIP>();
        const s32 side = static_cast<s32>(gte::get<24>());
        if (side >= 0 && (side == 0 || (kind & kBothSides) == 0))
            continue;
        u32 &slot = table[(za + zb + zc + zd) >> shift];

        const u32 shade = face[1];
        u32      *p     = at + 1;
        *p++            = entry(colors, shade, 0) | code;
        *p++            = a;
        u32 first = 0, second = 0;
        if (kTexture) {
            first  = textureWords(face[2], look);
            second = textureWords(face[3], look);
            *p++   = (first & 0xFFFF) | clut;
        }
        if ((kind & kShaded) != 0)
            *p++ = entry(colors, shade, 1);
        *p++ = b;
        if (kTexture)
            *p++ = first >> 16 | page;
        if ((kind & kShaded) != 0)
            *p++ = entry(colors, shade, 2);
        *p++ = c;
        if (kTexture)
            *p++ = second & 0xFFFF;
        if ((kind & kQuad) != 0) {
            if ((kind & kShaded) != 0)
                *p++ = entry(colors, shade, 3);
            *p++ = d;
            if (kTexture)
                *p++ = second >> 16;
        }
        at[0] = slot | static_cast<u32>(p - at - 1) << 24;
        slot  = hw::address(at);
        at    = p;
    }
    state.counters.faces += batch.count;
    state.at = at;
    return from;
}

PELICAN_HOT void batches(const Part &part, const u8 *from, const u32 *colors, const Order &order, u32 level, s32 near) {
    for (u32 i = part.batches; i != 0; --i) {
        const Batch &batch = *reinterpret_cast<const Batch *>(from);
        const Look  &look  = draw::look(batch.texture, level);
        from += sizeof(Batch);
        from = (batch.kind & kTextured) != 0 ? faces<true>(batch, from, colors, order, look, near) : faces<false>(batch, from, colors, order, look, near);
    }
}

// ── What comes too near ─────────────────────────────────────────────────────

// The GPU draws nothing larger than 1023 by 511, and bends textures on slanted polygons. The
// GTE takes whatever is nearer than half the lens's length for being just there. So what comes
// near is cut in four, and those again, until neither shows. All of it with the GTE.

struct Node {
    Point point;
    u32   screen, depth, color, uv;
};
struct Surface {
    u32         code;
    const Look *look;
    Order       order;
    s32         nearest; ///< that the GTE can do right
};

[[gnu::always_inline]] inline u32 half(u32 a, u32 b) { return ((a & 0x00FEFEFE) >> 1) + ((b & 0x00FEFEFE) >> 1); }

[[gnu::noinline]] void between(const Node &a, const Node &b, Node &out) {
    out.point.x = static_cast<s16>((a.point.x + b.point.x) >> 1);
    out.point.y = static_cast<s16>((a.point.y + b.point.y) >> 1);
    out.point.z = static_cast<s16>((a.point.z + b.point.z) >> 1);
    out.color   = half(a.color, b.color);
    out.uv      = half(a.uv, b.uv);
}

[[gnu::noinline]] void project(Node *const (&nodes)[3]) {
    gte::load<0>(&nodes[0]->point.x);
    gte::load<1>(&nodes[0]->point.z);
    gte::load<2>(&nodes[1]->point.x);
    gte::load<3>(&nodes[1]->point.z);
    gte::load<4>(&nodes[2]->point.x);
    gte::load<5>(&nodes[2]->point.z);
    gte::run<gte::kRTPT>();
    gte::store<12>(&nodes[0]->screen);
    gte::store<13>(&nodes[1]->screen);
    gte::store<14>(&nodes[2]->screen);
    gte::store<17>(&nodes[0]->depth);
    gte::store<18>(&nodes[1]->depth);
    gte::store<19>(&nodes[2]->depth);
}

[[gnu::noinline]] void emit(const Node &a, const Node &b, const Node &c, const Node &d, const Surface &surface) {
    if (state.at >= state.end)
        return;
    const s32  depths = static_cast<s32>(a.depth + b.depth + c.depth + d.depth);
    const bool shaded = ((a.color ^ b.color) | (a.color ^ c.color) | (a.color ^ d.color)) != 0;
    const u32  code   = surface.code | (shaded ? 0x10000000 : 0);
    u32       *p;
    if (surface.look) {
        const Look &look = *surface.look;
        const u32   ab = textureWords(a.uv | b.uv << 16, look), cd = textureWords(c.uv | d.uv << 16, look);
        p    = add(shaded ? 12 : 9, surface.order, depths);
        *p++ = a.color | code;
        *p++ = a.screen;
        *p++ = (ab & 0xFFFF) | static_cast<u32>(look.clut) << 16;
        if (shaded)
            *p++ = b.color;
        *p++ = b.screen;
        *p++ = ab >> 16 | static_cast<u32>(look.page) << 16;
        if (shaded)
            *p++ = c.color;
        *p++ = c.screen;
        *p++ = cd & 0xFFFF;
        if (shaded)
            *p++ = d.color;
        *p++ = d.screen;
        *p   = cd >> 16;
    } else {
        p    = add(shaded ? 8 : 5, surface.order, depths);
        *p++ = a.color | code;
        *p++ = a.screen;
        if (shaded)
            *p++ = b.color;
        *p++ = b.screen;
        if (shaded)
            *p++ = c.color;
        *p++ = c.screen;
        if (shaded)
            *p++ = d.color;
        *p = d.screen;
    }
}

void cut(const Node &a, const Node &b, const Node &c, const Node &d, const Surface &surface, u32 depth) {
    const s32 ax = static_cast<s16>(a.screen), bx = static_cast<s16>(b.screen), cx = static_cast<s16>(c.screen), dx = static_cast<s16>(d.screen);
    const s32 ay = static_cast<s32>(a.screen) >> 16, by = static_cast<s32>(b.screen) >> 16, cy = static_cast<s32>(c.screen) >> 16,
              dy = static_cast<s32>(d.screen) >> 16;
    const s32 left = least(least(ax, bx), least(cx, dx)), right = most(most(ax, bx), most(cx, dx));
    const s32 top = least(least(ay, by), least(cy, dy)), bottom = most(most(ay, by), most(cy, dy));
    if (right <= 0 || left >= 640 || bottom <= 0 || top >= 480)
        return;
    const s32 az = static_cast<s32>(a.depth), bz = static_cast<s32>(b.depth), cz = static_cast<s32>(c.depth), dz = static_cast<s32>(d.depth);
    const s32 nearest = least(least(az, bz), least(cz, dz)), farthest = most(most(az, bz), most(cz, dz));
    if (farthest <= surface.nearest)
        return;
    const s32  size  = most(right - left, bottom - top);
    const bool split = depth < 4 && (nearest <= surface.nearest || right - left > 1000 || bottom - top > 500 ||
                                     (depth < 2 && surface.look && size > 220 && farthest * 2 > nearest * 3));
    if (!split) {
        if (right - left < 1024 && bottom - top < 512)
            emit(a, b, c, d, surface);
        return;
    }
    ++state.counters.careful;
    Node up, down, west, east, middle;
    between(a, b, up);
    between(a, c, west);
    between(b, d, east);
    between(c, d, down);
    between(west, east, middle);
    project({&up, &west, &middle});
    project({&east, &down, &down});
    cut(a, up, west, middle, surface, depth + 1);
    cut(up, b, middle, east, surface, depth + 1);
    cut(west, middle, c, down, surface, depth + 1);
    cut(middle, east, down, d, surface, depth + 1);
}

/// For a face that comes close. Its points are on the screen already.
[[gnu::noinline]] void carefully(const Face &face, const Batch &batch, const u32 *colors, const Order &order, const Look &look) {
    const u32 *const screen = state.screen, *const depths = state.depths;
    const bool       textured = (batch.kind & kTextured) != 0, shaded = (batch.kind & kShaded) != 0;
    const Surface    surface  = {textured ? 0x2C000000u : 0x28000000u, textured ? &look : nullptr, order, state.camera.lens >> 1};
    const u32        a = face.corner[0], b = face.corner[1], c = face.corner[2];
    // Which side shows cannot be told on the screen of corners that are too near: so in the city,
    // by the way from the camera to the face and its normal.
    if ((batch.kind & kBothSides) == 0) {
        const Point &o = state.points[a], &p = state.points[b], &q = state.points[c];
        const s32    ux = p.x - o.x, uy = p.y - o.y, uz = p.z - o.z, vx = q.x - o.x, vy = q.y - o.y, vz = q.z - o.z;
        const s32    nx = (uy * vz - uz * vy) >> 8, ny = (uz * vx - ux * vz) >> 8, nz = (ux * vy - uy * vx) >> 8;
        if ((nx * ((state.eye.x - state.pivot.x - o.x) >> 3) + ny * ((state.eye.y - state.pivot.y - o.y) >> 3) + nz * ((state.eye.z - state.pivot.z - o.z) >> 3)) <= 0)
            return;
    }
    Node nodes[4];
    for (u32 k = 0; k < 4; ++k) {
        const u32 corner = face.corner[k];
        nodes[k].point   = state.points[corner];
        nodes[k].screen  = screen[corner];
        nodes[k].depth   = depths[corner];
        nodes[k].color   = colors[face.shade[shaded ? k : 0]];
        nodes[k].uv      = textured ? static_cast<const TexturedFace &>(face).uv[k] : 0;
    }
    cut(nodes[0], nodes[1], nodes[2], nodes[3], surface, 0);
}

} // namespace

void start(const Look *looks) {
    state       = {};
    state.looks = looks;
    for (List &list : state.lists) {
        list.table = hw::allocate<u32>(kSlots);
        list.words = hw::allocate<u32>(kListWords);
    }
    // 84 of each at most: see MOST in blender/build_assets.py.
    state.screen = hw::scratchpad();
    state.depths = state.screen + 84;
    state.colors = state.depths + 84;
}

const Look &look(Texture texture, u32 level) { return state.looks[static_cast<u32>(texture) * 3 + level]; }

void begin(const Camera &camera) {
    state.which ^= 1;
    List &list     = state.lists[state.which];
    state.at       = list.words;
    state.end      = list.words + kListWords - 3400; // more than any part needs
    state.camera   = camera;
    state.eye      = {camera.eye.x >> 4, camera.eye.y >> 4, camera.eye.z >> 4};
    state.counters = {};
    hw::startDMA(6, hw::address(list.table + kSlots - 1), kSlots, 0x11000002);
    hw::waitDMA(6);
    hw::refresh(list.table, kSlots * 4);
    gte::control<24>(320u << 16);
    gte::control<25>(240u << 16);
    gte::control<26>(static_cast<u32>(camera.lens));
    gte::control<21>(150 << 4); // the haze
    gte::control<22>(162 << 4);
    gte::control<23>(178 << 4);
    // Draw only the lines that are not on the screen now, in the whole picture, without waiting.
    u32 *const p = add(4, kStart);
    p[0]         = 0xE1000200;
    p[1]         = 0xE3000000;
    p[2]         = 0xE4000000 | 479 << 10 | 639;
    p[3]         = 0xE5000000;
}

u32 finish() {
    *add(1, kEnd)    = 0x1F000000; // the GPU tells when it gets here
    const List &list = state.lists[state.which];
    hw::flush(list.words, static_cast<u32>(state.at - list.words) * 4);
    hw::flush(list.table, kSlots * 4);
    return hw::address(list.table + kSlots - 1);
}

const Camera &camera() { return state.camera; }
Counters      counters() {
    state.counters.polygons = static_cast<u32>(state.at - state.lists[state.which].words);
    return state.counters;
}
Order mains() { return {state.lists[state.which].table + kMain, 8}; }     // 65535 * 4 >> 8 is 1023
Order grounds() { return {state.lists[state.which].table + kGround, 11}; } // and 127 here
Order only(Slot slot) { return {state.lists[state.which].table + slot, 31}; }
bool  full() { return state.at >= state.end; }

u32 *add(u32 words, u32 slot) {
    u32 *const p     = state.at;
    u32 *const table = state.lists[state.which].table;
    p[0]             = table[slot] | words << 24;
    table[slot]      = hw::address(p);
    state.at += words + 1;
    return p + 1;
}
u32 *add(u32 words, const Order &order, s32 depths) {
    const s32  slot = depths >> order.shift;
    u32 *const p    = state.at;
    p[0]              = order.table[slot] | words << 24;
    order.table[slot] = hw::address(p);
    state.at += words + 1;
    return p + 1;
}

Vector fromCamera(const Vector &place) {
    // The way from the camera, with 4 more bits than the result has.
    const Vector way = {(place.x << 4) - state.camera.eye.x, (place.y << 4) - state.camera.eye.y, (place.z << 4) - state.camera.eye.z};
    gte::rotation(state.camera.turn);
    const Vector coarse = gte::rotate(way.x >> 4, way.y >> 4, way.z >> 4);
    return coarse;
}

bool visible(const Vector &place, s32 radius, Vector &seen) {
    seen            = fromCamera(place);
    const s32 depth = seen.z + radius;
    if (depth < kNear)
        return false;
    const s32 lens = state.camera.lens, reach = (radius * state.camera.slant) >> 4;
    return distance(seen.x) * lens < 320 * seen.z + reach && distance(seen.y) * lens < 240 * seen.z + reach;
}

bool project(const Vector &place, s32 &x, s32 &y, s32 &z) {
    const Vector seen = fromCamera(place);
    if (seen.z < kNear)
        return false;
    x = 320 + seen.x * state.camera.lens / seen.z;
    y = 240 + seen.y * state.camera.lens / seen.z;
    z = seen.z;
    return x > -400 && x < 1000 && y > -200 && y < 700;
}

void project(const Point (&points)[3], u32 (&screen)[3]) {
    const u32 *const from = reinterpret_cast<const u32 *>(points);
    gte::load<0>(from);
    gte::load<1>(from + 1);
    gte::load<2>(from + 2);
    gte::load<3>(from + 3);
    gte::load<4>(from + 4);
    gte::load<5>(from + 5);
    gte::run<gte::kRTPT>();
    gte::store<12>(&screen[0]);
    gte::store<13>(&screen[1]);
    gte::store<14>(&screen[2]);
}

void beginParts(s32 pixels, s32 fineness, s32 blur) {
    gte::rotation(state.camera.turn);
    state.smallest = pixels;
    state.fineness = fineness;
    state.blur     = blur;
}

/// Farther away colours fade.
[[gnu::noinline]] const u32 *haze(const Part &part, s32 strength) {
    const u32 *from = static_cast<const u32 *>(part.shadeList());
    u32       *to   = state.colors;
    gte::set<8>(static_cast<u32>(strength));
    gte::set<6>(0);
    for (s32 left = part.shades; left > 0; left -= 3, from += 3, to += 3) {
        gte::load<20>(from);
        gte::load<21>(from + 1);
        gte::load<22>(from + 2);
        gte::run<gte::kDPCT>();
        gte::store<20>(to);
        gte::store<21>(to + 1);
        gte::store<22>(to + 2);
    }
    state.counters.shades += part.shades;
    return state.colors;
}

PELICAN_HOT void part(const Part &fine, const Part *simple) {
    if (full())
        return;
    // As in visible(), but most parts are not, and that should show quickly.
    const s32 radius = fine.radius, lens = state.camera.lens;
    gte::set<0>((static_cast<u32>(fine.pivot[0] - state.eye.x) & 0xFFFF) | static_cast<u32>(fine.pivot[1] - state.eye.y) << 16);
    gte::set<1>(static_cast<u32>(fine.pivot[2] - state.eye.z));
    gte::run<gte::kRotate>();
    Vector seen;
    seen.z = static_cast<s32>(gte::get<27>());
    if (seen.z + radius < kNear)
        return;
    const s32 reach = (radius * state.camera.slant) >> 4;
    seen.x          = static_cast<s32>(gte::get<25>());
    if (distance(seen.x) * lens >= 320 * seen.z + reach)
        return;
    seen.y = static_cast<s32>(gte::get<26>());
    if (distance(seen.y) * lens >= 240 * seen.z + reach || radius * lens < state.smallest * seen.z) // or too small to see
        return;
    const bool far = fine.far != 0 && seen.z * state.fineness > fine.far * lens;
    if (far && !simple)
        return;
    const Part &part = far ? *simple : fine;
    gte::translation(seen);
    const s32 nearest = seen.z - radius;

    const u32 *colors = static_cast<const u32 *>(part.shadeList());
    if (seen.z > 5800)
        colors = haze(part, least((seen.z - 5000) >> 2, 2600));

    const s32   blur  = state.blur * lens;
    const u32   level = nearest > 18 * lens - blur ? 2 : nearest > 8 * lens - blur ? 1 : 0;
    const Order order = part.layer != 0 ? grounds() : mains();
    transform(part);
    state.points = part.pointList();
    state.pivot  = {part.pivot[0], part.pivot[1], part.pivot[2]};
    // Near enough to reach behind the camera, or to be larger than the GPU can draw?
    const bool near = nearest * 2 <= lens || 2 * radius * lens > 250 * nearest || (distance(seen.x) + radius) * lens > 700 * nearest ||
                      (distance(seen.y) + radius) * lens > 780 * nearest;
    batches(part, static_cast<const u8 *>(part.shadeList()) + part.shades * 4, colors, order, level, near ? lens >> 1 : 0);
}

PELICAN_HOT void light(const Part &part, u32 *out) {
    const LitShade *shade = static_cast<const LitShade *>(part.shadeList());
    for (u32 i = part.shades; i != 0; --i, ++shade) {
        gte::load<0>(&shade->normal[0]);
        gte::load<1>(&shade->normal[2]);
        gte::load<6>(&shade->color);
        gte::run<gte::kNCCS>();
        gte::store<22>(out++);
    }
    state.counters.shades += part.shades;
}

void piece(const Part &part, const Matrix &turn, const Vector &at, const u32 *colors, const Order &order) {
    if (full() || at.z - part.radius < state.camera.lens / 2 || at.z - part.radius < 300)
        return;
    gte::rotation(turn);
    gte::translation(at);
    transform(part);
    batches(part, static_cast<const u8 *>(part.shadeList()) + part.shades * sizeof(LitShade), colors, order, 0, 0);
}

void surface(const Corner (&corners)[4], u32 code, const Look *look, const Order &order) {
    Node nodes[4];
    for (u32 i = 0; i < 4; ++i) {
        const Corner &corner = corners[i];
        nodes[i].point = {static_cast<s16>(corner.x), static_cast<s16>(corner.y), static_cast<s16>(corner.z), 0};
        nodes[i].color = static_cast<u32>(corner.r | corner.g << 8 | corner.b << 16);
        nodes[i].uv    = static_cast<u32>(corner.u | corner.v << 8);
    }
    gte::rotation(kStraight); // they are given as the camera sees them
    gte::translation({0, 0, 0});
    project({&nodes[0], &nodes[1], &nodes[2]});
    project({&nodes[3], &nodes[3], &nodes[3]});
    cut(nodes[0], nodes[1], nodes[2], nodes[3], {code & ~0x10000000u, look, order, state.camera.lens >> 1}, 0);
}

} // namespace draw
