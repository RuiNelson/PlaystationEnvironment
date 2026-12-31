/**
 * @file SerialPort.cpp
 * @brief The controller and memory card port.
 */

#include "system/controllers/SerialPort.hpp"

#include <algorithm>

namespace {
/// From the end of a byte until the device pulls /ACK, and for how long.
constexpr Scheduler::Cycles kAcknowledgeDelay  = 170;
constexpr Scheduler::Cycles kAcknowledgeLength = 100;
constexpr std::size_t       kBufferSize        = 8;
} // namespace

SerialPort::SerialPort(Scheduler &scheduler, InterruptController &interrupts)
    : scheduler_(scheduler), interrupts_(interrupts) {
    scheduler_.setHandler(Scheduler::Event::SerialByte, [this] { byteDone(); });
    scheduler_.setHandler(Scheduler::Event::SerialAcknowledge, [this] { acknowledged(); });
}

void SerialPort::attach(unsigned port, SerialDevice &device) {
    auto &slot = devices_[port & 1];
    (slot[0] ? slot[1] : slot[0]) = &device;
}

void SerialPort::reset() {
    selectDevices(-1);
    scheduler_.cancel(Scheduler::Event::SerialByte);
    mode_ = control_ = baud_ = 0;
    interrupt_               = false;
    waiting_.reset();
    sending_.reset();
    received_.clear();
    last_           = 0;
    acknowledgeEnd_ = 0;
}

void SerialPort::selectDevices(int port) {
    if (port == selected_)
        return;
    for (const int which : {selected_, port})
        if (which >= 0)
            for (SerialDevice *device : devices_[static_cast<std::size_t>(which)])
                if (device)
                    device->select(which == port);
    selected_ = port;
    scheduler_.cancel(Scheduler::Event::SerialAcknowledge);
}

unsigned SerialPort::bitTime() const {
    static constexpr unsigned kFactor[4] = {1, 1, 16, 64};
    // Shorter than any device can follow; it only keeps the clock moving.
    return std::max((baud_ * kFactor[mode_ & 3]) & ~1u, 0x20u);
}

void SerialPort::tryStart() {
    if (!waiting_ || sending_ || (control_ & TransmitEnable) == 0)
        return;
    sending_ = waiting_;
    waiting_.reset();
    scheduler_.schedule(Scheduler::Event::SerialByte, scheduler_.now() + 8 * bitTime());
}

void SerialPort::byteDone() {
    const p_byte sent = *sending_;
    sending_.reset();
    SerialDevice::Reply reply;
    if (selected_ >= 0)
        for (SerialDevice *device : devices_[static_cast<std::size_t>(selected_)])
            if (device) { // on one wire, where a zero wins
                const auto [data, acknowledge] = device->exchange(sent);
                reply.data &= data;
                reply.acknowledge = reply.acknowledge || acknowledge;
            }
    if ((control_ & (Select | ReceiveEnable)) != 0) {
        if (received_.size() == kBufferSize)
            received_.back() = reply.data;
        else
            received_.push_back(reply.data);
        if ((control_ & ReceiveInterrupt) != 0 && received_.size() >= 1u << (control_ >> 8 & 3))
            interrupt();
    }
    if (reply.acknowledge)
        scheduler_.schedule(Scheduler::Event::SerialAcknowledge, scheduler_.now() + kAcknowledgeDelay);
    if ((control_ & TransmitInterrupt) != 0)
        interrupt();
    tryStart();
}

void SerialPort::acknowledged() {
    acknowledgeEnd_ = scheduler_.now() + kAcknowledgeLength;
    if ((control_ & AcknowledgeInterrupt) != 0)
        interrupt();
}

void SerialPort::interrupt() {
    if (!interrupt_) // I_STAT only sees it go up
        interrupts_.raise(Interrupt::Controller);
    interrupt_ = true;
}

p_word SerialPort::status() const {
    p_word value = 0;
    value |= p_word{!waiting_} << 0;
    value |= p_word{!received_.empty()} << 1;
    value |= p_word{!waiting_ && !sending_} << 2;
    value |= p_word{scheduler_.now() < acknowledgeEnd_} << 7;
    value |= p_word{interrupt_} << 9;
    return value;
}

void SerialPort::writeControl(p_half value) {
    if ((value & Reset) != 0) {
        reset();
        return;
    }
    control_ = value & 0x3F2F;
    if ((value & Acknowledge) != 0)
        interrupt_ = false;
    selectDevices((control_ & Select) == 0 ? -1 : (control_ & SecondPort) != 0 ? 1 : 0);
    if ((control_ & (Select | ReceiveEnable)) == 0)
        received_.clear();
    tryStart();
}

p_word SerialPort::readRegister(p_word address, unsigned) {
    switch (address & 0xE) {
        case 0x0: {
            p_word value = last_;
            if (!received_.empty()) {
                value = last_ = received_.front();
                received_.pop_front();
            }
            // The bytes after it can be seen too.
            for (std::size_t i = 0; i < 3; ++i)
                value |= p_word{i < received_.size() ? received_[i] : last_} << (8 * (i + 1));
            return value;
        }
        case 0x4: return status() >> (8 * (address & 1));
        case 0x8: return p_word{mode_} | p_word{control_} << 16;
        case 0xA: return control_;
        case 0xE: return baud_;
        default:  return 0;
    }
}

void SerialPort::writeRegister(p_word address, p_word value, unsigned width) {
    switch (address & 0xE) {
        case 0x0:
            waiting_ = static_cast<p_byte>(value);
            tryStart();
            break;
        case 0x8:
            mode_ = value & 0x013F;
            if (width == 4)
                writeControl(static_cast<p_half>(value >> 16));
            break;
        case 0xA: writeControl(static_cast<p_half>(value)); break;
        case 0xE: baud_ = static_cast<p_half>(value); break;
        default:  break;
    }
}
