// The pelican: a ride through a town, to try everything a PlayStation has.

#include "disc.hpp"
#include "draw.hpp"
#include "film.hpp"
#include "hud.hpp"
#include "ports.hpp"
#include "scene.hpp"
#include "sound.hpp"
#include "system.hpp"

namespace {

struct State {
    bool         paused, details, help;
    u32          choice;
    sound::Music music;
    const char  *message;
    u32          messageLeft;
    u32          fields, second, missedBefore;
    u32          rate;
    hw::Load     load, highest;
} state;

void say(const char *message) {
    state.message     = message;
    state.messageLeft = 150;
}

void moveCamera(const ports::Pad &pad) {
    scene::Aim &aim  = scene::aim();
    const auto  held = [&pad](u16 button) { return (pad.held & button) != 0 ? 1 : 0; };
    // The nearer the view, the slower.
    const s32 slow = limit(aim.field * 4096 / 640, 1600, 5000);
    aim.yaw += times(24, slow) * (held(ports::kLeft) - held(ports::kRight)) - times(pad.rightX, slow) / 4;
    aim.pitch += times(14, slow) * (held(ports::kUp) - held(ports::kDown)) + times(pad.rightY, slow) / 7;
    aim.distance += 220 * (held(ports::kL2) - held(ports::kR2)) + pad.leftY * 2;
    aim.height += pad.leftX / 2;
    aim.field += 5 * (held(ports::kL1) - held(ports::kR1));
    if (aim.view == scene::View::Tour && (pad.held & (ports::kLeft | ports::kRight | ports::kUp | ports::kDown)) != 0)
        aim.view = scene::View::Follow;
    if ((pad.pressed & ports::kSquare) != 0) {
        static constexpr const char *kNames[] = {"CAMERA: YOURS", "CAMERA: TOUR", "CAMERA: IN THE SQUARE"};
        aim.view = static_cast<scene::View>((static_cast<u32>(aim.view) + 1) % static_cast<u32>(scene::View::Count));
        say(kNames[static_cast<u32>(aim.view)]);
    }
    if ((pad.pressed & ports::kCircle) != 0)
        aim = scene::kFirstAim;
    scene::limitAim(aim);
}

void card() {
    ports::Saved      saved{};
    const ports::Card news = ports::card(&saved);
    switch (news) {
        case ports::Card::Saved:       say("CAMERA SAVED"); break;
        case ports::Card::Full:        say("THE MEMORY CARD IS FULL"); break;
        case ports::Card::Unformatted: say("THE MEMORY CARD IS NOT FORMATTED"); break;
        case ports::Card::Failed:      say("THE MEMORY CARD CANNOT BE READ"); break;
        case ports::Card::None:        say("NO MEMORY CARD"); break;
        case ports::Card::Loaded: {
            scene::Aim aim = {saved.yaw, saved.pitch, saved.distance, saved.view, saved.height, static_cast<scene::View>(saved.mode)};
            scene::limitAim(aim);
            scene::aim() = aim;
            say("CAMERA FROM THE MEMORY CARD");
            break;
        }
        default: break;
    }
}

void menu(const ports::Pad &pad) {
    if ((pad.pressed & (ports::kLeft | ports::kRight)) != 0) {
        const u32 step = (pad.pressed & ports::kRight) != 0 ? 1 : 2;
        const auto before = state.music;
        // The drive stops at once, and does so before the SPU begins.
        state.music       = static_cast<sound::Music>((static_cast<u32>(state.music) + step) % 3);
        if (before == sound::Music::Disc)
            disc::stop();
        sound::play(state.music);
    }
}

void showBar(s32 y, const char *name, u32 value, u32 highest) {
    const u32 part = value * 100 / 263;
    hud::number(84, y, part, 3);
    hud::text(108, y, "%");
    hud::text(24, y, name);
    const s32 width = static_cast<s32>(least(value, 263u)) * 3 / 4;
    hud::box(128 + static_cast<s32>(least(highest, 263u)) * 3 / 4, y + 2, 2, 12, 0xFFFFFF, false);
    hud::box(128, y + 4, width, 8, part < 75 ? 0x50C050 : part < 95 ? 0x30B0E0 : 0x3030E0, false);
    hud::box(128, y + 4, 263 * 3 / 4, 8, 0x303030, true);
}

void overlay() {
    if (state.details) {
        showBar(416, "CPU", state.load.cpu, state.highest.cpu);
        showBar(434, "GPU", state.load.gpu, state.highest.gpu);
        hud::number(344, 416, state.rate, 2);
        hud::text(368, 416, "FIELDS A SECOND, 640X480");
        const draw::Counters counters = draw::counters();
        hud::number(344, 434, counters.faces, 4);
        hud::text(384, 434, "FACES");
        hud::number(440, 434, counters.points, 4);
        hud::text(480, 434, "POINTS");
        hud::number(544, 434, static_cast<u32>(scene::aim().field) * 360 / 4096, 3);
        hud::text(576, 434, "FOV");
        hud::number(576, 416, scene::detail(), 1);
    }
    if (state.paused) {
        static constexpr const char *kMusic[] = {"MUSIC < DISC >", "MUSIC < SPU >", "MUSIC < NONE >"};
        hud::text(320 - hud::widthOf("PAUSED") / 2, 200, "PAUSED");
        const char *const line = kMusic[static_cast<u32>(state.music)];
        hud::text(320 - hud::widthOf(line) / 2, 224, line, 0x40C0E0);
    } else if (state.help) {
        static constexpr const char *kLines[] = {"D-PAD, RIGHT STICK   TURN", "L1 R1   FIELD OF VIEW", "L2 R2   DISTANCE", "CROSS   BELL",
                                                 "SQUARE   CAMERA", "CIRCLE   CAMERA BACK", "TRIANGLE   METERS", "SELECT   SAVE CAMERA", "START   PAUSE"};
        s32 y = 32;
        for (const char *line : kLines) {
            hud::text(32, y, line);
            y += 18;
        }
    }
    if (state.messageLeft != 0) {
        --state.messageLeft;
        hud::text(320 - hud::widthOf(state.message) / 2, 384, state.message, 0x60D0F0);
    }
}

void measure() {
    state.load        = video::load();
    state.highest.cpu = most(state.highest.cpu, state.load.cpu);
    state.highest.gpu = most(state.highest.gpu, state.load.gpu);
    ++state.fields;
    scene::budget(state.load.cpu, state.load.gpu);
    if (video::field() - state.second >= 60) {
        state.rate         = 60 - least(video::missed() - state.missedBefore, 60u);
        state.missedBefore = video::missed();
        state.second       = video::field();
        state.highest      = state.load;
    }
}

} // namespace

