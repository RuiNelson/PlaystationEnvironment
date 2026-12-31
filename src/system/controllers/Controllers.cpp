/**
 * @file Controllers.cpp
 * @brief Keyboard and gamepads.
 */

#include "system/controllers/Controllers.hpp"

#include "util/Logger.hpp"

#include <algorithm>
#include <utility>

namespace {

constexpr const char *kNames[] = {"Select", "L3", "R3", "Start", "Up", "Right", "Down", "Left", "L2",
                                  "R2",     "L1", "R1", "Triangle", "Circle", "Cross", "Square", "Analog"};
static_assert(std::size(kNames) == static_cast<std::size_t>(Control::Count));

/// How far a stick or trigger goes before it counts as a button: a quarter.
constexpr Sint16 kPressed = 8000;
constexpr Uint32 kRumbleMs = 500;

std::string guidOf(SDL_JoystickID id) {
    char text[33] = {};
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), text, sizeof text);
    return text;
}

p_byte stick(SDL_Gamepad *gamepad, SDL_GamepadAxis axis) {
    return static_cast<p_byte>((int{SDL_GetGamepadAxis(gamepad, axis)} + 0x8000) >> 8);
}

/// Opposite directions together are something no pad can do, and few games expect.
void cancelOpposites(p_half &buttons) {
    for (const auto &[one, other] : {std::pair{PadButton::Up, PadButton::Down}, {PadButton::Left, PadButton::Right}}) {
        const auto both = static_cast<p_half>(padBit(one) | padBit(other));
        if ((buttons & both) == both)
            buttons &= static_cast<p_half>(~both);
    }
}

} // namespace

std::span<const char *const> controlNames() {
    return kNames;
}

Controllers::Controllers() {
    setConfiguration(ControlsConfigStore{});
}

Controllers::~Controllers() {
    close();
}

void Controllers::open() {
    if (open_)
        return;
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    {
        const GamepadLock guard(mutex_);
        open_ = true;
        openGamepads();
    }
    SDL_AddEventWatch(eventWatch, this);
}

void Controllers::close() {
    if (!open_)
        return;
    SDL_RemoveEventWatch(eventWatch, this);
    {
        const GamepadLock guard(mutex_);
        for (const auto &[id, gamepad] : gamepads_)
            SDL_CloseGamepad(gamepad);
        gamepads_.clear();
        keys_.fill(false);
        assignGamepads();
        open_ = false;
    }
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

// ── Configuration ────────────────────────────────────────────────────────────

ControlsConfigStore Controllers::configuration() const {
    const std::lock_guard guard(mutex_);
    ControlsConfigStore   store = ControlsConfigStore::defaults();
    store.player1               = players_[0].configuration;
    store.player2               = players_[1].configuration;
    return store;
}

void Controllers::setConfiguration(const ControlsConfigStore &configuration) {
    const GamepadLock guard(mutex_);
    players_[0].configuration = configuration.player1;
    players_[1].configuration = configuration.player2;
    keys_.fill(false);
    for (Player &player : players_)
        player.bindings = parse(player.configuration);
    assignGamepads();
    ++generation_;
}

void Controllers::setConfigurationAndSave(const ControlsConfigStore &configuration) {
    setConfiguration(configuration);
    configuration.save();
}

std::uint32_t Controllers::configurationGeneration() const {
    const std::lock_guard guard(mutex_);
    return generation_;
}

std::vector<Controllers::Binding> Controllers::parse(const PlayerConfiguration &configuration) {
    std::vector<Binding> bindings;
    const auto           add = [&bindings](const std::string &text, bool gamepad) {
        const auto        at    = text.find('@');
        const std::string name  = text.substr(0, at);
        const std::string input = at == std::string::npos ? "" : text.substr(at + 1);
        Binding           binding;
        binding.control = static_cast<std::size_t>(std::ranges::find(kNames, name) - std::begin(kNames));
        bool known      = binding.control < kControls;
        if (!gamepad) {
            binding.key = SDL_GetScancodeFromName(input.c_str());
            known       = known && binding.key != SDL_SCANCODE_UNKNOWN;
        } else if (input == "auto") {
            binding.source = Source::Directions;
        } else if (binding.button = SDL_GetGamepadButtonFromString(input.c_str());
                   binding.button != SDL_GAMEPAD_BUTTON_INVALID) {
            binding.source = Source::Button;
        } else {
            binding.source = Source::Trigger;
            binding.axis   = SDL_GetGamepadAxisFromString(input.c_str());
            known          = known && binding.axis != SDL_GAMEPAD_AXIS_INVALID;
        }
        if (known)
            bindings.push_back(binding);
        else
            Logger::log("[controls] unknown binding \"%s\"", text.c_str());
    };
    if (configuration.keyboardEnabled)
        for (const std::string &text : configuration.keyboardBindings)
            add(text, false);
    if (configuration.gamepadEnabled)
        for (const std::string &text : configuration.gamepadBindings)
            add(text, true);
    return bindings;
}

// ── Gamepads ─────────────────────────────────────────────────────────────────

std::vector<AvailableGamepad> Controllers::availableGamepads() {
    std::vector<AvailableGamepad> found;
    int                           count = 0;
    SDL_JoystickID               *ids   = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i) {
        const char *name = SDL_GetGamepadNameForID(ids[i]);
        found.push_back({ids[i], guidOf(ids[i]), name ? name : ""});
    }
    SDL_free(ids);
    return found;
}

