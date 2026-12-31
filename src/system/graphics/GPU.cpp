/**
 * @file GPU.cpp
 * @brief GPU commands, status, transfers and display.
 */

#include "system/graphics/GPU.hpp"

#include "util/Logger.hpp"

#include <algorithm>

namespace {

constexpr int signed11(p_word value) {
    return static_cast<int>(value << 21) >> 21;
}

/// The part of a line and of a frame that a television shows, in video clocks
/// and lines: 2560 clocks make 320 dots of 8.
constexpr unsigned kScreenClocks     = 2560;
constexpr unsigned kScreenLinesNTSC  = 240;
constexpr unsigned kScreenLinesPAL   = 288;
constexpr int      kScreenTopNTSC    = 0x10;

constexpr std::uint32_t kBlack = 0xFF000000;

} // namespace

GPU::GPU(VideoTiming &video, InterruptController &interrupts) : video_(video), interrupts_(interrupts) {
}

void GPU::reset(VideoStandard standard) {
    vram_.clear();
    latch_ = 0;
    writeGP1(0);
    displayMode_ = standard == VideoStandard::PAL ? 8 : 0;
    displayChanged();
}

// ── Status ───────────────────────────────────────────────────────────────────

p_word GPU::status() const {
    const DrawSettings &draw       = rasterizer_.settings;
    const bool          idle       = state_ == State::Command && words_.empty();
    const bool          toRead     = state_ == State::Download;

    p_word value = environment_[1] & 0x7FF;
    value |= p_word{draw.setMask} << 11;
    value |= p_word{draw.checkMask} << 12;
    value |= p_word{!video_.oddField()} << 13; // never odd without interlace
    value |= (displayMode_ >> 7 & 1) << 14;
    value |= (displayMode_ >> 6 & 1) << 16;
    value |= (displayMode_ & 0x3F) << 17;
    value |= p_word{displayOff_} << 23;
    value |= p_word{interrupt_} << 24;
    value |= p_word{idle} << 26;
    value |= p_word{toRead} << 27;
    // Whether a whole block of data would be taken: also while one is coming in.
    const bool empty = idle || state_ == State::Upload;
    value |= p_word{empty} << 28;
    value |= dmaDirection_ << 29;
    const bool request = dmaDirection_ == 1 || (dmaDirection_ == 2 && empty) || (dmaDirection_ == 3 && toRead);
    value |= p_word{request} << 25;
    value |= (lineShown() & 1) << 31;
    return value;
}

/// The line of VRAM on its way to the screen; in VBlank the first one. With 480
/// lines only its parity is right, which is that of the field.
unsigned GPU::lineShown() const {
    const unsigned first = displayStart_ >> 10 & 0x1FF;
    if (video_.inVBlank())
        return first;
    if ((displayMode_ & 0x24) == 0x24)
        return first + (video_.oddField() ? 1 : 0);
    return first + video_.line() - video_.mode().verticalStart;
}

p_word GPU::readGP0() {
    if (state_ != State::Download)
        return latch_;
    p_word word = 0;
    for (unsigned half = 0; half < 2 && !transfer_.done(); ++half) {
        word |= p_word{vram_.at(transfer_.x + transfer_.column, transfer_.y + transfer_.row)} << (16 * half);
        transfer_.next();
    }
    if (transfer_.done())
        state_ = State::Command;
    latch_ = word;
    return word;
}

// ── GP0 ──────────────────────────────────────────────────────────────────────

unsigned GPU::wordsOf(p_word command) {
    const unsigned code = command >> 24;
    switch (code >> 5) {
        case 0: return code == 0x02 ? 3 : 1;
        case 1: { // polygon
            const unsigned corners = (code & 8) != 0 ? 4 : 3;
            return 1 + corners * ((code & 4) != 0 ? 2 : 1) + ((code & 0x10) != 0 ? corners - 1 : 0);
        }
        case 2:  return (code & 0x10) != 0 ? 4 : 3; // line; polylines go their own way
        case 3:  return 2 + ((code & 4) != 0 ? 1 : 0) + ((code & 0x18) == 0 ? 1 : 0);
        case 4:  return 4;
        case 5:
        case 6:  return 3;
        default: return 1;
    }
}

