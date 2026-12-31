/**
 * @file GTE.cpp
 * @brief The Geometry Transformation Engine.
 */

#include "system/gte/GTE.hpp"

#include <algorithm>
#include <bit>

namespace {

// Bits of FLAG. For the three axes they follow each other downwards.
constexpr p_word kMacOver        = 1u << 30;
constexpr p_word kMacUnder       = 1u << 27;
constexpr p_word kIRSaturated    = 1u << 24;
constexpr p_word kColourOut      = 1u << 21;
constexpr p_word kDepthSaturated = 1u << 18;
constexpr p_word kDivideOverflow = 1u << 17;
constexpr p_word kMac0Over       = 1u << 16;
constexpr p_word kMac0Under      = 1u << 15;
constexpr p_word kScreenX        = 1u << 14;
constexpr p_word kScreenY        = 1u << 13;
constexpr p_word kIR0Saturated   = 1u << 12;
constexpr p_word kWritableFlags  = 0x7FFFF000;
constexpr p_word kErrorFlags     = 0x7F87E000; ///< those that set bit 31

constexpr std::int32_t signed16(p_word value) {
    return static_cast<std::int16_t>(value);
}

constexpr p_word pack(std::int32_t low, std::int32_t high) {
    return static_cast<p_half>(low) | static_cast<p_word>(high) << 16;
}

/// The hardware's table of reciprocals.
constexpr auto kReciprocals = [] {
    std::array<p_byte, 257> table{};
    for (int i = 0; i < 257; ++i)
        table[static_cast<std::size_t>(i)] = static_cast<p_byte>(std::max(0, (0x40000 / (i + 0x100) + 1) / 2 - 0x101));
    return table;
}();

template <typename Matrix>
p_word readMatrix(const Matrix &m, unsigned index) {
    if (index == 4)
        return static_cast<p_word>(std::int32_t{m[2][2]});
    const unsigned first = index * 2;
    return pack(m[first / 3][first % 3], m[(first + 1) / 3][(first + 1) % 3]);
}

template <typename Matrix>
void writeMatrix(Matrix &m, unsigned index, p_word value) {
    const unsigned first     = index * 2;
    m[first / 3][first % 3] = static_cast<std::int16_t>(value);
    if (index != 4)
        m[(first + 1) / 3][(first + 1) % 3] = static_cast<std::int16_t>(value >> 16);
}

} // namespace

// ── Registers ────────────────────────────────────────────────────────────────

GTE::Colour GTE::unpackColour(p_word word) {
    return {static_cast<p_byte>(word), static_cast<p_byte>(word >> 8), static_cast<p_byte>(word >> 16),
            static_cast<p_byte>(word >> 24)};
}

p_word GTE::packColour(Colour colour) {
    return p_word{colour.r} | p_word{colour.g} << 8 | p_word{colour.b} << 16 | p_word{colour.code} << 24;
}

p_word GTE::readData(unsigned index) const {
    switch (index & 31) {
        case 0:
        case 2:
        case 4:  return pack(v_[index / 2][0], v_[index / 2][1]);
        case 1:
        case 3:
        case 5:  return static_cast<p_word>(v_[index / 2][2]);
        case 6:  return packColour(rgbc_);
        case 7:  return otz_;
        case 8:  return static_cast<p_word>(ir0_);
        case 9:
        case 10:
        case 11: return static_cast<p_word>(ir_[index - 9]);
        case 12:
        case 13:
        case 14: return pack(sxy_[index - 12].x, sxy_[index - 12].y);
        case 15: return pack(sxy_[2].x, sxy_[2].y);
        case 16:
        case 17:
        case 18:
        case 19: return sz_[index - 16];
        case 20:
        case 21:
        case 22: return packColour(rgb_[index - 20]);
        case 23: return res1_;
        case 24: return static_cast<p_word>(mac0_);
        case 25:
        case 26:
        case 27: return static_cast<p_word>(mac_[index - 25]);
        case 28:
        case 29: {
            const auto five = [this](unsigned axis) { return static_cast<p_word>(std::clamp(ir_[axis] >> 7, 0, 31)); };
            return five(0) | five(1) << 5 | five(2) << 10;
        }
        case 30: return lzcs_;
        default: return static_cast<p_word>(std::countl_zero((lzcs_ >> 31) != 0 ? ~lzcs_ : lzcs_));
    }
}

