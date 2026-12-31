/**
 * @file MDEC.cpp
 * @brief The picture decoder.
 */

#include "system/mdec/MDEC.hpp"

#include <algorithm>

namespace {

constexpr p_word            kReset       = 1u << 31;
constexpr p_word            kInRequest   = 1u << 30;
constexpr p_word            kOutRequest  = 1u << 29;
constexpr p_word            kSigned      = 1u << 26;
constexpr p_word            kBit15       = 1u << 25;
constexpr p_half            kNoneLeft    = 0xFFFF;
constexpr p_half            kEndOfBlock  = 0xFE00;
constexpr unsigned          kFirstY      = 2;   ///< block_ of Y1
constexpr Scheduler::Cycles kBlockCycles = 512; ///< on average, on a console

enum Command : p_word { Decode = 1, SetQuantisation = 2, SetScale = 3 };

/// Where the coefficients go: up and down the diagonals.
constexpr auto kZigZag = [] {
    std::array<p_byte, 64> order{};
    int                    x = 0, y = 0;
    for (p_byte &place : order) {
        place         = static_cast<p_byte>(y * 8 + x);
        const bool up = (x + y) % 2 == 0;
        int       &to = up ? x : y, &from = up ? y : x;
        if (to == 7) {
            ++from;
        } else {
            ++to;
            if (from != 0)
                --from;
        }
    }
    return order;
}();

constexpr int signed10(p_half half) {
    return ((half & 0x3FF) ^ 0x200) - 0x200;
}

/// The decoder keeps 9 bits of a result before it limits it to 8.
constexpr int limited(int value) {
    return std::clamp(((value & 0x1FF) ^ 0x100) - 0x100, -128, 127);
}

} // namespace

MDEC::MDEC(Scheduler &scheduler, DMA &dma) : scheduler_(scheduler), dma_(dma) {
    scheduler_.setHandler(Scheduler::Event::MDEC, [this] { onEvent(); });
}

void MDEC::reset() {
    abort();
    requests_     = 0;
    quantisation_ = {};
    scale_        = {};
}

/// What a write to the control register resets: all but the tables.
void MDEC::abort() {
    scheduler_.cancel(Scheduler::Event::MDEC);
    input_.clear();
    output_.clear();
    pixels_.clear();
    sent_    = 0;
    command_ = 0;
    busy_    = false;
    left_    = 0;
    at_      = 0;
    block_   = 0;
    readyAt_ = 0;
    taken_   = 0;
}

// ── Registers ────────────────────────────────────────────────────────────────

p_word MDEC::readRegister(p_word address, unsigned) {
    if ((address & 4) == 0)
        return nextPixels();
    run();
    return status() >> (8 * (address & 3));
}

void MDEC::writeRegister(p_word address, p_word value, unsigned) {
    if ((address & 4) == 0) {
        input_.push_back(value);
        run();
    } else {
        if ((value & kReset) != 0)
            abort();
        requests_ = value & (kInRequest | kOutRequest);
    }
    wake();
}

p_word MDEC::status() const {
    const auto bit = [](bool set, unsigned number) { return static_cast<p_word>(set) << number; };
    // With pixels waiting it is their block, or else the one being read.
    const p_word block = !output_.empty() ? output_.front().block : inColour() ? (block_ + 4) % 6 : 4;
    return bit(output_.empty(), 31) | bit(input_.size() >= kFIFO, 30) | bit(busy_, 29) |
           bit((requests_ & kInRequest) != 0 && busy_ && left_ != kNoneLeft && input_.empty(), 28) |
           bit((requests_ & kOutRequest) != 0 &&
                   (output_.size() >= kFIFO || (!busy_ && !inColour() && !output_.empty())),
               27) |
           (command_ >> 25 & 0xF) << 23 | block << 16 | left_;
}

/// The next word of pixels. The console holds a reader up while one is being made.
p_word MDEC::nextPixels() {
    run();
    if (output_.empty())
        run(true);
    if (output_.empty())
        return 0;
    const p_word word = output_.front().word;
    output_.pop_front();
    run();
    wake();
    return word;
}

// ── DMA ──────────────────────────────────────────────────────────────────────

/// The same as the request bits of the status. A picture without colour can end with
/// less than the 32 words that are usually waited for; no more would come.
bool MDEC::dmaReady(bool toDevice) {
    run();
    return (status() >> (toDevice ? 28 : 27) & 1) != 0;
}