void GPU::writeGP0(p_word word) {
    switch (state_) {
        case State::Upload:
            for (unsigned half = 0; half < 2 && !transfer_.done(); ++half) {
                rasterizer_.store(transfer_.x + transfer_.column, transfer_.y + transfer_.row,
                                  static_cast<p_half>(word >> (16 * half)));
                transfer_.next();
            }
            if (transfer_.done())
                state_ = State::Command;
            return;
        case State::Polyline: polylineWord(word); return;
        case State::Download: // a new command gives up what was not read
            state_ = State::Command;
            [[fallthrough]];
        case State::Command: break;
    }
    words_.push_back(word);
    if (words_.size() == 1 && word >> 29 == 2 && (word >> 27 & 1) != 0) {
        lineFill_                 = Fill{};
        lineFill_.shaded          = (word >> 28 & 1) != 0;
        lineFill_.semiTransparent = (word >> 25 & 1) != 0;
        lineColour_               = word;
        lineHasColour_            = true;
        lineStarted_              = false;
        words_.clear();
        state_ = State::Polyline;
        return;
    }
    if (words_.size() == wordsOf(words_[0])) {
        updateSkippedLines();
        execute();
        words_.clear();
    }
}

void GPU::execute() {
    const p_word   command = words_[0];
    const unsigned code    = command >> 24;
    switch (code >> 5) {
        case 0:
            if (code == 0x02) {
                const p_half colour = static_cast<p_half>((command >> 3 & 0x1F) | (command >> 6 & 0x3E0) |
                                                          (command >> 9 & 0x7C00));
                rasterizer_.clear(words_[1] & 0x3F0, words_[1] >> 16 & 0x1FF, ((words_[2] & 0x3FF) + 0xF) & ~0xFu,
                                  words_[2] >> 16 & 0x1FF, colour);
            } else if (code == 0x1F && !interrupt_) {
                interrupt_ = true;
                interrupts_.raise(Interrupt::GPU);
            }
            break; // the rest does nothing: 01h clears a cache that is not modelled
        case 1: polygon(); break;
        case 2: line(); break;
        case 3: rectangle(); break;
        case 4: {
            const Transfer from = transfer(words_[1], words_[3]);
            const Transfer to   = transfer(words_[2], words_[3]);
            rasterizer_.copy(from.x, from.y, to.x, to.y, to.width, to.height);
            break;
        }
        case 5:
            transfer_ = transfer(words_[1], words_[2]);
            state_    = State::Upload;
            break;
        case 6:
            transfer_ = transfer(words_[1], words_[2]);
            state_    = State::Download;
            break;
        default: environment(command); break;
    }
}

GPU::Transfer GPU::transfer(p_word corner, p_word size) const {
    Transfer block;
    block.x      = corner & 0x3FF;
    block.y      = corner >> 16 & 0x1FF;
    block.width  = ((size - 1) & 0x3FF) + 1;
    block.height = (((size >> 16) - 1) & 0x1FF) + 1;
    return block;
}

Vertex GPU::position(p_word word) const {
    Vertex vertex;
    vertex.x = signed11(word) + rasterizer_.settings.offsetX;
    vertex.y = signed11(word >> 16) + rasterizer_.settings.offsetY;
    return vertex;
}

namespace {

void setColour(Vertex &vertex, p_word word) {
    vertex.r = static_cast<p_byte>(word);
    vertex.g = static_cast<p_byte>(word >> 8);
    vertex.b = static_cast<p_byte>(word >> 16);
}

void setTexture(Vertex &vertex, p_word word) {
    vertex.u = static_cast<p_byte>(word);
    vertex.v = static_cast<p_byte>(word >> 8);
}

void setPalette(Fill &fill, p_word word) {
    fill.paletteX = (word >> 16 & 0x3F) * 16;
    fill.paletteY = word >> 22 & 0x1FF;
}

} // namespace

