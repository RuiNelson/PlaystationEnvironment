// The engine's sums, the ground and what stands on it, and what comes from the disc, without a console.

#include "engine/packs.hpp"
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
void     hw::breathe() { hw::sleep(); }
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
void     hw::finished(u32, u32, u32) {}
void     hw::stepped(u32) {}
void     hw::leave(const void *) {}
void     hw::note(s32, s32, s32, s32, s32, s32) {}

/// A disc of which the test says when something comes.
namespace {
struct FakeDisc {
    std::vector<u8>         data;
    std::vector<disc::Part> parts;
    std::vector<u32>        begun;  ///< sectors at which reading began
    u32                     sector = 0, there = 0;

    /// The next part is there.
    void arrive() {
        const disc::Part &part = parts[there++];
        std::memcpy(part.to, &data[sector * disc::kSector], part.sectors * disc::kSector);
        sector += part.sectors;
    }
    void arriveAll() {
        while (there < parts.size())
            arrive();
    }
} drive;
} // namespace

void disc::start() {}
void disc::onInterrupt() {}
bool disc::find(const char *, File &file) {
    file = {0, static_cast<u32>(drive.data.size())};
    return true;
}
void disc::begin(u32 sector, const Part *parts, u32 count) {
    CHECK(!busy());
    drive.parts.assign(parts, parts + count);
    drive.sector = sector;
    drive.there  = 0;
    drive.begun.push_back(sector);
}
u32   disc::arrived() { return drive.there; }
bool  disc::busy() { return drive.there < drive.parts.size(); }
void *disc::load(const char *, u32 *) { return nullptr; }
/// Whoever waits gets one part after the other.
void hw::sleep() {
    if (disc::busy())
        drive.arrive();
}

