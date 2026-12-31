/**
 * @file ControlsConfigUI.cpp
 * @brief The controls menu and its window.
 */

#include "config/controls/ControlsConfigUI.hpp"

#include "util/Logger.hpp"
#include "util/font/Font.hpp"

#include <algorithm>
#include <array>

namespace {

/// Controls by number (see Control), in the order that is easiest to go through.
constexpr std::array<std::size_t, 17> kOrder = {4, 6, 7, 5, 14, 13, 15, 12, 10, 11, 8, 9, 1, 2, 3, 0, 16};

const char *yesNo(bool value) {
    return value ? "Yes" : "No";
}

} // namespace

// ── Menu ─────────────────────────────────────────────────────────────────────

ControlsMenu::ControlsMenu(Controllers &controllers) : controllers_(controllers) {
    show(Screen::Main);
}

void ControlsMenu::show(Screen screen) {
    // Coming back, the cursor is where one left.
    cursor_ = screen == Screen::Main ? static_cast<int>(player_) : screen == Screen::Player && screen_ != Screen::Main ? cursor_ : 0;
    screen_ = screen;
    const std::string who = "Player " + std::to_string(player_ + 1);
    title_ = screen == Screen::Main     ? "Controls"
             : screen == Screen::Player ? who
             : screen == Screen::Bind   ? who + (bindingGamepad_ ? ": gamepad buttons" : ": keys")
                                        : who + ": test";
}

PlayerConfiguration ControlsMenu::player() const {
    const ControlsConfigStore store = controllers_.configuration();
    return player_ == 0 ? store.player1 : store.player2;
}

void ControlsMenu::change(const std::function<void(PlayerConfiguration &)> &edit) const {
    ControlsConfigStore store = controllers_.configuration();
    edit(player_ == 0 ? store.player1 : store.player2);
    controllers_.setConfiguration(store);
}

/// From automatic through those connected and back.
void ControlsMenu::nextGamepad() const {
    const std::vector<AvailableGamepad> all = Controllers::availableGamepads();
    change([&all](PlayerConfiguration &player) {
        const auto now  = std::ranges::find(all, player.gamepadGuid, &AvailableGamepad::guid);
        const auto next = player.gamepadGuid.empty() ? all.begin() : now == all.end() ? now : now + 1;
        player.gamepadGuid = next == all.end() ? "" : next->guid;
        player.gamepadName = next == all.end() ? "" : next->name;
    });
}

std::vector<ControlsMenu::Item> ControlsMenu::items() const {
    // The actions change the menu; they are only called through press().
    auto *self = const_cast<ControlsMenu *>(this);
    if (screen_ == Screen::Main) {
        const auto open = [self](unsigned player) {
            return [self, player] {
                self->player_ = player;
                self->show(Screen::Player);
            };
        };
        return {{"Player 1", "", true, open(0)},
                {"Player 2", "", true, open(1)},
                {"Save and exit", "", true, [self] {
                     self->controllers_.configuration().save();
                     self->show(Screen::Finished);
                 }}};
    }
    if (screen_ != Screen::Player)
        return {};
    const PlayerConfiguration now  = player();
    const auto                flip = [self](bool PlayerConfiguration::*field) {
        return [self, field] { self->change([field](PlayerConfiguration &player) { player.*field = !(player.*field); }); };
    };
    const bool shock = now.enabled && now.pad == PadKind::DualShock;
    return {
        {"Pad plugged in", yesNo(now.enabled), true, flip(&PlayerConfiguration::enabled)},
        {"Kind", now.pad == PadKind::DualShock ? "DualShock" : "Digital", now.enabled, [self] {
             self->change([](PlayerConfiguration &player) {
                 player.pad = player.pad == PadKind::DualShock ? PadKind::Digital : PadKind::DualShock;
             });
         }},
        {"Starts in analog mode", yesNo(now.analogAtStart), shock, flip(&PlayerConfiguration::analogAtStart)},
        {"Vibration", yesNo(now.rumble), shock, flip(&PlayerConfiguration::rumble)},
        {"Keyboard", yesNo(now.keyboardEnabled), now.enabled, flip(&PlayerConfiguration::keyboardEnabled)},
        {"Set up the keys", "", now.enabled && now.keyboardEnabled, [self] { self->startBinding(false); }},
        {"Gamepad", yesNo(now.gamepadEnabled), now.enabled, flip(&PlayerConfiguration::gamepadEnabled)},
        {"Which gamepad", now.gamepadGuid.empty() ? "Automatic" : now.gamepadName, now.enabled && now.gamepadEnabled,
         [self] { self->nextGamepad(); }},
        {"Set up its buttons", "", now.enabled && now.gamepadEnabled, [self] { self->startBinding(true); }},
        {"Test", "", now.enabled, [self] { self->show(Screen::Test); }},
        {"Back to the defaults", "", true, [self] {
             const ControlsConfigStore defaults = ControlsConfigStore::defaults();
             self->change([&](PlayerConfiguration &player) {
                 player = self->player_ == 0 ? defaults.player1 : defaults.player2;
             });
         }},
        {"Back", "", true, [self] { self->show(Screen::Main); }},
    };
}