/// All of them, not only the players': a binding screen and hotkeys listen to
/// any, and SDL sends no events from those that are not open.
void Controllers::openGamepads() {
    for (const AvailableGamepad &available : availableGamepads())
        if (!gamepads_.contains(available.id))
            if (SDL_Gamepad *gamepad = SDL_OpenGamepad(available.id))
                gamepads_.emplace(available.id, gamepad);
    assignGamepads();
}

void Controllers::assignGamepads() {
    std::array<SDL_JoystickID, 2> chosen{};
    // Those asked for by name first; then whatever is left, player 1 first.
    for (const bool named : {true, false})
        for (unsigned i = 0; i < 2; ++i) {
            const PlayerConfiguration &wants = players_[i].configuration;
            if (chosen[i] != 0 || !wants.enabled || !wants.gamepadEnabled || !physicalEnabled_)
                continue;
            for (const auto &[id, gamepad] : gamepads_)
                if (id != chosen[1 - i] && (!named || guidOf(id) == wants.gamepadGuid)) {
                    chosen[i] = id;
                    break;
                }
        }
    for (unsigned i = 0; i < 2; ++i) {
        players_[i].gamepad = chosen[i];
        readInputs(players_[i]);
    }
}

void Controllers::rumble(unsigned player, bool small, p_byte large) {
    const std::lock_guard guard(mutex_);
    players_[player & 1].small = small;
    players_[player & 1].large = large;
}

void Controllers::update() {
    const GamepadLock   guard(mutex_);
    const std::uint64_t now = SDL_GetTicks();
    for (Player &player : players_) {
        const auto gamepad = gamepads_.find(player.gamepad);
        if (gamepad == gamepads_.end())
            continue;
        const bool   small = player.small && player.configuration.rumble;
        const p_byte large = player.configuration.rumble ? player.large : p_byte{0};
        const bool   on    = small || large != 0;
        // SDL stops them after a while, so that they never run on by mistake.
        if (small == player.toldSmall && large == player.toldLarge && (!on || now - player.toldAt < kRumbleMs / 2))
            continue;
        player.toldSmall = small;
        player.toldLarge = large;
        player.toldAt    = now;
        SDL_RumbleGamepad(gamepad->second, static_cast<Uint16>(large * 0x101), small ? 0xFFFF : 0, kRumbleMs);
    }
}

// ── State ────────────────────────────────────────────────────────────────────

