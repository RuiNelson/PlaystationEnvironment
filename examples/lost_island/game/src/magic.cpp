#include "game.hpp"

#include "engine/draw.hpp"

using namespace tuning;

namespace magic {

namespace {

struct Swarm {
    s16 x, z; ///< metres
};
/// Where fireflies are, in the dark.
constexpr Swarm kSwarms[] = {{20, -34}, {12, -30}, {26, -40}, {-8, -22}, {-24, -8}, {-48, 22}, {-70, 38}, {-52, 44}, {-68, 22}, {-51, 64}};
constexpr u32   kCount    = sizeof(kSwarms) / sizeof(kSwarms[0]);

struct State {
    u32    back[kCount]; ///< steps until they are there again
    /// One more swarm, that is always near her while she needs it.
    Vector nearby;
    bool   there;
    u32    until;        ///< steps until it comes
    u32    shines;       ///< steps since the flash and one, or 0
    Vector from;
} state;

s32 away(const Vector &at) { return length(at.x - girl.place.x, at.z - girl.place.z); }

/// On the map, and as far above the ground as they fly.
Vector middle(u32 i) { return {kSwarms[i].x * kMetre, 0, kSwarms[i].z * kMetre}; }
Vector above(const Vector &at) { return {at.x, world::height(at.x, at.z) - kMetre * 11 / 10, at.z}; }

/// She has touched some.
void gather(const Vector &at) {
    girl.magic = least(girl.magic + 2, kFireflies);
    audio::play(kFireflySound, {.priority = 4});
    sparks::burst(above(at), 12, 200, {0x60E0F0, 20, 4, -10, true});
}

/// Without Light she can do nothing against the shadow, and little in the dark: so fireflies come to her. Always in
/// the fight, and elsewhere when she has none left.
void comeNear() {
    const bool fights = creatures::jaguar() != nullptr;
    if (ravine::playing() || girl.magic >= kFireflies || !(fights || girl.magic == 0)) {
        state.there = false;
        state.until = 0;
        return;
    }
    if (state.there) {
        if (away(state.nearby) < kMetre * 3 / 2) {
            gather(state.nearby);
            state.there = false;
            state.until = kNearbyReturns;
        } else if (away(state.nearby) > 11 * kMetre) { // she has left them behind
            state.there = false;
        }
        return;
    }
    if (state.until != 0) {
        --state.until;
        return;
    }
    // Before her rather than behind, five metres away, where she can go. If not here, then at the next step.
    const s32 to = game::follower.heading() + static_cast<s32>(ec_random_below(&game::dice, 2400)) - 1200;
    Vector    at = girl.place + ahead(to, 5 * kMetre);
    if (const Vector middle = places::kArena.at(); fights && length(at.x - middle.x, at.z - middle.z) > kArena - 3 * kMetre)
        at = girl.place + ahead(heading(middle - girl.place), 5 * kMetre);
    world::push(at, kMetre / 2);
    const world::Floor floor = world::floor(at.x, at.z);
    if (floor.y > 0 || distance(floor.dx) > 2000 || distance(floor.dz) > 2000 || distance(floor.y - girl.place.y) > kMetre * 3)
        return;
    state.nearby = {at.x, 0, at.z};
    state.there  = true;
}

void drawSwarm(const Vector &place, u32 seed) {
    if (length(place.x - draw::camera().at.x, place.z - draw::camera().at.z) > 34 * kMetre)
        return;
    const Vector at = above(place);
    for (u32 k = 0; k < 6; ++k) {
        const s32 t = static_cast<s32>(game::steps) * (17 + static_cast<s32>(k) * 3) + static_cast<s32>(k * 700 + seed * 333);
        const Vector fly = {at.x + times(ec_sine(t), kMetre * 9 / 10), at.y + times(ec_sine(t * 2 + 500), kMetre * 4 / 10), at.z + times(ec_cosine(t * 3 / 2), kMetre * 9 / 10)};
        const u32 beat = static_cast<u32>(40 + (ec_sine(t * 3) + 4096) / 80);
        draw::glow(fly, kMetre / 6, beat * 3 / 4 | beat << 8 | (beat / 4) << 16);
    }
}

} // namespace

void start() { state = {}; }

bool fireflies(Vector &at) {
    s32 best = 0x7FFFFFFF;
    const auto look = [&](const Vector &place) {
        if (away(place) < best) {
            best = away(place);
            at   = place;
        }
    };
    if (state.there)
        look(state.nearby);
    for (u32 i = 0; i < kCount; ++i)
        if (state.back[i] == 0)
            look(middle(i));
    return best != 0x7FFFFFFF;
}

void light(const Vector &from) {
    state.from   = {from.x, from.y - kMetre * 2, from.z};
    state.shines = 1;
    audio::play(kFlashSound, {.priority = 6});
    sparks::burst(state.from, 22, 420, {0x70E0F0, 26, 6, 6, true});
    creatures::dazzle(from, kLightReach);
    spots::shine(from, kLightReach);
}
bool shining() { return state.shines != 0; }

void step() {
    if (state.shines != 0 && ++state.shines > 26)
        state.shines = 0;
    if (!hours::dark()) {
        state.there = false;
        return;
    }
    for (u32 i = 0; i < kCount; ++i) {
        if (state.back[i] != 0) {
            --state.back[i];
            continue;
        }
        if (!progress.has(Progress::kLight) || girl.magic >= kFireflies || away(middle(i)) > kMetre * 3 / 2)
            continue;
        gather(middle(i));
        state.back[i] = kSwarmReturns;
    }
    if (progress.has(Progress::kLight))
        comeNear();
}

void draw() {
    if (state.shines != 0) {
        const s32 passed = static_cast<s32>(state.shines), left = 27 - passed;
        const u32 bright = static_cast<u32>(left * 5);
        draw::glow(state.from, times(ec_sine(least(passed * 60, 1024)), kLightReach), bright | bright << 8 | (bright / 2) << 16);
        draw::glow(state.from, kMetre, 0x80C0C0);
    }
    if (!hours::dark())
        return;
    for (u32 i = 0; i < kCount; ++i)
        if (state.back[i] == 0)
            drawSwarm(middle(i), i);
    if (state.there)
        drawSwarm(state.nearby, kCount);
}

} // namespace magic