void game::run() {
    state = {};
    video::start();
    hud::start();
    hud::loading("PELICAN");
    ports::start();
    disc::start();
    sound::start();
    film::start();
    scene::start();
    film::playOpening();

    ports::loadCamera();
    sound::play(state.music);
    state.details = true;
    state.help    = true;
    scene::step(true);
    // The first list, before anything shows.
    scene::build();
    const u32 first = draw::finish();
    video::showScene();
    video::submit(first);
    state.second = video::field();
    for (u32 count = 0;; ++count) {
        video::waitUntilTaken();
        hw::mark(0);
        const ports::Pad pad = ports::read();
        if (state.help && (count > 480 || (pad.pressed & ~u32{ports::kSelect}) != 0))
            state.help = false;
        if ((pad.pressed & ports::kStart) != 0) {
            state.paused = !state.paused;
            sound::quiet(state.paused);
        }
        if (state.paused)
            menu(pad);
        if (!state.paused || (pad.held & (ports::kLeft | ports::kRight)) == 0)
            moveCamera(pad);
        if ((pad.pressed & ports::kTriangle) != 0)
            state.details = !state.details;
        if ((pad.pressed & ports::kSelect) != 0) {
            const scene::Aim &aim = scene::aim();
            ports::saveCamera({aim.yaw, aim.pitch, aim.distance, aim.field, aim.height, static_cast<s32>(aim.view)});
        }
        if ((pad.pressed & ports::kCross) != 0 && !state.paused) {
            sound::bell();
            ports::shake(120, 14);
        }
        if ((pad.pressed & ports::kCross) != 0 && !state.paused && !sound::croaking()) {
            sound::croak();
            scene::speak();
        }
        card();
        scene::step(!state.paused);
        const scene::Sounds sounds = scene::sounds();
        sound::around(state.paused ? 0 : 700, sounds.fountain);
        if (sounds.gull)
            sound::gull(sounds.gullPan);
        scene::build();
        measure();
        overlay();
        hw::mark(7);
        video::submit(draw::finish());
    }
}
