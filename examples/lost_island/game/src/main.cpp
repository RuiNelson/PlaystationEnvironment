// The game's beginning.
//
// Numbers for looking at something in particular, --set N=VALUE on a PC:
//   0   1: a free camera, which numbers 1 to 5 place: x, z and height in decimetres, heading and down in degrees
//   6   then the movement of somebody who stands number 7 decimetres before the camera and looks to number 8 degrees
//   12  who that is: 0 Maria Beatriz, 1 a crab, 2 a snake, 3 a bat, 4 the jaguar
//   13  the hour, from 1 for the storm on; at a place of number 10, other dice
//   9   1: no meters there. 2: meters in the game
//   10  begins at a place, with what she has by then: 1 the beach, 2 the dunes, 3 the hollow, 4 the glade, 5 the ravine, 6 the lookout
//   11  1: the game plays itself; and with number 12 it leaves out the scenes
//   15  1 and more: measures every place, in the hour with this number; 11 and more: how the disc keeps up
//   14  the leaves she has at such a place

#include "game.hpp"

#include "engine/draw.hpp"
#include "engine/image.hpp"

#include "hw/card.hpp"
#include "hw/disc.hpp"
#include "hw/pads.hpp"

namespace {

/// The free camera.
void look() {
    draw::Camera camera{};
    camera.at      = {hw::setting(1) * kMetre / 10, 0, hw::setting(2) * kMetre / 10};
    const u32 pack = hw::setting(12) != 0 ? kPropPacks + static_cast<u32>(hw::setting(12)) - 1 : 0, packs = hw::setting(12) != 0 ? 1u << pack : 0;
    world::settle(camera.at, packs);
    camera.at.y    = world::height(camera.at.x, camera.at.z) - hw::setting(3) * kMetre / 10;
    camera.heading = hw::setting(4) * 4096 / 360;
    camera.down    = hw::setting(5) * 4096 / 360;
    static Body body;
    body.start(static_cast<const Skin *>(pack != 0 ? packs::item(pack, 0) : disc::load(beatriz::kFile)));
    // The jaguar's coat, and its movements of the scenes. Number 14 is which colours it has.
    if (hw::setting(12) == 4) {
        world::settle(camera.at, packs | 1u << (kPropPacks + kScenePack));
        image::show(static_cast<const Image *>(packs::item(pack, 1)));
        body.look(image::look(static_cast<u32>(hw::setting(14))));
        body.borrow(static_cast<const MotionBank *>(packs::item(kPropPacks + kScenePack, 1)));
        body.hide(jaguar::kSmoke1, hw::setting(14) != 1);
        body.hide(jaguar::kSmoke2, hw::setting(14) != 1);
    }
    body.play(static_cast<u32>(hw::setting(6)), 0);
    hours::turn(hw::setting(13) != 0 ? static_cast<u32>(hw::setting(13)) - 1 : u32{hours::kMorning}, 0);
    for (u32 step = 1;; ++step) {
        hw::stepped(step);
        const pads::Pad pad = pads::read();
        camera.heading += pad.rightX / 4 + ((pad.held & pads::kR1) != 0 ? 24 : 0) - ((pad.held & pads::kL1) != 0 ? 24 : 0);
        camera.down += pad.rightY / 6;
        camera.at = camera.at + ahead(camera.heading, ((pad.held & pads::kUp) != 0 ? 1200 : 0) - ((pad.held & pads::kDown) != 0 ? 1200 : 0) - pad.leftY * 10);
        world::around(camera.at, hw::setting(12) == 4 ? packs | 1u << (kPropPacks + kScenePack) : packs);
        draw::begin(camera);
        world::draw();
        if (hw::setting(7) != 0) {
            Vector at = camera.at + ahead(camera.heading, hw::setting(7) * kMetre / 10);
            at.y      = world::height(at.x, at.z);
            body.advance();
            draw::shadow(at, kMetre * 3 / 10);
            // A shadow is not lit: it has the colours of its coat as they are.
            body.draw(at, hw::setting(8) * 4096 / 360, kOne, 0x909090, hw::setting(14) == 1 ? 3700 : 0);
        }
        if (hw::setting(9) == 0)
            text::meters();
        draw::finish();
    }
}

/// For trying a place without walking there.
void beginAt(s32 number) {
    struct Start {
        places::Place place;
        u32           flags;
        u32           hour;
    };
    constexpr u32 kFirst = Progress::kStick | Progress::kSnakeSeen | Progress::kGate | Progress::kLockTold;
    static constexpr Start kStarts[] = {
        {places::kWake, 0, hours::kMorning}, {{-34, -168}, Progress::kStick, hours::kMorning}, {{70, -78}, kFirst, hours::kAfternoon}, {{10, -62}, kFirst, hours::kAfternoon},
        {{-30, -6}, kFirst | Progress::kLight | Progress::kOpen | Progress::kBarrier, hours::kNight},
        {{-40, 74}, kFirst | Progress::kLight | Progress::kOpen | Progress::kBarrier | Progress::kRavine | Progress::kJaguar, hours::kDawn}};
    const Start &start = kStarts[limit(number, 1, 6) - 1];
    ec_random_start(&game::dice, 1640 + static_cast<u32>(hw::setting(13)));
    progress           = {};
    progress.version   = 1;
    progress.leaves    = tuning::kLeaves;
    progress.flags     = start.flags;
    game::arriveAt(start.place.at());
    girl.start(start.place.at(), 0);
    spots::start();
    hours::turn(start.hour, 0);
    game::follower.start(girl.place, 0);
    if (hw::setting(14) != 0)
        girl.health = hw::setting(14);
    game::dim = 0;
}

/// Goes on until the player leaves, or the first part is over.
void play() {
    while (!progress.has(Progress::kEnded)) {
        game::step();
        if (player::pressed(pads::kStart) && !menu::pause())
            break;
        game::show();
    }
    talk::clear();
}

/// The fallen trunk lies on both banks, and she can walk on it: its top is so high above its model's ground.
constexpr s32         kTrunkTop = single::kFallenTrunk1At.y - kMetre * 46 / 100;
constexpr world::Deck kDecks[]  = {{{(places::kTrunk.x * 10 - 75) * kMetre / 10, kTrunkTop, -87 * kMetre}, {(places::kTrunk.x * 10 + 35) * kMetre / 10, kTrunkTop, -87 * kMetre}, kMetre * 6 / 10}};

} // namespace

