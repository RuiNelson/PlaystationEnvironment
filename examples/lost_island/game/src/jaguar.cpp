#include "game.hpp"

#include "engine/draw.hpp"

#include "hw/pads.hpp"

using namespace tuning;
using creatures::become;

/**
 * The shadow jaguar. The stick goes through it unless Light has made it solid. The fight has three parts:
 *
 *  1. It circles, pounces, and strikes with a paw when she comes near. Now and then it charges.
 *  2. It pounces twice, strikes with both paws, charges more often, and roars: the wave has to be rolled
 *     through, and takes the light from it.
 *  3. It sinks into the ground, and comes out of it somewhere behind her.
 *
 * Whatever it does can be seen coming, and after each attack it stands for a moment. Who lures it into a
 * boulder while it charges needs no Light: the blow makes it solid.
 */
namespace jaguarFight {

namespace {

enum State : u8 { kWaits, kStalks, kCrouches, kLeaps, kLands, kSwipes, kScrapes, kCharges, kCrashes, kIsDizzy, kRoars, kFlinches, kStaggers, kSinks, kGone, kRises, kBeaten };

struct Fight {
    u32    phase;
    u32    pause;      ///< steps until the next attack
    u32    again;      ///< leaps or strokes that follow this one
    u32    roared, sunk; ///< steps since it last did that
    s32    wave;       ///< how far it has come, or -1
    Vector center;     ///< of the wave
    bool   waved;      ///< it has hit her already
    s32    depth;      ///< in the ground
    bool   fruit;      ///< she has been told about it
    u32    breaking;   ///< steps in which the light breaks out of it
} fight;

s32  away(const Creature &c) { return length(girl.place.x - c.place.x, girl.place.z - c.place.z); }
s32  toGirl(const Creature &c) { return heading(girl.place - c.place); }
void face(Creature &c, s32 to, s32 most) { c.heading = (c.heading + limit(turn(c.heading, to), -most, most)) & 4095; }
u32  any(u32 below) { return ec_random_below(&game::dice, below); }
s32  fromMiddle(const Vector &at) { return length(at.x - places::kArena.at().x, at.z - places::kArena.at().z); }
/// Whether she is before it, so near and within an angle to either side.
bool reaches(const Creature &c, s32 reach, s32 angle) { return away(c) < reach && distance(turn(c.heading, toGirl(c))) < angle; }

void say(audio::Sound sound, const Creature &c, s32 pitch = kOne, s32 volume = kOne) { audio::playAt(sound, c.place, 60 * kMetre, {.volume = volume, .pitch = pitch, .priority = 5}); }

void dust(const Vector &at, u32 count) { sparks::burst({at.x, at.y - kMetre / 5, at.z}, count, 260, {0x6890A8, 16, 12, 8, false}); }
void smoke(const Vector &at, u32 count, s32 wide) {
    for (u32 i = 0; i < count; ++i)
        sparks::burst({at.x + static_cast<s32>(any(static_cast<u32>(wide * 2))) - wide, at.y - static_cast<s32>(any(kMetre)), at.z + static_cast<s32>(any(static_cast<u32>(wide * 2))) - wide}, 1, 70,
                      {(i & 1) != 0 ? 0x40182Au : 0x702850u, 26, 14, -14, false});
}

void stalk(Creature &c) {
    become(c, kStalks, jaguar::kStalk, 6);
    fight.pause = kPause[fight.phase] + any(20);
}
void rest(Creature &c) {
    become(c, kLands, jaguar::kIdle, 6);
    fight.pause = kOpen[fight.phase];
}
void crouch(Creature &c) {
    become(c, kCrouches, jaguar::kCrouch);
    say(kGrowlSound, c, 5000);
}
void roar(Creature &c) {
    become(c, kRoars, jaguar::kRoar, 5);
    fight.roared = 0;
}

void sink(Creature &c) {
    become(c, kSinks, jaguar::kCrouch, 4);
    say(kSinkSound, c);
    fight.sunk = 0;
}

/// Something that fits the distance and the part of the fight.
void attack(Creature &c) {
    const s32 far = away(c);
    if (far < kMetre * 34 / 10) {
        become(c, kSwipes, jaguar::kSwipeR, 3);
        c.struck    = false;
        fight.again = fight.phase != 0 ? 1 : 0;
        return;
    }
    if (fight.phase != 0 && fight.roared > 330 && any(c.solid > 60 ? 2 : 4) == 0) {
        roar(c);
        return;
    }
    if (fight.phase == 2 && fight.sunk > 240 && any(2) == 0) {
        sink(c);
        return;
    }
    if (far > 6 * kMetre && any(5) < 1 + fight.phase) {
        become(c, kScrapes, jaguar::kScrape);
        say(kSnarlSound, c);
        return;
    }
    fight.again = fight.phase != 0 && any(3) != 0 ? 1 : 0;
    crouch(c);
}

/// To where she will be when it comes down.
void leap(Creature &c) {
    const Vector goal = girl.place + Vector{(girl.place.x - girl.before.x) * 9, 0, (girl.place.z - girl.before.z) * 9}, way = goal - c.place;
    const s32    far = most(length(way.x, way.z), 1), step = limit((far + kMetre / 2) / 16, perStep(350), perStep(1350));
    become(c, kLeaps, jaguar::kPounce, 2);
    c.struck  = false;
    c.heading = heading(way);
    c.way     = ahead(c.heading, step);
    say(kSnarlSound, c, 4600);
}

/// The roar's wave runs over the ground. Who rolls gets through it.
void moveWave() {
    if (fight.wave < 0)
        return;
    fight.wave += kRing;
    const s32 far = length(girl.place.x - fight.center.x, girl.place.z - fight.center.z);
    if (!fight.waved && distance(far - fight.wave) < kMetre * 7 / 10) {
        fight.waved = true;
        girl.hurt(1, fight.center);
    }
    if (fight.wave > kRingEnd)
        fight.wave = -1;
}

} // namespace

Creature *call(const Vector &at, s32 heading) {
    creatures::clear();
    Creature *const c = creatures::appear(Animal::Jaguar, at, heading);
    fight             = {};
    fight.wave        = -1;
    fight.roared      = 150;
    become(*c, kWaits, jaguar::kIdle, 0);
    return c;
}

void begin() {
    if (Creature *const c = creatures::jaguar())
        stalk(*c);
    audio::music(phrases::kFight);
}
void leave() {
    creatures::clear();
    audio::music(nullptr);
    fight.wave = -1;
}

bool beaten() {
    const Creature *const c = creatures::jaguar();
    return c && c->state == kBeaten;
}
bool hidden() {
    const Creature *const c = creatures::jaguar();
    return c && c->state == kGone;
}
u32 phase() { return fight.phase; }
s32 wave() { return fight.wave; }

Threat threat() {
    const Creature *const c = creatures::jaguar();
    if (!c)
        return Threat::None;
    switch (c->state) {
        case kLeaps:   return c->ticks < 12 ? Threat::Leap : Threat::Open;
        case kCharges: return Threat::Charge;
        case kSwipes:  return Threat::Swipe;
        case kRoars:   return c->ticks > 6 ? Threat::Wave : Threat::None;
        case kLands:
        case kCrashes:
        case kIsDizzy:
        case kStaggers:
        case kFlinches: return Threat::Open;
        default:        return fight.wave >= 0 ? Threat::Wave : Threat::None;
    }
}

void lit(Creature &c) {
    if (c.state == kBeaten || c.state == kGone || c.state == kWaits)
        return;
    c.solid        = kSolid[fight.phase];
    fight.breaking = 12;
    fight.depth    = 0;
    if (c.state == kStalks || c.state == kCrouches || c.state == kScrapes || c.state == kSinks || c.state == kRises) {
        become(c, kFlinches, jaguar::kHurt, 3);
        say(kYelpSound, c, 3300);
    }
}

bool struck(Creature &c, s32 power) {
    if (c.solid == 0 || c.state == kGone || c.state == kStaggers) {
        audio::play(kThroughSound, {.priority = 4});
        smoke({c.place.x, c.place.y - kMetre / 2, c.place.z}, 6, kMetre / 2);
        static u32 told;
        if (c.solid == 0 && told++ % 5 == 0)
            talk::say("The stick goes right through it!\nIt is only a shadow... Light!", 110);
        return false;
    }
    c.health -= power;
    say(power > 1 ? kYelpSound : kSnarlSound, c, power > 1 ? 3600 : 5200);
    const u32 now = c.health > kPhaseHealth[1] ? 0 : c.health > kPhaseHealth[2] ? 1 : 2;
    if (c.health <= 0) {
        become(c, kBeaten, jaguar::kFall, 4);
        audio::music(nullptr);
        fight.wave = -1;
    } else if (now != fight.phase) {
        // Thrown over: it has to gather itself, and is angrier afterwards.
        fight.phase = now;
        become(c, kStaggers, jaguar::kStagger, 3);
        say(kYelpSound, c, 2700);
        if (now == 2)
            audio::music(phrases::kFightFaster);
    } else if (c.state == kLands || c.state == kStalks || c.state == kFlinches) {
        if (power > 1 || c.state == kStalks)
            become(c, kFlinches, jaguar::kHurt, 2);
    }
    return true;
}

void step(Creature &c) {
    const s32 far = away(c);
    ++fight.roared;
    ++fight.sunk;
    if (fight.breaking != 0)
        --fight.breaking;
    moveWave();
    if (c.solid == 0 && c.state != kGone && c.state != kBeaten && c.state != kWaits && (game::steps & 1) == 0)
        smoke({c.place.x, c.place.y - kMetre * 8 / 10, c.place.z}, 1, kMetre * 8 / 10);
    if (!fight.fruit && girl.health <= 3 && girl.health > 0 && girl.ready() && talk::silent() && c.state != kBeaten) {
        fight.fruit = true;
        talk::say("Fruit, at the edge of the clearing!\nI need to eat.", 90);
    }
    // It is in the way.
    if (c.state != kLeaps && c.state != kGone && c.state != kWaits && far < kMetre && far > 0) {
        const Vector out = girl.place - c.place;
        girl.place.x += out.x * ((kMetre - far) >> 4) / (far >> 4 | 1);
        girl.place.z += out.z * ((kMetre - far) >> 4) / (far >> 4 | 1);
    }
    // The shadow closes the ways out.
    if (const s32 out = fromMiddle(girl.place); out > kArena - kMetre && c.state != kWaits && c.state != kBeaten) {
        const Vector middle = places::kArena.at(), way = ahead(heading(middle - girl.place), out - kArena + kMetre);
        smoke({girl.place.x - way.x * 4, girl.place.y, girl.place.z - way.z * 4}, 2, kMetre);
        girl.place.x += way.x;
        girl.place.z += way.z;
        static u32 told;
        if (told++ % 200 == 0)
            talk::say("The shadow has closed the way.", 80);
    }
    switch (c.state) {
        case kWaits: break;
        case kStalks: {
            if (girl.health <= 0) {
                c.body.play(jaguar::kIdle);
                break;
            }
            // Around her, a few metres away, and always inside the arena.
            const bool out    = fromMiddle(c.place) > kArena - 3 * kMetre;
            const s32  around = out ? heading(places::kArena.at() - c.place) : toGirl(c) + c.turned * (1024 - limit((far - 6 * kMetre) >> 3, -560, 950));
            face(c, around, 100);
            if (!go(c.place, ahead(c.heading, kStalkSpeed[fight.phase]), kMetre * 7 / 10, 0) && c.ticks % 10 == 0)
                c.turned = -c.turned;
            if (c.ticks % 64 == 30)
                say(kGrowlSound, c);
            if (c.ticks >= fight.pause || (far < kMetre * 26 / 10 && c.ticks > 14))
                attack(c);
            break;
        }
        case kCrouches: {
            const u32 tell = fight.again == 9 ? 12 : kTell[fight.phase];
            face(c, toGirl(c), c.ticks + 5 < tell ? 190 : 0);
            if (c.ticks >= tell)
                leap(c);
            break;
        }
        case kLeaps:
            if (c.ticks >= 4 && c.ticks < 20) {
                go(c.place, c.way, kMetre * 6 / 10, 0);
                c.height = most(times(ec_sine(static_cast<s32>(c.ticks - 4) * 128), kMetre * 11 / 10), 0);
                if (!c.struck && c.ticks > 6 && far < kMetre * 17 / 10) {
                    c.struck = true;
                    girl.hurt(2, c.place);
                }
            }
            if (c.ticks == 20) {
                c.height     = 0;
                game::quake  = 7;
                say(kThudSound, c);
                dust(c.place, 12);
            }
            if (c.ticks >= 26) {
                if (fight.again == 1 && far > kMetre * 3) { // at once once more
                    fight.again = 9;
                    crouch(c);
                } else {
                    rest(c);
                }
            }
            break;
        case kLands: // the moment to answer
            if (c.ticks > fight.pause) {
                if (any(2) != 0)
                    c.turned = -c.turned;
                stalk(c);
            }
            break;
        case kSwipes:
            face(c, toGirl(c), c.ticks < 6 ? 170 : 0);
            if (c.ticks == 5)
                say(kHeavySwingSound, c, 2700);
            if (c.ticks >= 5 && c.ticks < 10) {
                go(c.place, ahead(c.heading, perStep(260)), kMetre * 7 / 10, 0);
                if (!c.struck && reaches(c, kMetre * 29 / 10, 700)) {
                    c.struck = true;
                    girl.hurt(1, c.place);
                }
            }
            if (c.ticks == 11 && fight.again != 0) {
                --fight.again;
                become(c, kSwipes, jaguar::kSwipeL, 2);
                c.struck = false;
            } else if (c.ticks > 15) {
                rest(c);
            }
            break;
        case kScrapes:
            face(c, toGirl(c), 130);
            if (c.ticks % 11 == 4) {
                say(kScrapeSound, c, 3800 + static_cast<s32>(any(500)));
                dust(c.place - ahead(c.heading, kMetre / 2), 4);
            }
            if (c.ticks >= kTell[fight.phase] + 8) {
                become(c, kCharges, jaguar::kRun, 3);
                c.struck = false;
                say(kRoarSound, c, 5200, 2600);
            }
            break;
        case kCharges: {
            face(c, toGirl(c), c.ticks < 12 ? 22 : 0);
            const bool moved = go(c.place, ahead(c.heading, kCharge), kMetre / 10, 0);
            Vector     near  = c.place;
            // Into a boulder? They stand 12 m from the middle; what is farther out is only a bush.
            if (world::push(near, kMetre * 9 / 10) && c.ticks > 3 && fromMiddle(c.place) < 15 * kMetre) {
                c.place = near;
                become(c, kCrashes, jaguar::kCrash, 2);
                c.solid     = most(c.solid, kDizzy + 20);
                game::quake = 16;
                say(kThudSound, c, 3000);
                say(kYelpSound, c, 3000);
                dust(c.place, 20);
                pads::shake(220, 12);
                break;
            }
            if (c.ticks % 5 == 0) {
                say(kPawsSound, c, 3600 + static_cast<s32>(any(600)));
                dust(c.place, 3);
            }
            if (!c.struck && reaches(c, kMetre * 19 / 10, 900)) {
                c.struck = true;
                girl.hurt(2, c.place);
            }
            if (!moved || c.ticks > 44 || (c.ticks > 8 && fromMiddle(c.place) > kArena - kMetre * 3 / 2))
                rest(c);
            break;
        }
        case kCrashes:
            if (c.ticks >= 14)
                become(c, kIsDizzy, jaguar::kDizzy, 4);
            break;
        case kIsDizzy:
            if (c.ticks % 12 == 0)
                sparks::burst({c.place.x, c.place.y - kMetre * 3 / 2, c.place.z}, 3, 110, {0x60E0F0, 20, 5, 0, true});
            if (c.ticks > kDizzy)
                stalk(c);
            break;
        case kRoars:
            face(c, toGirl(c), c.ticks < 10 ? 160 : 0);
            if (c.ticks == 12) {
                say(kRoarSound, c);
                game::quake  = 26;
                fight.wave   = kMetre;
                fight.center = c.place;
                fight.waved  = false;
                if (c.solid != 0) { // it drives the light away
                    c.solid = 0;
                    smoke({c.place.x, c.place.y - kMetre, c.place.z}, 14, kMetre);
                }
            }
            if (c.ticks > 42)
                rest(c);
            break;
        case kFlinches:
            if (c.ticks > 9)
                rest(c);
            break;
        case kStaggers:
            if (c.ticks == 8) {
                game::quake = 8;
                say(kThudSound, c);
                dust(c.place, 14);
            }
            if (c.ticks > 32) {
                if (fight.phase == 1) {
                    talk::say("It does not give up.\nIt only gets angrier!", 90);
                    roar(c);
                } else {
                    talk::say("It sinks into the ground...\nWhere is it?", 90);
                    sink(c);
                }
            }
            break;
        case kSinks:
            fight.depth = static_cast<s32>(c.ticks) * kMetre / 8;
            smoke(c.place, 2, kMetre);
            if (c.ticks > 16) {
                c.state = kGone;
                c.ticks = 0;
                c.solid = 0;
            }
            break;
        case kGone: {
            // It comes out behind her, or beside her; a growl from there tells.
            if (c.ticks == 1) {
                const s32 back = game::follower.heading() + 2048 + static_cast<s32>(any(1600)) - 800;
                Vector    at   = girl.place + ahead(back, 6 * kMetre);
                if (fromMiddle(at) > kArena - 3 * kMetre)
                    at = girl.place + ahead(heading(places::kArena.at() - girl.place), 6 * kMetre);
                world::push(at, kMetre);
                c.place = {at.x, world::height(at.x, at.z), at.z};
            }
            smoke(c.place, c.ticks > 14 ? 2 : 1, kMetre * 6 / 10);
            if (c.ticks == 18)
                say(kGrowlSound, c, 3400);
            if (c.ticks > 34) {
                c.heading = toGirl(c);
                become(c, kRises, jaguar::kCrouch, 0);
                say(kSinkSound, c, 5200);
            }
            break;
        }
        case kRises:
            fight.depth = most(kMetre * 2 - static_cast<s32>(c.ticks) * kMetre / 5, 0);
            face(c, toGirl(c), 200);
            smoke(c.place, 2, kMetre);
            if (c.ticks > 10) {
                fight.depth = 0;
                fight.again = 0;
                crouch(c);
            }
            break;
        case kBeaten: break; // the rest is a scene
    }
}

void show(Creature &c, Look look, s32 sunk) {
    if (!image::ready())
        return;
    const bool dark = look == kShadow;
    c.body.look(image::look(look));
    c.body.hide(jaguar::kSmoke1, !dark);
    c.body.hide(jaguar::kSmoke2, !dark);
    c.body.bury(sunk != 0, c.place.y);
    draw::shadow({c.place.x, c.place.y - 100, c.place.z}, kMetre * 9 / 10 + sunk / 3);
    // A shadow is not lit. Its marks glow, now more and now less.
    const u32 glow = static_cast<u32>(0x84 + (ec_sine(static_cast<s32>(game::steps * 70)) >> 8));
    c.body.draw({c.place.x, c.place.y - c.height + sunk, c.place.z}, c.heading, kOne, look == kOwn ? 0 : dark ? glow * 0x010101 : 0xA0A0A0, look == kOwn ? 0 : 3700);
}

void draw(Creature &c) {
    // Its time in the light is nearly over: it flickers.
    const bool dark = c.solid == 0 || (c.solid < 50 && (c.solid & 4) != 0);
    if (c.state != kGone && !ravine::playing())
        show(c, c.flash != 0 ? kStruck : fight.breaking != 0 ? kBreaking : dark && c.state != kBeaten ? kShadow : kOwn, fight.depth);
    if (fight.wave < 0)
        return;
    // The wave: a ring that lies on the ground.
    constexpr u32 kParts = 20;
    Vector inner[2], outer[2];
    constexpr u32 color = 0xA03060;
    for (u32 i = 0; i <= kParts; ++i) {
        const s32    angle = static_cast<s32>(i * 4096 / kParts);
        const Vector in = fight.center + ahead(angle, most(fight.wave - kMetre * 3 / 2, 0)), at = fight.center + ahead(angle, fight.wave);
        inner[i & 1] = {in.x, world::height(in.x, in.z) - 160, in.z};
        outer[i & 1] = {at.x, world::height(at.x, at.z) - kMetre * 4 / 10, at.z};
        if (i != 0)
            draw::surface({{outer[~i & 1], color}, {outer[i & 1], color}, {inner[~i & 1], 0}, {inner[i & 1], 0}}, draw::kAdded, 2);
    }
}

void prepare() {
    if (awakening::packsNear() != 0)
        return; // the place for a texture has her hair now
    const Image *const coat = static_cast<const Image *>(packs::item(kPropPacks + ::jaguar::kPack, 1));
    if (coat)
        image::show(coat);
    else if (!image::ready())
        image::show(nullptr);
}

} // namespace jaguarFight
