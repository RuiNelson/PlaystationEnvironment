// The elementary library, against the PC's own.

#include "clib/memory.h"
#include "clib/numbers.h"
#include "clib/text.h"

#include "check.hpp"

#include <cmath>
#include <numbers>
#include <string>

namespace {

template <typename... Values>
std::string written(u32 size, const char *format, Values... values) {
    char text[64];
    const u32 length = ec_format(text, size, format, values...);
    CHECK(length == std::string(text).size());
    return text;
}

void texts() {
    CHECK(written(64, "plain %d", 1) == "plain 1");
    CHECK(written(64, "%d %d %u", 0, -15, 4000000000u) == "0 -15 4000000000");
    CHECK(written(64, "%d", -2147483647 - 1) == "-2147483648");
    CHECK(written(64, "%5d|%05d|%04x|%3u", -42, -42, 0xBEu, 12345u) == "  -42|-0042|00be|12345");
    CHECK(written(64, "%s and %4s, %c%%", "one", "two", 'x') == "one and  two, x%");
    CHECK(written(5, "%d", 1234567) == "1234");
    CHECK(written(1, "%s", "nothing").empty());
    char copy[4];
    CHECK(ec_copy(copy, "abcdef", 4) == 3 && std::string(copy) == "abc");
    CHECK(ec_compare("abc", "abc") == 0 && ec_compare("ab", "abc") < 0 && ec_compare("b", "abc") > 0);
    CHECK(ec_length("") == 0 && ec_length("four") == 4);
}

void numbers() {
    double worst = 0, worstAngle = 0;
    for (s32 a = -5000; a < 5000; ++a) {
        worst = std::max(worst, std::abs(ec_sine(a) - std::sin(a * std::numbers::pi / 2048) * 4096));
        worst = std::max(worst, std::abs(ec_cosine(a) - std::cos(a * std::numbers::pi / 2048) * 4096));
    }
    CHECK(worst < 1.1);
    for (s32 length : {30, 4000, 90000, 100000000})
        for (s32 a = 0; a < 4096; a += 3) {
            const double turn = a * std::numbers::pi / 2048;
            const s32    x = static_cast<s32>(std::lround(std::cos(turn) * length)), y = static_cast<s32>(std::lround(std::sin(turn) * length));
            const double right = std::atan2(y, x) / (2 * std::numbers::pi) * 4096;
            worstAngle         = std::max(worstAngle, std::abs(std::remainder(ec_angle(y, x) - right, 4096.0)));
        }
    CHECK(worstAngle < 1.1);
    CHECK(ec_angle(0, 0) == 0 && ec_angle(0, -5) == 2048 && ec_angle(5, 0) == 1024 && ec_angle(-5, 0) == 3072);
    for (u32 value : {0u, 1u, 2u, 3u, 4u, 99u, 100u, 65535u, 65536u, 4294967295u})
        CHECK(ec_root(value) == static_cast<u32>(std::sqrt(static_cast<double>(value))));
    ec_random dice;
    ec_random_start(&dice, 0);
    u32 seen[6] = {};
    for (int i = 0; i < 6000; ++i)
        ++seen[ec_random_below(&dice, 6)];
    for (const u32 count : seen)
        CHECK(count > 850 && count < 1150);
}

void arenas() {
    alignas(16) u8 room[256];
    ec_arena       arena;
    ec_arena_start(&arena, room, sizeof room);
    u8 *const first = static_cast<u8 *>(ec_arena_take(&arena, 5));
    first[0]        = 7;
    const u32 mark  = ec_arena_mark(&arena);
    CHECK(mark == 16);
    CHECK(ec_arena_take(&arena, 240) == room + 16);
    CHECK(ec_arena_take(&arena, 1) == nullptr && ec_arena_take(&arena, 0xFFFFFFFF) == nullptr);
    room[16] = 9;
    ec_arena_release(&arena, mark);
    CHECK(ec_arena_left(&arena) == 240 && arena.most == 256 && first[0] == 7);
    CHECK(static_cast<u8 *>(ec_arena_take(&arena, 1))[0] == 0);
}

} // namespace

int main() {
    texts();
    numbers();
    arenas();
    return failures();
}