void program::run() {
    hw::start();
    draw::start();
    text::start();
    disc::start();
    const u32 mark = hw::allocated();
    if (const void *const settings = disc::load("SETTINGS.BIN"))
        hw::setSettings(static_cast<const s32 *>(settings));
    hw::release(mark);
    card::name("BELISL-00001ISLAND", "LOST ISLAND");
    stream::start();
    // The large place has the jaguar, or her head from near: never both. The others are for all that is ever near at the same time.
    static constexpr const char *kPackFiles[] = {"PROPS.BIN", "ANIMALS.BIN", "PORTRAIT.BIN"};
    static constexpr u8          kPackPlaces[] = {70, 4, 4, 4, 4, 4, 4, 4};
    packs::start(kPackFiles, 3, kPackPlaces, 8);
    disc::File regions{};
    disc::find("REGIONS.BIN", regions);
    world::start(static_cast<const Island *>(disc::load("ISLAND.BIN")), regions);
    world::decks(kDecks, 1);
    if (hw::setting(0) == 1)
        look();
    audio::start("SOUND.BIN");
    sparks::start();
    ec_random_start(&game::dice, 1640);
    girl.body.start(static_cast<const Skin *>(disc::load(beatriz::kFile)));
    creatures::start();
    magic::start();
    player::start();
    game::meters = hw::setting(9) == 2;
    progress.leaves = tuning::kLeaves;
    if (hw::setting(15) != 0)
        game::survey(static_cast<u32>(hw::setting(15)) - 1);
    if (hw::setting(10) != 0) {
        beginAt(hw::setting(10));
        play();
    }
    for (;;) {
        if (menu::title())
            story::resume();
        else
            story::newGame();
        play();
    }
}
