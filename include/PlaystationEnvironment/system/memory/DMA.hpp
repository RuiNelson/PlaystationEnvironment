#pragma once

#include "data_types.hpp"
#include "system/cpu/InterruptController.hpp"
#include "system/memory/IODevice.hpp"
#include "system/memory/SystemMemory.hpp"
#include "system/timing/Scheduler.hpp"

#include <array>
#include <span>

/// The far end of a DMA channel. Called with the scheduler's lock taken.
class DMADevice {
    public:
    virtual ~DMADevice() = default;

    /// Whether the next block can move. A device that says no calls
    /// DMA::resume() once it can. @p toDevice is the direction.
    virtual bool dmaReady(bool toDevice) {
        (void)toDevice;
        return true;
    }
    virtual void dmaWrite(std::span<const p_word> words) = 0; ///< RAM to device
    virtual void dmaRead(std::span<p_word> words)        = 0; ///< device to RAM
    /// Asked before dmaRead(), for as many words. A device whose words do not go to RAM
    /// one after the other says how far from its turn each one goes, and returns true.
    virtual bool dmaOrder(std::span<int> offsets) {
        (void)offsets;
        return false;
    }
    /// About how long a word takes, in CPU cycles.
    virtual unsigned dmaCyclesPerWord() const {
        return 1;
    }
};

/**
 * @brief The seven DMA channels (1F801080h – 1F8010FFh).
 *
 * The data moves at once, on the thread that starts the transfer. The channel
 * then stays busy, and its interrupt is held back, for as long as the console
 * would have taken. Software that waits for the end sees the console's order
 * of events; software that changes a buffer too early gets away with it.
 */
class DMA final : public IODevice {
    public:
    static constexpr p_word kBase = 0x1F801080;
    static constexpr p_word kSize = 0x80;

    enum class Channel : p_byte { MDECIn, MDECOut, GPU, CDROM, SPU, Expansion, OrderingTable };

    DMA(Scheduler &scheduler, SystemMemory &memory, InterruptController &interrupts);

    void reset();
    void setDevice(Channel channel, DMADevice *device);

    /// The device can take or give data again.
    void resume(Channel channel);
    bool busy(Channel channel) const;

    p_word readRegister(p_word address, unsigned width) override;
    void   writeRegister(p_word address, p_word value, unsigned width) override;

    private:
    /// Bits of a channel's control register.
    enum Control : p_word {
        FromRAM       = 1u << 0,
        Backwards     = 1u << 1,
        SyncModeShift = 9,
        Busy          = 1u << 24,
        Trigger       = 1u << 28,
    };

    struct ChannelState {
        p_word     address = 0;
        p_word     blocks  = 0;
        p_word     control = 0;
        bool       started = false; ///< moving data, or waiting for the time that takes
        p_word     next    = 0;     ///< where a transfer under way goes on
        p_word     left    = 0;     ///< blocks it still has to move
        DMADevice *device  = nullptr;
    };

    static Scheduler::Event event(unsigned index) {
        return static_cast<Scheduler::Event>(static_cast<unsigned>(Scheduler::Event::DMA0) + index);
    }

    void tryStart(unsigned index);
    void moveBlocks(unsigned index);
    void moveList(unsigned index);
    void clearOrderingTable(unsigned index);
    void finishAfter(unsigned index, std::uint64_t cycles);
    void finish(unsigned index);
    void updateInterrupt();

    Scheduler                  &scheduler_;
    SystemMemory               &memory_;
    InterruptController        &interrupts_;
    std::array<ChannelState, 7> channels_;
    p_word                      enables_   = 0x07654321; ///< DPCR
    p_word                      interrupt_ = 0;          ///< DICR without its master flag
    bool                        master_    = false;      ///< DICR bit 31
};
