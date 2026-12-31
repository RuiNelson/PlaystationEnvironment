#pragma once

#include "config/ControlsConfigStore.hpp"
#include "system/controllers/Pad.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

/// What a player can bind: the pad's buttons, then its Analog button.
enum class Control : p_byte {
    // The first sixteen are the PadButtons, in their order.
    Analog = 16,
    Count,
};

/// The names of all controls, as bindings spell them, by number.
std::span<const char *const> controlNames();

/// A gamepad connected to the host.
struct AvailableGamepad {
    SDL_JoystickID id = 0; ///< only good while it stays connected
    std::string    guid;   ///< for PlayerConfiguration::gamepadGuid
    std::string    name;
};

/// A key or gamepad button somebody pressed, for a binding screen. Its name is
/// what goes after the @ of a binding.
struct CapturedInput {
    enum class Device : p_byte { Keyboard, Gamepad };

    Device         device = Device::Keyboard;
    std::string    name;
    SDL_JoystickID gamepadId = 0;
};

/**
 * @brief The host's keyboards and gamepads, as the two players' pads.
 *
 * Follows SDL's events between open() and close(), which belong to the main
 * thread, like the events and update(). The rest may be called from any thread,
 * setConfiguration() and setPhysicalInputEnabled() not with the scheduler's lock
 * taken: SDL sends gamepad events with a lock of its own, which they need too.
 *
 * Remote control and tests add to what the players do: see setRemoteState() and
 * queueRemotePress().
 */
class Controllers {
    public:
    /// With the configuration in controls.yaml.
    Controllers();
    ~Controllers();

    Controllers(const Controllers &)            = delete;
    Controllers &operator=(const Controllers &) = delete;

    /// Opens the gamepads and starts following events.
    void open();
    void close();
    /// Passes the motors' state on to the gamepads. Call it at least every few
    /// milliseconds.
    void update();

    /// What @p player (0 or 1) does now, remote control included.
    PadState state(unsigned player) const;

    ControlsConfigStore configuration() const;
    /// Takes effect at once; what was held is let go.
    void setConfiguration(const ControlsConfigStore &configuration);
    void setConfigurationAndSave(const ControlsConfigStore &configuration);
    /// Goes up with every setConfiguration().
    std::uint32_t configurationGeneration() const;

    static std::vector<AvailableGamepad> availableGamepads();

    /// Turns the keyboard and gamepads off and on. A game that reads SDL's input
    /// itself turns them off; remote control goes on working.
    void setPhysicalInputEnabled(bool enabled);
    bool physicalInputEnabled() const;

    /// Records the next key or gamepad button that is held for at least
    /// @p minimumHoldMs. It still does what it is bound to.
    void                         beginInputCapture(std::uint32_t minimumHoldMs = 0);
    void                         cancelInputCapture();
    bool                         inputCapturePending();
    std::optional<CapturedInput> consumeCapturedInput();

    /// Whether the left stick also counts as the D-pad, for "auto" bindings:
    /// it does while the pad has no sticks to offer.
    void setStickAsDirections(unsigned player, bool enabled);
    /// Whether a player has pressed the pad's Analog button since the last call.
    bool takeAnalogPress(unsigned player);

    /// Sets the motors of a player's gamepad. They stay on until set again.
    void rumble(unsigned player, bool small, p_byte large);

    // ── Remote control ───────────────────────────────────────────────────────

    /// Held on top of what the player holds, until changed. Sticks away from the
    /// middle replace the player's.
    void setRemoteState(unsigned player, const PadState &state);
    void clearRemoteState();
    /// Presses @p buttons for exactly @p frames frames from the next VBlank on,
    /// instead of the remote state. One can wait behind a running one, and starts
    /// one frame after it; a newer one takes its place. Returns the frame, in
    /// PlaystationEnvironment::gameUptimeFrames(), at which they are let go.
    std::uint64_t queueRemotePress(unsigned player, const PadState &buttons, std::uint32_t frames);
    /// The environment calls this at every VBlank, with the new frame's number.
    void advanceFrame(std::uint64_t frame);

    private:
    static constexpr std::size_t kControls = static_cast<std::size_t>(Control::Count);

    enum class Source : p_byte { Key, Button, Trigger, Directions };
    struct Binding {
        std::size_t       control = 0;
        Source            source  = Source::Key;
        SDL_Scancode      key     = SDL_SCANCODE_UNKNOWN;
        SDL_GamepadButton button  = SDL_GAMEPAD_BUTTON_INVALID;
        SDL_GamepadAxis   axis    = SDL_GAMEPAD_AXIS_INVALID;
    };
    struct Press {
        PadState      state;
        std::uint32_t frames = 0;
    };
    struct Player {
        PlayerConfiguration  configuration;
        std::vector<Binding> bindings;
        SDL_JoystickID       gamepad = 0; ///< 0 for none
        bool                 stickAsDirections = true;
        bool                 analogHeld        = false;
        bool                 analogPressed     = false; ///< for takeAnalogPress()
        PadState             state; ///< from keyboard and gamepad
        PadState             remote;
        std::optional<Press> running, waiting;
        // The motors as they should be, and what the gamepad was last told
        bool          small = false, toldSmall = false;
        p_byte        large = 0, toldLarge = 0;
        std::uint64_t toldAt = 0;
    };

    static std::vector<Binding> parse(const PlayerConfiguration &configuration);
    static bool SDLCALL         eventWatch(void *userdata, SDL_Event *event);

    /// For whatever asks SDL about gamepads. SDL's lock always comes first, since
    /// its events arrive with it taken.
    struct GamepadLock {
        explicit GamepadLock(std::mutex &mutex) : own((SDL_LockJoysticks(), mutex)) {
        }
        ~GamepadLock() {
            own.unlock();
            SDL_UnlockJoysticks();
        }
        std::unique_lock<std::mutex> own;
    };

    void handleEvent(const SDL_Event &event);
    void openGamepads();
    void assignGamepads();
    /// Works a player's state out again from what is held.
    void readInputs(Player &player);
    void beginHold(CapturedInput input, std::uint64_t what);
    void endHold(std::uint64_t what);
    void finishCapture();

    mutable std::mutex                      mutex_;
    std::array<Player, 2>                   players_;
    std::map<SDL_JoystickID, SDL_Gamepad *> gamepads_; ///< all that are connected
    std::array<bool, SDL_SCANCODE_COUNT>    keys_{};
    bool                                    open_            = false;
    bool                                    physicalEnabled_ = true;
    std::uint32_t                           generation_      = 0;
    std::uint64_t                           frame_           = 0;

    bool                         capturing_ = false;
    std::optional<CapturedInput> holding_, captured_;
    std::uint64_t                heldWhat_ = 0, heldSince_ = 0, minimumHold_ = 0;
};
