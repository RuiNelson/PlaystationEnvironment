// Pads and host input beyond what the recordings cover: configuration, SDL's
// events and a virtual gamepad, remote control, motors.

#include "config/controls/ControlsConfigUI.hpp"
#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"
#include "support/Offline.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <thread>
#include <utility>
#include <vector>

namespace {

void key(SDL_Scancode code, bool down) {
    SDL_Event event{};
    event.type         = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = code;
    event.key.key      = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
    event.key.down     = down;
    SDL_PushEvent(&event);
    SDL_PumpEvents();
    while (SDL_PollEvent(&event)) {
    }
}

void configurationFile() {
    std::filesystem::remove("controls.yaml");
    const ControlsConfigStore defaults = ControlsConfigStore::defaults();
    CHECK(ControlsConfigStore{}.player1 == defaults.player1); // no file
    ControlsConfigStore changed = defaults;
    changed.player1.pad           = PadKind::Digital;
    changed.player1.analogAtStart = true;
    changed.player1.keyboardBindings = {"Cross@Space"};
    changed.player2.enabled       = false;
    changed.player2.gamepadGuid   = "0123";
    CHECK(changed.save());
    const ControlsConfigStore loaded;
    CHECK(loaded.player1 == changed.player1);
    CHECK(loaded.player2 == changed.player2);

    // What is missing comes from the defaults, and a broken file is all missing.
    std::ofstream("controls.yaml") << "player1:\n  rumble: false\n";
    const ControlsConfigStore partial;
    CHECK(!partial.player1.rumble);
    CHECK(partial.player1.keyboardBindings == defaults.player1.keyboardBindings);
    CHECK(partial.player2 == defaults.player2);
    std::ofstream("controls.yaml") << "player1: [unfinished\n";
    CHECK(ControlsConfigStore{}.player1 == defaults.player1);
    std::ofstream("controls.yaml") << "player1:\n  enabled: perhaps\n";
    CHECK(ControlsConfigStore{}.player1 == defaults.player1);
    std::filesystem::remove("controls.yaml");
}

void keyboard() {
    Controllers controllers;
    controllers.setConfiguration(ControlsConfigStore::defaults());
    controllers.open();
    CHECK(controllers.state(0).connected);
    key(SDL_SCANCODE_X, true);
    key(SDL_SCANCODE_UP, true);
    CHECK_EQUAL(controllers.state(0).buttons, padBit(PadButton::Cross) | padBit(PadButton::Up));
    CHECK_EQUAL(controllers.state(1).buttons, 0);
    key(SDL_SCANCODE_DOWN, true); // no pad can press both
    CHECK_EQUAL(controllers.state(0).buttons, padBit(PadButton::Cross));
    key(SDL_SCANCODE_UP, false);
    CHECK_EQUAL(controllers.state(0).buttons, padBit(PadButton::Cross) | padBit(PadButton::Down));

    key(SDL_SCANCODE_B, true);
    CHECK(controllers.takeAnalogPress(0));
    CHECK(!controllers.takeAnalogPress(0));
    key(SDL_SCANCODE_B, true); // held, not pressed again
    key(SDL_SCANCODE_B, false);
    CHECK(!controllers.takeAnalogPress(0));
    CHECK(!controllers.takeAnalogPress(1));

    controllers.setPhysicalInputEnabled(false);
    CHECK(!controllers.state(0).connected);
    controllers.setPhysicalInputEnabled(true);
    CHECK_EQUAL(controllers.state(0).buttons, 0); // let go

    controllers.beginInputCapture();
    CHECK(controllers.inputCapturePending());
    key(SDL_SCANCODE_SPACE, true);
    CHECK(!controllers.inputCapturePending());
    const auto captured = controllers.consumeCapturedInput();
    CHECK(captured && captured->device == CapturedInput::Device::Keyboard && captured->name == "Space");
    CHECK(!controllers.consumeCapturedInput());
    controllers.beginInputCapture(10'000);
    key(SDL_SCANCODE_RETURN, true);
    key(SDL_SCANCODE_RETURN, false); // not for long enough
    CHECK(controllers.inputCapturePending());
    CHECK(!controllers.consumeCapturedInput());

    // Every default binding means something.
    for (const PlayerConfiguration &player : {ControlsConfigStore::defaults().player1, ControlsConfigStore::defaults().player2}) {
        CHECK_EQUAL(player.keyboardBindings.size(), controlNames().size());
        CHECK_EQUAL(player.gamepadBindings.size(), controlNames().size());
        for (const std::string &binding : player.keyboardBindings)
            CHECK(SDL_GetScancodeFromName(binding.substr(binding.find('@') + 1).c_str()) != SDL_SCANCODE_UNKNOWN);
    }
}

/// A gamepad that only exists here.
struct VirtualGamepad {
    static inline Uint16 low = 0, high = 0;

    SDL_JoystickID id = 0;
    SDL_Joystick  *joystick = nullptr;

    explicit VirtualGamepad(const char *name) {
        SDL_VirtualJoystickDesc description;
        SDL_INIT_INTERFACE(&description);
        description.type        = SDL_JOYSTICK_TYPE_GAMEPAD;
        description.name        = name;
        description.vendor_id   = 0x1234;
        description.product_id  = static_cast<Uint16>(SDL_strlen(name));
        description.naxes       = SDL_GAMEPAD_AXIS_COUNT;
        description.nbuttons    = SDL_GAMEPAD_BUTTON_COUNT;
        description.axis_mask   = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        description.button_mask = 0x7FFF;
        description.Rumble      = [](void *, Uint16 slow, Uint16 fast) {
            low  = slow;
            high = fast;
            return true;
        };
        id = SDL_AttachVirtualJoystick(&description);
        CHECK(id != 0);
        joystick = SDL_OpenJoystick(id);
        CHECK(joystick != nullptr);
    }
    ~VirtualGamepad() {
        SDL_CloseJoystick(joystick);
        SDL_DetachVirtualJoystick(id);
    }
    void button(SDL_GamepadButton which, bool down) {
        SDL_SetJoystickVirtualButton(joystick, which, down);
        settle();
    }
    void axis(SDL_GamepadAxis which, Sint16 value) {
        SDL_SetJoystickVirtualAxis(joystick, which, value);
        settle();
    }
    static void settle() {
        SDL_Event event;
        SDL_UpdateJoysticks();
        while (SDL_PollEvent(&event)) {
        }
    }
};

void gamepads() {
    Controllers controllers;
    controllers.setConfiguration(ControlsConfigStore::defaults());
    controllers.open();
    if (!Controllers::availableGamepads().empty()) {
        std::cerr << "a gamepad is connected: skipping the virtual ones\n";
        return;
    }
    {
        VirtualGamepad first("one");
        VirtualGamepad::settle();
        first.button(SDL_GAMEPAD_BUTTON_SOUTH, true);
        first.axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 20000);
        first.axis(SDL_GAMEPAD_AXIS_LEFTX, -32768);
        first.axis(SDL_GAMEPAD_AXIS_RIGHTY, 32767);
        PadState state = controllers.state(0);
        // The stick is the D-pad too, until the pad has sticks to show.
        CHECK_EQUAL(state.buttons, padBit(PadButton::Cross) | padBit(PadButton::L2) | padBit(PadButton::Left));
        CHECK_EQUAL(state.leftX, 0x00);
        CHECK_EQUAL(state.leftY, 0x80);
        CHECK_EQUAL(state.rightY, 0xFF);
        controllers.setStickAsDirections(0, false);
        first.axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
        CHECK_EQUAL(controllers.state(0).buttons, padBit(PadButton::Cross));

        // The second gamepad goes to the second player, unless asked for.
        VirtualGamepad second("other");
        VirtualGamepad::settle();
        second.button(SDL_GAMEPAD_BUTTON_START, true);
        CHECK_EQUAL(controllers.state(1).buttons, padBit(PadButton::Start));
        ControlsConfigStore named = ControlsConfigStore::defaults();
        for (const AvailableGamepad &available : Controllers::availableGamepads())
            if (available.id == second.id)
                named.player1.gamepadGuid = available.guid;
        controllers.setConfiguration(named);
        CHECK_EQUAL(controllers.state(0).buttons, padBit(PadButton::Start));
        CHECK_EQUAL(controllers.state(1).buttons, padBit(PadButton::Cross) | padBit(PadButton::Left));

        controllers.rumble(1, true, 0x80);
        controllers.update();
        CHECK_EQUAL(VirtualGamepad::low, 0x8080);
        CHECK_EQUAL(VirtualGamepad::high, 0xFFFF);
        controllers.rumble(1, false, 0);
        controllers.update();
        CHECK_EQUAL(VirtualGamepad::high, 0);

        controllers.beginInputCapture();
        first.button(SDL_GAMEPAD_BUTTON_NORTH, true);
        const auto captured = controllers.consumeCapturedInput();
        CHECK(captured && captured->name == "y" && captured->gamepadId == first.id);
    }
    VirtualGamepad::settle(); // unplugged: nothing is held any more
    CHECK_EQUAL(controllers.state(0).buttons, 0);
    CHECK_EQUAL(controllers.state(0).leftX, 0x80);
    CHECK(controllers.state(0).connected); // the keyboard is still there
}

void remoteControl() {
    Controllers controllers;
    PadState    cross, circle;
    cross.buttons  = padBit(PadButton::Cross);
    circle.buttons = padBit(PadButton::Circle);
    circle.leftX   = 10;
    const auto buttonsAt = [&controllers](std::uint64_t frame) {
        controllers.advanceFrame(frame);
        return controllers.state(0).buttons;
    };
    CHECK_EQUAL(buttonsAt(10), 0);
    CHECK_EQUAL(controllers.queueRemotePress(0, cross, 2), 13u);
    CHECK_EQUAL(buttonsAt(11), cross.buttons);
    CHECK_EQUAL(controllers.queueRemotePress(0, circle, 1), 15u);
    CHECK_EQUAL(buttonsAt(12), cross.buttons);
    CHECK_EQUAL(buttonsAt(13), 0); // a frame between two presses
    CHECK_EQUAL(buttonsAt(14), circle.buttons);
    CHECK_EQUAL(controllers.state(0).leftX, 10);
    CHECK_EQUAL(buttonsAt(15), 0);
    controllers.setRemoteState(0, cross);
    CHECK_EQUAL(buttonsAt(16), cross.buttons);
    controllers.clearRemoteState();
    CHECK_EQUAL(buttonsAt(17), 0);
}

/// Sends a command and gives what came back after the address.
std::vector<p_byte> talk(Pad &pad, std::vector<p_byte> bytes) {
    std::vector<p_byte> reply;
    bytes.insert(bytes.begin(), 0x01);
    pad.select(true);
    for (const p_byte byte : bytes) {
        const auto [data, more, delay] = pad.exchange(byte);
        reply.push_back(data);
        if (!more)
            break;
    }
    pad.select(false);
    reply.erase(reply.begin());
    return reply;
}

void motorsAndModes() {
    PadState                            held{.connected = true};
    std::vector<std::pair<bool, p_byte>> motors;
    Pad                                 pad([&held] { return held; });
    pad.setKind(PadKind::DualShock);
    pad.setMotorHandler([&motors](bool small, p_byte large) { motors.emplace_back(small, large); });

    held.buttons = padBit(PadButton::L3) | padBit(PadButton::R3) | padBit(PadButton::Square);
    CHECK((talk(pad, {0x42, 0, 0, 0}) == std::vector<p_byte>{0x41, 0x5A, 0xFF, 0x7F})); // no L3 without the sticks
    pad.pressAnalog();
    CHECK((talk(pad, {0x42, 0, 0, 0, 0, 0, 0, 0}) == std::vector<p_byte>{0x73, 0x5A, 0xF9, 0x7F, 0x80, 0x80, 0x80, 0x80}));

    // The older way: only the small motor.
    talk(pad, {0x42, 0, 0x40, 0x01, 0, 0, 0, 0});
    CHECK((motors.back() == std::pair<bool, p_byte>{true, 0}));
    talk(pad, {0x42, 0, 0, 0, 0, 0, 0, 0});
    CHECK((motors.back() == std::pair<bool, p_byte>{false, 0}));

    // Both, once the game has said which byte is for which, and the mode locked.
    talk(pad, {0x43, 0, 1, 0, 0, 0, 0, 0});
    talk(pad, {0x4D, 0, 0, 1, 0xFF, 0xFF, 0xFF, 0xFF});
    talk(pad, {0x44, 0, 1, 3, 0, 0, 0, 0});
    talk(pad, {0x43, 0, 0, 0, 0, 0, 0, 0});
    talk(pad, {0x42, 0, 1, 0xC0, 0, 0, 0, 0});
    CHECK((motors.back() == std::pair<bool, p_byte>{true, 0xC0}));
    pad.pressAnalog();
    CHECK(pad.analog()); // locked
    pad.reset();
    CHECK(!pad.analog());
    CHECK((motors.back() == std::pair<bool, p_byte>{false, 0}));

    held.connected = false;
    CHECK(pad.readAll().empty());
    CHECK(talk(pad, {0x42}).empty());
}

/// A change of configuration reaches the running console, and its pads.
void replugging() {
    HeadlessConsole console;
    const auto      kinds = [&console] {
        const auto guard = console.scheduler().lock();
        return std::pair{console.pad(0).kind(), console.pad(0).analog()};
    };
    CHECK((kinds() == std::pair{PadKind::DualShock, false}));
    ControlsConfigStore store     = ControlsConfigStore::defaults();
    store.player1.analogAtStart = true;
    console.controllers().setConfiguration(store);
    console.advance(Scheduler::kClockHz / 50);
    CHECK((kinds() == std::pair{PadKind::DualShock, true}));
    store.player1.pad = PadKind::Digital;
    console.controllers().setConfiguration(store);
    console.advance(Scheduler::kClockHz / 50);
    CHECK((kinds() == std::pair{PadKind::Digital, false}));
}

/// The menu from its first screen: change a setting, bind the keys, save.
void menu() {
    using Key = ControlsMenu::Key;
    Controllers controllers;
    controllers.setConfiguration(ControlsConfigStore::defaults());
    controllers.open();
    ControlsMenu menu(controllers);
    const auto   selected = [&menu]() -> std::string {
        for (const ControlsMenu::Line &line : menu.lines())
            if (line.selected)
                return line.text;
        return "";
    };
    const auto choose = [&](const std::string &text) {
        for (int i = 0; i < 20 && selected() != text; ++i)
            menu.press(Key::Down);
        CHECK(selected() == text);
        menu.press(Key::Confirm);
    };
    choose("Player 1");
    CHECK(menu.title() == "Player 1");
    choose("Kind");
    CHECK(controllers.configuration().player1.pad == PadKind::Digital);
    for (int i = 0; i < 12; ++i) { // what a digital pad does not have is passed over
        menu.press(Key::Down);
        CHECK(selected() != "Vibration");
    }

    choose("Set up the keys");
    CHECK(menu.update());
    key(SDL_SCANCODE_I, true); // Up
    key(SDL_SCANCODE_I, false);
    menu.update();
    CHECK(menu.lines()[0].value == "I");
    CHECK(menu.lines()[1].selected);
    key(SDL_SCANCODE_RETURN, true); // Down stays as it was
    key(SDL_SCANCODE_RETURN, false);
    menu.update();
    CHECK(menu.lines()[1].value == "Down");
    key(SDL_SCANCODE_ESCAPE, true); // give up: nothing has changed
    key(SDL_SCANCODE_ESCAPE, false);
    CHECK(!menu.update());
    CHECK(controllers.configuration().player1.keyboardBindings == ControlsConfigStore::defaults().player1.keyboardBindings);

    choose("Set up the keys");
    for (int i = 0; i < 17; ++i) {
        CHECK(menu.update());
        const auto code = static_cast<SDL_Scancode>(SDL_SCANCODE_A + i);
        key(code, true);
        key(code, false);
        menu.update();
    }
    CHECK(!menu.update());
    CHECK(menu.title() == "Player 1");
    key(SDL_SCANCODE_A, true);
    CHECK_EQUAL(controllers.state(0).buttons, padBit(PadButton::Up));
    choose("Test");
    CHECK(menu.lines()[0].lit);
    key(SDL_SCANCODE_A, false);
    CHECK(!menu.lines()[0].lit);
    menu.press(Key::Back);
    menu.press(Key::Back);
    CHECK(menu.title() == "Controls");
    CHECK(!menu.finished());
    choose("Save and exit");
    CHECK(menu.finished());
    const ControlsConfigStore saved;
    CHECK(saved.player1.pad == PadKind::Digital);
    CHECK(saved.player1.keyboardBindings.front() == "Up@A");
    std::filesystem::remove("controls.yaml");
}

/// A game that drives the pad and its motors while a gamepad is being moved, and
/// changes its configuration too: no thread may end up waiting for another.
class Busy final : public Offline<> {
    public:
    std::atomic<bool> running{false};
    int               analogSeen = 0;