void GPU::polygon() {
    const p_word command = words_[0];
    Fill         fill;
    fill.raw              = (command >> 24 & 1) != 0;
    fill.semiTransparent  = (command >> 25 & 1) != 0;
    fill.textured         = (command >> 26 & 1) != 0;
    fill.shaded           = (command >> 28 & 1) != 0;
    const unsigned corner = (command >> 27 & 1) != 0 ? 4 : 3;

    std::array<Vertex, 4> corners;
    std::size_t           next = 1;
    for (unsigned i = 0; i < corner; ++i) {
        const p_word colour = i == 0 || !fill.shaded ? command : words_[next++];
        corners[i]          = position(words_[next++]);
        setColour(corners[i], colour);
        if (fill.textured) {
            const p_word texture = words_[next++];
            setTexture(corners[i], texture);
            if (i == 0)
                setPalette(fill, texture);
            else if (i == 1)
                setPage((environment_[1] & ~0x9FFu) | (texture >> 16 & 0x9FF));
        }
    }
    rasterizer_.triangle({corners[0], corners[1], corners[2]}, fill);
    if (corner == 4)
        rasterizer_.triangle({corners[1], corners[2], corners[3]}, fill);
}

void GPU::rectangle() {
    const p_word command = words_[0];
    Fill         fill;
    fill.raw             = (command >> 24 & 1) != 0;
    fill.semiTransparent = (command >> 25 & 1) != 0;
    fill.textured        = (command >> 26 & 1) != 0;

    Vertex      corner = position(words_[1]);
    std::size_t next   = 2;
    setColour(corner, command);
    if (fill.textured) {
        setTexture(corner, words_[next]);
        setPalette(fill, words_[next++]);
    }
    static constexpr int kSizes[4] = {0, 1, 8, 16};
    int                  width     = kSizes[command >> 27 & 3];
    int                  height    = width;
    if (width == 0) {
        width  = static_cast<int>(words_[next] & 0x3FF);
        height = static_cast<int>(words_[next] >> 16 & 0x1FF);
    }
    rasterizer_.rectangle(corner, width, height, fill);
}

void GPU::line() {
    const p_word command = words_[0];
    Fill         fill;
    fill.semiTransparent = (command >> 25 & 1) != 0;
    fill.shaded          = (command >> 28 & 1) != 0;
    Vertex from          = position(words_[1]);
    Vertex to            = position(words_.back());
    setColour(from, command);
    setColour(to, fill.shaded ? words_[2] : command);
    rasterizer_.line(from, to, fill);
}

void GPU::polylineWord(p_word word) {
    if (lineStarted_ && (word & 0xF000F000) == 0x50005000 && (!lineFill_.shaded || !lineHasColour_)) {
        state_ = State::Command;
        return;
    }
    if (!lineHasColour_ && lineFill_.shaded) {
        lineColour_    = word;
        lineHasColour_ = true;
        return;
    }
    Vertex to = position(word);
    setColour(to, lineColour_);
    lineHasColour_ = false;
    if (lineStarted_) {
        updateSkippedLines();
        rasterizer_.line(lineFrom_, to, lineFill_);
    }
    lineFrom_    = to;
    lineStarted_ = true;
}

void GPU::setPage(p_word page) {
    environment_[1]    = page;
    DrawSettings &draw = rasterizer_.settings;
    draw.pageX         = (page & 0xF) * 64;
    draw.pageY         = (page >> 4 & 1) * 256;
    draw.blend         = static_cast<Blend>(page >> 5 & 3);
    draw.textureDepth  = page >> 7 & 3;
}