void ControlsMenu::press(Key key) {
    if (screen_ == Screen::Test) {
        if (key == Key::Back)
            show(Screen::Player);
        return;
    }
    if (screen_ == Screen::Bind) {
        // Confirm leaves this one as it is; Back gives up on all of them.
        if (key == Key::Back) {
            controllers_.cancelInputCapture();
            show(Screen::Player);
        } else if (key == Key::Confirm) {
            bound("");
        }
        return;
    }
    const std::vector<Item> all = items();
    if (all.empty())
        return;
    const int count = static_cast<int>(all.size());
    if (key == Key::Up || key == Key::Down) {
        do
            cursor_ = (cursor_ + (key == Key::Down ? 1 : count - 1)) % count;
        while (!all[static_cast<std::size_t>(cursor_)].enabled);
    } else if (key == Key::Confirm) {
        if (all[static_cast<std::size_t>(cursor_)].enabled)
            all[static_cast<std::size_t>(cursor_)].confirm();
    } else {
        all.back().confirm();
    }
}

void ControlsMenu::startBinding(bool gamepad) {
    bindingGamepad_ = gamepad;
    bindingNow_     = 0;
    newBindings_.clear();
    show(Screen::Bind);
    controllers_.beginInputCapture();
}

/// Gives the control being asked for an input, or keeps its old one for "".
void ControlsMenu::bound(const std::string &input) {
    const PlayerConfiguration now  = player();
    const auto               &old  = bindingGamepad_ ? now.gamepadBindings : now.keyboardBindings;
    const std::string         name = std::string(controlNames()[kOrder[bindingNow_]]) + '@';
    if (!input.empty())
        newBindings_.push_back(name + input);
    else if (const auto kept = std::ranges::find_if(old, [&name](const std::string &b) { return b.starts_with(name); });
             kept != old.end())
        newBindings_.push_back(*kept);
    if (++bindingNow_ < kOrder.size()) {
        controllers_.beginInputCapture();
        return;
    }
    change([this](PlayerConfiguration &player) {
        (bindingGamepad_ ? player.gamepadBindings : player.keyboardBindings) = newBindings_;
    });
    controllers_.cancelInputCapture();
    show(Screen::Player);
}

bool ControlsMenu::update() {
    if (screen_ != Screen::Bind)
        return false;
    if (const auto input = controllers_.consumeCapturedInput()) {
        const bool gamepad = input->device == CapturedInput::Device::Gamepad;
        if (!gamepad && input->name == "Escape") {
            press(Key::Back);
        } else if (!gamepad && input->name == "Return") {
            press(Key::Confirm);
        } else if (gamepad != bindingGamepad_) {
            controllers_.beginInputCapture(); // the other device: not asked for
        } else {
            bound(input->name);
        }
    }
    return screen_ == Screen::Bind;
}

std::vector<ControlsMenu::Line> ControlsMenu::lines() const {
    std::vector<Line> lines;
    if (screen_ == Screen::Bind || screen_ == Screen::Test) {
        const PlayerConfiguration now   = player();
        const PadState            state = controllers_.state(player_);
        const auto inputOf = [](const std::vector<std::string> &bindings, const std::string &name) -> std::string {
            for (const std::string &binding : bindings)
                if (binding.starts_with(name + '@'))
                    return binding.substr(name.size() + 1);
            return "-";
        };
        for (std::size_t i = 0; i < kOrder.size(); ++i) {
            const std::string name = controlNames()[kOrder[i]];
            Line              line{name, "", false, true, false};
            if (screen_ == Screen::Test) {
                if (kOrder[i] >= 16)
                    continue; // the Analog button is not part of the state
                line.lit   = (state.buttons >> kOrder[i] & 1) != 0;
                line.value = line.lit ? "held" : "";
            } else {
                line.selected = i == bindingNow_;
                line.value    = i < bindingNow_ ? inputOf(newBindings_, name)
                                : line.selected ? "press it now"
                                                : inputOf(bindingGamepad_ ? now.gamepadBindings : now.keyboardBindings, name);
            }
            lines.push_back(line);
        }
        if (screen_ == Screen::Test) {
            const auto stick = [](p_byte x, p_byte y) { return std::to_string(x) + ", " + std::to_string(y); };
            lines.push_back({"Left stick", stick(state.leftX, state.leftY), false, true, false});
            lines.push_back({"Right stick", stick(state.rightX, state.rightY), false, true, false});
        }
        return lines;
    }
    int index = 0;
    for (const Item &item : items())
        lines.push_back({item.text, item.value, index++ == cursor_, item.enabled, false});
    return lines;
}

