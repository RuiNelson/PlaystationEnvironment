#include "game.hpp"

#include "engine/draw.hpp"

#include "hw/card.hpp"
#include "hw/pads.hpp"

#include "clib/text.h"

namespace menu {

namespace {

/// Slowly over the bay.
draw::Camera overBay(u32 step) {
    const s32 t = static_cast<s32>(step);
    return {{-times(ec_cosine(t * 2), 40 * kMetre), -7 * kMetre - times(ec_sine(t * 6), kMetre), -238 * kMetre}, 120 - times(ec_sine(t * 3), 260), 20};
}

/// Large letters: each point of the font is a square.
void large(s32 x, s32 y, const char *words, s32 size, u32 color) { text::large(x, y, words, size, color); }

/// Moves the choice with up and down, or a push of the stick.
u32 choose(u32 choice, u32 count) {
    static bool pushed;
    const s32   way = player::pressed(pads::kDown) || (player::input.z < -80 && !pushed) ? 1 : player::pressed(pads::kUp) || (player::input.z > 80 && !pushed) ? -1 : 0;
    pushed          = distance(player::input.z) > 80;
    if (way != 0)
        audio::play(kMoveSound, {.priority = 8});
    return (choice + count + static_cast<u32>(way)) % count;
}

void lines(const char *const *words, u32 count, u32 choice, s32 y) {
    for (u32 i = 0; i < count; ++i)
        text::centred(gpu::kWidth / 2, y + static_cast<s32>(i) * 15, words[i], i == choice ? text::kGold : text::kDim);
}

} // namespace

bool title() {
    static constexpr const char *kWithSaved[] = {"Continue", "New game"}, *kWithout[] = {"New game"};
    hours::turn(hours::kMorning, 0);
    talk::clear();
    creatures::clear();
    girl.act     = Girl::Still;
    girl.place.z = -400 * kMetre; // out of the way
    game::dim    = 255;
    world::settle(overBay(0).at);
    card::load();
    bool saved = false, asked = true;
    u32  choice = 0;
    audio::cue(phrases::kTitle);
    for (u32 step = 0;; ++step) {
        player::read();
        ++game::steps;
        hours::step();
        ambience::step();
        world::around(overBay(step).at);
        const card::News news = card::news();
        if (asked && news != card::News::Busy) {
            asked = false;
            saved = news == card::News::Loaded;
        }
        const u32 count = saved ? 2 : 1;
        choice          = choose(choice % count, count);
        if (step > 30 && !asked && (player::pressed(pads::kStart | pads::kCross) || player::robot())) {
            audio::play(kPickSound, {.priority = 8});
            for (s32 dim = 0; dim <= 255; dim += 9) {
                draw::begin(overBay(step));
                world::draw();
                draw::fade(static_cast<u32>(dim));
                draw::finish();
            }
            return saved && choice == 0;
        }
        game::dim = most(game::dim - 8, 0);
        draw::begin(overBay(step));
        audio::listen(draw::camera().at, draw::camera().heading);
        world::draw();
        large(gpu::kWidth / 2, 48, "LOST ISLAND", 3, 0x70D8F8);
        lines(saved ? kWithSaved : kWithout, count, choice, 150);
        text::centred(gpu::kWidth / 2, 214, "Cross: choose", text::kDim);
        draw::fade(static_cast<u32>(game::dim));
        draw::finish();
    }
}

bool pause() {
    static constexpr const char *kLines[] = {"Go on", "Leave the game"};
    u32 choice = 0;
    audio::pause(true);
    audio::play(kPickSound, {.priority = 8});
    for (bool first = true;; first = false) {
        player::read();
        choice = choose(choice, 2);
        if (!first && (player::pressed(pads::kStart) || player::pressed(pads::kCross)))
            break;
        draw::begin(game::follower.camera());
        world::draw();
        creatures::draw();
        girl.draw();
        large(gpu::kWidth / 2, 40, "PAUSE", 2, 0x70D8F8);
        lines(kLines, 2, choice, 84);
        s32 y = 130;
        const auto line = [&](const char *button, const char *what) {
            text::write(92, y, button, text::kGold);
            text::write(156, y, what);
            y += 11;
        };
        if (progress.has(Progress::kStick))
            line("Square", "strike");
        line("Cross", "roll away");
        if (progress.has(Progress::kLight))
            line("Circle", "Light");
        line("Triangle", "use, take, rest");
        line("L2", "watch an enemy");
        char amber[32];
        const u32 found = (progress.flags / Progress::kAmber1 & 1) + (progress.flags / Progress::kAmber2 & 1) + (progress.flags / Progress::kAmber3 & 1);
        ec_format(amber, sizeof amber, "Amber: %u of 3", found);
        if (progress.has(Progress::kLight))
            text::centred(gpu::kWidth / 2, 206, amber, text::kDim);
        draw::box(0, 0, gpu::kWidth, gpu::kHeight, 0, true);
        draw::finish();
    }
    audio::pause(false);
    return choice == 0;
}

} // namespace menu