void GPU::environment(p_word word) {
    const unsigned number = word >> 24 & 0xF;
    DrawSettings  &draw   = rasterizer_.settings;
    switch (number) {
        case 1:
            setPage(word & 0x3FFF);
            draw.dither        = (word >> 9 & 1) != 0;
            draw.drawToDisplay = (word >> 10 & 1) != 0;
            draw.flipX         = (word >> 12 & 1) != 0;
            draw.flipY         = (word >> 13 & 1) != 0;
            break;
        case 2:
            environment_[2]    = word & 0xFFFFF;
            draw.windowMaskX   = (word & 0x1F) * 8;
            draw.windowMaskY   = (word >> 5 & 0x1F) * 8;
            draw.windowOffsetX = (word >> 10 & 0x1F) * 8 & draw.windowMaskX;
            draw.windowOffsetY = (word >> 15 & 0x1F) * 8 & draw.windowMaskY;
            break;
        case 3:
            environment_[3] = word & 0xFFFFF;
            draw.left       = static_cast<int>(word & 0x3FF);
            draw.top        = static_cast<int>(word >> 10 & 0x1FF);
            break;
        case 4:
            environment_[4] = word & 0xFFFFF;
            draw.right      = static_cast<int>(word & 0x3FF);
            draw.bottom     = static_cast<int>(word >> 10 & 0x1FF);
            break;
        case 5:
            environment_[5] = word & 0x3FFFFF;
            draw.offsetX    = signed11(word);
            draw.offsetY    = signed11(word >> 11);
            break;
        case 6:
            environment_[6] = word & 3;
            draw.setMask    = (word & 1) != 0;
            draw.checkMask  = (word & 2) != 0;
            break;
        default: break;
    }
}

void GPU::updateSkippedLines() {
    const bool tall = (displayMode_ & 0x24) == 0x24;
    rasterizer_.settings.skippedLines =
        tall && !rasterizer_.settings.drawToDisplay
            ? static_cast<int>(lineShown() & 1)
            : -1;
}

// ── GP1 ──────────────────────────────────────────────────────────────────────

void GPU::abandon() {
    words_.clear();
    state_ = State::Command;
}

void GPU::resetDisplay() {
    displayOff_    = true;
    dmaDirection_  = 0;
    displayStart_  = 0;
    displayAcross_ = 0x200 | (0x200 + 256 * 10) << 12;
    displayDown_   = 0x10 | (0x10 + 240) << 10;
    displayMode_   = 0;
}

void GPU::writeGP1(p_word command) {
    switch (command >> 24 & 0x3F) {
        case 0x00:
            abandon();
            interrupt_ = false;
            resetDisplay();
            for (p_word number = 1; number <= 6; ++number)
                environment(0xE0000000 | number << 24);
            displayChanged();
            break;
        case 0x01: abandon(); break;
        case 0x02: interrupt_ = false; break;
        case 0x03: displayOff_ = (command & 1) != 0; break;
        case 0x04: dmaDirection_ = command & 3; break;
        case 0x05: displayStart_ = command & 0x7FFFF; break;
        case 0x06:
            displayAcross_ = command & 0xFFFFFF;
            displayChanged();
            break;
        case 0x07:
            displayDown_ = command & 0xFFFFF;
            displayChanged();
            break;
        case 0x08:
            displayMode_ = command & 0xFF;
            displayChanged();
            break;
        case 0x09: break; // 2 MiB of VRAM, which no console has
        default:
            if ((command >> 24 & 0x30) == 0x10) {
                const unsigned index = command & 0xF;
                if (index >= 2 && index <= 5)
                    latch_ = environment_[index];
                else if (index == 7)
                    latch_ = 2; // the GPU's version
                else if (index == 8)
                    latch_ = 0;
            } else {
                Logger::log("[gpu] unknown command GP1(%08X)", static_cast<unsigned>(command));
            }
    }
}

// ── Display ──────────────────────────────────────────────────────────────────

void GPU::displayChanged() {
    static constexpr unsigned kClocksPerDot[4] = {10, 8, 5, 4};
    VideoTiming::DisplayMode  mode;
    mode.standard        = (displayMode_ & 8) != 0 ? VideoStandard::PAL : VideoStandard::NTSC;
    mode.interlaced      = (displayMode_ & 0x20) != 0;
    mode.clocksPerDot    = (displayMode_ & 0x40) != 0 ? 7 : kClocksPerDot[displayMode_ & 3];
    mode.horizontalStart = displayAcross_ & 0xFFF;
    mode.horizontalEnd   = displayAcross_ >> 12 & 0xFFF;
    mode.verticalStart   = displayDown_ & 0x3FF;
    mode.verticalEnd     = displayDown_ >> 10 & 0x3FF;
    video_.setMode(mode);
}