std::string ControlsMenu::hint() const {
    switch (screen_) {
        case Screen::Bind: return "Enter: keep the old one   Escape: cancel all";
        case Screen::Test: return "Escape: back";
        default:           return "Up, Down: move   Enter or A: choose   Escape or B: back";
    }
}

// ── Window ───────────────────────────────────────────────────────────────────

namespace {

constexpr int kWidth = 640, kHeight = 480;

/// Text in the 8×8 font, twice its size unless told otherwise.
class Writer {
    public:
    explicit Writer(SDL_Renderer *renderer) : renderer_(renderer) {
        for (std::size_t i = 0; i < glyphs_.size(); ++i)
            glyphs_[i] = Font::fontCharToTexture(renderer, static_cast<std::uint8_t>(0x20 + i), {255, 255, 255, 255}, {0, 0, 0, 0});
    }
    ~Writer() {
        for (SDL_Texture *glyph : glyphs_)
            SDL_DestroyTexture(glyph);
    }
    Writer(const Writer &)            = delete;
    Writer &operator=(const Writer &) = delete;

    void write(int x, int y, const std::string &text, SDL_Color colour, int scale = 2) const {
        for (const char c : text) {
            const auto   index = static_cast<std::size_t>(static_cast<unsigned char>(c) - 0x20);
            SDL_Texture *glyph = glyphs_[index < glyphs_.size() ? index : 0];
            SDL_SetTextureColorMod(glyph, colour.r, colour.g, colour.b);
            const SDL_FRect place{static_cast<float>(x), static_cast<float>(y), 8.0f * static_cast<float>(scale),
                                  8.0f * static_cast<float>(scale)};
            SDL_RenderTexture(renderer_, glyph, nullptr, &place);
            x += 8 * scale;
        }
    }

    private:
    SDL_Renderer                 *renderer_;
    std::array<SDL_Texture *, 95> glyphs_{};
};

void draw(SDL_Renderer *renderer, const Writer &writer, const ControlsMenu &menu) {
    constexpr SDL_Color kTitle{255, 220, 0, 255}, kText{230, 230, 230, 255}, kOff{90, 90, 90, 255}, kLit{90, 230, 120, 255},
        kHint{160, 160, 160, 255};
    SDL_SetRenderDrawColor(renderer, 12, 12, 24, 255);
    SDL_RenderClear(renderer);
    writer.write(24, 16, menu.title(), kTitle);
    int y = 48;
    for (const ControlsMenu::Line &line : menu.lines()) {
        if (line.selected) {
            SDL_SetRenderDrawColor(renderer, 50, 60, 110, 255);
            const SDL_FRect bar{16, static_cast<float>(y - 3), kWidth - 32, 22};
            SDL_RenderFillRect(renderer, &bar);
        }
        const SDL_Color colour = !line.enabled ? kOff : line.lit ? kLit : kText;
        writer.write(24, y, line.text, colour);
        writer.write(400, y, line.value.substr(0, 13), colour);
        y += 22;
    }
    writer.write(24, kHeight - 16, menu.hint(), kHint, 1);
    SDL_RenderPresent(renderer);
}

} // namespace

bool runControlsConfig() {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        Logger::log("[controls] no video: %s", SDL_GetError());
        return false;
    }
    SDL_Window   *window   = nullptr;
    SDL_Renderer *renderer = nullptr;
    const bool    created  = SDL_CreateWindowAndRenderer("Controls", kWidth, kHeight, 0, &window, &renderer);
    if (created) {
        SDL_SetRenderVSync(renderer, 1);
        SDL_RaiseWindow(window);
        Controllers controllers;
        controllers.open();
        ControlsMenu menu(controllers);
        const Writer writer(renderer);
        bool         closed = false;
        while (!menu.finished() && !closed) {
            const bool binding = menu.update();
            SDL_Event  event;
            while (SDL_PollEvent(&event)) {
                using Key = ControlsMenu::Key;
                if (event.type == SDL_EVENT_QUIT)
                    closed = true; // without saving
                if (binding) // they reach the menu through update()
                    continue;
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                    if (event.key.key == SDLK_ESCAPE)
                        menu.press(Key::Back);
                    else if (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER)
                        menu.press(Key::Confirm);
                    else if (event.key.key == SDLK_UP)
                        menu.press(Key::Up);
                    else if (event.key.key == SDLK_DOWN)
                        menu.press(Key::Down);
                } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                    switch (event.gbutton.button) {
                        case SDL_GAMEPAD_BUTTON_DPAD_UP:   menu.press(Key::Up); break;
                        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: menu.press(Key::Down); break;
                        case SDL_GAMEPAD_BUTTON_SOUTH:     menu.press(Key::Confirm); break;
                        case SDL_GAMEPAD_BUTTON_EAST:      menu.press(Key::Back); break;
                        default:                           break;
                    }
                }
            }
            draw(renderer, writer, menu);
            SDL_Delay(5);
        }
    } else {
        Logger::log("[controls] no window: %s", SDL_GetError());
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return created;
}
