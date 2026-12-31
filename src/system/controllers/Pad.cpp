/**
 * @file Pad.cpp
 * @brief The digital pad and the DualShock.
 */

#include "system/controllers/Pad.hpp"

#include <algorithm>

namespace {

enum Command : p_byte {
    SetAttributes = 0x40,
    Read          = 0x42,
    Configure     = 0x43,
    SetMode       = 0x44,
    GetMode       = 0x45,
    MotorInfo     = 0x46,
    Constants     = 0x47,
    MotorCount    = 0x48,
    ModeInfo      = 0x4C,
    MapMotors     = 0x4D,
    LastCommand   = 0x4F,
};

constexpr p_byte kAddress = 0x01;

} // namespace

void Pad::reset() {
    analog_ = locked_ = configuring_ = motorsMapped_ = false;
    motorMap_.fill(kNoMotor);
    setMotors(false, 0);
    active_ = false;
}

void Pad::setKind(PadKind kind) {
    if (kind != kind_) {
        kind_ = kind;
        reset();
    }
}

void Pad::pressAnalog() {
    if (kind_ != PadKind::DualShock || locked_)
        return;
    const bool analog = !analog_;
    reset();
    analog_ = analog;
}

void Pad::setMotors(bool small, p_byte large) {
    if (small == small_ && large == large_)
        return;
    small_ = small;
    large_ = large;
    if (onMotors_)
        onMotors_(small, large);
}

p_byte Pad::identifier() const {
    return configuring_ ? 0xF3 : analog_ ? 0x73 : 0x41;
}

void Pad::select(bool selected) {
    selected_ = selected;
    active_   = false;
    position_ = 0;
}

/// Sets up the answer to a command.
void Pad::begin(p_byte command) {
    command_ = command;
    data_.fill(0);
    size_        = configuring_ || analog_ ? 6 : 2;
    const bool dualShock = kind_ == PadKind::DualShock;
    if (configuring_)
        active_ = command >= SetAttributes && command <= LastCommand;
    else
        active_ = command == Read || (command == Configure && dualShock);
    if (command == Read || (command == Configure && !configuring_)) {
        p_half buttons = state_.buttons;
        if (!analog_ && !configuring_) // the sticks' buttons go with the sticks
            buttons &= static_cast<p_half>(~(padBit(PadButton::L3) | padBit(PadButton::R3)));
        const auto released = static_cast<p_half>(~buttons);
        data_ = {static_cast<p_byte>(released), static_cast<p_byte>(released >> 8), state_.rightX, state_.rightY,
                 state_.leftX, state_.leftY};
    } else if (command == GetMode) {
        data_ = {0x01, 0x02, static_cast<p_byte>(analog_ ? 1 : 0), 0x02, 0x01, 0x00};
    } else if (command == Constants) {
        data_ = {0x00, 0x00, 0x02, 0x00, 0x01, 0x00};
    } else if (command == MapMotors) {
        data_ = motorMap_;
    }
}

/// A byte sent along with the data.
void Pad::parameter(std::size_t index, p_byte value) {
    if (command_ == Read) {
        if (motorsMapped_) {
            if (motorMap_[index] == 0)
                setMotors((value & 1) != 0, large_);
            else if (motorMap_[index] == 1)
                setMotors(small_, value);
        } else if (kind_ == PadKind::DualShock) { // the older way: the small motor, by two bytes
            if (index == 0)
                oldWay_ = value;
            else if (index == 1)
                setMotors((oldWay_ & 0xC0) == 0x40 && (value & 1) != 0, 0);
        }
        return;
    }
    if (command_ == MapMotors) {
        motorMap_[index] = value;
        motorsMapped_    = true;
        if (index + 1 == motorMap_.size())
            setMotors(false, 0);
        return;
    }
    if (index == 1 && command_ == SetMode)
        locked_ = (value & 3) == 3;
    if (index != 0)
        return;
    switch (command_) {
        case Configure: configuring_ = value == 1 || (value != 0 && configuring_); break;
        case SetMode:
            if (value <= 1)
                analog_ = value == 1;
            break;
        case MotorInfo:
            if (value <= 1)
                data_ = {0x00, 0x00, 0x01, static_cast<p_byte>(value == 0 ? 0x02 : 0x01), value,
                         static_cast<p_byte>(value == 0 ? 0x0A : 0x14)};
            break;
        case MotorCount: data_[4] = value <= 1 ? 1 : 0; break;
        case ModeInfo:   data_[3] = value == 0 ? 4 : value == 1 ? 7 : 0; break;
        default:         break;
    }
}

SerialDevice::Reply Pad::exchange(p_byte sent) {
    const std::size_t position = position_++;
    if (position == 0) {
        state_  = read_ ? read_() : PadState{};
        active_ = selected_ && state_.connected && sent == kAddress;
        return {0xFF, active_};
    }
    if (!active_)
        return {};
    if (position == 1) {
        const p_byte kind = identifier();
        begin(sent);
        return {kind, active_};
    }
    if (position == 2)
        return {0x5A, true};
    const std::size_t index = position - 3;
    const p_byte      data  = data_[index];
    const bool        more  = index + 1 < size_;
    parameter(index, sent);
    active_ = more;
    return {data, more};
}

std::vector<p_byte> Pad::readAll() {
    std::vector<p_byte> all;
    const bool          before = selected_;
    select(true);
    Reply reply = exchange(kAddress);
    for (p_byte next = Read; reply.acknowledge; next = 0) {
        reply = exchange(next);
        all.push_back(reply.data);
    }
    select(before);
    return all;
}