GPU::DisplayArea GPU::displayArea() const {
    const unsigned dot    = video_.mode().clocksPerDot;
    const unsigned across = (displayAcross_ >> 12 & 0xFFF) - std::min(displayAcross_ & 0xFFF, displayAcross_ >> 12 & 0xFFF);
    const unsigned down   = (displayDown_ >> 10 & 0x3FF) - std::min(displayDown_ & 0x3FF, displayDown_ >> 10 & 0x3FF);
    DisplayArea    area;
    area.x         = displayStart_ & 0x3FF;
    area.y         = displayStart_ >> 10 & 0x1FF;
    area.width     = (across / dot + 2) & ~3u;
    area.height    = std::min(down, 312u) * ((displayMode_ & 0x24) == 0x24 ? 2 : 1);
    area.enabled   = !displayOff_;
    area.trueColor = (displayMode_ & 0x10) != 0;
    return area;
}

void GPU::compose(Picture &out) const {
    const DisplayArea area  = displayArea();
    const bool        pal   = video_.mode().standard == VideoStandard::PAL;
    const bool        tall  = (displayMode_ & 0x24) == 0x24;
    const unsigned    dot   = video_.mode().clocksPerDot;
    const int         scale = tall ? 2 : 1;
    // The 368-dot mode shows 368 dots, a little more than the others' width.
    const int screenWidth  = dot == 7 ? 368 : static_cast<int>(kScreenClocks / dot);
    const int screenHeight = static_cast<int>(pal ? kScreenLinesPAL : kScreenLinesNTSC) * scale;
    out.width              = std::max(screenWidth, static_cast<int>(area.width));
    out.height             = screenHeight;
    out.pixels.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height), kBlack);
    out.aspect = 4.0f / 3.0f * static_cast<float>(out.width * static_cast<int>(dot)) / static_cast<float>(kScreenClocks);
    if (!area.enabled || area.width == 0 || area.height == 0)
        return;

    // Across, games start anywhere around the edge of the screen, so the
    // picture is centred. Down, NTSC games agree on where the screen is, and
    // some move the picture to shake it; PAL games do not agree at all.
    const int left = (out.width - static_cast<int>(area.width)) / 2;
    const int top  = pal ? (out.height - static_cast<int>(area.height)) / 2
                         : (static_cast<int>(displayDown_ & 0x3FF) - kScreenTopNTSC) * scale;
    const auto expand = [](unsigned five) { return five << 3 | five >> 2; };
    for (int y = 0; y < static_cast<int>(area.height); ++y) {
        const int line = top + y;
        if (line < 0 || line >= out.height)
            continue;
        std::uint32_t *row  = out.pixels.data() + static_cast<std::size_t>(line) * static_cast<std::size_t>(out.width) + left;
        const unsigned from = area.y + static_cast<unsigned>(y);
        for (unsigned x = 0; x < area.width; ++x) {
            if (area.trueColor) {
                const unsigned byte = 3 * x;
                const auto     at   = [&](unsigned offset) {
                    const unsigned index = byte + offset;
                    return static_cast<std::uint32_t>(vram_.at(area.x + index / 2, from) >> (index % 2 * 8) & 0xFF);
                };
                row[x] = kBlack | at(0) << 16 | at(1) << 8 | at(2);
            } else {
                const unsigned pixel = vram_.at(area.x + x, from);
                row[x] = kBlack | expand(pixel & 31) << 16 | expand(pixel >> 5 & 31) << 8 | expand(pixel >> 10 & 31);
            }
        }
    }
}

// ── Ports ────────────────────────────────────────────────────────────────────

p_word GPU::readRegister(p_word address, unsigned) {
    const p_word value = (address & 4) == 0 ? readGP0() : status();
    return value >> (8 * (address & 3));
}

void GPU::writeRegister(p_word address, p_word value, unsigned) {
    value <<= 8 * (address & 3);
    if ((address & 4) == 0)
        writeGP0(value);
    else
        writeGP1(value);
}

bool GPU::dmaReady(bool) {
    return true;
}

void GPU::dmaWrite(std::span<const p_word> words) {
    for (const p_word word : words)
        writeGP0(word);
}

void GPU::dmaRead(std::span<p_word> words) {
    for (p_word &word : words)
        word = readGP0();
}