void GTE::writeData(unsigned index, p_word value) {
    switch (index & 31) {
        case 0:
        case 2:
        case 4:
            v_[index / 2][0] = signed16(value);
            v_[index / 2][1] = signed16(value >> 16);
            break;
        case 1:
        case 3:
        case 5: v_[index / 2][2] = signed16(value); break;
        case 6: rgbc_ = unpackColour(value); break;
        case 7: otz_ = static_cast<p_half>(value); break;
        case 8: ir0_ = signed16(value); break;
        case 9:
        case 10:
        case 11: ir_[index - 9] = signed16(value); break;
        case 15: // a write here moves the others up
            sxy_[0] = sxy_[1];
            sxy_[1] = sxy_[2];
            index   = 14;
            [[fallthrough]];
        case 12:
        case 13:
        case 14:
            sxy_[index - 12] = {static_cast<std::int16_t>(value), static_cast<std::int16_t>(value >> 16)};
            break;
        case 16:
        case 17:
        case 18:
        case 19: sz_[index - 16] = static_cast<p_half>(value); break;
        case 20:
        case 21:
        case 22: rgb_[index - 20] = unpackColour(value); break;
        case 23: res1_ = value; break;
        case 24: mac0_ = static_cast<std::int32_t>(value); break;
        case 25:
        case 26:
        case 27: mac_[index - 25] = static_cast<std::int32_t>(value); break;
        case 28:
            for (unsigned axis = 0; axis < 3; ++axis)
                ir_[axis] = static_cast<std::int32_t>(value >> (5 * axis) & 31) << 7;
            break;
        case 30: lzcs_ = value; break;
        default: break; // 29 and 31 only read
    }
}

p_word GTE::readControl(unsigned index) const {
    index &= 31;
    if (index < 5)
        return readMatrix(rotation_, index);
    if (index < 8)
        return static_cast<p_word>(translation_[index - 5]);
    if (index < 13)
        return readMatrix(light_, index - 8);
    if (index < 16)
        return static_cast<p_word>(background_[index - 13]);
    if (index < 21)
        return readMatrix(lightColour_, index - 16);
    if (index < 24)
        return static_cast<p_word>(far_[index - 21]);
    switch (index) {
        case 24: return static_cast<p_word>(ofx_);
        case 25: return static_cast<p_word>(ofy_);
        case 26: return static_cast<p_word>(signed16(h_)); // unsigned, but read as signed: a hardware fault
        case 27: return static_cast<p_word>(std::int32_t{dqa_});
        case 28: return static_cast<p_word>(dqb_);
        case 29: return static_cast<p_word>(std::int32_t{zsf3_});
        case 30: return static_cast<p_word>(std::int32_t{zsf4_});
        default: return flag_ | ((flag_ & kErrorFlags) != 0 ? 1u << 31 : 0u);
    }
}

void GTE::writeControl(unsigned index, p_word value) {
    index &= 31;
    const auto whole = static_cast<std::int32_t>(value);
    const auto half  = static_cast<std::int16_t>(value);
    if (index < 5)
        writeMatrix(rotation_, index, value);
    else if (index < 8)
        translation_[index - 5] = whole;
    else if (index < 13)
        writeMatrix(light_, index - 8, value);
    else if (index < 16)
        background_[index - 13] = whole;
    else if (index < 21)
        writeMatrix(lightColour_, index - 16, value);
    else if (index < 24)
        far_[index - 21] = whole;
    else if (index == 24)
        ofx_ = whole;
    else if (index == 25)
        ofy_ = whole;
    else if (index == 26)
        h_ = static_cast<p_half>(value);
    else if (index == 27)
        dqa_ = half;
    else if (index == 28)
        dqb_ = whole;
    else if (index == 29)
        zsf3_ = half;
    else if (index == 30)
        zsf4_ = half;
    else
        flag_ = value & kWritableFlags;
}

// ── Saturation ───────────────────────────────────────────────────────────────

/// Sums for MAC1-3 are kept in 44 bits, and flagged when they do not fit.
std::int64_t GTE::accumulate(unsigned axis, std::int64_t value) {
    if (value >= std::int64_t{1} << 43)
        flag_ |= kMacOver >> axis;
    else if (value < -(std::int64_t{1} << 43))
        flag_ |= kMacUnder >> axis;
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(value) << 20) >> 20;
}

std::int64_t GTE::checkMac0(std::int64_t value) {
    if (value > INT32_MAX)
        flag_ |= kMac0Over;
    else if (value < INT32_MIN)
        flag_ |= kMac0Under;
    return value;
}

