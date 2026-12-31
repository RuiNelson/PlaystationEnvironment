#pragma once

#include "data_types.hpp"
#include "system/memory/DMA.hpp"
#include "system/memory/IODevice.hpp"
#include "system/timing/Scheduler.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <span>
#include <vector>

/**
 * @brief The picture decoder (1F801820h – 1F801827h).
 *
 * Turns compressed blocks of 8x8 values into pixels of 4, 8, 15 or 24 bits. It takes
 * about as long as the console's, and stops while nobody takes the pixels, so DMA
 * channels 0 and 1 run side by side as they do there.
 *
 * It is more patient than the console in two ways: input beyond the 32 words that
 * fit is kept, and whoever reads pixels that are still being made gets them at once.
 *
 * Everything needs the scheduler's lock.
 */
class MDEC final : public IODevice, public DMADevice {
    public:
    static constexpr p_word kBase = 0x1F801820;
    static constexpr p_word kSize = 8;

    /// @p dma is told when a channel that waits for the decoder can go on.
    MDEC(Scheduler &scheduler, DMA &dma);

    void reset();

    p_word readRegister(p_word address, unsigned width) override;
    void   writeRegister(p_word address, p_word value, unsigned width) override;

    bool dmaReady(bool toDevice) override;
    void dmaWrite(std::span<const p_word> words) override;
    void dmaRead(std::span<p_word> words) override;
    /// Puts the rows of a macroblock's four blocks next to each other.
    bool dmaOrder(std::span<int> offsets) override;

    private:
    enum class Depth : p_byte { Bits4, Bits8, Bits24, Bits15 };
    using Block = std::array<std::int8_t, 64>; ///< row by row

    struct Output {
        p_word word;
        p_byte block; ///< as in the status
    };

    static constexpr std::size_t kFIFO = 32; ///< words, in and out

    Depth depth() const {
        return static_cast<Depth>(command_ >> 27 & 3);
    }
    bool inColour() const {
        return depth() >= Depth::Bits24;
    }
    p_word status() const;
    p_word nextPixels();
    void   abort();

    void run(bool hurry = false);
    void wake();
    void onEvent();

    void begin(p_word command);
    void parameter(p_word word);
    void compressed(p_half half);
    void coefficient(int value);
    void finishBlock();
    void transform(Block &block) const;
    void makePixels();

    Scheduler &scheduler_;
    DMA       &dma_;

    std::deque<p_word> input_;
    std::deque<Output> output_;

    p_word requests_ = 0;     ///< bits 29 and 30 of the control register
    p_word command_  = 0;
    bool   busy_     = false; ///< with a command
    p_half left_     = 0;     ///< parameters still to come, minus 1
    p_byte loaded_   = 0;     ///< parameters of a table command so far

    std::array<std::array<p_byte, 64>, 2>  quantisation_{}; ///< luminance, colour
    std::array<std::int16_t, 64>           scale_{};

    // The block being read
    std::array<std::int16_t, 64> coefficients_{};
    unsigned                     at_    = 0; ///< the next coefficient; 0 before the block
    unsigned                     quant_ = 0;
    unsigned                     block_ = 0; ///< Cr, Cb, Y1 to Y4; Y1 without colour

    Block red_{}, blue_{}, luminance_{}; ///< Cr, Cb and the latest Y

    /// Pixels of the latest block that did not fit in output_ yet, from sent_ on.
    std::vector<p_word> pixels_;
    std::size_t         sent_        = 0;
    p_byte              pixelsBlock_ = 0;
    Scheduler::Cycles   readyAt_     = 0; ///< when the latest block is done

    unsigned taken_ = 0; ///< words of the picture that DMA has had, for dmaOrder()
};