void MDEC::dmaWrite(std::span<const p_word> words) {
    input_.insert(input_.end(), words.begin(), words.end());
    run();
    wake();
}

void MDEC::dmaRead(std::span<p_word> words) {
    for (p_word &word : words)
        word = nextPixels();
}

/// Blocks come out one after the other: Y1, Y2 to its right, Y3 and Y4 below.
bool MDEC::dmaOrder(std::span<int> offsets) {
    if (!inColour())
        return false;
    const unsigned row = depth() == Depth::Bits24 ? 6 : 4; // words in a row of a block
    for (int &offset : offsets) {
        const unsigned line  = taken_ / row % 8;
        const bool     right = taken_ / (row * 8) % 2 != 0;
        offset               = static_cast<int>(row * line) - (right ? static_cast<int>(row * 7) : 0);
        taken_               = (taken_ + 1) % (row * 32);
    }
    return true;
}

// ── Decoding ─────────────────────────────────────────────────────────────────

/// Goes on as far as the input, the room for pixels and the time allow; in a
/// @p hurry whatever the time, until there are pixels.
void MDEC::run(bool hurry) {
    while (true) {
        if (!hurry && scheduler_.now() < readyAt_)
            return;
        for (; sent_ < pixels_.size() && output_.size() < kFIFO; ++sent_)
            output_.push_back({pixels_[sent_], pixelsBlock_});
        if (sent_ < pixels_.size() || (hurry && !output_.empty()))
            return;
        if (busy_ && left_ == kNoneLeft)
            busy_ = false;
        if (input_.empty())
            return;
        const p_word word = input_.front();
        input_.pop_front();
        if (busy_)
            parameter(word);
        else
            begin(word);
    }
}

/// Sees to it that waiting DMA channels go on: not from here, since one of them may
/// be what called, but as an event of its own.
void MDEC::wake() {
    scheduler_.schedule(Scheduler::Event::MDEC, std::max(scheduler_.now(), readyAt_));
}

void MDEC::onEvent() {
    run();
    if (scheduler_.now() < readyAt_)
        wake();
    if (dmaReady(true))
        dma_.resume(DMA::Channel::MDECIn);
    if (dmaReady(false))
        dma_.resume(DMA::Channel::MDECOut);
}

void MDEC::begin(p_word command) {
    command_ = command;
    loaded_  = 0;
    switch (command >> 29) {
        case Decode:
            busy_ = true;
            left_ = static_cast<p_half>(command - 1);
            // What is left of the picture before is gone.
            output_.clear();
            at_    = 0;
            block_ = inColour() ? 0 : kFirstY;
            taken_ = 0;
            break;
        case SetQuantisation:
            busy_ = true;
            left_ = (command & 1) != 0 ? 31 : 15;
            break;
        case SetScale:
            busy_ = true;
            left_ = 31;
            break;
        default: left_ = static_cast<p_half>(command); break;
    }
}

void MDEC::parameter(p_word word) {
    --left_;
    switch (command_ >> 29) {
        case Decode:
            compressed(static_cast<p_half>(word));
            compressed(static_cast<p_half>(word >> 16));
            break;
        case SetQuantisation:
            for (unsigned i = 0; i < 4; ++i, ++loaded_)
                quantisation_[loaded_ / 64][loaded_ % 64] = static_cast<p_byte>(word >> (8 * i));
            break;
        default: // the scale; its low 3 bits do not count
            for (unsigned i = 0; i < 2; ++i, ++loaded_)
                scale_[loaded_] = static_cast<std::int16_t>(static_cast<std::int16_t>(word >> (16 * i)) >> 3);
            break;
    }
}

void MDEC::compressed(p_half half) {
    if (at_ == 0) {
        if (half == kEndOfBlock) // padding between blocks
            return;
        coefficients_.fill(0);
        quant_ = half >> 10;
        coefficient(signed10(half));
    } else {
        at_ += half >> 10; // zeros. The end code has 63 of them
        if (at_ < 64)
            coefficient(signed10(half));
    }
    if (at_ >= 64)
        finishBlock();
}