std::int32_t GTE::saturateIR(unsigned axis, std::int64_t value, bool fromZero) {
    const std::int64_t kept = std::clamp<std::int64_t>(value, fromZero ? 0 : -0x8000, 0x7FFF);
    if (kept != value)
        flag_ |= kIRSaturated >> axis;
    return static_cast<std::int32_t>(kept);
}

/// MAC1-3 from finished sums, and IR1-3 from those.
void GTE::setVector(const std::array<std::int64_t, 3> &sums, bool fromZero) {
    for (unsigned axis = 0; axis < 3; ++axis) {
        mac_[axis] = static_cast<std::int32_t>(sums[axis] >> shift_);
        ir_[axis]  = saturateIR(axis, mac_[axis], fromZero);
    }
}

p_half GTE::saturateDepth(std::int64_t value) {
    const std::int64_t kept = std::clamp<std::int64_t>(value, 0, 0xFFFF);
    if (kept != value)
        flag_ |= kDepthSaturated;
    return static_cast<p_half>(kept);
}

std::int16_t GTE::saturateScreen(std::int64_t value, p_word flag) {
    const std::int64_t kept = std::clamp<std::int64_t>(value, -0x400, 0x3FF);
    if (kept != value)
        flag_ |= flag;
    return static_cast<std::int16_t>(kept);
}

/// MAC1-3 as the newest colour.
void GTE::pushColour() {
    std::array<p_byte, 3> channel;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const std::int32_t value = mac_[axis] >> 4;
        const std::int32_t kept  = std::clamp(value, 0, 0xFF);
        if (kept != value)
            flag_ |= kColourOut >> axis;
        channel[axis] = static_cast<p_byte>(kept);
    }
    rgb_[0] = rgb_[1];
    rgb_[1] = rgb_[2];
    rgb_[2] = {channel[0], channel[1], channel[2], rgbc_.code};
}

// ── Commands ─────────────────────────────────────────────────────────────────

/// H / SZ3 with 16 bits of fraction, by one Newton-Raphson step from a table.
p_word GTE::divide() {
    const p_word depth = sz_[3];
    if (h_ >= depth * 2) {
        flag_ |= kDivideOverflow;
        return 0x1FFFF;
    }
    const int           shift      = std::countl_zero(sz_[3]);
    const std::uint64_t numerator  = std::uint64_t{h_} << shift;
    const p_word        divisor    = depth << shift;
    const p_word        guess      = kReciprocals[(divisor - 0x7FC0) >> 7] + 0x101u;
    const p_word        error      = (0x2000080 - divisor * guess) >> 8;
    const p_word        reciprocal = (0x80 + error * guess) >> 8;
    return static_cast<p_word>(std::min<std::uint64_t>((numerator * reciprocal + 0x8000) >> 16, 0x1FFFF));
}

void GTE::transform(const Vector &vector, bool last) {
    std::array<std::int64_t, 3> sums;
    for (unsigned axis = 0; axis < 3; ++axis) {
        std::int64_t sum = std::int64_t{translation_[axis]} * 0x1000;
        for (unsigned i = 0; i < 3; ++i)
            sum = accumulate(axis, sum + std::int64_t{rotation_[axis][i]} * vector[i]);
        sums[axis] = sum;
        mac_[axis] = static_cast<std::int32_t>(sum >> shift_);
    }
    ir_[0] = saturateIR(0, mac_[0], fromZero_);
    ir_[1] = saturateIR(1, mac_[1], fromZero_);
    // IR3 is flagged by the depth with its fraction taken off, and never by
    // being negative, whatever is stored.
    saturateIR(2, static_cast<std::int32_t>(sums[2] >> 12), false);
    ir_[2] = std::clamp(mac_[2], fromZero_ ? 0 : -0x8000, 0x7FFF);

    std::shift_left(sz_.begin(), sz_.end(), 1);
    sz_[3] = saturateDepth(static_cast<std::int32_t>(sums[2] >> 12));

    const std::int64_t scale = divide();
    const std::int64_t x     = checkMac0(scale * ir_[0] + ofx_);
    const std::int64_t y     = checkMac0(scale * ir_[1] + ofy_);
    sxy_[0]                  = sxy_[1];
    sxy_[1]                  = sxy_[2];
    sxy_[2]                  = {saturateScreen(x >> 16, kScreenX), saturateScreen(y >> 16, kScreenY)};
    mac0_                    = static_cast<std::int32_t>(y);
    if (last) {
        const std::int64_t depth = checkMac0(scale * dqa_ + dqb_);
        mac0_                    = static_cast<std::int32_t>(depth);
        const std::int64_t kept  = std::clamp<std::int64_t>(depth >> 12, 0, 0x1000);
        if (kept != depth >> 12)
            flag_ |= kIR0Saturated;
        ir0_ = static_cast<std::int32_t>(kept);
    }
}

