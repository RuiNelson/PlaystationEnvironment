#pragma once

#include "data_types.hpp"
#include "system/cpu/InterruptController.hpp"
#include "system/memory/IODevice.hpp"
#include "system/timing/Scheduler.hpp"

#include <array>
#include <deque>
#include <optional>

/// Something in a controller port or memory card slot. Called with the
/// scheduler's lock taken.
class SerialDevice {
    public:
    virtual ~SerialDevice() = default;

    struct Reply {
        p_byte data        = 0xFF;  ///< all ones when it does not answer
        bool   acknowledge = false; ///< it pulls /ACK, to have the next byte
        /// From the end of the byte until it does.
        Scheduler::Cycles delay = 170;
    };

    /// The console starts or ends talking to its port.
    virtual void select(bool selected) = 0;
    /// A byte from the console, and the one that comes back at the same time.
    virtual Reply exchange(p_byte sent) = 0;
};

/**
 * @brief SIO0 (1F801040h – 1F80104Fh), the port of the pads and memory cards.
 *
 * A controller port and its card slot share their wires: each byte goes to both,
 * and only the one whose address came first answers. After a byte the device
 * asks for the next with a pulse, which raises Interrupt::Controller.
 * Needs the scheduler's lock.
 */
class SerialPort final : public IODevice {
    public:
    static constexpr p_word kBase = 0x1F801040;
    static constexpr p_word kSize = 0x10;

    SerialPort(Scheduler &scheduler, InterruptController &interrupts);

    void reset();

    /// Puts a device in port 0 or 1; there may be several, a pad and a card.
    void attach(unsigned port, SerialDevice &device);

    p_word readRegister(p_word address, unsigned width) override;
    void   writeRegister(p_word address, p_word value, unsigned width) override;

    private:
    enum Control : p_half {
        TransmitEnable       = 1u << 0,
        Select               = 1u << 1,
        ReceiveEnable        = 1u << 2,
        Acknowledge          = 1u << 4,
        Reset                = 1u << 6,
        TransmitInterrupt    = 1u << 10,
        ReceiveInterrupt     = 1u << 11,
        AcknowledgeInterrupt = 1u << 12,
        SecondPort           = 1u << 13,
    };

    void     writeControl(p_half value);
    void     tryStart();
    void     byteDone();
    void     acknowledged();
    void     interrupt();
    void     selectDevices(int port);
    p_word   status() const;
    unsigned bitTime() const;

    Scheduler           &scheduler_;
    InterruptController &interrupts_;

    std::array<std::array<SerialDevice *, 2>, 2> devices_{};

    p_half                mode_     = 0;
    p_half                control_  = 0;
    p_half                baud_     = 0;
    int                   selected_ = -1; ///< the port being talked to
    bool                  interrupt_ = false;
    std::optional<p_byte> waiting_;       ///< to be sent
    std::optional<p_byte> sending_;
    std::deque<p_byte>    received_;
    p_byte                last_           = 0; ///< what an empty buffer reads as
    Scheduler::Cycles     acknowledgeEnd_ = 0; ///< the device pulls /ACK until then
};
