#include "scene.hpp"

#include "disc.hpp"
#include "draw.hpp"
#include "system.hpp"

namespace scene {

namespace {

// The street: a rectangle with round corners, as in blender/city.py. 4096 a metre.
constexpr s32 kFlatX = 21 * kOne, kFlatZ = 8 * kOne, kRadius = 9 * kOne;
constexpr s32 kQuarter = 57906; ///< of a circle of that radius
constexpr s32 kLength  = 4 * kFlatX + 4 * kFlatZ + 4 * kQuarter;
constexpr s32 kSpeed   = 287;   ///< a field: 4.2 metres a second

constexpr u32 kSteps = 224; ///< in depth, for the rider

constexpr u32 kLiveX = 896; ///< in VRAM: the big screen's picture, 128 by 96

struct Place {
    s32 x, z, heading;
};

Place street(s32 way) {
    way %= kLength;
    struct Stretch {
        s32 length, x, z, heading;
        bool bend;
    };
    static constexpr Stretch kStretches[8] = {
        {2 * kFlatX, -kFlatX, -kFlatZ - kRadius, 0, false},   {kQuarter, kFlatX, -kFlatZ, 0, true},
        {2 * kFlatZ, kFlatX + kRadius, -kFlatZ, 1024, false}, {kQuarter, kFlatX, kFlatZ, 1024, true},
        {2 * kFlatX, kFlatX, kFlatZ + kRadius, 2048, false},  {kQuarter, -kFlatX, kFlatZ, 2048, true},
        {2 * kFlatZ, -kFlatX - kRadius, kFlatZ, 3072, false}, {kQuarter, -kFlatX, -kFlatZ, 3072, true},
    };
    const Stretch *on = kStretches;
    while (way >= on->length)
        way -= (on++)->length;
    if (!on->bend)
        return {on->x + (cosine(on->heading) >> 12) * way, on->z + (sine(on->heading) >> 12) * way, on->heading};
    const s32 heading = on->heading + way * 64 / (kQuarter / 16);
    return {on->x + sine(heading) * 9, on->z - cosine(heading) * 9, heading};
}

/// How far a place is from the street's middle, outwards; negative on the square's side.
s32 outwards(s32 x, s32 z) {
    const s32 dx = distance(x) - kFlatX, dz = distance(z) - kFlatZ;
    if (dx <= 0 || dz <= 0)
        return most(dx, dz) - kRadius;
    return static_cast<s32>(root(static_cast<u32>((dx >> 4) * (dx >> 4) + (dz >> 4) * (dz >> 4))) << 4) - kRadius;
}

struct Bird {
    s32 phase, radius, height, x, z;
};

struct State {
    const Model  *city, *rider[2];
    const u8     *riderParts[2]; ///< where the parts of each piece begin
    const Motion *motion;
    Look          shadowLook, screenLook;

    Aim aim;
    s32 way;     ///< along the street
    u32 phase;   ///< of the movement, 65536 a step
    s32 lean, steer, heading;
    s32 beak, speaking;
    s32 clock;
    s32 tourYaw;