void GTE::multiply(const Matrix &matrix, const Vector &vector, const Vector &translation, bool fromZero) {
    std::array<std::int64_t, 3> sums;
    for (unsigned axis = 0; axis < 3; ++axis) {
        std::int64_t sum = std::int64_t{translation[axis]} * 0x1000;
        for (unsigned i = 0; i < 3; ++i)
            sum = accumulate(axis, sum + std::int64_t{matrix[axis][i]} * vector[i]);
        sums[axis] = sum;
    }
    setVector(sums, fromZero);
}

/// MVMVA with the far colour as translation: a hardware fault. The sum so far
/// is dropped after the first product, having only set flags.
void GTE::multiplyWithoutFirst(const Matrix &matrix, const Vector &vector, const Vector &translation) {
    std::array<std::int64_t, 3> sums;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const std::int64_t dropped = accumulate(axis, std::int64_t{translation[axis]} * 0x1000 + std::int64_t{matrix[axis][0]} * vector[0]);
        saturateIR(axis, static_cast<std::int32_t>(dropped >> shift_), false);
        const std::int64_t sum = accumulate(axis, std::int64_t{matrix[axis][1]} * vector[1]);
        sums[axis]             = accumulate(axis, sum + std::int64_t{matrix[axis][2]} * vector[2]);
    }
    setVector(sums, fromZero_);
}

void GTE::matrixCommand(p_word command) {
    static constexpr Vector kNothing{};
    Matrix                  garbage;
    const Matrix           *matrix = &rotation_;
    switch (command >> 17 & 3) {
        case 1: matrix = &light_; break;
        case 2: matrix = &lightColour_; break;
        case 3: { // no matrix: what happens to be on the wires
            const auto red = static_cast<std::int16_t>(rgbc_.r << 4);
            const auto ir0 = static_cast<std::int16_t>(ir0_);
            garbage        = {{{static_cast<std::int16_t>(-red), red, ir0},
                               {rotation_[0][2], rotation_[0][2], rotation_[0][2]},
                               {rotation_[1][1], rotation_[1][1], rotation_[1][1]}}};
            matrix         = &garbage;
            break;
        }
        default: break;
    }
    const unsigned which  = command >> 15 & 3;
    const Vector   vector = which == 3 ? ir_ : v_[which];
    switch (command >> 13 & 3) {
        case 0:  multiply(*matrix, vector, translation_, fromZero_); break;
        case 1:  multiply(*matrix, vector, background_, fromZero_); break;
        case 2:  multiplyWithoutFirst(*matrix, vector, far_); break;
        default: multiply(*matrix, vector, kNothing, fromZero_); break;
    }
}

/// Moves from the given colour towards the far one, by IR0.
void GTE::towardsFar(const std::array<std::int64_t, 3> &from) {
    std::array<std::int64_t, 3> sums;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const std::int64_t distance = accumulate(axis, std::int64_t{far_[axis]} * 0x1000 - from[axis]);
        const std::int32_t kept     = saturateIR(axis, static_cast<std::int32_t>(distance >> shift_), false);
        sums[axis]                  = accumulate(axis, std::int64_t{kept} * ir0_ + from[axis]);
    }
    setVector(sums, fromZero_);
}

void GTE::light(const Vector &normal) {
    static constexpr Vector kNothing{};
    multiply(light_, normal, kNothing, fromZero_);
}

/// From the light on a surface (IR1-3) to its colour.
void GTE::colour(bool withColour, bool withDepth) {
    multiply(lightColour_, Vector{ir_}, background_, fromZero_);
    if (withColour) {
        const std::array<std::int64_t, 3> lit{std::int64_t{rgbc_.r} * ir_[0] * 16, std::int64_t{rgbc_.g} * ir_[1] * 16,
                                              std::int64_t{rgbc_.b} * ir_[2] * 16};
        if (withDepth)
            towardsFar(lit);
        else
            setVector(lit, fromZero_);
    }
    pushColour();
}

