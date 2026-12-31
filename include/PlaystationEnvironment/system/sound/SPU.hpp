#pragma once

#include "data_types.hpp"
#include "system/cpu/InterruptController.hpp"
#include "system/memory/DMA.hpp"
#include "system/memory/IODevice.hpp"
#include "system/timing/Scheduler.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

/// One moment of sound at 44.1 kHz.
struct StereoSample {
    std::int16_t left  = 0;
    std::int16_t right = 0;

    bool operator==(const StereoSample &) const = default;
};

/**
 * @brief The sound processor (1F801C00h – 1F801FFFh) and its 512 KiB of RAM.
 *
 * 24 voices of ADPCM samples or noise, with their envelopes and volume sweeps,
 * pitch modulation, reverb, the capture buffers and the interrupt.
 *
 * It makes a sample every 768 CPU cycles, on the console's clock. It works
 * behind: the samples due are made when a register is accessed, so software
 * sees no difference, and otherwise a batch at a time. Only its interrupt may
 * come late for that, by under a millisecond.
 *
 * Voices are keyed on and off at the next sample. On a console two writes to the
 * same register are nearly always further apart than that, but native code is
 * faster: writes that fall into one sample add up, instead of the last one
 * undoing the others.
 *
 * Everything needs the scheduler's lock.
 */
class SPU final : public IODevice, public DMADevice {
    public:
    static constexpr p_word            kBase            = 0x1F801C00;
    static constexpr p_word            kSize            = 0x400;
    static constexpr unsigned          kVoices          = 24;
    static constexpr unsigned          kSampleRate      = 44100;
    static constexpr Scheduler::Cycles kCyclesPerSample = Scheduler::kClockHz / kSampleRate;
    static constexpr p_word            kRAMSize         = 0x80000; ///< in bytes

    SPU(Scheduler &scheduler, InterruptController &interrupts);

    void reset();

    /// Makes the samples due by now.
    void update();

    /// Where the finished sound goes, a batch at a time.
    void setOutput(std::function<void(std::span<const StereoSample>)> output) {
        output_ = std::move(output);
    }
    /// The disc drive's sound, asked for once a sample.
    void setDiscInput(std::function<StereoSample()> input) {
        disc_ = std::move(input);
    }

    /// Sound RAM, as halfwords.
    std::span<const p_half> ram() const {
        return ram_;
    }
    /// All there is to see, for debugging. Unlike reading the registers it changes nothing.
    struct State {
        struct Voice {
            p_word address = 0; ///< in bytes: where it reads next
            p_byte phase   = 0; ///< attack, decay, sustain, release
        };
        std::array<p_half, 0x140>  registers{}; ///< as they read, from 1F801C00h on
        std::array<Voice, kVoices> voices{};
    };
    State state();

    /// What the noise generator puts out now. Nothing on the console can set it;
    /// tests start it where Beetle PSX's was.
    void setNoiseLevel(p_half level) {
        noiseLevel_ = level;
        noiseTimer_ = 0;
    }

    p_word   readRegister(p_word address, unsigned width) override;
    void     writeRegister(p_word address, p_word value, unsigned width) override;
    void     dmaWrite(std::span<const p_word> words) override;
    void     dmaRead(std::span<p_word> words) override;
    unsigned dmaCyclesPerWord() const override {
        return 64; // it moves twelve words between two samples
    }

    private:
    /// Volume that moves by itself, from its control register.
    struct Sweep {
        std::int16_t level   = 0;
        p_word       counter = 0;

        void clock(p_half control);
    };

    enum class Phase : p_byte { Attack, Decay, Sustain, Release };

    struct Voice {
        p_word address   = 0; ///< the halfword it reads next
        p_word loop      = 0; ///< and where it goes from the end of the sample
        bool   loopFixed = false; ///< set by software: the sample's own mark is ignored
        p_byte shift     = 0;
        p_byte filter    = 0;
        p_byte flags     = 0;

        std::array<std::int16_t, 32> decoded{}; ///< a ring
        std::array<std::int16_t, 2>  history{}; ///< the last two
        unsigned                     readAt    = 0;
        unsigned                     writeAt   = 0;
        unsigned                     available = 0;
        p_word                       position  = 0; ///< between two samples, in 1/4096
        unsigned                     delay     = 0; ///< samples until it starts to move

        Phase                phase   = Phase::Release;
        std::int16_t         level   = 0;
        p_word               counter = 0;
        std::array<Sweep, 2> volume;
        int                  output = 0; ///< before its volume, for the next voice's pitch
    };

    /// Reverb of one side; they take turns.
    struct ReverbSide {
        std::array<std::int16_t, 64> input{};  ///< at 44.1 kHz
        std::array<std::int16_t, 32> output{}; ///< at 22.05 kHz
    };

    p_half &reg(p_word offset) {
        return registers_[offset >> 1];
    }
    p_half reg(p_word offset) const {
        return registers_[offset >> 1];
    }
    std::int16_t signedReg(p_word offset) const {
        return static_cast<std::int16_t>(reg(offset));
    }
    p_word voiceBits(p_word offset) const {
        return reg(offset) | p_word{reg(offset + 2)} << 16;
    }

    p_half readHalf(p_word offset);
    void   writeHalf(p_word offset, p_half value);

    void                makeSample();
    void                runVoice(unsigned index, std::array<int, 2> &dry, std::array<int, 2> &wet);
    void                decode(unsigned index);
    void                runEnvelope(Voice &voice, p_word control);
    void                runNoise();
    std::array<int, 2>  runReverb(const std::array<int, 2> &input);
    std::int16_t        reverbSide(unsigned side, int input);
    p_word              reverbAddress(p_half distance, int more = 0) const;

    void   touch(p_word address);
    void   store(p_word address, p_half value);
    p_half load(p_word address);
    void   transferWrite(p_half value);
    p_half transferRead();
    void   flushFifo();
    void   dmaBusy(std::size_t words);
    void   scheduleNext();

    Scheduler                                         &scheduler_;
    InterruptController                               &interrupts_;
    std::function<void(std::span<const StereoSample>)> output_;
    std::function<StereoSample()>                      disc_;

    std::vector<p_half>         ram_;
    std::array<p_half, 0x140>   registers_{}; ///< as last written
    std::array<Voice, kVoices>  voices_;
    std::array<Sweep, 2>        mainVolume_;
    p_word                      keyOn_  = 0; ///< for the next sample
    p_word                      keyOff_ = 0;
    p_word                      ended_  = 0;
    std::uint64_t               samples_    = 0; ///< made since reset
    p_half                      applied_    = 0; ///< the control bits that the status shows
    bool                        secondHalf_ = false; ///< of the capture buffers
    bool                        interrupt_  = false;

    p_word              transfer_ = 0; ///< the halfword that is next
    std::vector<p_half> fifo_;
    Scheduler::Cycles   busyUntil_ = 0;

    p_half noiseLevel_ = 0;
    p_word noiseTimer_ = 0;

    p_word                    reverbAt_ = 0;
    std::array<ReverbSide, 2> reverb_;

    std::vector<StereoSample> made_; ///< and not handed to output_ yet
};
