#pragma once

#include "data_types.hpp"
#include "system/cdrom/DiscImage.hpp"
#include "system/cdrom/DiscSound.hpp"
#include "system/cpu/InterruptController.hpp"
#include "system/memory/DMA.hpp"
#include "system/memory/IODevice.hpp"
#include "system/timing/Scheduler.hpp"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

/**
 * @brief The disc drive (1F801800h – 1F801803h).
 *
 * Commands are answered by interrupts, one at a time, in the order and with about
 * the delays of the console. Sectors come at the speed of the disc whether or not
 * software takes them: the drive keeps the oldest one it has announced and the
 * newest, and the ones between are lost.
 *
 * Any disc is accepted, licensed or not, as by a console with a modchip.
 *
 * Everything needs the scheduler's lock.
 */
class CDROM final : public IODevice, public DMADevice {
    public:
    static constexpr p_word kBase = 0x1F801800;
    static constexpr p_word kSize = 4;

    CDROM(Scheduler &scheduler, InterruptController &interrupts);

    void reset();

    /// Puts a disc in, or null for none, before power-on. Changing it later is
    /// openLid() and closeLid().
    void setDisc(std::shared_ptr<DiscImage> disc) {
        disc_ = std::move(disc);
    }
    const std::shared_ptr<DiscImage> &disc() const {
        return disc_;
    }
    /// Stops the drive and takes the disc out; software is told.
    void openLid();
    void closeLid(std::shared_ptr<DiscImage> disc);

    /// Reads data and seeks this many times faster than the console; 1 is normal.
    /// Sound keeps its pace. The drive then waits for software to take each sector.
    void setFastLoading(unsigned factor) {
        fast_ = factor == 0 ? 1 : factor;
    }

    /// The letter that ends the console's region, as in DiscImage::region().
    void setRegion(char region) {
        region_ = region;
    }

    /// The drive's sound: the next of 44100 samples a second.
    StereoSample nextSound() {
        return sound_.next();
    }
    /// Called before the sound changes, for what has been played so far.
    void setSoundHook(std::function<void()> hook) {
        beforeSound_ = std::move(hook);
    }

    p_word   readRegister(p_word address, unsigned width) override;
    void     writeRegister(p_word address, p_word value, unsigned width) override;
    void     dmaWrite(std::span<const p_word>) override {
    }
    void     dmaRead(std::span<p_word> words) override;
    unsigned dmaCyclesPerWord() const override {
        return 24;
    }

    private:
    using Bytes = std::vector<p_byte>;

    /// What software sees of an interrupt.
    struct Answer {
        p_byte interrupt = 0;
        Bytes  bytes;
        bool   sector = false; ///< comes with waiting_
    };
    enum class State : p_byte {
        Stopped,
        Idle, ///< turning, staying at a place
        Seeking,
        Reading,
        Playing,
    };
    /// Fewest and most parameters of a command; none is wrong when it is not one.
    struct Parameters {
        p_byte least, most;
    };

    p_byte readByte(unsigned index);
    void   writeByte(unsigned index, p_byte value);
    p_byte nextData();

    // Commands and answers
    void                                          onCommand();
    void                                          execute(p_byte command, const Bytes &parameters);
    void                                          test(const Bytes &parameters);
    static std::optional<Parameters>              parametersOf(p_byte command);
    p_byte                                        status() const;
    void                                          answer(p_byte interrupt, Bytes bytes, bool sector = false);
    void                                          acknowledge() {
        answer(3, {status()});
    }
    void fail(p_byte error) {
        answer(5, {static_cast<p_byte>(status() | 1), error});
    }
    /// The second answer to a command, made when its time has come.
    void later(Scheduler::Cycles cycles, std::function<Answer()> what);
    void laterStatus(Scheduler::Cycles cycles) {
        later(cycles, [this] { return Answer{2, {status()}}; });
    }
    void deliver();
    void deliverSoon();
    void updateInterrupt();

    // The drive
    void              onDrive();
    void              seek(State next);
    void              arrive();
    void              stopDrive(State state, bool quiet = true);
    void              readSector();
    void              playSector();
    Scheduler::Cycles sectorTime() const;
    Scheduler::Cycles seekTime(int from, int to) const;
    int               place() const;
    void              silence();

    Scheduler           &scheduler_;
    InterruptController &interrupts_;

    std::shared_ptr<DiscImage> disc_;
    std::function<void()>      beforeSound_;
    unsigned                   fast_   = 1;
    char                       region_ = 'A';

    // Host side
    p_byte                 bank_      = 0;
    p_byte                 mask_      = 0;
    p_byte                 interrupt_ = 0;
    bool                   line_      = false; ///< interrupt_ gets through the mask
    std::array<p_byte, 16> result_{};
    unsigned               resultSize_ = 0;
    unsigned               resultAt_   = 0;
    Bytes                  parameters_;
    std::optional<p_byte>  command_;      ///< written and not carried out yet
    bool                   ready_ = false; ///< and only waiting for an acknowledgement
    std::function<Answer()> later_;
    std::optional<Answer>  second_, data_; ///< waiting for an acknowledgement
    Bytes                  waiting_;       ///< the sector that data_ announces
    Bytes                  announced_;     ///< the one last announced
    Bytes                  requested_;     ///< the one being read
    std::size_t            requestedAt_ = 0;

    // Drive side
    State              state_     = State::Stopped;
    State              afterSeek_ = State::Idle;
    bool               lidOpen_   = false;
    bool               lidOpened_ = false; ///< until software has seen it
    std::optional<int> setLocation_;       ///< asked for and not gone to
    int                target_ = 0;        ///< of a seek
    int                sector_ = 0;        ///< the next to pass, or to stay at
    bool               seekForCommand_ = false; ///< it is answered at the end
    bool               seekData_       = false; ///< by the headers of data sectors
    int                skip_           = 0; ///< fast forward or back
    unsigned           playTrack_      = 0; ///< for the automatic pause; 0 is not known yet
    p_byte             mode_           = 0x20;
    bool               wholeSectors_   = true;
    std::array<p_byte, 2>              filter_{}; ///< file and channel
    std::optional<std::array<p_byte, 8>> header_;
    DiscSound                          sound_;
    std::array<p_byte, 4>              volumeWanted_{0x80, 0, 0x80, 0}; ///< until it is applied
    bool                               soundMapReported_ = false;
};
