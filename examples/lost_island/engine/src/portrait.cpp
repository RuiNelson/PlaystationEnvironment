#include "engine/portrait.hpp"

#include "engine/image.hpp"
#include "engine/packs.hpp"

#include "clib/memory.h"

namespace portrait {

namespace {

/// What blender/portrait.py makes: 16384 units a metre, x to her left, y down and z away from the camera.
struct Shape {
    struct Target {
        u16 first, count;
    };
    struct Move {
        u16 point;
        s16 x, y, z;
    };
    struct Group {
        u16 first, quads, triangles;
        u8  flags;
        s8  nearer; ///< slots
    };
    struct Face {
        u16 corner[4];
    };
    u16 points, groups, targets, faces;
    u16 eyeGroup, eyeFirst, eyeCount, unused;
    u32 pointAt, shadeAt, placeAt, targetAt, moveAt, groupAt, faceAt, eyesAt;

    template <typename T>
    const T *at(u32 offset) const { return reinterpret_cast<const T *>(reinterpret_cast<const u8 *>(this) + offset); }
    /// Each eye's middle, and how it moves when the head turns and nods.
    const Point *eyes() const { return at<Point>(eyesAt); }
};
static_assert(sizeof(Shape) == 48 && sizeof(Shape::Group) == 8 && sizeof(Shade) == 12);

enum Flag : u8 { kThin = 1, kGround = 2, kEye = 4, kFarApart = 8, kPainted = 16 }; ///< thin: seen from both sides; far apart: its slots count four times; painted: with the texture

constexpr u32 kSlots = 1344;
constexpr s32 kLens = 1053, kAway = 20480, kMiddle = -328, kFront = 900; ///< of the camera that it is made for

struct State {
    bool   on;
    u32    pack;
    u32    mark;    ///< the memory before
    Point *points;
    u32   *screen, *depths, *colors;
} state;

HW_HOT void change(Point *points, const Shape::Move *move, u32 count, s32 much) {
    for (const Shape::Move *const end = move + count; move != end; ++move) {
        Point &p = points[move->point];
        p.x      = static_cast<s16>(p.x + times(move->x, much));
        p.y      = static_cast<s16>(p.y + times(move->y, much));
        p.z      = static_cast<s16>(p.z + times(move->z, much));
    }
}

/// With @p places, one for each point, they have a texture.
template <bool kFour, bool kTexture>
HW_HOT void faces(const Shape::Face *face, u32 count, u32 *table, s32 nearest, bool both, const u16 *places = nullptr, u32 look = 0) {
    constexpr u32 kWords = kTexture ? 12 : kFour ? 8 : 6, kCode = kTexture ? 0x3C000000 : kFour ? 0x38000000 : 0x30000000;
    const u32 *const screen = state.screen, *const depths = state.depths, *const colors = state.colors;
    u32 *at = gpu::list->at;
    for (const Shape::Face *const end = face + count; face != end; ++face) {
        const u32 a = face->corner[0], b = face->corner[1], c = face->corner[2], d = face->corner[3];
        const u32 sa = screen[a], sb = screen[b], sc = screen[c];
        if (!both) {
            gte::set<12>(sa);
            gte::set<13>(sb);
            gte::set<14>(sc);
            gte::run<gte::kNCLIP>();
            if (static_cast<s32>(gte::get<24>()) <= 0) {
                // A face that is bent may still show its other half.
                if constexpr (!kFour)
                    continue;
                gte::set<12>(sc);
                gte::set<13>(sb);
                gte::set<14>(screen[d]);
                gte::run<gte::kNCLIP>();
                if (static_cast<s32>(gte::get<24>()) <= 0)
                    continue;
            }
        }
        const s32 depth = (static_cast<s32>(depths[a] + depths[b] + depths[c] + depths[d]) - nearest) >> 4;
        u32      &own   = table[limit(depth, 0, static_cast<s32>(kSlots) - 1)];
        at[0] = own | kWords << 24;
        at[1] = (colors[a] & 0xFFFFFF) | kCode;
        if constexpr (kTexture) {
            at[2]  = sa;
            at[3]  = places[a] | look << 16;
            at[4]  = colors[b];
            at[5]  = sb;
            at[6]  = places[b] | (look & 0xFFFF0000);
            at[7]  = colors[c];
            at[8]  = sc;
            at[9]  = places[c];
            at[10] = colors[d];
            at[11] = screen[d];
            at[12] = places[d];
            own    = hw::address(at);
            at += kWords + 1;
            continue;
        }
        at[2] = sa;
        at[3] = colors[b];
        at[4] = sb;
        at[5] = colors[c];
        at[6] = sc;
        if constexpr (kFour) {
            at[7] = colors[d];
            at[8] = screen[d];
        }
        own = hw::address(at);
        at += kWords + 1;
    }
    gpu::list->at = at;
}

void group(const Shape &shape, const Shape::Group &g, u32 *table, s32 nearest) {
    if (gpu::full(9u * g.quads + 7u * g.triangles + 64))
        return;
    const Shape::Face *const face = shape.at<Shape::Face>(shape.faceAt) + g.first;
    const bool both = (g.flags & (kThin | kGround)) != 0;
    nearest += g.nearer * ((g.flags & kFarApart) != 0 ? 64 : 16);
    if ((g.flags & kPainted) != 0) {
        if (image::ready() && !gpu::full(13u * g.quads + 64))
            faces<true, true>(face, g.quads, table, nearest, both, shape.at<u16>(shape.placeAt), image::look(0));
        draw::work.faces += g.quads;
        return;
    }
    faces<true, false>(face, g.quads, table, nearest, both);
    faces<false, false>(face + g.quads, g.triangles, table, nearest, both);
    draw::work.faces += g.quads + g.triangles;
}

/// The same light as on a Body, for all points: the sun of the hour, a weaker one from the camera, and the sky.
void light(const Shape &shape, s32 heading, const Matrix &view) {
    const light::Hour &hour = light::hour();
    const s32    c   = ec_cosine(hour.sunHeight);
    const Vector sun = {times(ec_sine(hour.sunHeading), c), -ec_sine(hour.sunHeight), times(ec_cosine(hour.sunHeading), c)};
    // She lies there: what is right, down and away from the camera for her, in the world.
    gte::rotation(::view(heading, 1024));
    const Vector own = gte::rotate(sun.x, sun.y, sun.z);
    gte::rotation({{static_cast<s16>(own.x), static_cast<s16>(own.y), static_cast<s16>(own.z), static_cast<s16>(-view.m[6]), static_cast<s16>(-view.m[7]), static_cast<s16>(-view.m[8]), 0, 0, 0}});
    const Matrix lit = gte::product(kStraight);
    const u32 *const w = reinterpret_cast<const u32 *>(lit.m);
    gte::control<8>(w[0]);
    gte::control<9>(w[1]);
    gte::control<10>(w[2]);
    gte::control<11>(0);
    gte::control<12>(0);
    const auto weak = [](u8 value) { return static_cast<u32>(value) * 8; };
    gte::control<16>(static_cast<u32>(hour.sun.r) * 32 | weak(hour.sun.r) << 16);
    gte::control<17>(static_cast<u32>(hour.sun.g) * 32 << 16);
    gte::control<18>(weak(hour.sun.g));
    gte::control<19>(static_cast<u32>(hour.sun.b) * 32 | weak(hour.sun.b) << 16);
    gte::control<20>(0);
    gte::control<13>(static_cast<u32>(hour.ambient.r) << 5);
    gte::control<14>(static_cast<u32>(hour.ambient.g) << 5);
    gte::control<15>(static_cast<u32>(hour.ambient.b) << 5);
    const Shade *shade = shape.at<Shade>(shape.shadeAt);
    for (u32 i = 0; i < shape.points; ++i, ++shade) {
        if (shade->color >> 24 != 0) {
            state.colors[i] = shade->color & 0xFFFFFF;
            continue;
        }
        gte::load<0>(&shade->normal[0]);
        gte::load<1>(&shade->normal[2]);
        gte::load<6>(&shade->color);
        gte::run<gte::kNCCS>();
        gte::store<22>(&state.colors[i]);
    }
}

} // namespace

void begin(u32 pack) {
    state      = {};
    state.on   = true;
    state.pack = pack;
}
bool active() { return state.on; }
u32  wants() { return state.on ? 1u << state.pack : 0; }
bool ready() {
    if (!state.on || !packs::has(wants()))
        return false;
    // Her hair's texture goes to VRAM with the pictures of the shot before.
    image::show(static_cast<const Image *>(packs::item(state.pack, 1)));
    return image::ready();
}

void draw(const Shot &shot, const Expression &e, s32 heading) {
    const Shape *const found = static_cast<const Shape *>(packs::item(state.pack, 0));
    if (!found)
        return;
    const Shape &shape = *found;
    if (!state.points) {
        // Room for the moved points, only while she is seen.
        state.mark   = hw::allocated();
        state.points = hw::allocate<Point>(shape.points);
        state.screen = hw::allocate<u32>(shape.points);
        state.depths = hw::allocate<u32>(shape.points);
        state.colors = hw::allocate<u32>(shape.points);
        // She hardly turns, so her light is worked out once.
        light(shape, heading, ::turned(shot.over, shot.around, 0));
    }
    memcpy(state.points, shape.at<Point>(shape.pointAt), shape.points * sizeof(Point));
    s32 much[kChanges] = {};
    // From calm over half to shut: the lids go along the ball and not through it.
    if (e.lids < 0)
        much[kWide] = -e.lids;
    else if (e.lids < 2048)
        much[kHalf] = e.lids * 2;
    else
        much[kShut] = (e.lids - 2048) * 2, much[kHalf] = kOne - much[kShut];
    much[kSmile] = e.smile, much[kBrows] = e.brows, much[kKnit] = e.knit, much[kTurn] = e.turn, much[kNod] = e.nod;
    const Shape::Target *const targets = shape.at<Shape::Target>(shape.targetAt);
    for (u32 i = 0; i < shape.targets; ++i)
        if (much[i] != 0)
            change(state.points, shape.at<Shape::Move>(shape.moveAt) + targets[i].first, targets[i].count, much[i]);

    gte::control<26>(static_cast<u32>(kLens));
    const Matrix view  = ::turned(shot.over, shot.around, 0);
    const s32    away  = times(kAway, shot.away);
    gte::rotation(view);
    const Vector moved = gte::rotate(-shot.x * 4, kMiddle + shot.y * 4, 0);
    gte::translation({moved.x, moved.y, moved.z + away});
    draw::transform(state.points, shape.points, state.screen, state.depths);
    draw::work.other += 14u * shape.points;

    u32 *const table   = gpu::nest(kSlots, draw::kMain);
    const s32  nearest = (away - kFront) * 4;
    const Shape::Group *const groups = shape.at<Shape::Group>(shape.groupAt);
    for (u32 i = 0; i < shape.groups; ++i)
        if (i != shape.eyeGroup)
            group(shape, groups[i], table, nearest);

    // The eyeballs look where they want, and go along with the head.
    const Point *middle = shape.eyes(), *const ball = shape.at<Point>(shape.pointAt) + shape.eyeFirst;
    const Matrix gaze = ::turned(-e.lookY, -e.lookX, 0);
    for (u32 eye = 0; eye < 2; ++eye, middle += 3) {
        gte::rotation(gaze);
        for (u32 k = 0; k < shape.eyeCount; ++k) {
            const Vector p = gte::rotate(ball[k].x, ball[k].y, ball[k].z);
            const auto   part = [&](s32 value, s32 m, s32 t, s32 n) { return static_cast<s16>(value + m + times(t, e.turn) + times(n, e.nod)); };
            state.points[shape.eyeFirst + k] = {part(p.x, middle[0].x, middle[1].x, middle[2].x), part(p.y, middle[0].y, middle[1].y, middle[2].y), part(p.z, middle[0].z, middle[1].z, middle[2].z), 0};
        }
        gte::rotation(view);
        for (u32 k = 0; k < shape.eyeCount; ++k) {
            const Point *const p = state.points + shape.eyeFirst + k;
            gte::load<0>(&p->x);
            gte::load<1>(&p->z);
            gte::run<gte::kRTPS>();
            gte::store<14>(&state.screen[shape.eyeFirst + k]);
            gte::store<19>(&state.depths[shape.eyeFirst + k]);
        }
        group(shape, groups[shape.eyeGroup], table, nearest);
    }
    gte::control<26>(static_cast<u32>(draw::kLens));
}

void end() {
    if (state.points)
        hw::release(state.mark);
    image::show(nullptr);
    state = {};
}

} // namespace portrait
