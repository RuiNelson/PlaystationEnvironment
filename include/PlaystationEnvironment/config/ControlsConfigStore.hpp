#pragma once

#include "system/controllers/Pad.hpp"

#include <string>
#include <vector>

/**
 * @brief One player's controls, as kept in controls.yaml.
 *
 * The keyboard and a gamepad can both be on; either then presses the same
 * buttons. Bindings are strings, "Button@Input": the button is one of
 * controlNames(), the input an SDL key name ("Cross@X") or an SDL gamepad button
 * or trigger ("Cross@a", "L2@lefttrigger"). "Up@auto" is the D-pad and, while the
 * pad is in digital mode, the left stick as well.
 */
struct PlayerConfiguration {
    bool                     enabled = false; ///< whether a pad is plugged in
    PadKind                  pad     = PadKind::DualShock;
    bool                     analogAtStart   = false; ///< a DualShock with its Analog button already pressed
    bool                     keyboardEnabled = false;
    bool                     gamepadEnabled  = false;
    bool                     rumble          = true;
    std::string              gamepadGuid; ///< SDL's; empty for the first one free, player 1 first
    std::string              gamepadName; ///< to show
    std::vector<std::string> keyboardBindings;
    std::vector<std::string> gamepadBindings;

    bool operator==(const PlayerConfiguration &) const = default;
};

/// controls.yaml in the working directory. A missing or broken file gives the
/// defaults, and so does anything missing in it.
class ControlsConfigStore {
    public:
    ControlsConfigStore(); ///< loads it
    bool save() const;     ///< false when it cannot be written

    /// The built-in configuration, without looking at the file.
    static ControlsConfigStore defaults();

    PlayerConfiguration player1;
    PlayerConfiguration player2;

    private:
    struct WithoutFile {};
    explicit ControlsConfigStore(WithoutFile);
};
