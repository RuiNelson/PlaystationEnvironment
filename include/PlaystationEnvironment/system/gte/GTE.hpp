#pragma once

#include "data_types.hpp"

#include <array>
#include <cstdint>

/**
 * @brief The Geometry Transformation Engine, the CPU's coprocessor 2.
 *
 * Sixty-four registers and the commands that work on them, exact to the bit:
 * saturation, overflow flags and the hardware's approximate division included
 * (tests/vectors/gte.regs).
 *
 * It is part of the CPU and belongs to the CPU thread: it takes no lock, and a
 * command's result is there as soon as execute() returns.
 *
 * | Instruction     | Here                        |
 * |-----------------|-----------------------------|
 * | mtc2 / lwc2     | writeData(n, value)         |
 * | mfc2 / swc2     | readData(n)                 |
 * | ctc2            | writeControl(n, value)      |
 * | cfc2            | readControl(n)              |
 * | cop2 command    | execute(command)            |
 */
class GTE {
    public:
    /// Commands with the settings Sony's libraries use. Only bits 0-19 matter.
    enum Command : p_word {
        RTPS  = 0x0180001, ///< rotate, translate and project V0
        RTPT  = 0x0280030, ///< the same for V0, V1 and V2
        NCLIP = 0x1400006, ///< which way round a triangle is
        AVSZ3 = 0x158002D, ///< average depth of three points
        AVSZ4 = 0x168002E, ///< average depth of four points
        MVMVA = 0x0400012, ///< matrix times vector plus vector; add its settings
        SQR   = 0x0A00428,
        OP    = 0x170000C, ///< cross product
        NCS   = 0x0C8041E, ///< light on a normal
        NCT   = 0x0D80420,
        NCCS  = 0x108041B, ///< light on a normal, times a colour
        NCCT  = 0x118043F,
        NCDS  = 0x0E80413, ///< the same, with depth cueing
        NCDT  = 0x0F80416,
        CC    = 0x138041C,
        CDP   = 0x1280414,
        DCPL  = 0x0680029,
        DPCS  = 0x0780010, ///< depth cueing
        DPCT  = 0x0F8002A,
        INTPL = 0x0980011, ///< interpolation
        GPF   = 0x190003D,
        GPL   = 0x1A0003E,
    };

    void reset() {
        *this = GTE{};
    }

    p_word readData(unsigned index) const;
    void   writeData(unsigned index, p_word value);
    p_word readControl(unsigned index) const;
    void   writeControl(unsigned index, p_word value);

    /// Runs a command: the instruction's low 25 bits, or the whole instruction.
    void execute(p_word command);

    private:
    using Vector = std::array<std::int32_t, 3>;
    using Matrix = std::array<std::array<std::int16_t, 3>, 3>;

    struct Colour {
        p_byte r = 0, g = 0, b = 0, code = 0;
    };
    struct Point {
        std::int16_t x = 0, y = 0;
    };

    std::int64_t accumulate(unsigned axis, std::int64_t value);
    std::int64_t checkMac0(std::int64_t value);
    void         setVector(const std::array<std::int64_t, 3> &sums, bool fromZero);
    std::int32_t saturateIR(unsigned axis, std::int64_t value, bool fromZero);
    p_half       saturateDepth(std::int64_t value);
    std::int16_t saturateScreen(std::int64_t value, p_word flag);
    void         pushColour();
    p_word       divide();

    void transform(const Vector &vector, bool last);
    void multiply(const Matrix &matrix, const Vector &vector, const Vector &translation, bool fromZero);
    void multiplyWithoutFirst(const Matrix &matrix, const Vector &vector, const Vector &translation);
    void light(const Vector &normal);
    void colour(bool withColour, bool withDepth);
    void towardsFar(const std::array<std::int64_t, 3> &from);
    void matrixCommand(p_word command);

    static Colour unpackColour(p_word word);
    static p_word packColour(Colour colour);

    // Data registers
    std::array<Vector, 3> v_{}; ///< V0, V1, V2: 16 bits each
    Colour                rgbc_;
    p_half                otz_ = 0;
    std::int32_t          ir0_ = 0; ///< 16 bits
    Vector                ir_{};    ///< IR1, IR2, IR3: 16 bits each
    std::array<Point, 3>  sxy_{};
    std::array<p_half, 4> sz_{};
    std::array<Colour, 3> rgb_{};
    p_word                res1_ = 0;
    std::int32_t          mac0_ = 0;
    Vector                mac_{};
    p_word                lzcs_ = 0;

    // Control registers
    Matrix       rotation_{};
    Vector       translation_{};
    Matrix       light_{};
    Vector       background_{};
    Matrix       lightColour_{};
    Vector       far_{};
    std::int32_t ofx_ = 0, ofy_ = 0;
    p_half       h_    = 0;
    std::int16_t dqa_  = 0;
    std::int32_t dqb_  = 0;
    std::int16_t zsf3_ = 0, zsf4_ = 0;
    p_word       flag_ = 0; ///< without the error bit, which is worked out on reading

    // Settings of the command being run
    unsigned shift_    = 0; ///< 12 with sf set
    bool     fromZero_ = false; ///< lm
};