    Place  at;
    Vector eye;
    u32    detail, easy; ///< and for how many fields there has been time to spare
    Bird   birds[3];
    bool   gull;
    s32    gullPan;
    u32   *tables[2]; ///< for the order of the rider's pieces
    u32    which;
    u32   *riderColors; ///< of all its pieces, one after another
    u32    litOne;      ///< whose they are
} state;

constexpr Matrix kLights = {{-2564, -3044, -962, 0, -4096, 0, 2700, 900, 2900}}; ///< the sun, the sky, and what the street throws back
constexpr Matrix kLightColors = {{3800, 700, 1000, 3550, 850, 1040, 3000, 1150, 1100}};

s32 between(s32 a, s32 b, s32 part) { return a + ((b - a) * part >> 12); }

Placement between(const Placement &a, const Placement &b, s32 part) {
    Placement out;
    for (u32 i = 0; i < 9; ++i)
        out.rotation[i] = static_cast<s16>(between(a.rotation[i], b.rotation[i], part));
    for (u32 i = 0; i < 3; ++i)
        out.at[i] = static_cast<s16>(between(a.at[i], b.at[i], part));
    return out;
}

/// Is there room for a camera?
bool open(const Vector &eye) {
    const s32 high = -eye.y, out = outwards(eye.x, eye.z);
    if (high < kOne / 3)
        return false;
    // In front of the houses, except beyond the canal; over their roofs it may go anywhere.
    const bool canal = eye.z > 0 && distance(eye.x) < kFlatX + 4 * kOne;
    if (high < 15 * kOne && out > (canal ? 12 : 5) * kOne)
        return false;
    const bool church = eye.x > -21 * kOne && eye.x < 2 * kOne && distance(eye.z) < 5 * kOne;
    return !(church && high < (eye.x > -5 * kOne ? 24 : 12) * kOne);
}

draw::Camera makeCamera() {
    Aim       aim    = state.aim;
    Vector    target = {state.at.x, -aim.height, state.at.z};
    s32       yaw    = state.heading + aim.yaw;
    if (aim.view == View::Tour) {
        // Round and round, nearer and farther, higher and lower.
        yaw          = state.heading + state.tourYaw;
        aim.distance = 5 * kOne + sine(state.clock * 2 / 3) * 2;
        aim.pitch    = 170 + (sine(state.clock / 2 + 700) >> 5);
        aim.field    = 620 + (sine(state.clock * 3 / 5) >> 5);
    }
    s32 pitch = aim.pitch;
    if (aim.view == View::Square) {
        // From one of six places at the square, whichever comes next.
        constexpr s32 kPart = kLength / 6;
        const s32     which = (state.way - kPart / 5) / kPart;
        Place         post  = street(which * kPart + kPart * 7 / 10);
        const s32     in    = 7 * kOne;
        const Vector  eye   = {post.x - times(in, sine(post.heading)), -kOne * 2 - aim.height / 2, post.z + times(in, cosine(post.heading))};
        const Vector  way   = target - eye;
        const s32     flat  = static_cast<s32>(root(static_cast<u32>((way.x >> 4) * (way.x >> 4) + (way.z >> 4) * (way.z >> 4)))) << 4;
        state.eye           = eye;
        const auto part     = [](s32 a, s32 b) { return static_cast<s16>((a >> 4) * 4096 / most(b >> 4, 1)); };
        const s32  all      = static_cast<s32>(root(static_cast<u32>((flat >> 4) * (flat >> 4) + (way.y >> 4) * (way.y >> 4)))) << 4;
        const s32  cy = part(way.x, flat), sy = part(way.z, flat), cp = part(flat, all), sp = part(way.y, all);
        draw::Camera camera;
        camera.turn = {{static_cast<s16>(sy), 0, static_cast<s16>(-cy), static_cast<s16>(-times(sp, cy)), static_cast<s16>(cp),
                        static_cast<s16>(-times(sp, sy)), static_cast<s16>(times(cp, cy)), static_cast<s16>(sp), static_cast<s16>(times(cp, sy))}};
        camera.eye  = eye;
        camera.lens = 320 * cosine(aim.field / 2) / sine(aim.field / 2);
        return camera;
    }
    const s32    cy = cosine(yaw), sy = sine(yaw), cp = cosine(pitch), sp = sine(pitch);
    const Vector ahead = {times(cp, cy), sp, times(cp, sy)};
    const auto   back  = [&](s32 far) {
        return Vector{target.x - times(ahead.x, far), target.y - times(ahead.y, far), target.z - times(ahead.z, far)};
    };
    // Walls push the camera nearer.
    s32 far = aim.distance;
    if (!open(back(far))) {
        s32 low = kOne, high = far;
        for (u32 i = 0; i < 7; ++i) {
            const s32 middle = (low + high) / 2;
            (open(back(middle)) ? low : high) = middle;
        }
        far = low;
    }
    draw::Camera camera;
    camera.turn = {{static_cast<s16>(sy), 0, static_cast<s16>(-cy), static_cast<s16>(-times(sp, cy)), static_cast<s16>(cp),
                    static_cast<s16>(-times(sp, sy)), static_cast<s16>(ahead.x), static_cast<s16>(ahead.y), static_cast<s16>(ahead.z)}};
    camera.eye  = back(far);
    camera.lens = 320 * cosine(aim.field / 2) / sine(aim.field / 2);
    return camera;
}

// ── The sky ─────────────────────────────────────────────────────────────────

void skyAndHaze() {
    const draw::Camera &camera = draw::camera();
    // Where the horizon is, going by the way ahead.
    const s32 sp      = camera.turn.m[7], cp = most<s32>(camera.turn.m[4], 200);
    const s32 horizon = 240 - camera.lens * sp / cp;
    u32      *p       = nullptr;
    u32       before  = 0;
    s32       start   = 0;
    // Bands of one colour, the only thing the GPU fills quickly.
    const auto put = [&](s32 from, s32 to, u32 color) {
        p    = draw::add(3, draw::kSky + 3);
        p[0] = 0x02000000 | color;
        p[1] = static_cast<u32>(from) << 16;
        p[2] = static_cast<u32>(to - from) << 16 | 640;
    };
    // How high above the horizon, in a 4096th of what it takes to the darkest blue.
    s32       height = horizon * 3520 / camera.lens;
    const s32 less   = 8 * 3520 * 16 / camera.lens;
    s32       rest   = 0;
    for (s32 y = 0; y < 480 && height > 0; y += 8, rest += less, height -= rest >> 4, rest &= 15) {
        const s32 part  = least(height, kOne);
        const u32 color = static_cast<u32>(between(196, 58, part) & 0xF8) | static_cast<u32>(between(214, 116, part) & 0xF8) << 8 |
                          static_cast<u32>(between(226, 208, part) & 0xF8) << 16;
        if (color != before) {
            if (y > start)
                put(start, y, before);
            start  = y;
            before = color;
        }
    }
    // Under the horizon the streets' colour, for what may show between two of them.
    const s32 end = limit((horizon + 7) & ~7, 0, 480);
    if (end > start)
        put(start, end, before);
    if (end < 480)
        put(end, 480, 0x606468);
}

/// A picture on the inside of a ball round the camera. Angles of its left, right, bottom and top.
void onSky(const Look &look, u32 code, s32 left, s32 right, s32 low, s32 high, draw::Slot slot, s32 color, s32 u0, s32 u1) {
    constexpr s32 kFar = 14000;
    gte::rotation(draw::camera().turn);
    const auto    spot = [&](s32 yaw, s32 up, s32 u, s32 v) {
        const s32    c    = times(kFar, cosine(up));
        const Vector seen = gte::rotate(times(c, cosine(yaw)), -times(kFar, sine(up)), times(c, sine(yaw)));
        return draw::Corner{seen.x, seen.y, seen.z, u, v, color, color, color};
    };
    draw::Corner corners[4] = {spot(left, high, u0, 0), spot(right, high, u1, 0), spot(left, low, u0, look.bottom), spot(right, low, u1, look.bottom)};
    draw::surface(corners, code, &look, draw::only(slot));
}

void farAway() {
    if (state.detail == 0) // houses hide most of it
        return;
    const draw::Camera &camera = draw::camera();
    gte::rotation(camera.turn);
    const auto ahead = [&](s32 yaw, s32 up) { // roughly in view?
        return times(camera.turn.m[6], times(cosine(yaw), cosine(up))) - times(camera.turn.m[7], sine(up)) + times(camera.turn.m[8], times(sine(yaw), cosine(up)));
    };
    const Look &skyline = draw::look(Texture::Skyline);
    for (s32 i = 0; i < 16; ++i)
        if (ahead(i * 256 + 128, 0) > 1500)
            onSky(skyline, 0x3C000000, i * 256 + 256, i * 256, -6, 120, draw::kSky, 0x80, (i % 2) * 64 + 63, (i % 2) * 64);
    static constexpr struct {
        s16 yaw, up, wide, high;
        Texture look;
    } kClouds[] = {{300, 330, 330, 80, Texture::Cloud0},   {900, 420, 280, 90, Texture::Cloud1}, {1500, 300, 300, 70, Texture::Cloud1},
                   {2150, 380, 360, 90, Texture::Cloud0},  {2700, 280, 260, 60, Texture::Cloud1}, {3300, 440, 320, 90, Texture::Cloud0},
                   {3800, 260, 240, 60, Texture::Cloud1}};
    for (const auto &cloud : kClouds) {
        const s32 yaw = cloud.yaw + (state.clock >> 5);
        if (ahead(yaw, cloud.up) > 2200)
            onSky(draw::look(cloud.look), 0x3E000000, yaw + cloud.wide / 2, yaw - cloud.wide / 2, cloud.up - cloud.high / 2, cloud.up + cloud.high / 2,
                  draw::Slot(draw::kSky + 1), 0x58, 0, draw::look(cloud.look).right);
    }
    // The sun: 48 degrees up, where the light comes from.
    constexpr s32 kSunYaw = 2048 + 234, kSunUp = 546;
    if (ahead(kSunYaw, kSunUp) > 2400)
        onSky(draw::look(Texture::Glow), 0x3E000000, kSunYaw + 190, kSunYaw - 190, kSunUp - 130, kSunUp + 130, draw::Slot(draw::kSky + 1), 0xFF, 0, 63);
}

// ── What stands in the square ───────────────────────────────────────────────

void trees() {
    static constexpr s8 kTrees[][2] = {{-92, -28}, {-92, 2}, {-90, 30}, {18, -37}, {29, 35}, {82, 34}, {91, 8}, {58, 38}, {-40, 34}, {-62, -35}}; // 4 a metre
    const Look &look = draw::look(Texture::Tree);
    for (const auto &tree : kTrees) {
        const Vector foot = {tree[0] * 64, -28, tree[1] * 64};
        Vector       seen;
        if (!draw::visible({foot.x, foot.y - 660, foot.z}, 800, seen))
            continue;
        const Vector low = draw::fromCamera(foot), high = draw::fromCamera({foot.x, foot.y - 1330, foot.z});
        constexpr s32 kHalf = 450, kColor = 0x88;
        const s32     v = look.bottom, u = look.right;
        // It leans in the wind, a little.
        const s32          wind = sine(state.clock * 9 + tree[0] * 90) >> 8;
        const draw::Corner corners[4] = {{high.x - kHalf + wind, high.y, high.z, 0, 0, kColor, kColor, kColor},
                                         {high.x + kHalf + wind, high.y, high.z, u, 0, kColor, kColor, kColor},
                                         {low.x - kHalf, low.y, low.z, 0, v, kColor - 24, kColor - 24, kColor - 16},
                                         {low.x + kHalf, low.y, low.z, u, v, kColor - 24, kColor - 24, kColor - 16}};
        draw::surface(corners, 0x3C000000, &look, draw::mains());
        if (state.detail == 0)
            continue;
        // Shade under it
        const Vector ground = {foot.x + 500, -30, foot.z + 180};
        const auto   spot   = [&](s32 x, s32 z, s32 a, s32 b) {
            const Vector at = draw::fromCamera({ground.x + x, ground.y, ground.z + z});
            return draw::Corner{at.x, at.y, at.z, a, b, 0x48, 0x48, 0x40};
        };
        const draw::Corner shade[4] = {spot(-560, 420, 0, 0), spot(560, 420, 63, 0), spot(-560, -420, 0, 63), spot(560, -420, 63, 63)};
        draw::surface(shade, 0x3E000000, &state.shadowLook, draw::only(draw::kShadows));
    }
}

/// The big screen shows the ride as it happens: the picture itself, made smaller by the GPU, a
/// quarter of it in each field. Nothing has to be read or unpacked for that.
void broadcast() {
    const u32 part = static_cast<u32>(state.clock) & 3, right = part & 1, low = part >> 1;
    // The last one added goes first.
    u32 *p = draw::add(4, draw::kFirst);
    p[0]   = 0xE1000200; // back to the picture
    p[1]   = 0xE3000000;
    p[2]   = 0xE4000000 | 479 << 10 | 639;
    p[3]   = 0xE5000000;
    // The middle 512 by 384 points, as four textures of 15 bits
    const u32 u = 0, v = low == 0 ? 64 : 0, x = right * 64, y = low * 48;
    p     = draw::add(9, draw::kFirst);
    p[0]  = 0x2D808080;
    p[1]  = y << 16 | x;
    p[2]  = v << 8 | u;
    p[3]  = y << 16 | (x + 64);
    p[4]  = (right * 4 + 1) << 16 | low << 20 | 2 << 23 | v << 8 | 255;
    p[5]  = (y + 48) << 16 | x;
    p[6]  = (v + 191) << 8 | u;
    p[7]  = (y + 48) << 16 | (x + 64);
    p[8]  = (v + 191) << 8 | 255;
    p     = draw::add(4, draw::kFirst);
    p[0]  = 0xE1000400; // all lines, though half of them are on the television
    p[1]  = 0xE3000000 | kLiveX;
    p[2]  = 0xE4000000 | 95 << 10 | (kLiveX + 127);
    p[3]  = 0xE5000000 | kLiveX;
}

void bigScreen() {
    Vector seen;
    if (!draw::visible({3200, -1080, 819}, 1150, seen))
        return;
    broadcast();
    for (s32 side = -1; side <= 1; side += 2) {
        // Which side is the camera on?
        if ((state.eye.z / 16 - 819) * side < 0)
            continue;
        const auto spot = [&](s32 x, s32 y, s32 u, s32 v) {
            const Vector at = draw::fromCamera({x, y, 819 + side * 24});
            return draw::Corner{at.x, at.y, at.z, side < 0 ? u : 127 - u, v, 0x90, 0x90, 0x90};
        };
        const draw::Corner corners[4] = {spot(2304, -1754, 0, 0), spot(4096, -1754, 127, 0), spot(2304, -410, 0, 95), spot(4096, -410, 127, 95)};
        draw::surface(corners, 0x3C000000, &state.screenLook, draw::mains());
    }
}

void fountain() {
    Vector seen;
    if (!draw::visible({2944, -300, -1536}, 700, seen) || seen.z > 9000 || seen.z < 800)
        return;
    draw::beginParts(0, 0);
    gte::translation(draw::fromCamera({2944, 0, -1536}));
    const u32 size = static_cast<u32>(limit(14 * draw::camera().lens / most(seen.z, 1), 1, 12));
    for (s32 i = 0; i < 18; i += 3) {
        // Each drop goes up and comes down again, all at different times.
        const auto drop = [](s32 i) {
            const s32 time = (state.clock * 70 + i * 2503) & 4095, way = i * 910;
            const s32 out  = times(330, time), up = 440 + times(times(time, kOne - time), 1450) - times(300, time);
            return Point{static_cast<s16>(times(out, cosine(way))), static_cast<s16>(-up), static_cast<s16>(times(out, sine(way))), 0};
        };
        const Point drops[3] = {drop(i), drop(i + 1), drop(i + 2)};
        u32         where[3];
        draw::project(drops, where);
        for (const u32 at : where) {
            u32 *const p = draw::add(3, draw::mains(), seen.z * 4);
            p[0]         = 0x62D8C8B0;
            p[1]         = at;
            p[2]         = size * 2 << 16 | size;
        }
    }
}

void birds() {
    for (u32 i = 0; i < 3; ++i) {
        const Bird &bird = state.birds[i];
        const s32   turn = bird.phase + state.clock * 5;
        const Vector at  = {bird.x + times(bird.radius, cosine(turn)), -bird.height, bird.z + times(bird.radius, sine(turn))};
        const s32   flap = times(sine(state.clock * 110 + bird.phase), 90) + 30;
        const Vector ahead = {-sine(turn) >> 5, 0, cosine(turn) >> 5}, side = {cosine(turn) >> 4, 0, sine(turn) >> 4};
        const Vector points[4] = {at + ahead, at - ahead, {at.x + side.x, at.y - flap, at.z + side.z}, {at.x - side.x, at.y - flap, at.z - side.z}};
        s32  x[4], y[4], z = 0;
        bool shown = true;
        for (u32 j = 0; j < 4 && shown; ++j)
            shown = draw::project(points[j], x[j], y[j], z);
        if (!shown)
            continue;
        for (u32 wing = 2; wing < 4; ++wing) {
            u32 *const p = draw::add(4, draw::mains(), z * 4);
            p[0]         = wing == 2 ? 0x20F8F8F8 : 0x20D8D0C8;
            for (u32 j = 0; j < 3; ++j) {
                const u32 which = j == 2 ? wing : j;
                p[1 + j]        = static_cast<u32>(y[which]) << 16 | (static_cast<u32>(x[which]) & 0xFFFF);
            }
        }
        if (i == 0)
            state.gullPan = limit((x[0] - 320) * 12, -kOne, kOne);
    }
}

// ── The rider ───────────────────────────────────────────────────────────────

void shadow() {
    const s32   c = cosine(state.at.heading), s = sine(state.at.heading);
    const draw::Order order = draw::only(draw::kShadows);
    // From the wheels to where the shadow of the hat falls: 1.15 metres of shade for one of height.
    const auto quad = [&](s32 back, s32 front, s32 half, s32 fall, s32 strength) {
        const auto spot = [&](s32 along, s32 side, bool top, s32 u, s32 v) {
            const s32    x  = (state.at.x >> 4) + times(along, c) - times(side, s) + (top ? fall * 84 / 100 : 0);
            const s32    z  = (state.at.z >> 4) + times(along, s) + times(side, c) + (top ? fall * 32 / 100 : 0);
            const Vector at = draw::fromCamera({x, -2, z});
            return draw::Corner{at.x, at.y, at.z, u, v, strength, strength, strength};
        };
        const draw::Corner corners[4] = {spot(back, half, true, 0, 0), spot(front, half, true, 63, 0), spot(back, -half, false, 0, 63), spot(front, -half, false, 63, 63)};
        draw::surface(corners, 0x3E000000, &state.shadowLook, order);
    };
    quad(-250, 250, 90, 0, 0x68);
    if (state.detail != 0)
        quad(-210, 190, 110, 490, 0x60);
}

void rider(const draw::Camera &camera) {
    // How the rider lies in the city, and towards the camera.
    const s32    c = cosine(state.at.heading), s = sine(state.at.heading), cl = cosine(-state.lean), sl = sine(-state.lean);
    const Matrix inCity = {{static_cast<s16>(c), static_cast<s16>(-times(s, sl)), static_cast<s16>(-times(s, cl)), 0, static_cast<s16>(cl), static_cast<s16>(-sl),
                            static_cast<s16>(s), static_cast<s16>(times(c, sl)), static_cast<s16>(times(c, cl))}};
    gte::rotation(camera.turn);
    const Vector way  = {(state.at.x - camera.eye.x) >> 2, -camera.eye.y >> 2, (state.at.z - camera.eye.z) >> 2};
    const Vector seat = gte::rotate(way.x, way.y, way.z); // 1024 a metre
    const Matrix seen = gte::product(inCity);
    const Vector middle = gte::rotate(way.x, way.y - 1000, way.z);
    if (middle.z < -1500)
        return;

    // A table of its own, finer than the city's, which then goes into the city's at its place.
    state.which ^= 1;
    u32 *const table = state.tables[state.which];
    hw::startDMA(6, hw::address(table + kSteps - 1), kSteps, 0x11000002);
    hw::waitDMA(6);
    hw::refresh(table, kSteps * 4);
    const draw::Order mains = draw::mains();
    const s32         place = limit((middle.z >> 2) >> 6, 0, static_cast<s32>(draw::kMains) - 1);
    table[0]                = mains.table[place];
    mains.table[place]      = hw::address(table + kSteps - 1);
    const draw::Order order = {table - ((middle.z - 1700) >> 4), 6};

    // The finer pelican when it is large on the screen, and there is time.
    const bool   near   = state.detail >= 2 && middle.z < 9 * camera.lens;
    const Model &model  = *state.rider[near ? 0 : 1];
    const Motion &motion = *state.motion;
    const u32 step = state.phase >> 16, next = step + 1 == motion.steps ? 0 : step + 1;
    const s32 part = static_cast<s32>(state.phase >> 4 & 4095);
    const Placement *const now = motion.step(step), *const then = motion.step(next), *const bent = motion.bent(), *const first = motion.step(0);
    const Matrix wheel = rolled(static_cast<s32>(state.phase * 3 / 320)), crank = rolled(static_cast<s32>(state.phase >> 8));

    gte::control<13>(1000);  // what is there without any light
    gte::control<14>(1080);
    gte::control<15>(1300);
    const u32 *const strengths = reinterpret_cast<const u32 *>(kLightColors.m);
    gte::control<16>(strengths[0]);
    gte::control<17>(strengths[1]);
    gte::control<18>(strengths[2]);
    gte::control<19>(strengths[3]);
    gte::control<20>(static_cast<u32>(s32{kLightColors.m[8]}));

    gte::rotation(kLights);
    const Matrix lit = gte::product(inCity); // the lights as the rider sees them
    // Light changes slowly: every other piece gets it anew, in turn, unless it is another pelican.
    const bool all = state.litOne != (near ? 1u : 2u);
    state.litOne   = near ? 1 : 2;
    u32 *colors    = state.riderColors;
    for (u32 i = 0; i < motion.pieces; ++i) {
        const bool      steered = i == kSteering || i == kWheelFront, turning = steered || i == kWheelRear || i == kCrank;
        const Placement placement = steered ? between(first[i], bent[i], state.steer) : turning ? first[i] : between(now[i], then[i], part);
        Matrix          local;
        for (u32 j = 0; j < 9; ++j)
            local.m[j] = placement.rotation[j];
        if (i == kWheelRear || i == kWheelFront || i == kCrank || (i == kJaw && state.beak != 0)) {
            gte::rotation(local);
            local = gte::product(i == kCrank ? crank : i == kJaw ? rolled(state.beak) : wheel);
        }
        gte::rotation(lit);
        const Matrix lights = gte::product(local);
        gte::rotation(seen);
        const Matrix turn = gte::product(local);
        const Vector at   = gte::rotate(placement.at[0], placement.at[1], placement.at[2]);
        const u32 *const l = reinterpret_cast<const u32 *>(lights.m);
        gte::control<8>(l[0]);
        gte::control<9>(l[1]);
        gte::control<10>(l[2]);
        gte::control<11>(l[3]);
        gte::control<12>(static_cast<u32>(s32{lights.m[8]}));
        const u8 *const which = state.riderParts[near ? 0 : 1] + motion.order()[i];
        const Vector    where = seat + Vector{at.x >> 3, at.y >> 3, at.z >> 3};
        for (u32 j = which[0]; j < which[1]; ++j) {
            const Part &shape = model.part(j);
            if (all || (i & 1) == (state.which & 1))
                draw::light(shape, colors);
            draw::piece(shape, turn, where, colors, order);
            colors += shape.shades;
        }
        hw::breathe();
    }
    hw::flush(table, kSteps * 4);
}

} // namespace

void start() {
    state     = {};
    state.aim = kFirstAim;
    // Textures first: they only pass through memory.
    const u32 looks = static_cast<u32>(Texture::Count) * 3;
    Look *const kept = hw::allocate<Look>(looks);
    const u32   mark = hw::allocated();
    u32         size = 0;
    if (const u8 *const file = static_cast<const u8 *>(disc::load("TEXTURES.BIN", &size))) {
        const u32 count = *reinterpret_cast<const u16 *>(file), palettes = reinterpret_cast<const u16 *>(file)[1];
        const Look *const from = reinterpret_cast<const Look *>(file + 4);
        for (u32 i = 0; i < least(count * 3, looks); ++i)
            kept[i] = from[i];
        hw::flush(file, size);
        const u8 *at = file + 4 + count * 3 * sizeof(Look);
        for (u32 i = 0; i < palettes; ++i, at += 512)
            video::upload(at, i % 2 * 256, 480 + i / 2, 256, 1);
        // Five pages: beside the picture two by two, the last below the big screen's picture
        for (u32 page = 0; page < 5; ++page, at += 65536)
            video::upload(at, page == 4 ? 896 : 640 + page % 2 * 128, page >= 2 ? 256 : 0, 128, 256);
    }
    hw::release(mark);
    draw::start(kept);
    state.city     = static_cast<const Model *>(disc::load("CITY.MDL"));
    state.rider[0] = static_cast<const Model *>(disc::load("PELICAN.MDL"));
    state.rider[1] = static_cast<const Model *>(disc::load("PELICAN2.MDL"));
    state.riderParts[0] = static_cast<const u8 *>(disc::load("PELICAN.IDX"));
    state.riderParts[1] = static_cast<const u8 *>(disc::load("PELICAN2.IDX"));
    state.motion   = static_cast<const Motion *>(disc::load("MOTION.BIN"));

    state.shadowLook = kept[static_cast<u32>(Texture::Glow) * 3];
    state.shadowLook.page = static_cast<u16>((state.shadowLook.page & ~0x60) | 0x40); // taken away instead of added
    state.screenLook = {0, 0xFFFF, 0, kLiveX / 64 | 2 << 7, 0, 127, 95};
    state.birds[0] = {0, 9 * 256, 11 * 256, -2 * 256, 0};
    state.birds[1] = {900, 13 * 256, 14 * 256, 6 * 256, 3 * 256};
    state.birds[2] = {2600, 7 * 256, 9 * 256, 10 * 256, 12 * 256};
    for (u32 *&table : state.tables)
        table = hw::allocate<u32>(kSteps);
    state.riderColors = hw::allocate<u32>(1536);
    state.way    = 6 * kOne;
    state.detail = 2;
    state.at  = street(state.way);
}

void budget(u32 cpu, u32 gpu) {
    // A field has 263 lines; the GPU may draw during 239 of them.
    if (cpu > 244 || gpu > 222) {
        if (state.detail != 0 && state.easy != 0) // give the last change two fields to show
            --state.detail;
        state.easy = state.easy == 0 ? 1 : 0;
    } else if (cpu < 200 && gpu < 180) {
        if (++state.easy > 100 && state.detail < 3) {
            ++state.detail;
            state.easy = 0;
        }
    } else {
        state.easy = 0;
    }
}
u32 detail() { return state.detail; }

Aim &aim() { return state.aim; }
void limitAim(Aim &aim) {
    aim.yaw &= 4095;
    aim.pitch    = limit(aim.pitch, -90, 900);
    aim.distance = limit(aim.distance, kNearest, kFarthest);
    aim.field    = limit(aim.field, kNarrowest, kWidest);
    aim.height   = limit(aim.height, kOne / 4, 3 * kOne);
    if (aim.view >= View::Count)
        aim.view = View::Follow;
}

void speak() { state.speaking = 40; }

void step(bool riding) {
    state.gull = false;
    if (riding) {
        ++state.clock;
        state.way = (state.way + kSpeed) % kLength;
        const Motion &motion = *state.motion;
        const u32     steps  = static_cast<u32>(motion.steps) << 16;
        state.phase += (static_cast<u32>(motion.steps) << 24) / (motion.period >> 8);
        if (state.phase >= steps)
            state.phase -= steps;
        state.tourYaw = (state.tourYaw + 5) & 4095;
        const s32 cry = state.clock % 1100;
        state.gull    = cry == 400;
        if (state.speaking > 0)
            --state.speaking;
        state.beak = state.speaking > 0 ? (sine(state.speaking * 4096 / 20) + kOne) >> 5 : 0;
    }
    const Place ahead = street(state.way + 2 * kOne);
    state.at          = street(state.way);
    // Into a bend one leans, and steers.
    const s32 bend = ((ahead.heading - state.at.heading + 2048) & 4095) - 2048;
    state.lean += (bend * 100 / 145 * 16 - state.lean * 16) / 200;
    state.steer = limit(bend * 9, 0, kOne);
    // To the right of the street's middle, as is proper.
    state.at.x += times(sine(state.at.heading), kOne * 9 / 10);
    state.at.z -= times(cosine(state.at.heading), kOne * 9 / 10);
    state.heading = state.at.heading;
}

void build() {
    draw::Camera camera = makeCamera();
    camera.slant        = static_cast<s32>(root(static_cast<u32>(camera.lens * camera.lens + 320 * 320)) * 16);
    state.eye           = camera.eye;
    draw::begin(camera);
    hw::mark(1);
    skyAndHaze();
    farAway();
    hw::mark(2);
    rider(camera);
    hw::mark(3);
    shadow();
    trees();
    hw::mark(4);
    bigScreen();
    fountain();
    birds();
    hw::mark(5);
    const u32 parts = state.city->parts;
    const s32 less = 3 - static_cast<s32>(state.detail);
    draw::beginParts(4 + 4 * less, 480 + 120 * less, less == 3 ? 6 : 0);
    for (u32 i = 0; i < parts; ++i) {
        const Part &part = state.city->part(i);
        draw::part(part, part.coarse != 0 ? &state.city->part(++i) : nullptr);
        hw::breathe();
    }
    hw::mark(6);
}

Sounds sounds() {
    const s32 x = (state.eye.x - 47104) >> 8, z = (state.eye.z + 24576) >> 8;
    const s32 far = static_cast<s32>(root(static_cast<u32>(x * x + z * z))); // 16 a metre
    return {limit(kOne - far * 14, 0, kOne), state.gull, state.gullPan};
}

} // namespace scene
