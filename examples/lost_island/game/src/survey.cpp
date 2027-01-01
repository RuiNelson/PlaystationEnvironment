#include "game.hpp"

#include "engine/draw.hpp"

/// Measures the game on the console: from places all over the island it looks into eight directions, while the
/// animals of the place come and she runs on the spot. The table is for tools/survey.py. With 10 more for the hour
/// she crosses the island as fast as she can instead, to see whether the disc keeps up.
namespace game {

namespace {

constexpr s32 kApart = 9; ///< metres
constexpr u32 kPictures = 4;

struct Sample {
    s16 x, z;       ///< metres
    u16 cpu, gpu;   ///< lines, of 526
    u16 faces;
    u8  direction, late;
};
struct Table {
    u32    mark, count;
    Sample samples[1];
};

/// Straight across the island and back, through hills and trees, as fast as she rolls.
void race(u32 hour) {
    constexpr s32 kEdge = 112, kStep = tuning::kRollSpeed;
    const auto run = [&](const Vector &from, const Vector &to) {
        const Vector way = to - from;
        const s32    far = length(way.x, way.z), heading = ::heading(way), count = far / kStep;
        for (s32 i = 0; i < count; ++i) {
            Vector at = {from.x + way.x / count * i, 0, from.z + way.z / count * i};
            player::input = {};
            ++steps;
            talk::clear();
            hours::step();
            ambience::step();
            world::around(at, creatures::packsNear(), creatures::packsNeeded());
            at.y        = world::height(at.x, at.z);
            girl.place  = at;
            girl.health = progress.leaves;
            girl.act    = Girl::Free;
            girl.safe   = 0;
            girl.heading = heading;
            girl.step();
            girl.place = at;
            girl.body.play(beatriz::kRun);
            creatures::step();
            magic::step();
            sparks::step();
            spots::step();
            follower.follow(girl.place, heading, {});
            show();
        }
    };
    const auto spot = [](s32 x, s32 z) { return Vector{x * kMetre, 0, z * kMetre}; };
    arriveAt(spot(-kEdge, -200));
    girl.start(spot(-kEdge, -200), 0);
    hours::turn(hour, 0);
    follower.start(girl.place, 1024);
    s32 side = -kEdge;
    for (s32 z = -200; z <= 80; z += 56, side = -side) {
        run(spot(side, z), spot(-side, z));
        run(spot(-side, z), spot(-side, z + 56));
    }
    // And across, over the corners of the regions, where most of them change at once.
    run(spot(side, 136), spot(-side, -200));
    run(spot(-side, -200), spot(side, -100));
    run(spot(side, -100), spot(0, 130));
    run(spot(0, 130), spot(-side, -200));
}

} // namespace

void survey(u32 hour) {
    progress        = {};
    progress.leaves = tuning::kLeaves;
    progress.flags  = ~0u & ~static_cast<u32>(Progress::kEnded | Progress::kOpen | Progress::kAmber1 | Progress::kAmber2 | Progress::kAmber3);
    constexpr u32 kMost = 6200;
    Table *const table = static_cast<Table *>(hw::allocate(sizeof(Table) + kMost * sizeof(Sample)));
    if (hour >= 10) {
        race(hour - 10);
        reportStreaming();
        hw::finished(0, gpu::shown(), gpu::late());
        return;
    }
    hw::leave(table);
    Input &input = player::input;
    for (s32 z = -212; z <= 94; z += kApart)
        for (s32 x = -112; x <= 112; x += kApart) {
            const Vector       at = {x * kMetre, 0, z * kMetre};
            world::around(at);
            const world::Floor floor = world::floor(at.x, at.z);
            if (floor.y > tuning::kDeepest || distance(floor.dx) > 2600 || distance(floor.dz) > 2600)
                continue;
            arriveAt(at);
            girl.start(at, 0);
            girl.magic = tuning::kFireflies;
            spots::start();
            if (hour != hours::now() || table->count == 0)
                hours::turn(hour, 0);
            for (u32 direction = 0; direction < 8; ++direction) {
                const s32 heading = static_cast<s32>(direction * 512);
                follower.start(girl.place, heading);
                u32 before = gpu::late(), cpu = 0, gpu = 0, faces = 0;
                for (u32 i = 0; i < kPictures + 2; ++i) {
                    // As game::step() does it, but nobody goes away.
                    input = {};
                    ++steps;
                    talk::clear();
                    hours::step();
                    ambience::step();
                    girl.place  = at;
                    girl.health = progress.leaves;
                    girl.act    = Girl::Free;
                    girl.safe   = 0;
                    girl.heading = heading;
                    girl.step();
                    girl.body.play(beatriz::kRun);
                    world::around(girl.place, creatures::packsNear(), creatures::packsNeeded());
                    creatures::step();
                    magic::step();
                    sparks::step();
                    spots::step();
                    follower.follow(girl.place, heading, {});
                    show();
                    if (i == 1)
                        before = gpu::late();
                    if (i < 2) // these still belong to the direction before
                        continue;
                    const hw::Load load = gpu::load(draw::work);
                    cpu   = most(cpu, load.cpu);
                    gpu   = most(gpu, load.gpu);
                    faces = most(faces, draw::work.faces);
                }
                if (table->count < kMost)
                    table->samples[table->count++] = {static_cast<s16>(x), static_cast<s16>(z), static_cast<u16>(cpu), static_cast<u16>(gpu), static_cast<u16>(faces),
                                                      static_cast<u8>(direction), static_cast<u8>(gpu::late() - before)};
            }
        }
    table->mark = 1;
    hw::finished(table->count, gpu::shown(), gpu::late());
}

} // namespace game
