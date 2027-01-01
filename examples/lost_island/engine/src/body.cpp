#include "engine/body.hpp"

namespace {

constexpr u32 kNest = 256; ///< slots for the order of its own faces

/// For whoever is being drawn. All bodies share it.
constexpr u32 kMostPoints = 720, kMostShades = 1000;
u32 screen[kMostPoints], depths[kMostPoints], colors[kMostShades];

Body::Turn blended(const Body::Turn &a, const Body::Turn &b, s32 part) {
    return {static_cast<s16>(a.x + times(turn(a.x, b.x), part)), static_cast<s16>(a.y + times(turn(a.y, b.y), part)),
            static_cast<s16>(a.z + times(turn(a.z, b.z), part))};
}

/// The faces that show, into the small table: all with four corners, or all with three; and with a texture, or without.
template <bool kFour, bool kPainted, typename Face>
HW_HOT void faces(const Face *face, u32 count, u32 *table, s32 nearest, s32 shift, u32 look) {
    constexpr u32 kTrust = draw::kLens / 2, kWords = kFour ? (kPainted ? 12 : 8) : (kPainted ? 9 : 6);
    constexpr u32 kCode = (kFour ? 0x38000000 : 0x30000000) | (kPainted ? 0x04000000 : 0);
    const u32     clut = look << 16, page = look & 0xFFFF0000;
    u32          *at     = gpu::list->at;
    for (const Face *const end = face + count; face != end; ++face) {
        // Half of them look the other way: that first.
        const u32 a = face->corner[0], b = face->corner[1], c = face->corner[2];
        const u32 sa = screen[a], sb = screen[b], sc = screen[c];
        gte::set<12>(sa);
        gte::set<13>(sb);
        gte::set<14>(sc);
        gte::run<gte::kNCLIP>();
        const u32 za = depths[a], zb = depths[b], zc = depths[c];
        if (static_cast<s32>(gte::get<24>()) >= 0)
            continue;
        const u32 d = kFour ? face->corner[3] : c, zd = kFour ? depths[d] : zc;
        if (za <= kTrust || zb <= kTrust || zc <= kTrust || zd <= kTrust)
            continue;
        // What is painted on, such as eyes, comes before what it is on.
        const u32 first = face->shade[0];
        const s32 depth = ((static_cast<s32>(za + zb + zc + zd) - nearest) >> shift) - static_cast<s32>(first >> 13);
        u32      &own   = table[limit(depth, 0, static_cast<s32>(kNest) - 1)];
        u32      *p     = at + 1;
        *p++ = (colors[first & 0x1FFF] & 0xFFFFFF) | kCode;
        *p++ = sa;
        if constexpr (kPainted)
            *p++ = face->uv[0] | clut;
        *p++ = colors[face->shade[1]];
        *p++ = sb;
        if constexpr (kPainted)
            *p++ = face->uv[1] | page;
        *p++ = colors[face->shade[2]];
        *p++ = sc;
        if constexpr (kPainted)
            *p++ = face->uv[2];
        if constexpr (kFour) {
            *p++ = colors[face->shade[3]];
            *p++ = screen[d];
            if constexpr (kPainted)
                *p++ = face->uv[3];
        }
        at[0] = own | kWords << 24;
        own   = hw::address(at);
        at    = p;
    }
    gpu::list->at = at;
}

} // namespace

void Body::start(const Skin *skin) {
    *this = {};
    skin_ = skin;
    sample(now_);
    before_ = now_;
}

void Body::play(u32 motion, u32 ticks, bool again) {
    if (motion == motion_ && !again)
        return;
    before_   = now_;
    fade_     = ticks != 0 ? kOne : 0;
    fadeStep_ = ticks != 0 ? kOne / static_cast<s32>(ticks) : kOne;
    motion_   = motion;
    time_     = 0;
    ended_    = false;
}

const Motion &Body::motion(const u8 *&base) const {
    if (motion_ >= kBorrowed && bank_) {
        base = reinterpret_cast<const u8 *>(bank_);
        return bank_->list()[motion_ - kBorrowed];
    }
    base = reinterpret_cast<const u8 *>(skin_);
    return skin_->at<Motion>(skin_->motionAt)[motion_ < skin_->motions ? motion_ : 0];
}

