#include "game.hpp"

#include "hw/disc.hpp"
#include "hw/pads.hpp"

using namespace tuning;

namespace creatures {

Creature all[kMost];

namespace {

struct Spawn {
    Animal animal;
    s16    x, z; ///< metres
};
constexpr Spawn kSpawns[] = {
    {Animal::Crab, 14, -200},  {Animal::Crab, -4, -203},   {Animal::Crab, -30, -192},  {Animal::Crab, 48, -192},  {Animal::Crab, -52, -186}, {Animal::Crab, 62, -184},
    {Animal::Snake, -44, -168}, {Animal::Snake, -57, -152}, {Animal::Snake, -66, -158}, {Animal::Snake, -36, -138}, {Animal::Snake, -26, -128}, {Animal::Snake, -4, -108},
    {Animal::Snake, 24, -96},  {Animal::Snake, 10, -74},   {Animal::Snake, 62, -82},   {Animal::Snake, 26, -56},
    {Animal::Bat, 82, -70},    {Animal::Bat, 90, -76},     {Animal::Bat, 86, -64},     {Animal::Bat, 28, -68},    {Animal::Bat, -34, 4},     {Animal::Bat, -44, 12},
    {Animal::Bat, -42, 71},
};
constexpr u32 kSpawns_ = sizeof(kSpawns) / sizeof(kSpawns[0]);
constexpr s32 kAppear = 42 * kMetre, kVanish = 54 * kMetre;

u32 beaten; ///< a bit for each spawn

/// Where each animal is on the disc: its pack.
constexpr u32 kPacks[] = {0, kPropPacks + crab::kPack, kPropPacks + snake::kPack, kPropPacks + bat::kPack, kPropPacks + jaguar::kPack};
/// From this distance on an animal's pack is asked for, and has to be there: it appears at 42 m.
constexpr s32 kAskFor = 95 * kMetre, kNeed = 50 * kMetre;

enum Coiled : u8 { kCoiled, kSlithers, kRears, kLunges, kSnakeHurt, kSnakeDies };
enum Flying : u8 { kCircles, kWarns, kSwoops, kClimbs, kLies, kBatDies };
enum Shell : u8 { kSits, kScuttles, kCrabDies };

s32  away(const Creature &c) { return length(girl.place.x - c.place.x, girl.place.z - c.place.z); }
s32  toGirl(const Creature &c) { return heading(girl.place - c.place); }
void face(Creature &c, s32 to, s32 most) { c.heading = (c.heading + limit(turn(c.heading, to), -most, most)) & 4095; }
u32  any(u32 below) { return ec_random_below(&game::dice, below); }

void populate() {
    // Nobody else dares to come where the jaguar is.
    if (creatures::jaguar() || ravine::playing())
        return;
    // One a step is enough.
    const u32 i = game::steps % kSpawns_;
    const Spawn &spawn = kSpawns[i];
    if ((beaten >> i & 1) != 0)
        return;
    for (const Creature &c : all)
        if (c.animal != Animal::None && c.spawn == i)
            return;
    const Vector at = {spawn.x * kMetre, 0, spawn.z * kMetre};
    const s32    far = length(at.x - girl.place.x, at.z - girl.place.z);
    if (far > kAppear || (far < 20 * kMetre && game::steps > 200 && spawn.animal != Animal::Bat && spawn.animal != Animal::Snake))
        return;
    if (Creature *const c = appear(spawn.animal, at, static_cast<s32>(any(4096))))
        c->spawn = static_cast<u8>(i);
}

void vanish(Creature &c) {
    if (c.spawn < 32)
        beaten |= 1u << c.spawn;
    sparks::burst({c.place.x, c.place.y - kMetre / 4, c.place.z}, 8, 130, {0xA0E8F0, 14, 5, -14, true});
    c.animal = Animal::None;
}

/// Whether she stands before it, near enough and within an angle to either side.
bool bites(const Creature &c, s32 reach, s32 angle) { return away(c) < reach && distance(turn(c.heading, toGirl(c))) < angle && distance(girl.place.y - c.place.y) < kMetre * 3 / 2; }

// ── Each of them ────────────────────────────────────────────────────────────

void crab(Creature &c) {
    const s32 far = away(c);
    switch (c.state) {
        case kSits:
            if (far < 5 * kMetre) {
                become(c, kScuttles, crab::kScuttle);
                audio::playAt(kClickSound, c.place, 14 * kMetre);
            }
            break;
        case kScuttles: {
            // Sideways: it looks across the way it goes.
            const s32 off = toGirl(c) + 2048 + c.turned * 300;
            face(c, off + 1024, 260);
            if (!go(c.place, ahead(off, perStep(290)), kMetre / 8, kMetre / 4))
                c.turned = -c.turned;
            if (c.ticks % 7 == 0)
                audio::playAt(kClickSound, c.place, 14 * kMetre, {.volume = 1800, .pitch = 3600 + static_cast<s32>(any(1200))});
            if (far > 10 * kMetre && c.ticks > 30)
                become(c, kSits, crab::kIdle);
            break;
        }
        default:
            if (c.ticks > 40)
                vanish(c);
            break;
    }
}

void snake(Creature &c) {
    const s32 far = away(c);
    if (c.solid != 0 && (c.state == kRears || c.state == kSlithers)) { // dazzled: it does not know where she is
        if (c.body.playing() != snake::kCoil)
            c.body.play(snake::kCoil);
        c.ticks = 0;
        return;
    }
    switch (c.state) {
        case kCoiled:
            if (far < 6 * kMetre && girl.health > 0) {
                become(c, kRears, snake::kRear);
                audio::playAt(kRattleSound, c.place, 16 * kMetre, {.priority = 3});
                if (!progress.has(Progress::kSnakeSeen)) {
                    progress.set(Progress::kSnakeSeen);
                    if (progress.has(Progress::kStick))
                        talk::say("A snake! When it rattles, it is about\nto strike. Step back, then hit it.", 150);
                    else
                        talk::say("A snake! I have nothing to\ndefend myself with.", 110);
                }
            }
            break;
        case kRears:
            c.body.play(snake::kRear);
            face(c, toGirl(c), 90);
            if (c.ticks % 24 == 12)
                audio::playAt(kRattleSound, c.place, 16 * kMetre, {.priority = 3});
            if (c.ticks >= kRattle && far < kMetre * 22 / 10) {
                become(c, kLunges, snake::kLunge, 1);
                c.struck = false;
            } else if (c.ticks >= kRattle && far > kMetre * 28 / 10 && far < 9 * kMetre) {
                become(c, kSlithers, snake::kSlither);
            } else if (far > 11 * kMetre && c.ticks > 60) {
                become(c, kCoiled, snake::kCoil, 10);
            }
            break;
        case kSlithers:
            face(c, toGirl(c), 70);
            go(c.place, ahead(c.heading, perStep(170)), kMetre / 8, 0);
            if (far < kMetre * 2)
                become(c, kRears, snake::kRear);
            else if (c.ticks > 110 || far > 11 * kMetre)
                become(c, kCoiled, snake::kCoil, 10);
            break;
        case kLunges:
            if (c.ticks == 4)
                audio::playAt(kBiteSound, c.place, 14 * kMetre, {.priority = 3});
            if (c.ticks >= 4 && c.ticks < 9 && !c.struck && bites(c, kMetre * 165 / 100, 420)) {
                c.struck = true;
                girl.hurt(1, c.place);
            }
            if (c.ticks >= 13 + kSnakeRests)
                become(c, kRears, snake::kRear);
            else if (c.ticks == 14)
                c.body.play(snake::kCoil, 8);
            break;
        case kSnakeHurt:
            if (c.ticks >= 10)
                become(c, kRears, snake::kRear);
            break;
        default:
            if (c.ticks > 36)
                vanish(c);
            break;
    }
}

void bat(Creature &c) {
    const s32 far = away(c);
    const Vector chest = {girl.place.x, girl.place.y - kMetre * 11 / 10, girl.place.z};
    const auto fly = [&](s32 height) { c.height = approach(c.height, height, kMetre / 14); };
    if (c.state != kLies && c.state != kBatDies && c.body.tick() == 4 && c.ticks % 2 == 0)
        audio::playAt(kFlapSound, c.place, 12 * kMetre, {.volume = 2200, .pitch = 3700 + static_cast<s32>(any(800)), .priority = 0});
    switch (c.state) {
        case kCircles: {
            // Around her when she is near, else around where it lives.
            const Vector &middle = far < 11 * kMetre && girl.health > 0 ? girl.place : c.home;
            const Vector out = c.place - middle;
            const s32 radius = length(out.x, out.z), around = heading(out) + c.turned * (1024 - limit((radius - 4 * kMetre) >> 4, -600, 600) * -1);
            face(c, around, 170);
            c.place = c.place + ahead(c.heading, perStep(360));
            fly(kMetre * 24 / 10 + times(ec_sine(static_cast<s32>(c.ticks * 90)), kMetre / 4));
            if (c.ticks > kBatCircles + c.spawn % 4 * 14 && far < 9 * kMetre && girl.health > 0) {
                // One at a time.
                bool other = false;
                for (const Creature &o : all)
                    other |= o.animal == Animal::Bat && (o.state == kWarns || o.state == kSwoops);
                if (!other) {
                    become(c, kWarns, bat::kFly);
                    audio::playAt(kScreechSound, c.place, 20 * kMetre, {.priority = 3});
                }
            }
            break;
        }
        case kWarns:
            face(c, toGirl(c), 500);
            fly(kMetre * 3);
            if (c.ticks >= kBatWarns) {
                become(c, kSwoops, bat::kSwoop, 2);
                c.struck       = false;
                const Vector from = {c.place.x, c.place.y - c.height, c.place.z}, way = chest - from;
                const s32    steps = most((length(way.x, way.z)) / perStep(760), 5);
                c.way = {way.x / steps, way.y / steps, way.z / steps};
            }
            break;
        case kSwoops: {
            c.place.x += c.way.x;
            c.place.z += c.way.z;
            c.height = most(c.height - c.way.y, kMetre * 7 / 10);
            c.heading = heading(c.way);
            const s32 up = distance((world::height(c.place.x, c.place.z) - c.height) - chest.y);
            if (!c.struck && far < kMetre * 8 / 10 && up < kMetre * 9 / 10) {
                c.struck = true;
                girl.hurt(1, c.place);
            }
            if (c.ticks > 30 || (far > kMetre * 5 / 2 && distance(turn(c.heading, toGirl(c))) > 1024))
                become(c, kClimbs, bat::kFly);
            break;
        }
        case kClimbs:
            c.place = c.place + ahead(c.heading, perStep(420));
            fly(kMetre * 24 / 10);
            if (c.ticks > 24)
                become(c, kCircles, bat::kFly);
            break;
        case kLies:
            c.height = most(c.height - kMetre / 5, 0);
            if (c.solid == 0)
                become(c, kClimbs, bat::kFly);
            break;
        default:
            c.height = most(c.height - kMetre / 6, 0);
            if (c.ticks > 30)
                vanish(c);
            break;
    }
    // It flies over everything but hills.
    if (c.state != kLies && c.state != kBatDies && length(c.place.x - c.home.x, c.place.z - c.home.z) > 26 * kMetre)
        face(c, heading(c.home - c.place), 400);
}

/// The packs of all animals that live so near, or are there already.
u32 packsWithin(s32 far) {
    u32 packs = 0;
    for (const Spawn &spawn : kSpawns)
        if (length(spawn.x * kMetre - girl.place.x, spawn.z * kMetre - girl.place.z) < far)
            packs |= 1u << kPacks[static_cast<u32>(spawn.animal)];
    for (const Creature &c : all)
        if (c.animal != Animal::None)
            packs |= 1u << kPacks[static_cast<u32>(c.animal)];
    const Vector arena = places::kArena.at();
    if (!progress.has(Progress::kJaguar) && length(arena.x - girl.place.x, arena.z - girl.place.z) < far)
        packs |= 1u << kPacks[static_cast<u32>(Animal::Jaguar)];
    return packs;
}

} // namespace

void become(Creature &c, u8 state, u32 motion, u32 blend) {
    c.state = state;
    c.ticks = 0;
    c.body.play(motion, blend, true);
}

Creature *appear(Animal animal, const Vector &at, s32 heading) {
    for (Creature &c : all) {
        if (c.animal != Animal::None)
            continue;
        c          = {};
        c.animal   = animal;
        c.spawn    = 255;
        c.place    = c.home = at;
        c.place.y  = world::height(at.x, at.z);
        c.heading  = heading;
        c.turned   = any(2) != 0 ? 1 : -1;
        c.health   = animal == Animal::Jaguar ? kJaguarHealth : animal == Animal::Snake ? kSnakeHealth : animal == Animal::Bat ? kBatHealth : 1;
        c.height   = animal == Animal::Bat ? kMetre * 5 / 2 : 0;
        c.body.start(static_cast<const Skin *>(packs::item(kPacks[static_cast<u32>(animal)], 0)));
        return &c;
    }
    return nullptr;
}

/// The movements of the ravine's scenes: before the first one, and again when the fight comes to its end.
u32 scenePack(s32 far) {
    const Vector arena = places::kArena.at();
    if (progress.has(Progress::kJaguar) || length(arena.x - girl.place.x, arena.z - girl.place.z) > far)
        return 0;
    const Creature *const beast = jaguar();
    return !progress.has(Progress::kSeen) || (beast && beast->health <= tuning::kPhaseHealth[2]) ? 1u << (kPropPacks + kScenePack) : 0;
}

u32 packsNear() { return packsWithin(kAskFor) | scenePack(kAskFor); }
u32 packsNeeded() { return packsWithin(kNeed) | (ravine::playing() ? 1u << (kPropPacks + kScenePack) : 0); }

void start() {
    clear();
    revive();
}
void clear() {
    for (Creature &c : all)
        c.animal = Animal::None;
}
void revive() { beaten = 0; }

void step() {
    populate();
    for (Creature &c : all) {
        if (c.animal == Animal::None)
            continue;
        ++c.ticks;
        if (c.flash != 0)
            --c.flash;
        if (c.solid != 0)
            --c.solid;
        switch (c.animal) {
            case Animal::Crab:   crab(c); break;
            case Animal::Snake:  snake(c); break;
            case Animal::Bat:    bat(c); break;
            case Animal::Jaguar: jaguarFight::step(c); break;
            case Animal::None:   break;
        }
        if (c.animal == Animal::None)
            continue;
        c.place.y = world::height(c.place.x, c.place.z);
        c.body.advance();
        if (c.animal != Animal::Jaguar && away(c) > kVanish)
            c.animal = Animal::None;
    }
}

void draw() {
    for (Creature &c : all) {
        if (c.animal == Animal::None)
            continue;
        if (c.animal == Animal::Jaguar) {
            jaguarFight::draw(c);
            continue;
        }
        if (away(c) < 30 * kMetre)
            draw::shadow({c.place.x, c.place.y - 100, c.place.z}, kMetre / 4);
        // Struck it is white for a moment.
        c.body.draw({c.place.x, c.place.y - c.height, c.place.z}, c.heading, kOne, 0xF0F0F0, c.flash != 0 ? 2600 : 0);
    }
}

bool dangerous(const Creature &c) {
    switch (c.animal) {
        case Animal::Snake:  return c.state != kSnakeDies;
        case Animal::Bat:    return c.state != kBatDies;
        case Animal::Jaguar: return !jaguarFight::beaten() && !jaguarFight::hidden() && !ravine::playing();
        default:             return false;
    }
}

u32 strike(const Vector &from, s32 heading_, s32 reach, s32 power, u32 blow) {
    u32 hits = 0;
    for (Creature &c : all) {
        if (c.animal == Animal::None || c.blow == blow)
            continue;
        const Vector way  = c.place - from;
        const s32    far  = length(way.x, way.z), wide = c.animal == Animal::Jaguar ? kMetre * 12 / 10 : kMetre * 3 / 10;
        const bool   gone = (c.animal == Animal::Crab && c.state == kCrabDies) || (c.animal != Animal::Crab && !dangerous(c));
        if (gone || far > reach + wide || c.height > kMetre * 23 / 10 || distance(way.y) > kMetre * 3 / 2 || (far > kMetre * 6 / 10 && distance(turn(heading_, heading(way))) > 800))
            continue;
        c.blow          = blow;
        const Vector at = {c.place.x, c.place.y - most(c.height, kMetre / 4), c.place.z};
        if (c.animal == Animal::Jaguar && !jaguarFight::struck(c, power))
            continue;
        ++hits;
        if (c.animal != Animal::Jaguar)
            c.health -= power;
        c.flash      = 4;
        game::frozen = power > 1 ? 4 : 2;
        audio::play(kHitSound, {.pitch = power > 1 ? 3300 : 4096 + static_cast<s32>(any(500)), .priority = 4});
        pads::shake(power > 1 ? 180 : 90, 6);
        sparks::burst({at.x, at.y - kMetre / 6, at.z}, power > 1 ? 12 : 7, 260, {0x90F0FF, 9, 5, 16, true});
        if (c.animal != Animal::Jaguar) {
            const Vector push = ahead(heading_, kMetre / 3);
            go(c.place, push, kMetre / 8, 0);
        }
        const bool dies = c.health <= 0;
        switch (c.animal) {
            case Animal::Crab: become(c, kCrabDies, crab::kDie, 2); break;
            case Animal::Snake:
                c.solid = 0;
                become(c, dies ? kSnakeDies : kSnakeHurt, dies ? snake::kDie : snake::kHurt, 2);
                break;
            case Animal::Bat: become(c, kBatDies, bat::kDie, 2); break;
            case Animal::Jaguar:
            case Animal::None: break;
        }
    }
    return hits;
}

void dazzle(const Vector &from, s32 reach) {
    for (Creature &c : all) {
        if (c.animal == Animal::None || length(c.place.x - from.x, c.place.z - from.z) > reach || !dangerous(c))
            continue;
        if (c.animal == Animal::Bat) {
            c.solid = kStunned;
            become(c, kLies, bat::kStunned);
        } else if (c.animal == Animal::Snake) {
            c.solid = kDazzled;
        } else if (c.animal == Animal::Jaguar) {
            jaguarFight::lit(c);
        }
    }
}

s32 nearest(const Vector &from, s32 heading_, s32 reach) {
    s32 best = -1, least_ = 0x7FFFFFFF;
    for (u32 i = 0; i < kMost; ++i) {
        const Creature &c = all[i];
        if (!dangerous(c))
            continue;
        const Vector way = c.place - from;
        const s32    far = length(way.x, way.z), aside = distance(turn(heading_, heading(way)));
        if (far > reach || (aside > 1100 && far > 2 * kMetre))
            continue;
        const s32 worth = far + aside * 6;
        if (worth < least_) {
            least_ = worth;
            best   = static_cast<s32>(i);
        }
    }
    return best;
}

Creature *jaguar() {
    for (Creature &c : all)
        if (c.animal == Animal::Jaguar)
            return &c;
    return nullptr;
}

} // namespace creatures
