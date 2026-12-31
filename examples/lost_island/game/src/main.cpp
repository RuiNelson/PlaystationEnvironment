// The game. So far: Maria Beatriz walks about on the island.
//
// Numbers for looking at something in particular, --set N=VALUE on a PC:
//   0  1: a free camera, which numbers 1 to 5 place: x, z and height in decimetres, heading and down in degrees
//   6  then the movement of Maria Beatriz, who stands number 7 decimetres before the camera and looks to number 8 degrees
//   9  1: no meters. 2: with meters from the start, when she walks

#include "bodies.hpp"
#include "places.hpp"

#include "engine/body.hpp"
#include "engine/follower.hpp"
#include "engine/text.hpp"
#include "engine/world.hpp"

#include "hw/disc.hpp"
#include "hw/pads.hpp"

namespace {

Body     body;
Follower follower;
bool     meters;

constexpr light::Hour kMorning = {{128, 128, 128}, {196, 214, 206}, {128, 190, 220}, {52, 116, 190}, {80, 76, 78}, {98, 90, 74}, 2600, 600, 0};

constexpr s32 kWalk = kMetre * 14 / 300, kRun = kMetre * 42 / 300; ///< a step
constexpr s32 kSteep = 3700; ///< no way up from here on; 4096 is 45 degrees

/// The free camera.
void look() {
    draw::Camera camera{};
    camera.at      = {hw::setting(1) * kMetre / 10, 0, hw::setting(2) * kMetre / 10};
    camera.at.y    = world::height(camera.at.x, camera.at.z) - hw::setting(3) * kMetre / 10;
    camera.heading = hw::setting(4) * 4096 / 360;
    camera.down    = hw::setting(5) * 4096 / 360;
    body.play(static_cast<u32>(hw::setting(6)), 0);
    for (;;) {
        const pads::Pad pad = pads::read();
        camera.heading += pad.rightX / 4 + ((pad.held & pads::kR1) != 0 ? 24 : 0) - ((pad.held & pads::kL1) != 0 ? 24 : 0);
        camera.down += pad.rightY / 6;
        camera.at = camera.at + ahead(camera.heading, ((pad.held & pads::kUp) != 0 ? 1200 : 0) - ((pad.held & pads::kDown) != 0 ? 1200 : 0) - pad.leftY * 10);
        draw::begin(camera);
        world::draw();
        if (hw::setting(7) != 0) {
            Vector at = camera.at + ahead(camera.heading, hw::setting(7) * kMetre / 10);
            at.y      = world::height(at.x, at.z);
            body.advance();
            draw::shadow(at, kMetre * 3 / 10);
            body.draw(at, hw::setting(8) * 4096 / 360);
        }
        if (hw::setting(9) == 0)
            text::meters();
        draw::finish();
    }
}

/// Goes a step, along what is too steep or solid and not through it.
void go(Vector &place, const Vector &step) {
    const auto may = [&](const Vector &to) {
        const world::Floor floor = world::floor(to.x, to.z);
        const s32          up = -(times(floor.dx, step.x) + times(floor.dz, step.z)), far = length(step.x, step.z);
        return floor.y < kMetre * 3 / 4 && (up <= 0 || (up << 12) / most(far, 1) < kSteep) && distance(floor.y - place.y) < kMetre / 2;
    };
    const Vector ways[] = {step, {step.x, 0, 0}, {0, 0, step.z}};
    for (const Vector &way : ways) {
        const Vector to = place + way;
        if (!may(to))
            continue;
        place.x = to.x;
        place.z = to.z;
        break;
    }
    world::push(place, kMetre / 4);
    place.y = world::height(place.x, place.z);
}

void walk() {
    Vector place   = places::kWake.at();
    s32    heading = 4000;
    place.y        = world::height(place.x, place.z);
    follower.start(place, heading);
    meters = hw::setting(9) == 2;
    for (;;) {
        const pads::Pad pad = pads::read();
        s32 x = pad.leftX, z = -pad.leftY;
        if ((pad.held & (pads::kLeft | pads::kRight | pads::kUp | pads::kDown)) != 0) {
            x = ((pad.held & pads::kRight) != 0 ? 127 : 0) - ((pad.held & pads::kLeft) != 0 ? 127 : 0);
            z = ((pad.held & pads::kUp) != 0 ? 127 : 0) - ((pad.held & pads::kDown) != 0 ? 127 : 0);
        }
        const s32 force = least(length(x, z), 127);
        if (force != 0) {
            heading += limit(turn(heading, ec_angle(x, z) + follower.heading()), -300, 300);
            const bool slow = force < 80 || (pad.held & pads::kCross) != 0;
            body.play(slow ? beatriz::kWalk : beatriz::kRun);
            go(place, ahead(heading, slow ? kWalk : kRun));
        } else {
            body.play(beatriz::kIdle, 8);
        }
        heading &= 4095;
        body.advance();
        Follower::Wish wish{};
        wish.around = pad.rightX / 3 + ((pad.held & pads::kR1) != 0 ? 40 : 0) - ((pad.held & pads::kL1) != 0 ? 40 : 0);
        wish.down   = pad.rightY / 6;
        wish.behind = (pad.held & pads::kL2) != 0;
        wish.moving = x * 32;
        follower.follow(place, heading, wish);
        if ((pad.pressed & pads::kSelect) != 0)
            meters = !meters;

        draw::begin(follower.camera());
        world::draw();
        draw::shadow({place.x, place.y - 100, place.z}, kMetre * 3 / 10);
        body.draw(place, heading);
        if (meters)
            text::meters();
        draw::finish();
    }
}

} // namespace

void program::run() {
    hw::start();
    draw::start();
    text::start();
    disc::start();
    world::start(static_cast<const Island *>(disc::load("ISLAND.BIN")));
    body.start(static_cast<const Skin *>(disc::load(beatriz::kFile)));
    light::set(kMorning, true);
    if (hw::setting(0) == 1)
        look();
    walk();
}
