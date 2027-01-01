#include "game.hpp"

#include "engine/draw.hpp"

#include "hw/pads.hpp"

#include "clib/text.h"

namespace game {

Follower  follower;
ec_random dice;
u32       steps, frozen;
bool      meters;
s32       dim;
u32       quake;

void arriveAt(const Vector &place) { world::settle(place, story::packsNeeded()); }

void step(bool scene) {
    player::read();
    hw::stepped(++steps);
    if (player::pressed(pads::kSelect))
        meters = !meters;
    talk::step();
    hours::step();
    ambience::step();
    jaguarFight::prepare();
    world::around(girl.place, creatures::packsNear() | awakening::packsNear(), creatures::packsNeeded() | story::packsNeeded() | awakening::packsNeeded());
    if (quake != 0)
        --quake;
    if (frozen != 0) {
        --frozen;
        return;
    }
    girl.step();
    if (!scene || creatures::jaguar())
        creatures::step();
    magic::step();
    sparks::step();
    story::step();
    if (scene)
        return;
    spots::step();
    const Creature *const watched = girl.target >= 0 ? &creatures::all[girl.target] : nullptr;
    Follower::Wish wish{};
    wish.around = player::input.around;
    wish.down   = player::input.down;
    wish.behind = player::pressed(pads::kR3);
    wish.moving = girl.act == Girl::Free ? player::input.x * 32 : 0;
    // The jaguar is large: it is to be seen over her head.
    follower.away   = creatures::jaguar() ? kMetre * 6 : kMetre * 4;
    follower.height = approach(follower.height, creatures::jaguar() ? kMetre * 2 : kMetre * 5 / 4, kMetre / 20);
    follower.follow(girl.place, girl.heading, wish, watched ? &watched->place : nullptr);
}

namespace {
void watchCost();
}

void show(const draw::Camera *camera, bool plain) {
    draw::Camera now = camera ? *camera : follower.camera();
    if (quake != 0) {
        // Up and down more than to the side, and less and less.
        const s32 force = static_cast<s32>(least(quake, 24u)), t = static_cast<s32>(steps);
        now.down += times(ec_sine(t * 1500), force * 2);
        now.heading += times(ec_sine(t * 1130 + 700), force);
    }
    draw::begin(now, awakening::alone() ? 0x1C3C5C : -1); // the shade of her hair, between its locks
    audio::listen(camera ? camera->at : girl.place, draw::camera().heading);
    awakening::draw();
    if (!awakening::alone()) {
        world::draw();
        spots::draw();
        magic::draw();
        creatures::draw();
        girl.draw();
        sparks::draw();
        story::drawScene();
    }
    if (plain) {
        text::large(gpu::kWidth / 2, 70, "LOST ISLAND", 3, 0x70D8F8);
        text::centred(gpu::kWidth / 2, 112, "End of the first part");
        char line[48];
        ec_format(line, sizeof line, "%u minutes on the island", progress.steps / 1800);
        text::centred(gpu::kWidth / 2, 132, line, text::kDim);
    } else if (!camera) {
        hud::draw();
    }
    talk::draw();
    if (dim != 0)
        draw::fade(static_cast<u32>(distance(dim)), dim < 0);
    if (meters)
        text::meters();
    watchCost();
    draw::finish();
}

bool scene(u32 count, draw::Camera (*camera)(u32), bool maySkip) {
    for (u32 i = 0; i < count; ++i) {
        const draw::Camera now = camera(i);
        step(true);
        show(&now);
        if (maySkip && i > 10 && player::pressed(pads::kStart))
            return false;
    }
    return true;
}

void fade(s32 to, u32 count, draw::Camera (*camera)(u32)) {
    const s32 from = dim;
    for (u32 i = 1; i <= count; ++i) {
        dim = from + (to - from) * static_cast<s32>(i) / static_cast<s32>(count);
        step(true);
        if (camera) {
            const draw::Camera now = camera(i);
            show(&now);
        } else {
            show();
        }
    }
}

namespace {

/// The pictures that took longest while the game played itself: step, CPU and GPU in lines of 526, faces.
struct Costly {
    u16 step, cpu, gpu, faces;
};
constexpr u32 kCostly = 400, kDear = 470;
Costly *costly;
u32     costs;

void watchCost() {
    if (!player::robot())
        return;
    if (!costly)
        costly = hw::allocate<Costly>(kCostly);
    const hw::Load load = gpu::load(draw::work);
    if (most(load.cpu, load.gpu) > kDear && costs < kCostly)
        costly[costs++] = {static_cast<u16>(steps), static_cast<u16>(load.cpu), static_cast<u16>(load.gpu), static_cast<u16>(draw::work.faces)};
}

} // namespace

void reportStreaming() {
    static u32 table[9];
    const stream::Figures &figures = stream::figures();
    const world::Missing  &missing = world::missing();
    table[0] = figures.sectors;
    table[1] = figures.places;
    table[2] = figures.waits;
    table[3] = figures.waited;
    table[4] = missing.asked;
    table[5] = missing.drawn;
    table[6] = figures.late;
    table[7] = costs;
    table[8] = static_cast<u32>(reinterpret_cast<unsigned long>(costly)); // means something on the console only
    hw::leave(table);
    hw::note(static_cast<s32>(table[0]), static_cast<s32>(table[1]), static_cast<s32>(table[2]), static_cast<s32>(table[3]), static_cast<s32>(table[4]), static_cast<s32>(table[5]));
}

u32 checksum() {
    u32 sum = dice.state;
    const auto add = [&](u32 value) { sum = (sum << 7 | sum >> 25) * 31 + value; };
    add(static_cast<u32>(girl.place.x));
    add(static_cast<u32>(girl.place.y));
    add(static_cast<u32>(girl.place.z));
    add(static_cast<u32>(girl.heading));
    add(static_cast<u32>(girl.health));
    add(static_cast<u32>(girl.magic));
    add(progress.flags);
    for (const Creature &c : creatures::all)
        if (c.animal != Animal::None) {
            add(static_cast<u32>(c.place.x));
            add(static_cast<u32>(c.place.z));
            add(static_cast<u32>(c.state));
        }
    return sum;
}

} // namespace game
