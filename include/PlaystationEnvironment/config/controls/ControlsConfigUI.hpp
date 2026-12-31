#pragma once

#include "system/controllers/Controllers.hpp"

#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <vector>

/**
 * @brief The screens for setting up the controls, without a window.
 *
 * lines() says what to show and press() takes the menu keys, so a game can also
 * draw them in its own way. runControlsConfig() is the ready-made window.
 *
 * It works on @p controllers, which must be open, and changes its configuration
 * at once. Leaving the first screen finishes, and saves.
 */
class ControlsMenu {
    public:
    enum class Key { Up, Down, Confirm, Back };

    struct Line {
        std::string text;
        std::string value;
        bool        selected = false; ///< where the cursor is
        bool        enabled  = true;
        bool        lit      = false; ///< a button that is held, on the test screen
    };

    explicit ControlsMenu(Controllers &controllers);

    void press(Key key);
    /// Call it now and then: it notices inputs being bound. True while a key goes
    /// to a binding instead of the menu.
    bool update();

    const std::string &title() const {
        return title_;
    }
    std::vector<Line> lines() const;
    /// What the keys do on this screen.
    std::string hint() const;
    bool        finished() const {
        return screen_ == Screen::Finished;
    }

    private:
    enum class Screen { Main, Player, Bind, Test, Finished };

    struct Item {
        std::string           text;
        std::string           value;
        bool                  enabled = true;
        std::function<void()> confirm;
    };

    std::vector<Item>    items() const;
    void                 show(Screen screen);
    PlayerConfiguration  player() const;
    void                 change(const std::function<void(PlayerConfiguration &)> &edit) const;
    void                 nextGamepad() const;
    void                 startBinding(bool gamepad);
    void                 bound(const std::string &input);

    Controllers             &controllers_;
    Screen                   screen_ = Screen::Main;
    std::string              title_;
    int                      cursor_ = 0;
    unsigned                 player_ = 0;
    bool                     bindingGamepad_ = false;
    std::size_t              bindingNow_     = 0; ///< in the order they are asked for
    std::vector<std::string> newBindings_;
};

/// Opens a window with the ControlsMenu, for example for a --config-controls
/// option. For the main thread, outside boot(). Blocks until the user is done;
/// the result is in controls.yaml. False when there can be no window.
bool runControlsConfig();