/// Puts the next coefficient in its place, with 4 bits of fraction.
void MDEC::coefficient(int value) {
    if (quant_ == 0) { // neither quantised nor in zigzag
        coefficients_[at_++] = static_cast<std::int16_t>(value * 32);
        return;
    }
    // The first one is not scaled. Rounding is half a step towards zero.
    const int product             = value * quantisation_[block_ < kFirstY ? 1 : 0][at_];
    const int whole               = at_ == 0 ? product : (product * static_cast<int>(quant_)) >> 3;
    const int scaled              = whole * 16 + (product < 0 ? 8 : product > 0 ? -8 : 0);
    coefficients_[kZigZag[at_++]] = static_cast<std::int16_t>(std::clamp(scaled, -0x4000, 0x3FFF));
}

void MDEC::finishBlock() {
    at_      = 0;
    readyAt_ = std::max(readyAt_, scheduler_.now()) + kBlockCycles;
    transform(block_ == 0 ? red_ : block_ == 1 ? blue_ : luminance_);
    if (block_ >= kFirstY)
        makePixels();
    if (inColour())
        block_ = (block_ + 1) % 6;
}

/// The inverse cosine transform, with whatever is in the scale table: down the
/// columns first and then along the rows, rounding after each.
void MDEC::transform(Block &block) const {
    const auto rounded = [](int sum) { return (sum + 0x4000) >> 15; };
    std::array<int, 64> columns{};
    for (unsigned x = 0; x < 8; ++x) {
        for (unsigned y = 0; y < 8; ++y) {
            int sum = 0;
            for (unsigned i = 0; i < 8; ++i)
                sum += coefficients_[i * 8 + x] * scale_[i * 8 + y];
            columns[y * 8 + x] = rounded(sum);
        }
    }
    for (unsigned y = 0; y < 8; ++y) {
        for (unsigned x = 0; x < 8; ++x) {
            int sum = 0;
            for (unsigned i = 0; i < 8; ++i)
                sum += columns[y * 8 + i] * scale_[i * 8 + x];
            block[y * 8 + x] = static_cast<std::int8_t>(limited(rounded(sum)));
        }
    }
}

void MDEC::makePixels() {
    const bool isSigned = (command_ & kSigned) != 0;
    pixels_.clear();
    sent_        = 0;
    pixelsBlock_ = static_cast<p_byte>(inColour() ? block_ - kFirstY : 4);

    p_word     word = 0;
    unsigned   bits = 0;
    const auto put  = [&](p_word value, unsigned size) {
        word |= value << bits;
        bits += size;
        if (bits >= 32) {
            pixels_.push_back(word);
            bits -= 32;
            word = bits == 0 ? 0 : value >> (size - bits);
        }
    };

    if (!inColour()) {
        const p_word flip = isSigned ? 0 : 0x80;
        for (const std::int8_t value : luminance_) {
            if (depth() == Depth::Bits8)
                put(static_cast<p_byte>(value) ^ flip, 8);
            else // the upper 4 bits, rounded
                put((static_cast<p_byte>(std::min(value + 8, 127)) ^ flip) >> 4, 4);
        }
        return;
    }

    const unsigned right = (block_ - kFirstY) % 2 * 4, below = (block_ - kFirstY) / 2 * 4;
    for (unsigned y = 0; y < 8; ++y) {
        for (unsigned x = 0; x < 8; ++x) {
            const unsigned from = (below + y / 2) * 8 + right + x / 2;
            const int      cr = red_[from], cb = blue_[from], light = luminance_[y * 8 + x];
            // 1.402, 0.3437, 0.7143 and 1.772, in 256ths. Green loses some bits.
            const std::array<int, 3> add = {cr * 359, (cb * -88 & ~0x1F) + (cr * -183 & ~0x07), cb * 454};
            p_word                   pixel = 0;
            for (unsigned i = 0; i < 3; ++i) {
                const int channel = limited(light + ((add[i] + 0x80) >> 8)) + 128;
                if (depth() == Depth::Bits24)
                    put(static_cast<p_word>(isSigned ? channel ^ 0x80 : channel), 8);
                else
                    pixel |= static_cast<p_word>(std::min((channel + 4) >> 3, 31) ^ (isSigned ? 0x10 : 0)) << (5 * i);
            }
            if (depth() == Depth::Bits15)
                put(pixel | ((command_ & kBit15) != 0 ? 0x8000u : 0u), 16);
        }
    }
}