namespace {

constexpr s32 kSide = Region::kSide;

/// How many bytes a region has here: the ground, and a rock in one of them.
constexpr u32 kRegionSize = disc::kSector;

/// An island that rises to the east by a quarter of a metre a cell and falls to the north by an
/// eighth, with one round rock in it.
struct Made {
    Island         island{};
    u32            palette[256]{};
    Ground         far[(world::kChunks + 1) * (world::kChunks + 1)]{};
    Island::Bounds bounds[world::kChunks * world::kChunks]{};
    Island::Entry  regions[world::kRegions * world::kRegions]{};
    Island::Kind   kinds[1]{};
    u32            offsets[1]{};
    Model          model{};
};

std::unique_ptr<Made> make() {
    auto       made = std::make_unique<Made>();
    const auto at   = [&](const void *part) { return static_cast<u32>(static_cast<const u8 *>(part) - reinterpret_cast<const u8 *>(made.get())); };
    made->island    = {at(made->palette), at(made->far), at(made->bounds), at(made->regions), at(made->kinds), at(made->offsets), 1, 1};
    const auto corner = [](s32 i, s32 j) { return Ground{static_cast<s16>(-64 * i + 32 * j), 1, static_cast<u8>(i < 64 ? world::kSand : world::kGrass)}; };
    for (s32 j = 0; j <= world::kChunks; ++j)
        for (s32 i = 0; i <= world::kChunks; ++i)
            made->far[j * (world::kChunks + 1) + i] = corner(i * 8, j * 8);
    made->offsets[0]  = at(&made->model);
    made->kinds[0]    = {0x7FFF, 0x7FFF, 255, 0, 0};
    made->model.solid = 16; // a metre
    made->model.top   = -512;
    drive             = {};
    drive.data.resize(world::kRegions * world::kRegions * kRegionSize);
    for (s32 rz = 0; rz < world::kRegions; ++rz)
        for (s32 rx = 0; rx < world::kRegions; ++rx) {
            const u32 number      = static_cast<u32>(rz * world::kRegions + rx);
            made->regions[number] = {static_cast<u16>(number), 1, 0};
            Region &region        = *reinterpret_cast<Region *>(&drive.data[number * kRegionSize]);
            for (s32 j = 0; j < kSide; ++j)
                for (s32 i = 0; i < kSide; ++i)
                    region.ground[j * kSide + i] = corner(rx * 16 + i, rz * 16 + j);
            region.first = number;
            if (rx == 4 && rz == 4) { // 10 m to the east and to the north of the middle
                region.count     = 1;
                region.chunks[0] = {0, 1, 1, 0};
                const Thing rock = {10 * 512 | 10 * 512 << 16, static_cast<s16>(-64 * 66 + 32 * 66), 0, 0};
                std::memcpy(&region + 1, &rock, sizeof rock);
            }
        }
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
    stream::start();
    world::start(&made->island, {0, 0});
    // It is a plane, so every place on it can be told.
    for (s32 x = -200; x < 200; x += 7)
        for (s32 z = -200; z < 200; z += 11) {
            world::around({x * kMetre, 0, z * kMetre});
            const world::Floor floor = world::floor(x * kMetre + 77, z * kMetre + 991);
            const double       right = (-0.0625 * (x + 77 / 4096.0 + 256) + 0.03125 * (z + 991 / 4096.0 + 256)) * kMetre;
            CHECK(std::abs(floor.y - right) < 3);
            CHECK(floor.dx == -256 && floor.dz == 128);
        }
    CHECK(world::missing().asked == 0);
    world::settle({0, 0, 0});
    CHECK(world::floor(-10 * kMetre, 0).kind == world::kSand && world::floor(10 * kMetre, 0).kind == world::kGrass);

    // Whoever is in the rock is put beside it, on the side where they are.
    const s32 y = world::height(10 * kMetre, 10 * kMetre);
    Vector    who = {10 * kMetre + kMetre / 2, y, 10 * kMetre};
    CHECK(world::push(who, kMetre / 4));
    CHECK(std::abs(who.x - (10 * kMetre + kMetre * 5 / 4)) < 200 && who.z == 10 * kMetre);
    CHECK(!world::push(who = {12 * kMetre, y, 10 * kMetre}, kMetre / 4));
    CHECK(!world::push(who = {10 * kMetre + 9, y - 3 * kMetre, 10 * kMetre}, kMetre / 4)); // above it
    constexpr u32 kRock = 4 * world::kRegions + 4; // each region here has one number
    world::hide(kRock, true);
    CHECK(!world::push(who = {10 * kMetre + 9, y, 10 * kMetre}, kMetre / 4));
    world::hide(kRock, false);
    CHECK(world::push(who, kMetre / 4));

    // The hill is in the way of who looks through it.
    const Vector low = {0, world::height(0, 0) - kMetre, 0}, high = {40 * kMetre, world::height(40 * kMetre, 0) - kMetre, 0};
    CHECK(world::clear(low, high) == 4096);
    CHECK(world::clear(low, {40 * kMetre, low.y, 0}) < 4096);
}

std::vector<u32> told; ///< in the order in which it came
void             tell(u32 what) { told.push_back(what); }

void streams() {
    drive = {};
    drive.data.resize(64 * disc::kSector);
    std::vector<u32> room(16 * disc::kSector / 4);
    stream::start();
    told.clear();
    const disc::File file = {0, 0};
    const auto       ask  = [&](u32 from, u32 sectors, stream::Haste haste) { CHECK(stream::read(file, from, sectors, room.data(), haste, tell, from)); };
    // Neighbours come in one go, however they were asked for; what is needed now comes before all others.
    ask(20, 2, stream::Haste::Later);
    ask(12, 1, stream::Haste::Soon);
    ask(10, 2, stream::Haste::Soon);
    ask(40, 1, stream::Haste::Now);
    ask(13, 1, stream::Haste::Later);
    stream::step();
    CHECK(drive.begun == std::vector<u32>{40} && told.empty());
    stream::step(); // nothing yet, and nothing else begins
    CHECK(drive.begun.size() == 1);
    drive.arriveAll();
    stream::step();
    CHECK(told == std::vector<u32>{40});
    CHECK((drive.begun == std::vector<u32>{40, 10}) && drive.parts.size() == 3);
    // Each is told of as it comes.
    drive.arrive();
    stream::step();
    CHECK((told == std::vector<u32>{40, 10}));
    // Meanwhile somebody else becomes important.
    ask(50, 1, stream::Haste::Later);
    stream::hasten(tell, 50, stream::Haste::Now);
    drive.arriveAll();
    stream::step();
    CHECK((told == std::vector<u32>{40, 10, 12, 13}) && drive.begun.back() == 50);
    drive.arriveAll();
    stream::step();
    CHECK(drive.begun.back() == 20 && !stream::idle());
    drive.arriveAll();
    stream::step();
    CHECK(stream::idle() && told.back() == 20 && stream::figures().sectors == 8 && stream::figures().places == 4 && stream::figures().waits == 0);
    // There is an end to what can wait.
    u32 asked = 0;
    while (stream::read(file, 0, 1, room.data(), stream::Haste::Soon, tell, 0))
        ++asked;
    CHECK(asked >= 40);
}

void regions() {
    const auto made = make();
    stream::start();
    world::start(&made->island, {0, 0});
    // Who arrives gets all that is around: here in the corner of the island, where that is less.
    world::settle({-250 * kMetre, 0, -250 * kMetre});
    CHECK(stream::figures().waits == 1 && stream::figures().sectors == 9);
    CHECK(world::floor(-140 * kMetre, -140 * kMetre).dx == -256 && world::missing().asked == 0);
    // Farther away the ground is a guess, but not far from the truth.
    const s32 guess = world::floor(200 * kMetre, 200 * kMetre).y;
    CHECK(world::missing().asked == 1 && std::abs(guess - (-64 * 114 + 32 * 114) * 16) < 6 * kMetre);

    // Walking on, the next ones are asked for long before they are needed: with a disc that needs a
    // second for each, nobody has to wait. 15 cm a step, 30 steps a second.
    for (s32 step = 0; step < 3000; ++step) {
        world::around({-250 * kMetre + step * kMetre * 15 / 100, 0, -250 * kMetre + step * kMetre * 10 / 100});
        if (step % 30 == 0 && disc::busy())
            drive.arrive();
    }
    CHECK(stream::figures().waits == 1);
    // When the disc stands still that long the game waits for what it needs, and then has it.
    const u32 begun = static_cast<u32>(drive.begun.size());
    for (s32 step = 0; step < 1400; ++step)
        world::around({200 * kMetre - step * kMetre * 15 / 100, 0, 50 * kMetre});
    CHECK(stream::figures().waits > 1 && drive.begun.size() > begun);
    CHECK(world::missing().asked == 1);
    // To and fro over an edge between two regions nothing comes or goes.
    world::settle({0, 0, 0});
    const u32 before = stream::figures().sectors;
    for (s32 step = 0; step < 200; ++step)
        world::around({(step % 16 - 8) * kMetre, 0, (step % 10 - 5) * kMetre});
    CHECK(stream::figures().sectors == before);
}

void bundles() {
    // Four packs of a sector or two, each with two things in it: its number, and ten more.
    drive = {};
    drive.data.resize(8 * disc::kSector);
    u32 *const head = reinterpret_cast<u32 *>(drive.data.data());
    head[0]         = 4;
    const u32 from[4] = {1, 2, 4, 5}, sectors[4] = {1, 2, 1, 1};
    for (u32 i = 0; i < 4; ++i) {
        head[1 + i]     = from[i] | sectors[i] << 16;
        u32 *const pack = reinterpret_cast<u32 *>(&drive.data[from[i] * disc::kSector]);
        pack[0] = 2, pack[1] = 12, pack[2] = 16, pack[3] = i, pack[4] = i + 10;
    }
    stream::start();
    static constexpr const char *kFiles[]  = {"PACKS.BIN"};
    static constexpr u8          kPlaces[] = {1, 2};
    packs::start(kFiles, 1, kPlaces, 2);
    const auto come = [] {
        for (u32 i = 0; i < 6; ++i) {
            stream::step();
            drive.arriveAll();
        }
    };
    const auto number = [](u32 pack, u32 which) { return *static_cast<const u32 *>(packs::item(pack, which)); };
    CHECK(packs::item(0, 0) == nullptr && !packs::has(1));
    packs::want(0b0011);
    CHECK(!packs::has(0b0011));
    come();
    CHECK(packs::has(0b0011) && number(0, 0) == 0 && number(0, 1) == 10 && number(1, 1) == 11 && packs::item(0, 2) == nullptr);
    // What nobody wants stays, until its place is needed.
    packs::want(0b0010);
    come();
    CHECK(packs::has(0b0011));
    const u32 version = packs::version();
    packs::want(0b0110);
    CHECK(packs::item(0, 0) == nullptr && packs::version() != version);
    come();
    CHECK(packs::has(0b0110) && number(2, 0) == 2 && number(1, 0) == 1);
    // A pack too many has to wait, and the others stay.
    packs::want(0b1110);
    come();
    CHECK(packs::has(0b0110) && !packs::has(0b1000));
    packs::want(0b1010);
    come();
    CHECK(packs::has(0b1010) && number(3, 1) == 13);
}

} // namespace

int main() {
    sums();
    grounds();
    streams();
    regions();
    bundles();
    return failures();
}
