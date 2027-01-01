#include "game.hpp"

#include "engine/draw.hpp"

#include "hw/card.hpp"
#include "hw/pads.hpp"

using namespace tuning;

Progress progress;

namespace story {

namespace {

constexpr u32 kVersion = 0x4C493031; // "LI01"
constexpr s32 kShipZ   = -330 * kMetre;

enum Extra : u8 { kNothing, kShip, kGathering, kSmoke };
struct State {
    Extra extra;
    u32   ticks; ///< of the scene
    u32   lightning;
    bool  beaten; ///< what there is to say about the jaguar is said
} state;

struct Rest {
    s16 x, z, heading; ///< decimetres
};
/// Where she wakes: at the wreck, or beside a spring.
constexpr Rest kRests[] = {{40, -1940, 3960}, {-735, -1420, 3000}, {252, -285, 700}, {-588, 600, 2300}};

/// On the card. A trial that began in the middle (number 10 of main.cpp) leaves the player's own game alone.
void keep() {
    if (hw::setting(10) == 0)
        card::save(&progress, sizeof progress);
}

bool near(const places::Place &place, s32 metres) { return length(place.x * kMetre - girl.place.x, place.z * kMetre - girl.place.z) < metres * kMetre; }

/// A flag that is set now for the first time.
bool first(u32 flag) {
    if (progress.has(flag))
        return false;
    progress.set(flag);
    return true;
}

draw::Camera from(const Vector &at, const Vector &to) {
    const s32 far = length(to.x - at.x, to.z - at.z);
    return {at, heading(to - at), turn(0, ec_angle(to.y - at.y, far))};
}
/// Around a place, so far from it and so high above it.
draw::Camera around(const Vector &what, s32 angle, s32 far, s32 high) {
    const Vector out = ahead(angle, far);
    Vector       at  = {what.x + out.x, what.y - high, what.z + out.z};
    at.y             = least(at.y, least(world::height(at.x, at.z), 0) - kMetre / 2);
    world::show(what);
    return from(at, what);
}
Vector chest() { return {girl.place.x, girl.place.y - kMetre * 5 / 4, girl.place.z}; }

void quietGirl(u32 motion) {
    girl.act = Girl::Still;
    girl.body.play(motion, 8);
}

// ── The storm ───────────────────────────────────────────────────────────────

draw::Camera atSea(u32 step) {
    const s32 t = static_cast<s32>(step);
    draw::Camera camera = around({0, -9 * kMetre, kShipZ}, 2500 - t * 2, 38 * kMetre - t * 8, 2 * kMetre + times(ec_sine(t * 30), kMetre * 2));
    camera.at.y = -kMetre * 3 - times(ec_sine(t * 34), kMetre * 3 / 2);
    return camera;
}

draw::Camera onBeach(u32 step) { return around({girl.place.x, girl.place.y - kMetre / 3, girl.place.z}, 900 + static_cast<s32>(step), kMetre * 27 / 10, kMetre * 6 / 10); }
draw::Camera above(u32 step) {
    const s32 up = least(static_cast<s32>(step) * 60, kMetre * 5);
    return around({girl.place.x, girl.place.y - kMetre / 2, girl.place.z}, 1200 - static_cast<s32>(step) * 3, kMetre * 3 + up / 2, kMetre + up / 3);
}

// ── The fireflies ───────────────────────────────────────────────────────────

draw::Camera inGlade(u32 step) { return around(chest(), girl.heading + 350 + static_cast<s32>(step) * 4, kMetre * 4 - static_cast<s32>(step) * 14, kMetre / 2 + static_cast<s32>(step) * 6); }

void learn() {
    audio::duck(2200, 60);
    quietGirl(beatriz::kIdle);
    state.extra = kGathering;
    state.ticks = 0;
    talk::clear();
    talk::say("Fireflies... so many of them.", 90);
    talk::say("They are not afraid of me.", 80);
    game::scene(180, inGlade, false);
    girl.body.play(beatriz::kCast, 6, true);
    game::scene(9, inGlade, false);
    progress.set(Progress::kLight);
    girl.magic = kFireflies;
    magic::light(girl.place);
    audio::cue(phrases::kMagic);
    game::dim = -150;
    game::fade(0, 24, inGlade);
    girl.body.play(beatriz::kIdle, 10);
    talk::say("They leave me some of their light.", 90);
    talk::say("Circle: Light. It uses one firefly.\nThey gather in the dark.", 150);
    game::scene(70, inGlade, false);
    state.extra = kNothing;
    girl.act    = Girl::Free;
    game::follower.start(girl.place, girl.heading);
    hours::turn(hours::kNight, 500);
    audio::duck(4096, 90);
}

// ── The end ─────────────────────────────────────────────────────────────────

draw::Camera overIsland(u32 step) {
    const s32 t = static_cast<s32>(step);
    // From the south, where she came from, over the west to the north.
    const s32    to   = 2100 + least(t, 340) * 5;
    const Vector back = ahead(to, kMetre * 4);
    return {{girl.place.x - back.x, girl.place.y - kMetre * 3 - least(t, 500) * 150, girl.place.z - back.z}, to, 70 - least(t, 340) / 8};
}

draw::Camera overEnd(u32 step) { return overIsland(step + 330); }

void end() {
    talk::clear();
    quietGirl(beatriz::kIdle);
    girl.heading = 260;
    state.extra  = kSmoke;
    audio::cue(phrases::kEnding);
    talk::say("So much island. A mountain,\nand forests without end.", 130);
    talk::say("No ship. No sail.", 80);
    talk::say("But there, in the north...\nthat is smoke.", 130);
    game::scene(340, overIsland, false);
    progress.set(Progress::kEnded);
    keep();
    // The last picture stays behind the words until the player has read them.
    for (u32 step = 0;; ++step) {
        const draw::Camera camera = overEnd(least(step, 300u));
        game::step(true);
        game::dim = static_cast<s32>(least(step * 2, 90u));
        game::show(&camera, true);
        if (step > 60 && (player::pressed(pads::kStart | pads::kCross) || player::robot()))
            break;
    }
    game::fade(255, 40, overEnd);
    state.extra = kNothing;
    if (player::robot()) {
        game::reportStreaming();
        hw::finished(game::checksum(), gpu::shown(), gpu::late());
    }
}

/// She may not go through the night flowers: the line at which they stand, across the way.
void keepOut() {
    if (progress.has(Progress::kOpen))
        return;
    const s32 dx = girl.place.x + 16 * kMetre, dz = girl.place.z + 16 * kMetre;
    if (length(dx, dz) > 13 * kMetre)
        return;
    // Along the way to the ravine, -0.775 to the east and 0.632 to the north.
    const s32 past = times(dx, -3173) + times(dz, 2590) + kMetre * 3 / 2;
    if (past > 0) {
        girl.place.x += times(past, 3173);
        girl.place.z -= times(past, 2590);
        girl.place.y = world::stand(girl.place);
    }
    if (length(dx, dz) < 7 * kMetre && first(Progress::kBarrier))
        talk::say(progress.has(Progress::kLight) ? "Thorns as thick as my arm. But the\nflowers turn towards the light..."
                                                 : "Thorns as thick as my arm.\nI cannot get through.", 140);
}

void place() {
    const Rest  &rest = kRests[progress.spring < sizeof(kRests) / sizeof(kRests[0]) ? progress.spring : 0];
    const Vector at   = {rest.x * kMetre / 10, 0, rest.z * kMetre / 10};
    jaguarFight::leave();
    game::arriveAt(at);
    girl.start(at, rest.heading);
    creatures::revive();
    magic::start();
    spots::start();
    talk::clear();
    game::follower.start(girl.place, girl.heading);
    state.beaten = progress.has(Progress::kJaguar);
    hours::turn(progress.has(Progress::kJaguar) ? hours::kDawn : progress.has(Progress::kLight) ? hours::kNight : progress.has(Progress::kGate) ? hours::kAfternoon : hours::kMorning, 0);
}

} // namespace

void newGame() {
    progress        = {};
    progress.version = kVersion;
    progress.leaves = kLeaves;
    state           = {};
    // The same from the beginning every time, however long the title was shown.
    game::steps = 0;
    ec_random_start(&game::dice, 1640);
    place();
    opening();
}

void resume() {
    state = {};
    card::take(&progress, sizeof progress);
    if (progress.version != kVersion || progress.leaves < kLeaves || progress.leaves > kLeaves + 3) {
        newGame();
        return;
    }
    progress.flags &= ~static_cast<u32>(Progress::kEnded);
    place();
    game::dim = 255;
    game::fade(0, 30);
}

void opening() {
    girl.act = Girl::Still;
    hours::turn(hours::kStorm, 0);
    state.extra = kShip;
    game::dim   = 255;
    talk::say("Forty days out of Lisbon.", 100);
    talk::say("Brazil could not be far,\nthe pilot said.", 110);
    talk::say("Then the wind turned.", 90);
    game::fade(0, 40, atSea);
    if (game::scene(330, atSea)) {
        audio::play(kCrackSound, {.priority = 9});
        pads::shake(255, 30);
        game::dim = -255;
        game::fade(255, 40, atSea);
    }
    state.extra = kNothing;
    talk::clear();
    hours::turn(hours::kMorning, 0);
    game::dim = 255;
    girl.body.play(beatriz::kLie, 0, true);
    girl.act = Girl::Still;
    game::fade(0, 70, onBeach);
    talk::say("Sand...", 60);
    talk::say("I am alive.", 80);
    if (game::scene(120, onBeach)) {
        girl.body.play(beatriz::kRise, 6, true);
        game::scene(80, above);
    }
    talk::clear();
    girl.act = Girl::Free;
    girl.body.play(beatriz::kIdle, 6);
    game::follower.start(girl.place, girl.heading);
    talk::say("Is anybody there?", 80);
    talk::say("Nobody. Only the sea.", 90);
    talk::say("Left stick: run.\nRight stick, L1, R1: look around.", 150);
}

void rest(u32 spring) {
    quietGirl(beatriz::kRest);
    audio::play(kDrinkSound, {.priority = 4});
    audio::cue(phrases::kRest);
    game::fade(200, 36);
    progress.spring = spring;
    progress.hour   = hours::now();
    girl.health     = progress.leaves;
    if (progress.has(Progress::kLight))
        girl.magic = kFireflies;
    creatures::clear();
    creatures::revive();
    keep();
    game::fade(0, 36);
    girl.act = Girl::Free;
    talk::say("The water is cool and sweet.", 80);
}

void fallen() {
    audio::cue(phrases::kFallen);
    // The way back to the jaguar is short, also for who has not rested at the spring of the glade.
    if (creatures::jaguar())
        progress.spring = 2;
    game::fade(255, 50);
    place();
    girl.act = Girl::Still;
    girl.body.play(beatriz::kLie, 0, true);
    game::fade(0, 40, onBeach);
    girl.body.play(beatriz::kRise, 6, true);
    game::scene(78, above);
    girl.act = Girl::Free;
    girl.body.play(beatriz::kIdle, 6);
    game::follower.start(girl.place, girl.heading);
}

void step() {
    ++state.ticks;
    if (state.lightning != 0)
        --state.lightning;
    if (state.extra == kShip && state.ticks % 97 == 60) {
        state.lightning = 7;
        audio::play(kThunderSound, {.pitch = 3500 + static_cast<s32>(ec_random_below(&game::dice, 1200)), .priority = 6});
    }
    switch (card::news()) {
        case card::News::Saved:  talk::say("The game is saved.", 60); break;
        case card::News::NoCard: talk::say("No memory card: the game is not saved.", 90); break;
        case card::News::Full:
        case card::News::Unformatted:
        case card::News::Failed: talk::say("The memory card cannot be written.\nThe game is not saved.", 100); break;
        default: break;
    }
    if (girl.act == Girl::Still || girl.act == Girl::Fallen)
        return;
    ++progress.steps;
    keepOut();
    if (near(places::kGate, 12) && first(Progress::kGate)) {
        hours::turn(hours::kAfternoon, 900);
        talk::say("It is cooler under the trees.", 90);
    }
    if (near(places::kTrunk, 9) && first(Progress::kTrunk))
        talk::say("A fallen trunk. It will carry me.", 90);
    if (near(places::kHollow, 17) && first(Progress::kHollow))
        talk::say("Bats! They shriek before they swoop.", 110);
    if (!progress.has(Progress::kLight)) {
        if (near(places::kGlade, 42) && hours::now() != hours::kDusk)
            hours::turn(hours::kDusk, 600);
        if (near(places::kGlade, 7) && girl.ready())
            learn();
    }
    if (near(places::kRavine, 8) && first(Progress::kRavine))
        talk::say("The night is darker down there.\nSomething breathes.", 110);
    if (!progress.has(Progress::kJaguar)) {
        const Creature *const beast = creatures::jaguar();
        // Nor does anybody get past it along the edge.
        if (!beast && girl.ready() && (near(places::kArena, 13) || (near(places::kArena, 24) && girl.place.z > places::kArena.at().z + 2 * kMetre)))
            ravine::meet();
        else if (jaguarFight::beaten() && beast->ticks > 46 && girl.act != Girl::Fallen)
            ravine::free();
    } else if (!state.beaten) {
        state.beaten = true;
        audio::cue(phrases::kFound);
        hours::turn(hours::kDawn, 900);
        talk::say("I hope we meet again, you and I.", 100);
        talk::say("I can hear water, up there.\nAnd from the top I shall see where I am.", 140);
    }
    if (progress.has(Progress::kJaguar) && !progress.has(Progress::kEnded) && near(places::kLookout, 6) && girl.ready())
        end();
    // Told once there is somebody to watch.
    if (progress.has(Progress::kStick) && !progress.has(Progress::kLockTold) && creatures::nearest(girl.place, girl.heading, 7 * kMetre) >= 0 && talk::silent()) {
        progress.set(Progress::kLockTold);
        talk::say("L2: hold to watch an enemy\nand circle it.", 120);
    }
}

u32 packsNeeded() { return state.extra == kShip ? 1u << kShipPack : 0; }

void drawScene() {
    ravine::draw();
    if (state.extra == kShip) {
        const s32 t = static_cast<s32>(state.ticks);
        const Vector ship = {0, 0, kShipZ};
        static constexpr u32 kParts[] = {kShipHull, kShipSails};
        for (const u32 part : kParts)
            if (const Model *const model = world::model(part))
                draw::model(*model, ship, 700 + times(ec_sine(t * 21), 60));
        for (u32 i = 0; i < 70; ++i) { // rain
            const u32 x = (i * 7919 + state.ticks * 9) % 340, y = (i * 104729 + state.ticks * (26 + i % 9)) % 260;
            u32 *const p = gpu::add(3, draw::kFront);
            p[0]         = 0x42000000 | 0x908070;
            p[1]         = (y - 14) << 16 | ((x + 4) & 0xFFFF);
            p[2]         = y << 16 | x;
        }
        if (state.lightning != 0)
            draw::fade(state.lightning * 22, true);
    } else if (state.extra == kGathering) {
        // They come from all sides, and circle nearer and nearer.
        const s32 t = static_cast<s32>(state.ticks), far = most(kMetre * 5 - t * 90, kMetre * 6 / 10);
        for (s32 i = 0; i < 22; ++i) {
            const s32    angle = i * 186 + t * (24 + i % 5 * 5);
            const Vector out   = ahead(angle, far + times(ec_sine(t * 40 + i * 500), kMetre / 3));
            const u32    beat  = static_cast<u32>(60 + (ec_sine(t * 90 + i * 700) + 4096) / 70);
            draw::glow({girl.place.x + out.x, girl.place.y - kMetre * 3 / 4 - i * kMetre / 16 + times(ec_sine(t * 31 + i * 300), kMetre / 4), girl.place.z + out.z}, kMetre / 5,
                       beat * 3 / 4 | beat << 8 | (beat / 4) << 16);
        }
    } else if (state.extra == kSmoke) {
        const s32 t = static_cast<s32>(state.ticks);
        for (s32 i = 0; i < 9; ++i) {
            const s32 up = (i * 8 * kMetre + t * 130) % (72 * kMetre);
            s32 x, y, depth;
            if (draw::project({-74 * kMetre + times(up, 1400), -12 * kMetre - up, 186 * kMetre}, x, y, depth)) {
                const s32 size = 3 + up / kMetre / 9;
                draw::box(x - size / 2, y - size / 2, size, size, 0x585858, true, draw::kMain + draw::kMains - 1);
            }
        }
    }
}

} // namespace story
