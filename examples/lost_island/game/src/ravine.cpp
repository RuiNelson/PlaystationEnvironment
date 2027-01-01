#include "game.hpp"

#include "engine/draw.hpp"

#include "hw/pads.hpp"

using creatures::become;

/**
 * The two scenes in the ravine. Their movements come from the disc when she is near, and leave memory for
 * others afterwards. A scene is a row of shots, each with its camera and with what happens at each step; with
 * Start all of them are left out, and everything is as it would be after them.
 */
namespace ravine {

namespace {

struct Stage {
    bool             playing, skipped;
    bool             eyes, shown, name;
    jaguarFight::Look look;
    s32              sunk;
    s32              to;             ///< from the middle to where she came from
    Vector           middle, lair;   ///< lair: where it stands, or lies
    u32              ticks;          ///< of this shot
} stage;

Creature *beast() { return creatures::jaguar(); }

draw::Camera from(const Vector &at, const Vector &to) {
    const s32 far = length(to.x - at.x, to.z - at.z);
    return {at, heading(to - at), turn(0, ec_angle(to.y - at.y, far))};
}
/// From a place on the ground, so high above it, to something.
draw::Camera eye(const Vector &where, s32 high, const Vector &what) {
    world::show(what);
    return from({where.x, world::height(where.x, where.z) - high, where.z}, what);
}
Vector above(const Vector &at, s32 high) { return {at.x, at.y - high, at.z}; }
s32    cm(s32 centimetres) { return centimetres * kMetre / 100; }

/// So many steps through a camera; nothing at all once the player has had enough.
void shot(u32 count, draw::Camera (*camera)(s32), void (*act)(s32) = nullptr) {
    for (u32 i = 0; i < count && !stage.skipped; ++i) {
        stage.ticks = i;
        if (act)
            act(static_cast<s32>(i));
        game::step(true);
        const draw::Camera now = camera(static_cast<s32>(i));
        game::show(&now);
        stage.skipped = player::pressed(pads::kStart);
    }
}
void say(const char *text, u32 steps) {
    if (!stage.skipped)
        talk::say(text, steps);
}
void sound(audio::Sound which, s32 pitch = kOne, s32 volume = kOne) { audio::play(which, {.volume = volume, .pitch = pitch, .priority = 6}); }

void smoke(const Vector &at, s32 wide, u32 count, u32 color = 0x702850) {
    for (u32 i = 0; i < count; ++i) {
        const auto off = [&] { return static_cast<s32>(ec_random_below(&game::dice, static_cast<u32>(wide * 2))) - wide; };
        const s32  x = off(), z = off();
        sparks::burst({at.x + x, at.y - kMetre / 5, at.z + z}, 1, 80, {(i & 1) != 0 ? 0x40182Au : color, 28, 15, -16, false});
    }
}

/// Both of them get their movements of the scenes, once the disc has given them.
void borrow() {
    world::settle(girl.place, creatures::packsNear() | creatures::packsNeeded());
    girl.body.borrow(static_cast<const MotionBank *>(packs::item(kPropPacks + kScenePack, 0)));
    if (Creature *const c = beast())
        c->body.borrow(static_cast<const MotionBank *>(packs::item(kPropPacks + kScenePack, 1)));
}
void giveBack() {
    girl.body.play(beatriz::kIdle, 0, true);
    girl.body.borrow(nullptr);
    if (Creature *const c = beast()) {
        c->body.play(jaguar::kIdle, 0, true);
        c->body.borrow(nullptr);
    }
}

void begin() {
    stage         = {};
    stage.playing = true;
    stage.middle  = places::kArena.at();
    stage.middle.y = world::height(stage.middle.x, stage.middle.z);
    stage.to      = heading(girl.place - stage.middle);
    girl.act      = Girl::Still;
    girl.body.hide(beatriz::kStick, false);
    talk::clear();
}
void end() {
    giveBack();
    stage.playing = false;
    player::input = {}; // the button that ended the scene is not for the game
    girl.act      = Girl::Free;
    game::follower.start(girl.place, girl.heading);
}

// ── It comes ────────────────────────────────────────────────────────────────

/// Her way into the arena: she stops eight metres from its middle.
constexpr s32 kStops = 8 * kMetre, kWalks = 92;

void walkIn(s32 step) {
    if (step == 0)
        girl.body.play(beatriz::kWalk, 6);
    const Vector at = stage.middle + ahead(stage.to, kStops + (kWalks - step) * tuning::kWalk);
    girl.place      = {at.x, world::stand({at.x, girl.place.y, at.z}), at.z};
    girl.heading    = (stage.to + 2048) & 4095;
    if (step % 16 == 8)
        audio::play(kStepEarthSound, {.volume = 2400});
}
draw::Camera highAbove(s32 step) {
    return eye(stage.middle + ahead(stage.to + 1500, cm(900)), cm(620) - step * cm(3), above(girl.place, cm(60)));
}

void inTheDark(s32 step) {
    if (step == 0)
        girl.body.play(beatriz::kGuard, 8);
    if (step == 14) {
        stage.eyes = true;
        sound(kGrowlSound, 3300);
    }
}
draw::Camera overShoulder(s32 step) {
    return eye(girl.place + ahead(stage.to + 330, cm(230) - step), cm(165) - step / 3 * cm(1), above(stage.lair, cm(110)));
}

void outOfTheGround(s32 step) {
    Creature &c = *beast();
    if (step == 0) {
        become(c, c.state, jaguar::kEmerge, 0);
        stage.shown = true;
        stage.look  = jaguarFight::kShadow;
        sound(kSinkSound, 3000);
    }
    if (step <= 72) {
        stage.sunk = 72 - step; // the movement itself lifts it: this only says that the ground hides it
    }
    if (step == 30 || step == 52) {
        sound(kThudSound, 4300 - step * 12, 3000);
        game::quake = 5;
    }
    smoke(c.place, cm(step < 60 ? 130 : 80), step < 70 ? 3 : 1);
}
draw::Camera lowBeside(s32 step) {
    return eye(stage.lair + ahead(stage.to - 620 + step * 5, cm(400) - step), cm(55), above(stage.lair, cm(75)));
}

void startled(s32 step) {
    if (step == 0) {
        girl.body.play(beatriz::kStartle, 3, true);
        audio::play(kClothSound);
    }
}
draw::Camera herFace(s32 step) {
    return eye(girl.place + ahead(girl.heading + 260, cm(230) - step), cm(125), above(girl.place, cm(122)));
}

void snarls(s32 step) {
    Creature &c = *beast();
    if (step == 0) {
        become(c, c.state, jaguar::kSnarl, 5);
        sound(kSnarlSound, 3500);
    }
    if (step == 34)
        sound(kSnarlSound, 3900, 3000);
    smoke(c.place, cm(90), 1);
}
draw::Camera itsFace(s32 step) {
    const Vector head = stage.lair + ahead(stage.to, cm(135));
    return eye(head + ahead(stage.to + 330, cm(165) - step / 2 * cm(1)), cm(105), above(head, cm(112)));
}

void dares(s32 step) {
    if (step == 0) {
        girl.body.play(beatriz::kDare, 4, true);
        sound(kSwingSound, 3300);
    }
    if (step == 20)
        girl.body.play(beatriz::kReady, 4);
}
draw::Camera fromBelow(s32 step) {
    return eye(girl.place + ahead(girl.heading - 330, cm(240)), cm(60), above(girl.place, cm(110) + step / 3 * cm(1)));
}

void roars(s32 step) {
    Creature &c = *beast();
    if (step == 0)
        become(c, c.state, jaguar::kRoar, 4);
    if (step == 12) {
        sound(kRoarSound);
        audio::play(kDrumSound, {.pitch = 2400, .priority = 7});
        pads::shake(255, 24);
        game::quake = 34;
        stage.name  = true;
    }
    if (step > 12 && step < 40)
        smoke(c.place, cm(260), 2);
}
draw::Camera beforeIt(s32 step) {
    return eye(stage.lair + ahead(stage.to + 160, cm(330) + most(step - 12, 0) * cm(2)), cm(40), above(stage.lair, cm(120)));
}
draw::Camera seenAgain(s32 step) {
    return eye(girl.place + ahead(stage.to + 200, cm(260)), cm(200) - step * cm(1), above(stage.lair, cm(90)));
}

// ── It is free ──────────────────────────────────────────────────────────────

void breaksOut(s32 step) {
    Creature &c = *beast();
    // More and more of the light, and less and less of the shadow.
    stage.look = step < 78 && (step * step / 90 & 3) == 0 ? jaguarFight::kShadow : step < 84 ? jaguarFight::kBreaking : jaguarFight::kOwn;
    if (step == 0) {
        become(c, c.state, jaguar::kLie, 0);
        sound(kYelpSound, 2300, 3000);
    }
    if (step < 84) {
        smoke({c.place.x, c.place.y - step * cm(4), c.place.z}, cm(80), 2);
        if (step % 6 == 0)
            sparks::burst(above(c.place, cm(50)), 5, 200, {0x70E0F0, 24, 5, -10, true});
    }
    if (step == 84) {
        audio::cue(phrases::kMagic);
        sound(kFlashSound);
        game::dim = -140;
        sparks::burst(above(c.place, cm(60)), 26, 380, {0x80F0FF, 34, 6, -8, true});
    }
    if (game::dim < 0)
        game::dim = least(game::dim + 8, 0);
}
draw::Camera aroundIt(s32 step) {
    return eye(stage.lair + ahead(stage.to + 700 + step * 6, cm(420)), cm(150) + step * cm(1), above(stage.lair, cm(45)));
}
void lowers(s32 step) {
    if (step == 0)
        girl.body.play(beatriz::kLower, 6, true);
}
void wakes(s32 step) {
    if (step == 0) {
        become(*beast(), beast()->state, jaguar::kWake, 8);
        hours::turn(hours::kDawn, 420);
    }
    if (step == 24)
        sound(kGrowlSound, 5400, 1500);
}
draw::Camera nearIt(s32 step) {
    const Vector head = stage.lair + ahead(stage.to, cm(130));
    return eye(head + ahead(stage.to + 420, cm(190)), cm(60), above(head, cm(48) + step / 4 * cm(1)));
}
void reaches(s32 step) {
    if (step == 0) {
        become(*beast(), beast()->state, jaguar::kWatch, 8);
        girl.body.play(beatriz::kReach, 8, true);
        audio::cue(phrases::kFree);
    }
}
draw::Camera bothOfThem(s32 step) {
    const Vector between = {(girl.place.x + stage.lair.x) / 2, (girl.place.y + stage.lair.y) / 2, (girl.place.z + stage.lair.z) / 2};
    return eye(between + ahead(stage.to + 1024, cm(500) - step), cm(105), above(between, cm(75)));
}
void stands(s32 step) {
    if (step == 0)
        become(*beast(), beast()->state, jaguar::kStand, 6);
    if (step == 40)
        audio::play(kClothSound, {.pitch = 2600});
}
/// Away from her, with a glance behind.
void leaves(s32 step) {
    Creature &c = *beast();
    if (step == 0) {
        become(c, c.state, jaguar::kWalk, 8);
        girl.body.play(beatriz::kIdle, 12);
    }
    const s32 away = stage.to + 2048 + 300;
    c.heading      = (c.heading + limit(turn(c.heading, away), -60, 60)) & 4095;
    if (step < 118) {
        const Vector to = c.place + ahead(c.heading, tuning::perStep(105));
        c.place         = {to.x, world::height(to.x, to.z), to.z};
        if (step % 8 == 0)
            audio::play(kPawsSound, {.volume = 900, .pitch = 4600});
    } else if (step == 118) {
        become(c, c.state, jaguar::kLookBack, 8);
    } else if (step == 186) {
        become(c, c.state, jaguar::kWalk, 8);
    } else if (step > 186) {
        const Vector to = c.place + ahead(c.heading, tuning::perStep(105));
        c.place         = {to.x, world::height(to.x, to.z), to.z};
    }
    if (step > 200)
        game::dim = least((step - 200) * 9, 255);
}
draw::Camera behindHer(s32 step) {
    return eye(girl.place + ahead(stage.to - 330, cm(250) + step / 2 * cm(1)), cm(170), above(beast()->place, cm(80)));
}

} // namespace

bool playing() { return stage.playing; }

void meet() {
    begin();
    const bool again = progress.has(Progress::kSeen);
    stage.lair       = stage.middle + ahead(stage.to + 2048, 3 * kMetre);
    stage.lair.y     = world::height(stage.lair.x, stage.lair.z);
    jaguarFight::call(stage.lair, stage.to);
    if (again) { // she knows it: only the roar
        walkIn(kWalks);
        stage.shown = true;
        stage.look  = jaguarFight::kShadow;
        girl.body.play(beatriz::kGuard, 0, true);
        shot(48, beforeIt, roars);
    } else {
        borrow();
        audio::duck(2600, 40);
        say("The crickets have stopped.", 80);
        shot(kWalks, highAbove, walkIn);
        walkIn(kWalks);
        shot(64, overShoulder, inTheDark);
        stage.eyes = false;
        audio::cue(phrases::kDanger);
        shot(94, lowBeside, outOfTheGround);
        shot(34, herFace, startled);
        say("A jaguar... made of shadow.", 74);
        shot(66, itsFace, snarls);
        shot(40, fromBelow, dares);
        shot(64, beforeIt, roars);
        shot(20, seenAgain);
        audio::duck(4096, 10);
    }
    progress.set(Progress::kSeen);
    talk::clear();
    game::quake  = 0;
    girl.heading = (stage.to + 2048) & 4095;
    end();
    jaguarFight::begin();
}

void free() {
    begin();
    Creature &c = *beast();
    // Behind the white it comes to lie in the middle, and she stands before it.
    game::fade(-255, 8);
    stage.lair = stage.middle;
    c.place    = stage.lair;
    c.heading  = stage.to;
    c.height   = 0;
    borrow();
    become(c, c.state, jaguar::kLie, 0);
    const Vector at = stage.middle + ahead(stage.to, cm(330));
    girl.place      = {at.x, world::height(at.x, at.z), at.z};
    girl.heading    = (stage.to + 2048) & 4095;
    girl.safe       = 0;
    girl.body.play(beatriz::kReady, 0, true);
    stage.shown = true;
    shot(128, aroundIt, breaksOut);
    game::dim  = 0;
    stage.look = jaguarFight::kOwn;
    say("It was only an animal.\nAnd something held it.", 100);
    shot(48, herFace, lowers);
    shot(66, nearIt, wakes);
    shot(96, bothOfThem, reaches);
    shot(66, bothOfThem, stands);
    say("Go. You are free.", 80);
    shot(230, behindHer, leaves);
    talk::clear();
    game::dim = 255;
    progress.set(Progress::kJaguar);
    end();
    jaguarFight::leave();
    game::fade(0, 24);
}

void draw() {
    if (!stage.playing)
        return;
    Creature *const c = beast();
    if (c && stage.shown)
        jaguarFight::show(*c, stage.look, stage.sunk);
    if (stage.eyes) {
        // Two eyes; they close once.
        const s32 t = static_cast<s32>(stage.ticks), open = t > 40 && t < 45 ? 0 : least((t - 14) * 12, 110);
        for (s32 side = -1; side <= 1 && open > 0; side += 2) {
            const Vector at = above(stage.lair + ahead(stage.to, cm(100)) + ahead(stage.to + 1024, side * cm(17)), cm(118));
            draw::glow(at, cm(34), static_cast<u32>(open) | static_cast<u32>(open * 3 / 4) << 8);
            draw::glow(at, cm(11), 0x60C0F0);
        }
    }
    if (stage.name)
        text::large(gpu::kWidth / 2, 176, "SHADOW JAGUAR", 2, 0xE080B0);
}

} // namespace ravine