void GTE::execute(p_word command) {
    shift_    = (command >> 19 & 1) != 0 ? 12 : 0;
    fromZero_ = (command >> 10 & 1) != 0;
    flag_     = 0;

    const auto shifted = [](Colour c, int bits) {
        return std::array<std::int64_t, 3>{std::int64_t{c.r} << bits, std::int64_t{c.g} << bits, std::int64_t{c.b} << bits};
    };
    const auto each = [this](unsigned count, bool withColour, bool withDepth) {
        for (unsigned i = 0; i < count; ++i) {
            light(v_[i]);
            colour(withColour, withDepth);
        }
    };
    switch (command & 0x3F) {
        case RTPS & 0x3F: transform(v_[0], true); break;
        case RTPT & 0x3F:
            transform(v_[0], false);
            transform(v_[1], false);
            transform(v_[2], true);
            break;
        case NCLIP & 0x3F: {
            const auto [a, b, c] = sxy_;
            mac0_ = static_cast<std::int32_t>(checkMac0(std::int64_t{a.x} * (b.y - c.y) + std::int64_t{b.x} * (c.y - a.y) +
                                                        std::int64_t{c.x} * (a.y - b.y)));
            break;
        }
        case AVSZ3 & 0x3F:
        case AVSZ4 & 0x3F: {
            const bool         four = (command & 0x3F) == (AVSZ4 & 0x3F);
            const std::int64_t sum  = std::int64_t{sz_[1]} + sz_[2] + sz_[3] + (four ? sz_[0] : 0);
            const std::int64_t mean = checkMac0(sum * (four ? zsf4_ : zsf3_));
            mac0_                   = static_cast<std::int32_t>(mean);
            otz_                    = saturateDepth(mean >> 12);
            break;
        }
        case MVMVA & 0x3F: matrixCommand(command); break;
        case SQR & 0x3F:
            setVector({std::int64_t{ir_[0]} * ir_[0], std::int64_t{ir_[1]} * ir_[1], std::int64_t{ir_[2]} * ir_[2]},
                      fromZero_);
            break;
        case OP & 0x3F: {
            const std::int64_t d1 = rotation_[0][0], d2 = rotation_[1][1], d3 = rotation_[2][2];
            setVector({d2 * ir_[2] - d3 * ir_[1], d3 * ir_[0] - d1 * ir_[2], d1 * ir_[1] - d2 * ir_[0]}, fromZero_);
            break;
        }
        case NCS & 0x3F:  each(1, false, false); break;
        case NCT & 0x3F:  each(3, false, false); break;
        case NCCS & 0x3F: each(1, true, false); break;
        case NCCT & 0x3F: each(3, true, false); break;
        case NCDS & 0x3F: each(1, true, true); break;
        case NCDT & 0x3F: each(3, true, true); break;
        case CC & 0x3F:   colour(true, false); break;
        case CDP & 0x3F:  colour(true, true); break;
        case DCPL & 0x3F:
            towardsFar({std::int64_t{rgbc_.r} * ir_[0] * 16, std::int64_t{rgbc_.g} * ir_[1] * 16,
                        std::int64_t{rgbc_.b} * ir_[2] * 16});
            pushColour();
            break;
        case DPCS & 0x3F:
            towardsFar(shifted(rgbc_, 16));
            pushColour();
            break;
        case DPCT & 0x3F:
            for (int i = 0; i < 3; ++i) { // each push brings the next one to the front
                towardsFar(shifted(rgb_[0], 16));
                pushColour();
            }
            break;
        case INTPL & 0x3F:
            towardsFar({std::int64_t{ir_[0]} * 0x1000, std::int64_t{ir_[1]} * 0x1000, std::int64_t{ir_[2]} * 0x1000});
            pushColour();
            break;
        case GPF & 0x3F:
        case GPL & 0x3F: {
            std::array<std::int64_t, 3> sums;
            for (unsigned axis = 0; axis < 3; ++axis) {
                const std::int64_t base = (command & 0x3F) == (GPL & 0x3F) ? std::int64_t{mac_[axis]} * (1 << shift_) : 0;
                sums[axis]              = accumulate(axis, base + std::int64_t{ir_[axis]} * ir0_);
            }
            setVector(sums, fromZero_);
            pushColour();
            break;
        }
        default: break; // not a command
    }
}
