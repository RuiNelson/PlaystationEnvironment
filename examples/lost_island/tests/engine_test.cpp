// The engine's sums, and the ground and what stands on it, without a console.

#include "engine/world.hpp"

#include "check.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

// The machine, as far as this needs one.
namespace {
GTE coprocessor;
}
GTE                    *gte::unit       = &coprocessor;
PlaystationEnvironment *hw::environment = nullptr;

void     program::run() {}
u32      hw::address(const void *) { return 0; }
void     hw::flush(const void *, u32) {}
void     hw::refresh(void *, u32) {}
void     hw::breathe() {}
void     hw::sleep() {}
u32     *hw::scratchpad() { return nullptr; }
void    *hw::allocate(u32 size) {
    static std::vector<std::unique_ptr<std::uint64_t[]>> all;
    return all.emplace_back(std::make_unique<std::uint64_t[]>(size / 8 + 1)).get();
}
u32      hw::allocated() { return 0; }
void     hw::release(u32) {}
u32      hw::unallocated() { return 0; }
hw::Load hw::load(const Load &, const Work &) { return {}; }
void     hw::drawn(u32) {}
s32      hw::setting(u32) { return 0; }

namespace {

constexpr s32 kSide = world::kCells + 1;

/// An island that rises to the east by a quarter of a metre a cell and falls to the north by an
/// eighth, with one round rock in it.
struct Made {
    Island island{};
    u32    palette[256]{};
    Ground ground[kSide * kSide]{};
    Chunk  chunks[world::kChunks * world::kChunks]{};
    Thing  things[1]{};
    u32    offsets[1]{};
    Model  model{};
};

std::unique_ptr<Made> make() {
    auto       made = std::make_unique<Made>();
    const auto at   = [&](const void *part) { return static_cast<u32>(static_cast<const u8 *>(part) - reinterpret_cast<const u8 *>(made.get())); };
    made->island    = {at(made->palette), at(made->ground), at(made->chunks), at(made->things), at(made->offsets), 1, 1, 0};
    for (s32 j = 0; j < kSide; ++j)
        for (s32 i = 0; i < kSide; ++i)
            made->ground[j * kSide + i] = {static_cast<s16>(-64 * i + 32 * j), 1, i < 64 ? world::kSand : world::kGrass};
    made->offsets[0]  = at(&made->model);
    made->model.solid = 16; // a metre
    made->model.top   = -512;
    // 10 m to the east and 10 m to the north of the middle: in chunk 8, 8.
    made->things[0]            = {(256 + 10) * 128, (256 + 10) * 128, static_cast<s16>(-64 * 66 + 32 * 66), 0, 0};
    made->chunks[8 * 16 + 8]   = {0, 1, 1, 0, 0, 0};
    return made;
}

void sums() {
    CHECK(turn(4000, 100) == 196 && turn(100, 4000) == -196 && turn(0, 2048) == -2048);
    CHECK(approach(5, 9, 3) == 8 && approach(8, 9, 3) == 9 && approach(5, -9, 3) == 2);
    for (const auto &[x, z] : {std::pair{3 * kMetre, 4 * kMetre}, {-300 * kMetre, 400 * kMetre}, {5, -12}, {0, 0}})
        CHECK(std::abs(length(x, z) - std::hypot(x, z)) <= 200 + std::hypot(x, z) / 2000);
    const Vector east = ahead(1024, kMetre);
    CHECK(east.x == kMetre && east.z == 0 && heading(east) == 1024);
    // Who looks to the east sees the east ahead, and the south on the right.
    gte::rotation(view(1024, 0));
    const Vector seen = gte::rotate(1000, 0, 0), right = gte::rotate(0, 0, -1000);
    CHECK(seen.z == 1000 && seen.x == 0 && right.x == 1000 && right.z == 0);
    // Who looks down sees the ground ahead.
    gte::rotation(view(0, 1024));
    CHECK(gte::rotate(0, 1000, 0).z == 1000);
    // What hangs down swings ahead about x; and turning about y is turning to a heading.
    gte::rotation(turned(512, 0, 0));
    CHECK(gte::rotate(0, 1000, 0).z > 600);
    gte::rotation(turned(0, 700, 0));
    const Vector one = gte::rotate(300, 20, 1000);
    gte::rotation(upright(700));
    const Vector other = gte::rotate(300, 20, 1000);
    CHECK(std::abs(one.x - other.x) <= 1 && one.y == other.y && std::abs(one.z - other.z) <= 1);
}

void grounds() {
    const auto made = make();
    world::start(&made->island);
    // It is a plane, so every place on it can be told.
    for (s32 x = -200; x < 200; x += 7)
        for (s32 z = -200; z < 200; z += 11) {
            const world::Floor floor = world::floor(x * kMetre + 77, z * kMetre + 991);
            const double       right = (-0.0625 * (x + 77 / 4096.0 + 256) + 0.03125 * (z + 991 / 4096.0 + 256)) * kMetre;
            CHECK(std::abs(floor.y - right) < 3);
            CHECK(floor.dx == -256 && floor.dz == 128);
        }
    CHECK(world::floor(-10 * kMetre, 0).kind == world::kSand && world::floor(10 * kMetre, 0).kind == world::kGrass);
    CHECK(world::floor(-900 * kMetre, 900 * kMetre).y == world::floor(-256 * kMetre, 256 * kMetre - 1).y);

    // Whoever is in the rock is put beside it, on the side where they are.
    const s32 y = world::height(10 * kMetre, 10 * kMetre);
    Vector    who = {10 * kMetre + kMetre / 2, y, 10 * kMetre};
    CHECK(world::push(who, kMetre / 4));
    CHECK(std::abs(who.x - (10 * kMetre + kMetre * 5 / 4)) < 200 && who.z == 10 * kMetre);
    CHECK(!world::push(who = {12 * kMetre, y, 10 * kMetre}, kMetre / 4));
    CHECK(!world::push(who = {10 * kMetre + 9, y - 3 * kMetre, 10 * kMetre}, kMetre / 4)); // above it
    world::hide(0, true);
    CHECK(!world::push(who = {10 * kMetre + 9, y, 10 * kMetre}, kMetre / 4));
    world::hide(0, false);
    CHECK(world::push(who, kMetre / 4));

    // The hill is in the way of who looks through it.
    const Vector low = {0, world::height(0, 0) - kMetre, 0}, high = {40 * kMetre, world::height(40 * kMetre, 0) - kMetre, 0};
    CHECK(world::clear(low, high) == 4096);
    CHECK(world::clear(low, {40 * kMetre, low.y, 0}) < 4096);
}

} // namespace

int main() {
    sums();
    grounds();
    return failures();
}
