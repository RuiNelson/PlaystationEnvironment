#include "engine/sparks.hpp"

#include "engine/draw.hpp"

namespace sparks {

namespace {

constexpr u32 kMost = 72;

struct Spark {
    Vector at;
    s16    vx, vy, vz;
    u8     left;
    Kind   kind;
};
struct State {
    Spark     all[kMost];
    u32       next;
    ec_random dice;
} state;

} // namespace

void start() {
    state = {};
    ec_random_start(&state.dice, 99);
}

void burst(const Vector &at, u32 count, s32 speed, const Kind &kind) {
    for (; count != 0; --count) {
        Spark &spark = state.all[state.next];
        state.next   = state.next + 1 == kMost ? 0 : state.next + 1;
        const auto any = [](s32 most) { return static_cast<s16>(static_cast<s32>(ec_random_below(&state.dice, 4096)) * most / 2048 - most); };
        spark = {at, any(speed), static_cast<s16>(any(speed) - speed / 2), any(speed), static_cast<u8>(kind.life / 2 + ec_random_below(&state.dice, kind.life)), kind};
    }
}

void step() {
    for (Spark &spark : state.all)
        if (spark.left != 0) {
            --spark.left;
            spark.at = spark.at + Vector{spark.vx, spark.vy, spark.vz};
            spark.vy = static_cast<s16>(spark.vy + spark.kind.weight);
        }
}

void draw() {
    for (const Spark &spark : state.all) {
        if (spark.left == 0)
            continue;
        s32 x, y, depth;
        if (!draw::project(spark.at, x, y, depth) || depth > 40 * 256 || gpu::full(16))
            continue;
        const s32 size = limit(spark.kind.size * 2 * draw::kLens / depth * least<s32>(spark.left, 6) / 6, 1, 24);
        u32 *const p = gpu::add(5, draw::kMain + least(static_cast<u32>(depth) * 4 >> draw::kNearer, draw::kMains - 1));
        p[0]         = spark.kind.bright ? 0xE1000620 : 0xE1000600;
        p[1]         = (spark.kind.bright ? 0x62000000 : 0x60000000) | spark.kind.color;
        p[2]         = static_cast<u32>(y - size / 2) << 16 | (static_cast<u32>(x - size / 2) & 0xFFFF);
        p[3]         = static_cast<u32>(size) << 16 | static_cast<u32>(size);
        p[4]         = 0xE1000600;
    }
}

} // namespace sparks
