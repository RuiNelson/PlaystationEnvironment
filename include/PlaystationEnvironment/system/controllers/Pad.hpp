#pragma once

#include "data_types.hpp"
#include "system/controllers/SerialPort.hpp"

#include <array>
#include <functional>
#include <vector>

/// Buttons by their bit in what a pad sends, where pressed is 0; here it is 1.
enum class PadButton : p_byte {
    Select, L3, R3, Start, Up, Right, Down, Left, L2, R2, L1, R1, Triangle, Circle, Cross, Square,
};

constexpr p_half padBit(PadButton button) {
    return static_cast<p_half>(1u << static_cast<unsigned>(button));
}

/// Which pad is plugged in.
enum class PadKind : p_byte {
    Digital,   ///< the first one: buttons only
    DualShock, ///< with sticks and motors; starts out acting as a digital one
};

/// What a player does with a pad.
struct PadState {
    bool   connected = false;
    p_half buttons   = 0; ///< padBit()s of what is held
    // 0 is left or up, 80h the middle, FFh right or down.
    p_byte rightX = 0x80;
    p_byte rightY = 0x80;
    p_byte leftX  = 0x80;
    p_byte leftY  = 0x80;

    bool held(PadButton button) const {
        return (buttons & padBit(button)) != 0;
    }
    bool operator==(const PadState &) const = default;
};

/**
 * @brief A digital pad or a DualShock, as the console sees it on the wire.
 *
 * Answers the read command and, as a DualShock, those that games use to turn
 * the sticks on, lock that, and drive the motors. Checked byte for byte against
 * Beetle PSX (tests/vectors/pad_*.regs). Needs the scheduler's lock.
 */
class Pad final : public SerialDevice {
    public:
    /// @p state gives what the player does; it is asked as each exchange starts.
    explicit Pad(std::function<PadState()> state) : read_(std::move(state)) {
    }

    /// As when plugged in: a DualShock is back in digital mode.
    void reset();

    void setKind(PadKind kind);
    PadKind kind() const {
        return kind_;
    }

    /// Called when the motors change: the small one is on or off, the large one
    /// has a speed.
    void setMotorHandler(std::function<void(bool small, p_byte large)> handler) {
        onMotors_ = std::move(handler);
    }

    bool analog() const {
        return analog_;
    }
    /// The Analog button on a DualShock. Nothing if the game has locked it.
    void pressAnalog();

    /// All a read command returns after the address: the pad's kind, 5Ah and its
    /// data. Empty with nothing plugged in. For the kernel's pad functions.
    std::vector<p_byte> readAll();

    void  select(bool selected) override;
    Reply exchange(p_byte sent) override;

    private:
    static constexpr p_byte kNoMotor = 0xFF;

    void   begin(p_byte command);
    void   parameter(std::size_t index, p_byte value);
    void   setMotors(bool small, p_byte large);
    p_byte identifier() const;

    std::function<PadState()>                   read_;
    std::function<void(bool small, p_byte large)> onMotors_;

    PadKind kind_          = PadKind::Digital;
    bool    analog_        = false;
    bool    locked_        = false;
    bool    configuring_   = false; ///< in configuration mode
    bool    motorsMapped_  = false; ///< by command 4Dh, which ends the older way
    std::array<p_byte, 6> motorMap_{};
    bool    small_         = false;
    p_byte  large_         = 0;

    // The exchange under way
    bool                  selected_ = false;
    bool                  active_   = false; ///< it was for this device
    std::size_t           position_ = 0;
    p_byte                command_  = 0;
    PadState              state_;
    std::array<p_byte, 6> data_{};
    std::size_t           size_ = 0; ///< of data_
    p_byte                oldWay_ = 0;
};