    protected:
    void run() override {
        running = true;
        for (int frame = 0; frame < 90; ++frame) {
            waitForInterrupt();
            {
                const auto guard = scheduler().lock();
                Pad       &port  = pad(0);
                talk(port, {0x42, 0, 0x40, static_cast<p_byte>(frame & 1), 0, 0, 0, 0});
                analogSeen += port.analog() ? 1 : 0;
            }
            if (frame % 30 == 29)
                controllers().setConfiguration(ControlsConfigStore::defaults());
        }
    }
};

void underLoad() {
    if (!Controllers::availableGamepads().empty())
        return;
    VirtualGamepad    gamepad("busy");
    Busy              game;
    std::atomic<bool> done{false};
    game.controllers().setConfiguration(ControlsConfigStore::defaults());
    std::thread player([&] {
        while (!game.running)
            SDL_DelayNS(100'000);
        for (int i = 0; !done; ++i) { // boot() is pumping the events
            SDL_LockJoysticks();
            SDL_SetJoystickVirtualAxis(gamepad.joystick, SDL_GAMEPAD_AXIS_LEFTX, static_cast<Sint16>(i * 700));
            SDL_SetJoystickVirtualButton(gamepad.joystick, SDL_GAMEPAD_BUTTON_GUIDE, i / 100 % 2 != 0);
            SDL_UnlockJoysticks();
            SDL_DelayNS(200'000);
        }
    });
    game.boot();
    done = true;
    player.join();
    CHECK(game.analogSeen > 0 && game.analogSeen < 90); // the guide button is Analog
}

} // namespace

int main() {
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD));
    configurationFile();
    keyboard();
    gamepads();
    remoteControl();
    motorsAndModes();
    replugging();
    menu();
    underLoad();
}