void Body::sample(Pose &pose) const {
    const u8     *base   = nullptr;
    const Motion &motion = this->motion(base);
    const u32     size   = 4 + skin_->joints * 3u;
    const s16 *const first = reinterpret_cast<const s16 *>(base + motion.at), *key = first, *next = key;
    s32           time   = time_;
    for (u32 i = 0;; ++i) {
        next = i + 1 < motion.keys ? key + size : motion.loops ? first : key;
        if (time < key[0] << 12 || (i + 1 >= motion.keys))
            break;
        time -= key[0] << 12;
        key = next;
    }
    s32 part = key[0] > 0 ? least(time / key[0], kOne) : 0;
    // Slower at both ends: 3t^2 - 2t^3.
    if (!motion.loops)
        part = times(times(part, part), 3 * kOne - 2 * part);
    for (u32 i = 0; i < 3; ++i)
        pose.place[i] = static_cast<s16>(::between(key[1 + i], next[1 + i], part));
    const Turn *const from = reinterpret_cast<const Turn *>(key + 4), *const to = reinterpret_cast<const Turn *>(next + 4);
    for (u32 i = 0; i < skin_->joints; ++i)
        pose.turns[i] = blended(from[i], to[i], part);
}

void Body::advance(s32 ticks) {
    const u8     *base   = nullptr;
    const Motion &motion = this->motion(base);
    const s16    *key    = reinterpret_cast<const s16 *>(base + motion.at);
    s32           whole  = 0;
    for (u32 i = 0; i < motion.keys; ++i, key += 4 + skin_->joints * 3u)
        whole += key[0] << 12;
    time_ += ticks;
    if (time_ >= whole) {
        if (motion.loops && whole > 0) {
            time_ -= whole;
        } else {
            time_  = whole;
            ended_ = true;
        }
    }
    sample(now_);
    if (fade_ > 0) {
        fade_ = most(fade_ - times(fadeStep_, ticks), 0);
        for (u32 i = 0; i < 3; ++i)
            now_.place[i] = static_cast<s16>(::between(now_.place[i], before_.place[i], fade_));
        for (u32 i = 0; i < skin_->joints; ++i)
            now_.turns[i] = blended(now_.turns[i], before_.turns[i], fade_);
    }
}

