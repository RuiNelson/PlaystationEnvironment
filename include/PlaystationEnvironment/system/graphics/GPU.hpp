#pragma once

#include "data_types.hpp"
#include "system/cpu/InterruptController.hpp"
#include "system/graphics/Rasterizer.hpp"
#include "system/memory/DMA.hpp"
#include "system/memory/IODevice.hpp"
#include "system/timing/VideoTiming.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

/// A finished picture: what the television shows at one VBlank.
struct Picture {
    int                        width  = 0;
    int                        height = 0;
    float                      aspect = 4.0f / 3.0f; ///< width to height on the screen: dots are not square
    std::vector<std::uint32_t> pixels;               ///< FFRRGGBBh, width × height
};

/**
 * @brief The GPU's two ports (1F801810h, 1F801814h) and what is behind them.
 *
 * Commands draw into VRAM as soon as their last word arrives, on the thread
 * that sends them, so the GPU never reports being busy drawing. Reading the
 * display area at VBlank gives the picture. Needs the scheduler's lock.
 *
 * Not modelled: the texture cache, and the time drawing takes.
 */
class GPU final : public IODevice, public DMADevice {
    public:
    static constexpr p_word kBase = 0x1F801810;
    static constexpr p_word kSize = 8;

    GPU(VideoTiming &video, InterruptController &interrupts);

    /// Power-on: clears VRAM too. @p standard is what the console starts in.
    void reset(VideoStandard standard);

    void   writeGP0(p_word word);
    void   writeGP1(p_word command);
    p_word readGP0();
    p_word status() const;

    const VRAM &vram() const {
        return vram_;
    }
    const DrawSettings &drawSettings() const {
        return rasterizer_.settings;
    }

    /// Where in VRAM the picture comes from, in 16-bit pixels and lines.
    struct DisplayArea {
        unsigned x         = 0;
        unsigned y         = 0;
        unsigned width     = 0; ///< in dots; 24-bit dots take 1.5 pixels of VRAM
        unsigned height    = 0;
        bool     enabled   = false;
        bool     trueColor = false; ///< 24 bits a dot
    };
    DisplayArea displayArea() const;

    /// The settings as commands have made them, for debugging.
    struct Settings {
        std::array<p_word, 6> drawing{}; ///< the parameters of GP0(E1h) to GP0(E6h)
        p_word                start = 0, across = 0, down = 0, mode = 0; ///< of GP1(05h) to GP1(08h)
    };
    Settings settings() const {
        Settings all{.start = displayStart_, .across = displayAcross_, .down = displayDown_, .mode = displayMode_};
        std::copy_n(environment_.begin() + 1, all.drawing.size(), all.drawing.begin());
        return all;
    }

    /// Puts the current picture into @p out: the display area where it lies on
    /// a television, black around it.
    void compose(Picture &out) const;

    p_word readRegister(p_word address, unsigned width) override;
    void   writeRegister(p_word address, p_word value, unsigned width) override;

    bool dmaReady(bool toDevice) override;
    void dmaWrite(std::span<const p_word> words) override;
    void dmaRead(std::span<p_word> words) override;

    private:
    enum class State { Command, Polyline, Upload, Download };

    /// A block of VRAM moving through GP0, pixel by pixel.
    struct Transfer {
        unsigned x = 0, y = 0, width = 0, height = 0;
        unsigned column = 0, row = 0;

        bool done() const {
            return row >= height;
        }
        void next() {
            if (++column == width) {
                column = 0;
                ++row;
            }
        }
    };

    static unsigned wordsOf(p_word command);

    void     execute();
    void     polygon();
    void     rectangle();
    void     line();
    void     polylineWord(p_word word);
    void     environment(p_word word);
    void     setPage(p_word page);
    void     abandon();
    void     resetDisplay();
    void     displayChanged();
    void     updateSkippedLines();
    unsigned lineShown() const;
    Vertex   position(p_word word) const;
    Transfer transfer(p_word corner, p_word size) const;

    VideoTiming         &video_;
    InterruptController &interrupts_;
    VRAM                 vram_;
    Rasterizer           rasterizer_{vram_};

    State               state_ = State::Command;
    std::vector<p_word> words_; ///< the command being received
    Transfer            transfer_;
    // Polylines are drawn as their vertices come in.
    Vertex lineFrom_;
    Fill   lineFill_;
    p_word lineColour_    = 0;
    bool   lineHasColour_ = false;
    bool   lineStarted_   = false;

    std::array<p_word, 7> environment_{}; ///< the last GP0(E1h) to GP0(E6h), by number
    p_word                latch_ = 0;     ///< what GP0 reads as

    bool     interrupt_     = false;
    bool     displayOff_    = true;
    unsigned dmaDirection_  = 0;
    p_word   displayMode_   = 0; ///< GP1(08h)
    p_word   displayStart_  = 0; ///< GP1(05h)
    p_word   displayAcross_ = 0; ///< GP1(06h)
    p_word   displayDown_   = 0; ///< GP1(07h)
};