void Controllers::readInputs(Player &player) {
    PadState     state;
    bool         analog  = false;
    const auto   found   = gamepads_.find(player.gamepad);
    SDL_Gamepad *gamepad = found == gamepads_.end() ? nullptr : found->second;
    if (physicalEnabled_ && player.configuration.enabled) {
        // Plugged in also while nothing on the host can press its buttons.
        state.connected = true;
        for (const Binding &binding : player.bindings) {
            const auto button = static_cast<PadButton>(binding.control);
            bool       down   = false;
            if (binding.source == Source::Key) {
                down = keys_[binding.key];
            } else if (!gamepad) {
                continue;
            } else if (binding.source == Source::Button) {
                down = SDL_GetGamepadButton(gamepad, binding.button);
            } else if (binding.source == Source::Trigger) {
                down = SDL_GetGamepadAxis(gamepad, binding.axis) > kPressed;
            } else {
                const auto both = [&](SDL_GamepadButton direction, SDL_GamepadAxis axis, int sign) {
                    return SDL_GetGamepadButton(gamepad, direction) ||
                           (player.stickAsDirections && SDL_GetGamepadAxis(gamepad, axis) * sign > kPressed);
                };
                switch (button) {
                    case PadButton::Up:    down = both(SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_AXIS_LEFTY, -1); break;
                    case PadButton::Down:  down = both(SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_AXIS_LEFTY, 1); break;
                    case PadButton::Left:  down = both(SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_AXIS_LEFTX, -1); break;
                    case PadButton::Right: down = both(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_AXIS_LEFTX, 1); break;
                    default:               break;
                }
            }
            if (!down)
                continue;
            if (binding.control == static_cast<std::size_t>(Control::Analog))
                analog = true;
            else
                state.buttons |= padBit(button);
        }
        if (gamepad) {
            state.leftX  = stick(gamepad, SDL_GAMEPAD_AXIS_LEFTX);
            state.leftY  = stick(gamepad, SDL_GAMEPAD_AXIS_LEFTY);
            state.rightX = stick(gamepad, SDL_GAMEPAD_AXIS_RIGHTX);
            state.rightY = stick(gamepad, SDL_GAMEPAD_AXIS_RIGHTY);
        }
        cancelOpposites(state.buttons);
    }
    player.state         = state;
    player.analogPressed = player.analogPressed || (analog && !player.analogHeld);
    player.analogHeld    = analog;
}

PadState Controllers::state(unsigned index) const {
    const std::lock_guard guard(mutex_);
    const Player         &player = players_[index & 1];
    const PadState       &remote = player.running ? player.running->state : player.remote;
    PadState              state  = player.state;
    state.connected              = state.connected || remote.connected;
    state.buttons |= remote.buttons;
    for (const auto axis : {&PadState::leftX, &PadState::leftY, &PadState::rightX, &PadState::rightY})
        if (remote.*axis != 0x80)
            state.*axis = remote.*axis;
    return state;
}

void Controllers::setStickAsDirections(unsigned player, bool enabled) {
    const std::lock_guard guard(mutex_);
    players_[player & 1].stickAsDirections = enabled;
}

bool Controllers::takeAnalogPress(unsigned player) {
    const std::lock_guard guard(mutex_);
    return std::exchange(players_[player & 1].analogPressed, false);
}

void Controllers::setPhysicalInputEnabled(bool enabled) {
    const GamepadLock guard(mutex_);
    physicalEnabled_ = enabled;
    keys_.fill(false);
    assignGamepads();
}

bool Controllers::physicalInputEnabled() const {
    const std::lock_guard guard(mutex_);
    return physicalEnabled_;
}

// ── Events ───────────────────────────────────────────────────────────────────

bool SDLCALL Controllers::eventWatch(void *userdata, SDL_Event *event) {
    static_cast<Controllers *>(userdata)->handleEvent(*event);
    return true;
}

