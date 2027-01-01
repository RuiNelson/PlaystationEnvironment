#include "game.hpp"

#include "engine/draw.hpp"
#include "engine/portrait.hpp"

#include "hw/pads.hpp"

/**
 * How she wakes. What is shown is in memory, and what comes next is on its way from the disc:
 *
 *  1. From straight above, only her and the sand. Meanwhile the disc brings the detailed model of her head, which has
 *     more polygons than a whole picture of the island.
 *  2. Her face, drawn and lit as everything else in the game: the eyes open, and she finds out where she is.
 *  3. She gets up. The place belongs to others again; the jaguar will have it.
 */
namespace awakening {

namespace {

constexpr u32 kFace = kPropPacks + kAnimalPacks, kWaking = 1u << (kPropPacks + kWakePack);

struct Play {
    bool                 on, skipped, alone;
    portrait::Shot       shot;
    portrait::Expression face;
} play_;

/// Between two numbers, softly, within some steps.
s32 glide(s32 step, s32 from, s32 to, s32 a, s32 b) {
    const s32 t = limit((step - from) * kOne / most(to - from, 1), 0, kOne);
    return a + times(b - a, times(times(t, t), 3 * kOne - 2 * t));
}

void shot(u32 count, draw::Camera (*camera)(s32), void (*act)(s32)) {
    for (u32 i = 0; i < count && !play_.skipped; ++i) {
        if (act)
            act(static_cast<s32>(i));
        game::step(true);
        const draw::Camera now = camera(static_cast<s32>(i));
        game::show(&now);
        play_.skipped = player::pressed(pads::kStart);
    }
}

// ── From above ──────────────────────────────────────────────────────────────

constexpr s32 kAbove = 170;

draw::Camera fromAbove(s32 step) {
    // Down to her, and a little around. The top of the picture is where the top of her head is.
    const s32    high = glide(step, 0, kAbove, kMetre * 58 / 10, kMetre * 29 / 10);
    const Vector look = girl.place + ahead(girl.heading + 2048, glide(step, 0, kAbove, 0, kMetre * 55 / 100));
    world::show(look);
    return {{look.x, world::height(look.x, look.z) - high, look.z}, girl.heading + 2048 + glide(step, 0, kAbove, 420, 0), 1023};
}
void sleeps(s32 step) {
    game::dim = glide(step, 0, 44, 255, 0);
    if (step == 60)
        talk::say("Sand...", 70);
}

// ── Her face ────────────────────────────────────────────────────────────────

constexpr s32 kFaceSteps = 330;

/// A lid that closes and opens again around a step.
s32 blink(s32 step, s32 at, s32 open) {
    const s32 off = distance(step - at);
    return off >= 5 ? open : most(open, kOne - off * 800);
}

void wakes(s32 step) {
    portrait::Expression &e = play_.face;
    // The light is too bright at first: twice her eyes close again.
    s32 lids = step < 52 ? kOne : step < 84 ? glide(step, 52, 78, kOne, 2300) : step < 104 ? glide(step, 84, 98, 2300, kOne) : step < 150 ? glide(step, 104, 140, kOne, 1100) : glide(step, 176, 190, 1100, -1300);
    if (step >= 205)
        lids = glide(step, 205, 250, -1300, 0);
    lids   = blink(step, 158, lids);
    lids   = blink(step, 262, lids);
    e.lids = lids;
    // First she frowns, then she understands, and in the end there is that smile.
    e.knit  = step < 176 ? glide(step, 46, 80, 0, kOne) : glide(step, 176, 215, kOne, 500);
    e.brows = step < 205 ? glide(step, 174, 190, 0, kOne) : glide(step, 205, 260, kOne, 200);
    e.smile = glide(step, 236, 285, 0, 3300);
    e.turn  = step < 150 ? glide(step, 40, 120, 2300, 1500) : step < 232 ? glide(step, 150, 200, 1500, -1700) : glide(step, 232, 275, -1700, 0);
    e.nod   = glide(step, 176, 260, 0, -700) + times(ec_sine(step * 26), 160);
    e.lookX = step < 166 ? glide(step, 120, 140, 0, 150) : step < 226 ? glide(step, 166, 174, 150, -190) : glide(step, 226, 236, -190, 0);
    e.lookY = step < 196 ? glide(step, 130, 150, -60, 30) : glide(step, 196, 206, 30, 0);
    // Nearer and nearer, and a little around her.
    play_.shot = {glide(step, 0, kFaceSteps, 3900, 3000), glide(step, 0, kFaceSteps, -70, 50), glide(step, 0, kFaceSteps, 40, -10), 0, glide(step, 0, kFaceSteps, 0, -40)};
    if (step == 190)
        talk::say("I am alive.", 90);
    if (step == 6 || step == 120)
        audio::play(kClothSound, {.volume = 900, .pitch = 2600});
}
/// Straight down, where there is neither sky nor sea to draw.
draw::Camera still(s32) { return fromAbove(kAbove); }

// ── Up ──────────────────────────────────────────────────────────────────────

draw::Camera beside(s32 step) {
    const Vector what = {girl.place.x, girl.place.y - glide(step, 10, 70, kMetre / 3, kMetre), girl.place.z}, out = ahead(girl.heading + 760 + step * 2, kMetre * 34 / 10);
    Vector       at   = {what.x + out.x, 0, what.z + out.z};
    at.y              = least(world::height(at.x, at.z), 0) - glide(step, 0, 80, kMetre * 7 / 10, kMetre * 14 / 10);
    world::show(what);
    return {at, heading(what - at), turn(0, ec_angle(what.y - at.y, length(what.x - at.x, what.z - at.z)))};
}
void getsUp(s32 step) {
    if (step == 0)
        girl.body.play(kSitUp, 0, true);
    if (step == 10 || step == 48)
        audio::play(kStepSandSound, {.pitch = 3000});
}

} // namespace

bool alone() { return play_.alone; }
u32  packsNear() { return play_.on ? kWaking | portrait::wants() : 0; }
u32  packsNeeded() { return play_.on ? kWaking : 0; }

void draw() {
    if (!play_.on)
        return;
    if (!play_.alone)
        portrait::ready(); // so the texture comes along meanwhile
    if (play_.alone)
        portrait::draw(play_.shot, play_.face, girl.heading + 2048);
}

void play() {
    play_    = {};
    play_.on = true;
    girl.act = Girl::Still;
    game::dim = 255;
    portrait::begin(kFace);
    world::settle(girl.place, creatures::packsNear() | creatures::packsNeeded() | kWaking);
    girl.body.borrow(static_cast<const MotionBank *>(packs::item(kPropPacks + kWakePack, 0)));
    girl.body.play(kOnBack, 0, true);
    shot(kAbove, fromAbove, sleeps);
    // The disc had nearly six seconds. Should it not be enough, the picture waits, and nothing else goes on meanwhile.
    while (!play_.skipped && !portrait::ready()) {
        world::around(girl.place, creatures::packsNear() | packsNear(), creatures::packsNeeded() | packsNeeded());
        const draw::Camera now = fromAbove(kAbove);
        game::show(&now);
    }
    play_.alone = true;
    talk::clear();
    shot(kFaceSteps, still, wakes);
    play_.alone = false;
    portrait::end();
    game::dim = 0;
    shot(74, beside, getsUp);
    girl.body.play(beatriz::kIdle, 0, true);
    girl.body.borrow(nullptr);
    play_         = {};
    player::input = {}; // the button that ended it is not for the game
}

} // namespace awakening
