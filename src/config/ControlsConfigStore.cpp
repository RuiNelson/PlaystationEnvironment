/**
 * @file ControlsConfigStore.cpp
 * @brief controls.yaml.
 */

#include "config/ControlsConfigStore.hpp"

#include "util/Logger.hpp"

#include <filesystem>
#include <fstream>
#include <yaml-cpp/yaml.h>

namespace {

constexpr const char *kPath = "controls.yaml";

/// SDL names a gamepad's buttons after an Xbox pad's: a, b, x and y are where
/// Cross, Circle, Square and Triangle are.
PlayerConfiguration defaultsFor(int player) {
    PlayerConfiguration defaults;
    defaults.enabled          = true;
    defaults.keyboardEnabled  = player == 1;
    defaults.gamepadEnabled   = true;
    defaults.keyboardBindings = {"Up@Up",      "Down@Down", "Left@Left", "Right@Right", "Cross@X", "Circle@C",
                                 "Square@Z",   "Triangle@S", "L1@A",     "R1@D",        "L2@Q",    "R2@E",
                                 "L3@1",       "R3@3",       "Start@V",  "Select@F",    "Analog@B"};
    defaults.gamepadBindings  = {"Up@auto",        "Down@auto",       "Left@auto",       "Right@auto",
                                 "Cross@a",        "Circle@b",        "Square@x",        "Triangle@y",
                                 "L1@leftshoulder", "R1@rightshoulder", "L2@lefttrigger", "R2@righttrigger",
                                 "L3@leftstick",   "R3@rightstick",   "Start@start",     "Select@back",
                                 "Analog@guide"};
    return defaults;
}

YAML::Node toNode(const PlayerConfiguration &player) {
    YAML::Node node;
    node["enabled"]           = player.enabled;
    node["pad"]               = player.pad == PadKind::Digital ? "digital" : "dualshock";
    node["analog_at_start"]   = player.analogAtStart;
    node["rumble"]            = player.rumble;
    node["keyboard_enabled"]  = player.keyboardEnabled;
    node["keyboard_bindings"] = player.keyboardBindings;
    node["gamepad_enabled"]   = player.gamepadEnabled;
    node["gamepad_guid"]      = player.gamepadGuid;
    node["gamepad_name"]      = player.gamepadName;
    node["gamepad_bindings"]  = player.gamepadBindings;
    return node;
}

PlayerConfiguration fromNode(const YAML::Node &node, const PlayerConfiguration &defaults) {
    if (!node || !node.IsMap())
        return defaults;
    PlayerConfiguration player;
    player.enabled          = node["enabled"].as<bool>(defaults.enabled);
    player.pad              = node["pad"].as<std::string>("dualshock") == "digital" ? PadKind::Digital : PadKind::DualShock;
    player.analogAtStart    = node["analog_at_start"].as<bool>(defaults.analogAtStart);
    player.rumble           = node["rumble"].as<bool>(defaults.rumble);
    player.keyboardEnabled  = node["keyboard_enabled"].as<bool>(defaults.keyboardEnabled);
    player.keyboardBindings = node["keyboard_bindings"].as<std::vector<std::string>>(defaults.keyboardBindings);
    player.gamepadEnabled   = node["gamepad_enabled"].as<bool>(defaults.gamepadEnabled);
    player.gamepadGuid      = node["gamepad_guid"].as<std::string>("");
    player.gamepadName      = node["gamepad_name"].as<std::string>("");
    player.gamepadBindings  = node["gamepad_bindings"].as<std::vector<std::string>>(defaults.gamepadBindings);
    return player;
}

} // namespace

ControlsConfigStore::ControlsConfigStore(WithoutFile) : player1(defaultsFor(1)), player2(defaultsFor(2)) {
}

ControlsConfigStore ControlsConfigStore::defaults() {
    return ControlsConfigStore(WithoutFile{});
}

ControlsConfigStore::ControlsConfigStore() : ControlsConfigStore(WithoutFile{}) {
    if (!std::filesystem::exists(kPath))
        return;
    try {
        const YAML::Node root = YAML::LoadFile(kPath);
        player1               = fromNode(root["player1"], player1);
        player2               = fromNode(root["player2"], player2);
    } catch (const YAML::Exception &error) {
        Logger::log("[controls] %s cannot be read, using the defaults: %s", kPath, error.what());
        *this = defaults();
    }
}

bool ControlsConfigStore::save() const {
    YAML::Node root;
    root["player1"] = toNode(player1);
    root["player2"] = toNode(player2);
    std::ofstream out(kPath);
    out << root << '\n';
    out.close();
    if (!out)
        Logger::log("[controls] cannot write %s", kPath);
    return static_cast<bool>(out);
}