void Controllers::handleEvent(const SDL_Event &event) {
    const GamepadLock guard(mutex_);
    switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            const bool down = event.type == SDL_EVENT_KEY_DOWN;
            if (event.key.scancode >= SDL_SCANCODE_COUNT || event.key.repeat)
                return;
            if (down)
                beginHold({CapturedInput::Device::Keyboard, SDL_GetScancodeName(event.key.scancode), 0},
                          event.key.scancode);
            else
                endHold(event.key.scancode);
            keys_[event.key.scancode] = down;
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            const std::uint64_t what = std::uint64_t{event.gbutton.which} << 32 | 0x10000u | event.gbutton.button;
            const char *name = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(event.gbutton.button));
            if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                beginHold({CapturedInput::Device::Gamepad, name ? name : "", event.gbutton.which}, what);
            else
                endHold(what);
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            const auto axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
            if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                const std::uint64_t what = std::uint64_t{event.gaxis.which} << 32 | 0x20000u | event.gaxis.axis;
                const char         *name = SDL_GetGamepadStringForAxis(axis);
                if (event.gaxis.value > 2 * kPressed)
                    beginHold({CapturedInput::Device::Gamepad, name ? name : "", event.gaxis.which}, what);
                else if (event.gaxis.value < kPressed)
                    endHold(what);
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_ADDED: openGamepads(); break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (const auto gone = gamepads_.find(event.gdevice.which); gone != gamepads_.end()) {
                SDL_CloseGamepad(gone->second);
                gamepads_.erase(gone);
                assignGamepads();
            }
            break;
        default: return;
    }
    for (Player &player : players_)
        readInputs(player);
}

// ── Capture ──────────────────────────────────────────────────────────────────

void Controllers::beginInputCapture(std::uint32_t minimumHoldMs) {
    const std::lock_guard guard(mutex_);
    capturing_ = true;
    holding_.reset();
    captured_.reset();
    minimumHold_ = minimumHoldMs;
}

void Controllers::cancelInputCapture() {
    const std::lock_guard guard(mutex_);
    capturing_ = false;
    holding_.reset();
    captured_.reset();
}

void Controllers::beginHold(CapturedInput input, std::uint64_t what) {
    if (!capturing_ || holding_ || input.name.empty())
        return;
    holding_   = std::move(input);
    heldWhat_  = what;
    heldSince_ = SDL_GetTicks();
    finishCapture();
}

void Controllers::endHold(std::uint64_t what) {
    finishCapture();
    if (holding_ && heldWhat_ == what)
        holding_.reset(); // let go too soon
}

void Controllers::finishCapture() {
    if (!capturing_ || !holding_ || SDL_GetTicks() - heldSince_ < minimumHold_)
        return;
    captured_ = std::exchange(holding_, std::nullopt);
    capturing_ = false;
}

bool Controllers::inputCapturePending() {
    const std::lock_guard guard(mutex_);
    finishCapture();
    return capturing_;
}

std::optional<CapturedInput> Controllers::consumeCapturedInput() {
    const std::lock_guard guard(mutex_);
    finishCapture();
    return std::exchange(captured_, std::nullopt);
}

// ── Remote control ───────────────────────────────────────────────────────────

void Controllers::setRemoteState(unsigned player, const PadState &state) {
    const std::lock_guard guard(mutex_);
    players_[player & 1].remote = state;
}

void Controllers::clearRemoteState() {
    const std::lock_guard guard(mutex_);
    for (Player &player : players_) {
        player.remote = {};
        player.running.reset();
        player.waiting.reset();
    }
    frame_ = 0; // a restart counts from the beginning too
}

std::uint64_t Controllers::queueRemotePress(unsigned index, const PadState &buttons, std::uint32_t frames) {
    const std::lock_guard guard(mutex_);
    if (frames == 0)
        return frame_;
    Player &player = players_[index & 1];
    player.waiting = Press{buttons, frames};
    return frame_ + (player.running ? player.running->frames + 1 : 1) + frames;
}

void Controllers::advanceFrame(std::uint64_t frame) {
    const std::lock_guard guard(mutex_);
    frame_ = frame;
    for (Player &player : players_) {
        if (player.running) {
            // The frame in which one ends is let go, so that the next is a new press.
            if (--player.running->frames == 0)
                player.running.reset();
        } else {
            player.running = std::exchange(player.waiting, std::nullopt);
        }
    }
}