void Body::draw(const Vector &place, s32 heading, s32 size, u32 color, s32 flash) {
    const Skin &skin = *skin_;
    place_           = place;
    const Joint *const joints = skin.at<Joint>(skin.jointAt);

    // The pieces' places and turns in the world, from the first one on.
    for (u32 i = 0; i < skin.joints; ++i) {
        const Joint &joint = joints[i];
        const Turn  &turn = now_.turns[i], &more = extra_[i];
        const Matrix local = turned(turn.x + more.x, turn.y + more.y, turn.z + more.z);
        if (i == 0) {
            gte::rotation(upright(heading, size));
            places_[0] = gte::rotate(now_.place[0], now_.place[1], now_.place[2]);
        } else {
            gte::rotation(worlds_[joint.parent]);
            places_[i] = places_[joint.parent] + gte::rotate(joint.pivot[0], joint.pivot[1], joint.pivot[2]);
        }
        worlds_[i] = gte::product(local);
    }

    const Vector middle = draw::seen({place.x, place.y + times(skin.middle * 4, size), place.z}); // 256 a metre
    const s32    radius = times(skin.radius, size) >> 2;
    if (!draw::visible(middle, radius) || middle.z > 62 * 256 || gpu::full(9u * skin.quads + 7u * skin.triangles + 13u * skin.paintedQuads + 10u * skin.paintedTriangles + 256))
        return;

    // Light: the sun, and a weaker one from behind the camera so that no side is without form.
    const light::Hour &hour = light::hour();
    const s32 c = ec_cosine(hour.sunHeight);
    const Vector sun = {times(ec_sine(hour.sunHeading), c), -ec_sine(hour.sunHeight), times(ec_cosine(hour.sunHeading), c)};
    const Matrix &view = draw::view();
    // A normal's product with the way to the light is negative of the direction in which it shines.
    const Matrix lights = {{static_cast<s16>(sun.x), static_cast<s16>(sun.y), static_cast<s16>(sun.z), static_cast<s16>(-view.m[6]),
                            static_cast<s16>(-view.m[7]), static_cast<s16>(-view.m[8]), 0, 0, 0}};
    const auto weak = [](u8 value) { return static_cast<u32>(value) * 8; };
    gte::control<16>(static_cast<u32>(hour.sun.r) * 32 | weak(hour.sun.r) << 16);
    gte::control<17>(static_cast<u32>(hour.sun.g) * 32 << 16);
    gte::control<18>(weak(hour.sun.g));
    gte::control<19>(static_cast<u32>(hour.sun.b) * 32 | weak(hour.sun.b) << 16);
    gte::control<20>(0);
    gte::control<13>(static_cast<u32>(hour.ambient.r) << 5);
    gte::control<14>(static_cast<u32>(hour.ambient.g) << 5);
    gte::control<15>(static_cast<u32>(hour.ambient.b) << 5);

    // 1024 a metre from here on.
    const Vector way = place - draw::camera().at;
    gte::rotation(view);
    Vector origin;
    if (most(distance(way.x), distance(way.z)) < 30 * kMetre)
        origin = gte::rotate(way.x >> 2, way.y >> 2, way.z >> 2);
    else
        origin = gte::rotate(way.x >> 4, way.y >> 4, way.z >> 4) << 2;

    const Point *points = skin.at<Point>(skin.pointAt);
    const Shade *shades = skin.at<Shade>(skin.shadeAt);
    u32          point = 0, shade = 0;
    for (u32 i = 0; i < skin.joints; ++i) {
        const Joint &joint = joints[i];
        if (joint.points == 0)
            continue;
        gte::rotation(lights);
        const Matrix lit = gte::product(worlds_[i]);
        const u32 *const w = reinterpret_cast<const u32 *>(lit.m);
        gte::control<8>(w[0]);
        gte::control<9>(w[1]);
        gte::control<10>(w[2]);
        gte::control<11>(0);
        gte::control<12>(0);
        for (u32 k = 0; k < joint.shades; ++k, ++shade) {
            gte::load<0>(&shades[shade].normal[0]);
            gte::load<1>(&shades[shade].normal[2]);
            gte::load<6>(&shades[shade].color);
            gte::run<gte::kNCCS>();
            gte::store<22>(&colors[shade]);
            if (shades[shade].color >> 24 != 0) [[unlikely]]
                colors[shade] = shades[shade].color & 0xFFFFFF;
        }
        gte::rotation(view);
        const Vector at = origin + gte::rotate(places_[i].x, places_[i].y, places_[i].z);
        gte::rotation(gte::product(worlds_[i]));
        gte::translation(at);
        draw::transform(points + point, joint.points, screen + point, depths + point);
        if ((hidden_ >> i & 1) != 0) // too near to be drawn
            for (u32 k = 0; k < joint.points; ++k)
                depths[point + k] = 0;
        point += joint.points;
    }
    if (buried_) {
        // Every point under the ground goes up to it, on the picture: to where the ground is at the same depth.
        const s32 sine = ec_sine(draw::camera().down), cosine = most(ec_cosine(draw::camera().down), 256), high = (ground_ - draw::camera().at.y) >> 2;
        for (u32 i = 0; i < point; ++i) {
            const s32 depth = static_cast<s32>(depths[i]);
            if (depth < 256)
                continue;
            const s32 down = ((high - times(depth, sine)) << 12) / cosine, line = limit(gpu::kHeight / 2 + down * draw::kLens / depth, -1000, 1000);
            if (static_cast<s16>(screen[i] >> 16) > line)
                screen[i] = (screen[i] & 0xFFFF) | static_cast<u32>(line) << 16;
        }
    }
    // Haze, or a flash.
    const u32 level = light::level(middle.z);
    if (level != 0 || flash != 0) {
        const light::Color &haze = hour.haze;
        const u32 cover = flash != 0 ? color : haze.word();
        gte::control<21>((cover & 255) << 4);
        gte::control<22>((cover >> 8 & 255) << 4);
        gte::control<23>((cover >> 16 & 255) << 4);
        gte::set<8>(static_cast<u32>(flash != 0 ? flash : static_cast<s32>(level) * 200));
        for (u32 i = 0; i < shade; ++i) {
            gte::load<6>(&colors[i]);
            gte::run<gte::kDPCS>();
            if (shades[i].color >> 24 == 0) [[likely]]
                gte::store<22>(&colors[i]);
        }
    }
    draw::work.other += skin.joints * 700u + shade * 40u;

    // Its own faces are in order among themselves, and all of it is in one slot of the picture's.
    const u32  slot  = static_cast<u32>(limit((middle.z * 4 >> draw::kNearer) - 2, 0, static_cast<s32>(draw::kMains) - 1));
    u32 *const table = gpu::nest(kNest, draw::kMain + slot);
    const s32  nearest = most((middle.z - radius) * 4, 0) * 4;
    s32        shift = 5;
    while ((radius * 32) >> shift >= static_cast<s32>(kNest))
        ++shift;
    const SkinFace *const face = skin.at<SkinFace>(skin.faceAt);
    draw::work.faces += skin.quads + skin.triangles;
    faces<true, false>(face, skin.quads, table, nearest, shift, 0);
    faces<false, false>(face + skin.quads, skin.triangles, table, nearest, shift, 0);
    if (look_ == 0)
        return;
    const PaintedFace *const painted = reinterpret_cast<const PaintedFace *>(face + skin.quads + skin.triangles);
    draw::work.faces += skin.paintedQuads + skin.paintedTriangles;
    faces<true, true>(painted, skin.paintedQuads, table, nearest, shift, look_);
    faces<false, true>(painted + skin.paintedQuads, skin.paintedTriangles, table, nearest, shift, look_);
}

Vector Body::reach(u32 joint, const Vector &point) const {
    gte::rotation(worlds_[joint]);
    const Vector at = places_[joint] + gte::rotate(point.x, point.y, point.z);
    return place_ + (at << 2);
}
