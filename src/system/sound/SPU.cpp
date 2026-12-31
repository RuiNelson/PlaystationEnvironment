/**
 * @file SPU.cpp
 * @brief The sound processor.
 *
 * After psx-spx. Where that leaves open how results are rounded, when a voice
 * reads its data and when it starts, this does as Beetle PSX does, whose sound the
 * tests compare with every sample of (tools/beetle/generate_spu.py).
 */

#include "system/sound/SPU.hpp"

#include <algorithm>
#include <utility>

namespace {

// Offsets from 1F801C00h. A voice has eight halfwords of its own.
enum VoiceRegister : p_word { VolumeLeft = 0, Pitch = 4, Start = 6, Envelope = 8, EnvelopeLevel = 0xC, Loop = 0xE };
enum Register : p_word {
    MainVolume       = 0x180,
    ReverbVolume     = 0x184,
    KeyOn            = 0x188,
    KeyOff           = 0x18C,
    PitchModulation  = 0x190,
    NoiseVoices      = 0x194,
    ReverbVoices     = 0x198,
    Ended            = 0x19C,
    ReverbStart      = 0x1A2,
    InterruptAddress = 0x1A4,
    TransferAddress  = 0x1A6,
    TransferData     = 0x1A8,
    Control          = 0x1AA,
    TransferControl  = 0x1AC,
    Status           = 0x1AE,
    DiscVolume       = 0x1B0,
    MainVolumeNow    = 0x1B8,
    ReverbRegisters  = 0x1C0,
    VoiceVolumeNow   = 0x200,
    Unused           = 0x260,
    End              = 0x280,
};

enum ControlBit : p_half {
    Enable          = 1u << 15,
    Unmute          = 1u << 14,
    ReverbWrites    = 1u << 7,
    InterruptEnable = 1u << 6,
    TransferMode    = 3u << 4,
    DiscReverb      = 1u << 2,
    DiscEnable      = 1u << 0,
};
constexpr p_half kManualWrite = 1u << 4;

constexpr p_word      kRAMMask       = SPU::kRAMSize / 2 - 1; ///< in halfwords, as all addresses here
constexpr p_word      kCapture       = 0x200;                 ///< halfwords in each of the four buffers
constexpr std::size_t kFifoSize      = 32;
constexpr unsigned    kDecodeAhead   = 11; ///< a voice reads on while it has fewer samples than this
constexpr unsigned    kStartDelay    = 4;
constexpr unsigned    kBatch         = 256; ///< samples
constexpr unsigned    kInterruptBatch = 32; ///< while one may come

/// The filter for the samples between samples, from psx-spx.
constexpr std::array<std::int16_t, 512> kGauss = {
    -0x0001, -0x0001, -0x0001, -0x0001, -0x0001, -0x0001, -0x0001, -0x0001, -0x0001, -0x0001, -0x0001, -0x0001,
    -0x0001, -0x0001, -0x0001, -0x0001, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0001,
    0x0001, 0x0001, 0x0001, 0x0002, 0x0002, 0x0002, 0x0003, 0x0003, 0x0003, 0x0004, 0x0004, 0x0005,
    0x0005, 0x0006, 0x0007, 0x0007, 0x0008, 0x0009, 0x0009, 0x000A, 0x000B, 0x000C, 0x000D, 0x000E,
    0x000F, 0x0010, 0x0011, 0x0012, 0x0013, 0x0015, 0x0016, 0x0018, 0x0019, 0x001B, 0x001C, 0x001E,
    0x0020, 0x0021, 0x0023, 0x0025, 0x0027, 0x0029, 0x002C, 0x002E, 0x0030, 0x0033, 0x0035, 0x0038,
    0x003A, 0x003D, 0x0040, 0x0043, 0x0046, 0x0049, 0x004D, 0x0050, 0x0054, 0x0057, 0x005B, 0x005F,
    0x0063, 0x0067, 0x006B, 0x006F, 0x0074, 0x0078, 0x007D, 0x0082, 0x0087, 0x008C, 0x0091, 0x0096,
    0x009C, 0x00A1, 0x00A7, 0x00AD, 0x00B3, 0x00BA, 0x00C0, 0x00C7, 0x00CD, 0x00D4, 0x00DB, 0x00E3,
    0x00EA, 0x00F2, 0x00FA, 0x0101, 0x010A, 0x0112, 0x011B, 0x0123, 0x012C, 0x0135, 0x013F, 0x0148,
    0x0152, 0x015C, 0x0166, 0x0171, 0x017B, 0x0186, 0x0191, 0x019C, 0x01A8, 0x01B4, 0x01C0, 0x01CC,
    0x01D9, 0x01E5, 0x01F2, 0x0200, 0x020D, 0x021B, 0x0229, 0x0237, 0x0246, 0x0255, 0x0264, 0x0273,
    0x0283, 0x0293, 0x02A3, 0x02B4, 0x02C4, 0x02D6, 0x02E7, 0x02F9, 0x030B, 0x031D, 0x0330, 0x0343,
    0x0356, 0x036A, 0x037E, 0x0392, 0x03A7, 0x03BC, 0x03D1, 0x03E7, 0x03FC, 0x0413, 0x042A, 0x0441,
    0x0458, 0x0470, 0x0488, 0x04A0, 0x04B9, 0x04D2, 0x04EC, 0x0506, 0x0520, 0x053B, 0x0556, 0x0572,
    0x058E, 0x05AA, 0x05C7, 0x05E4, 0x0601, 0x061F, 0x063E, 0x065C, 0x067C, 0x069B, 0x06BB, 0x06DC,
    0x06FD, 0x071E, 0x0740, 0x0762, 0x0784, 0x07A7, 0x07CB, 0x07EF, 0x0813, 0x0838, 0x085D, 0x0883,
    0x08A9, 0x08D0, 0x08F7, 0x091E, 0x0946, 0x096F, 0x0998, 0x09C1, 0x09EB, 0x0A16, 0x0A40, 0x0A6C,
    0x0A98, 0x0AC4, 0x0AF1, 0x0B1E, 0x0B4C, 0x0B7A, 0x0BA9, 0x0BD8, 0x0C07, 0x0C38, 0x0C68, 0x0C99,
    0x0CCB, 0x0CFD, 0x0D30, 0x0D63, 0x0D97, 0x0DCB, 0x0E00, 0x0E35, 0x0E6B, 0x0EA1, 0x0ED7, 0x0F0F,
    0x0F46, 0x0F7F, 0x0FB7, 0x0FF1, 0x102A, 0x1065, 0x109F, 0x10DB, 0x1116, 0x1153, 0x118F, 0x11CD,
    0x120B, 0x1249, 0x1288, 0x12C7, 0x1307, 0x1347, 0x1388, 0x13C9, 0x140B, 0x144D, 0x1490, 0x14D4,
    0x1517, 0x155C, 0x15A0, 0x15E6, 0x162C, 0x1672, 0x16B9, 0x1700, 0x1747, 0x1790, 0x17D8, 0x1821,
    0x186B, 0x18B5, 0x1900, 0x194B, 0x1996, 0x19E2, 0x1A2E, 0x1A7B, 0x1AC8, 0x1B16, 0x1B64, 0x1BB3,
    0x1C02, 0x1C51, 0x1CA1, 0x1CF1, 0x1D42, 0x1D93, 0x1DE5, 0x1E37, 0x1E89, 0x1EDC, 0x1F2F, 0x1F82,
    0x1FD6, 0x202A, 0x207F, 0x20D4, 0x2129, 0x217F, 0x21D5, 0x222C, 0x2282, 0x22DA, 0x2331, 0x2389,
    0x23E1, 0x2439, 0x2492, 0x24EB, 0x2545, 0x259E, 0x25F8, 0x2653, 0x26AD, 0x2708, 0x2763, 0x27BE,
    0x281A, 0x2876, 0x28D2, 0x292E, 0x298B, 0x29E7, 0x2A44, 0x2AA1, 0x2AFF, 0x2B5C, 0x2BBA, 0x2C18,
    0x2C76, 0x2CD4, 0x2D33, 0x2D91, 0x2DF0, 0x2E4F, 0x2EAE, 0x2F0D, 0x2F6C, 0x2FCC, 0x302B, 0x308B,
    0x30EA, 0x314A, 0x31AA, 0x3209, 0x3269, 0x32C9, 0x3329, 0x3389, 0x33E9, 0x3449, 0x34A9, 0x3509,
    0x3569, 0x35C9, 0x3629, 0x3689, 0x36E8, 0x3748, 0x37A8, 0x3807, 0x3867, 0x38C6, 0x3926, 0x3985,
    0x39E4, 0x3A43, 0x3AA2, 0x3B00, 0x3B5F, 0x3BBD, 0x3C1B, 0x3C79, 0x3CD7, 0x3D35, 0x3D92, 0x3DEF,
    0x3E4C, 0x3EA9, 0x3F05, 0x3F62, 0x3FBD, 0x4019, 0x4074, 0x40D0, 0x412A, 0x4185, 0x41DF, 0x4239,
    0x4292, 0x42EB, 0x4344, 0x439C, 0x43F4, 0x444C, 0x44A3, 0x44FA, 0x4550, 0x45A6, 0x45FC, 0x4651,
    0x46A6, 0x46FA, 0x474E, 0x47A1, 0x47F4, 0x4846, 0x4898, 0x48E9, 0x493A, 0x498A, 0x49D9, 0x4A29,
    0x4A77, 0x4AC5, 0x4B13, 0x4B5F, 0x4BAC, 0x4BF7, 0x4C42, 0x4C8D, 0x4CD7, 0x4D20, 0x4D68, 0x4DB0,
    0x4DF7, 0x4E3E, 0x4E84, 0x4EC9, 0x4F0E, 0x4F52, 0x4F95, 0x4FD7, 0x5019, 0x505A, 0x509A, 0x50DA,
    0x5118, 0x5156, 0x5194, 0x51D0, 0x520C, 0x5247, 0x5281, 0x52BA, 0x52F3, 0x532A, 0x5361, 0x5397,
    0x53CC, 0x5401, 0x5434, 0x5467, 0x5499, 0x54CA, 0x54FA, 0x5529, 0x5558, 0x5585, 0x55B2, 0x55DE,
    0x5609, 0x5632, 0x565B, 0x5684, 0x56AB, 0x56D1, 0x56F6, 0x571B, 0x573E, 0x5761, 0x5782, 0x57A3,
    0x57C3, 0x57E2, 0x57FF, 0x581C, 0x5838, 0x5853, 0x586D, 0x5886, 0x589E, 0x58B5, 0x58CB, 0x58E0,
    0x58F4, 0x5907, 0x5919, 0x592A, 0x593A, 0x5949, 0x5958, 0x5965, 0x5971, 0x597C, 0x5986, 0x598F,
    0x5997, 0x599E, 0x59A4, 0x59A9, 0x59AD, 0x59B0, 0x59B2, 0x59B3,
};

/// The non-zero half of the filter between 44.1 and 22.05 kHz. Its middle, 4000h,
/// lies between the tenth and the eleventh.
constexpr std::array<int, 20> kResample = {-0x0001, 0x0002,  -0x000A, 0x0023,  -0x0067, 0x010A,  -0x0268,
                                           0x0534,  -0x0B90, 0x2806,  0x2806,  -0x0B90, 0x0534,  -0x0268,
                                           0x010A,  -0x0067, 0x0023,  -0x000A, 0x0002,  -0x0001};

constexpr std::int16_t saturate(std::int64_t value) {
    return static_cast<std::int16_t>(std::clamp<std::int64_t>(value, -0x8000, 0x7FFF));
}

struct EnvelopeStep {
    int    step;  ///< what the level changes by
    p_word clock; ///< it does when these add up to 8000h
};

/// How a level moves: @p rate is the shift and the step, seven bits, and does not
/// move at all when it is @p never.
EnvelopeStep envelopeStep(p_word rate, p_word never, bool exponential, bool decreasing, bool negative, int level) {
    const int shift = static_cast<int>(rate >> 2);
    int       step  = 7 - static_cast<int>(rate & 3);
    if (decreasing ? exponential || !negative : negative)
        step = ~step;
    step *= 1 << std::max(0, 11 - shift);
    p_word clock = 0x8000u >> std::max(0, shift - 11);
    if (exponential && decreasing) {
        step = step * level >> 15;
    } else if (exponential && (negative ? ~level : level) >= 0x6000) {
        if (shift < 10) {
            step >>= 2;
        } else if (shift > 10) {
            clock >>= 2;
        } else {
            step >>= 1;
            clock >>= 1;
        }
    }
    if (clock == 0 && rate != never)
        clock = 1;
    return {step, clock};
}

} // namespace

SPU::SPU(Scheduler &scheduler, InterruptController &interrupts)
    : scheduler_(scheduler), interrupts_(interrupts), ram_(kRAMSize / 2) {
    scheduler_.setHandler(Scheduler::Event::SPU, [this] {
        update();
        scheduleNext();
    });
}

void SPU::reset() {
    std::ranges::fill(ram_, p_half{0});
    registers_.fill(0);
    reg(TransferControl) = 4; // the BIOS sets it, and nothing works without
    voices_.fill(Voice{});
    mainVolume_.fill(Sweep{});
    keyOn_ = keyOff_ = ended_ = 0;
    samples_                  = scheduler_.now() / kCyclesPerSample;
    applied_                  = 0;
    secondHalf_ = interrupt_ = false;
    transfer_                = 0;
    fifo_.clear();
    busyUntil_  = 0;
    noiseLevel_ = 0;
    noiseTimer_ = 0;
    reverbAt_   = 0;
    reverb_.fill(ReverbSide{});
    made_.clear();
    scheduleNext();
}

// ── Time ─────────────────────────────────────────────────────────────────────

void SPU::update() {
    while ((samples_ + 1) * kCyclesPerSample <= scheduler_.now())
        makeSample();
    if (!made_.empty()) {
        if (output_)
            output_(made_);
        made_.clear();
    }
}

void SPU::scheduleNext() {
    const bool waiting = (reg(Control) & InterruptEnable) != 0 && !interrupt_;
    scheduler_.schedule(Scheduler::Event::SPU, (samples_ + (waiting ? kInterruptBatch : kBatch)) * kCyclesPerSample);
}

void SPU::makeSample() {
    const p_half control = reg(Control);
    const p_word capture = static_cast<p_word>(samples_ % kCapture);
    applied_             = control & 0x3F;
    secondHalf_          = capture >= kCapture / 2;

    std::array<int, 2> dry{}, wet{};
    for (unsigned index = 0; index < kVoices; ++index)
        runVoice(index, dry, wet);
    keyOn_ = keyOff_ = 0;
    if ((control & Unmute) == 0)
        dry = wet = {};

    const StereoSample       disc = disc_ ? disc_() : StereoSample{};
    const std::array<int, 2> discSides{disc.left, disc.right};
    for (unsigned side = 0; side < 2; ++side) {
        store(side * kCapture + capture, static_cast<p_half>(discSides[side]));
        const int sound = discSides[side] * signedReg(DiscVolume + 2 * side) >> 15;
        if ((control & DiscEnable) != 0) {
            dry[side] += sound;
            if ((control & DiscReverb) != 0)
                wet[side] += sound;
        }
    }
    runNoise();

    const std::array<int, 2>    echo = runReverb({saturate(wet[0]), saturate(wet[1])});
    std::array<std::int16_t, 2> out{};
    for (unsigned side = 0; side < 2; ++side) {
        const int sum = saturate(dry[side] + (echo[side] * signedReg(ReverbVolume + 2 * side) >> 15));
        out[side]     = saturate(sum * mainVolume_[side].level >> 15);
        mainVolume_[side].clock(reg(MainVolume + 2 * side));
    }
    made_.push_back({out[0], out[1]});
    ++samples_;
}

// ── Voices ───────────────────────────────────────────────────────────────────

void SPU::runVoice(unsigned index, std::array<int, 2> &dry, std::array<int, 2> &wet) {
    Voice       &voice = voices_[index];
    const p_word base  = index * 0x10;
    const p_word bit   = p_word{1} << index;
    if (voice.delay != 0)
        voice.loopFixed = false;

    if (voice.available < kDecodeAhead)
        decode(index);
    // It reads the header and a halfword of the block each time, needed or not.
    const p_word last = (voice.address - 1) & kRAMMask;
    touch(last & ~7u);
    touch(last);

    int sound = static_cast<std::int16_t>(noiseLevel_);
    if ((voiceBits(NoiseVoices) & bit) == 0) {
        const p_word i    = voice.position >> 4;
        const auto   part = [&](unsigned which, p_word entry) {
            return voice.decoded[(voice.readAt + which) % voice.decoded.size()] * kGauss[entry] >> 14;
        };
        sound = (part(0, 0xFF - i) + part(1, 0x1FF - i) + part(2, 0x100 + i) + part(3, i)) >> 1;
    }
    voice.output = sound * voice.level >> 15;
    if (index == 1 || index == 3)
        store((index == 1 ? 2 : 3) * kCapture + static_cast<p_word>(samples_ % kCapture),
              static_cast<p_half>(voice.output));
    for (unsigned side = 0; side < 2; ++side) {
        const int part = voice.output * voice.volume[side].level >> 15;
        dry[side] += part;
        if ((voiceBits(ReverbVoices) & bit) != 0)
            wet[side] += part;
        voice.volume[side].clock(reg(base + VolumeLeft + 2 * side));
    }

    if (voice.delay != 0) {
        --voice.delay;
    } else {
        runEnvelope(voice, reg(base + Envelope) | p_word{reg(base + Envelope + 2)} << 16);
        p_word step = reg(base + Pitch);
        if (index != 0 && (voiceBits(PitchModulation) & bit) != 0) {
            // A pitch from 8000h on counts as negative here.
            const int factor = voices_[index - 1].output + 0x8000;
            step = static_cast<p_word>(static_cast<std::int16_t>(step) * factor >> 15) & 0xFFFF;
        }
        voice.position += step > 0x3FFF ? 0x4000 : step;
        const unsigned passed = std::min(voice.position >> 12, voice.available);
        voice.position &= 0xFFF;
        voice.available -= passed;
        voice.readAt = (voice.readAt + passed) % voice.decoded.size();
    }

    if ((keyOff_ & bit) != 0 && voice.phase != Phase::Release && voice.delay < kStartDelay - 1) {
        voice.phase   = Phase::Release;
        voice.counter = 0;
    }
    if ((keyOn_ & bit) != 0) {
        const std::array<Sweep, 2> volume = voice.volume;
        const p_word               loop   = voice.loop;
        const int                  output = voice.output;
        voice                             = Voice{};
        voice.volume                      = volume;
        voice.loop                        = loop;
        voice.output                      = output;
        voice.address                     = p_word{reg(base + Start)} * 4 & kRAMMask & ~7u;
        voice.delay                       = kStartDelay;
        voice.phase                       = Phase::Attack;
        ended_ &= ~bit;
    }
    if ((reg(Control) & Enable) == 0) {
        voice.phase = Phase::Release;
        voice.level = 0;
    }
}

/// The next halfword of a voice's data, four samples, and the header before it at
/// the start of a block.
void SPU::decode(unsigned index) {
    Voice &voice = voices_[index];
    if ((voice.address & 7) == 0) {
        if ((voice.flags & 1) != 0) { // the block before was the last
            voice.address = voice.loop & ~7u;
            ended_ |= p_word{1} << index;
            if ((voice.flags & 2) == 0 && (voiceBits(NoiseVoices) >> index & 1) == 0) {
                voice.phase = Phase::Release;
                voice.level = 0;
            }
        }
        const p_half header = ram_[voice.address];
        voice.shift         = header & 0xF;
        voice.filter        = header >> 4 & 0xF;
        voice.flags         = static_cast<p_byte>(header >> 8);
        if ((voice.flags & 4) != 0 && !voice.loopFixed)
            voice.loop = voice.address;
        touch(voice.address);
        voice.address = (voice.address + 1) & kRAMMask;
    }

    static constexpr int kFilters[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    const int            newer = voice.filter < 5 ? kFilters[voice.filter][0] : 0;
    const int            older = voice.filter < 5 ? kFilters[voice.filter][1] : 0;
    const int            shift = voice.shift > 12 ? 9 : voice.shift;
    const p_half         data  = ram_[voice.address];
    for (unsigned i = 0; i < 4; ++i) {
        const auto nibble  = static_cast<std::int16_t>(data >> (4 * i) << 12);
        const int  guess   = ((voice.history[1] * older >> 5) + (voice.history[0] * newer >> 5)) >> 1;
        const auto decoded = saturate((nibble >> shift) + guess);
        voice.history      = {decoded, voice.history[0]};
        voice.decoded[(voice.writeAt + i) % voice.decoded.size()] = decoded;
    }
    voice.writeAt = (voice.writeAt + 4) % voice.decoded.size();
    voice.available += 4;
    voice.address = (voice.address + 1) & kRAMMask;
}

void SPU::runEnvelope(Voice &voice, p_word control) {
    constexpr p_word kNever = 0x7F, kNeverShort = 0x7C; // decay and release have no step bits
    if (voice.phase == Phase::Attack && voice.level == 0x7FFF)
        voice.phase = Phase::Decay;
    bool         rising = false;
    EnvelopeStep next{};
    switch (voice.phase) {
        case Phase::Attack:
            rising = true;
            next   = envelopeStep(control >> 8 & 0x7F, kNever, (control >> 15 & 1) != 0, false, false, voice.level);
            break;
        case Phase::Decay: next = envelopeStep(control >> 2 & 0x3C, kNeverShort, true, true, false, voice.level); break;
        case Phase::Sustain:
            rising = (control >> 30 & 1) == 0;
            next   = envelopeStep(control >> 22 & 0x7F, kNever, control >> 31 != 0, !rising, false, voice.level);
            break;
        case Phase::Release:
            next = envelopeStep(control >> 14 & 0x7C, kNeverShort, (control >> 21 & 1) != 0, true, false, voice.level);
            break;
    }
    voice.counter += next.clock;
    if ((voice.counter & 0x8000) == 0)
        return;
    voice.counter   = 0;
    const int level = voice.level + next.step;
    // Software can put it below zero, from where an attack still rises.
    if (level > 0x7FFF || (level < 0 && voice.phase != Phase::Attack))
        voice.level = rising ? 0x7FFF : 0;
    else
        voice.level = static_cast<std::int16_t>(level);
    if (voice.phase == Phase::Decay && voice.level < static_cast<int>((control & 0xF) + 1) * 0x800)
        voice.phase = Phase::Sustain;
}

void SPU::Sweep::clock(p_half control) {
    if ((control & 0x8000) == 0) {
        level = static_cast<std::int16_t>(control << 1);
        return;
    }
    const bool exponential = (control & 0x4000) != 0;
    const bool decreasing  = (control & 0x2000) != 0;
    const bool negative    = (control & 0x1000) != 0;
    if (decreasing && !(negative && exponential) && (negative ? level >= 0 : level <= 0)) {
        level = 0;
        return;
    }
    const EnvelopeStep next = envelopeStep(control & 0x7F, 0x7F, exponential, decreasing, negative, level);
    counter += next.clock;
    if ((counter & 0x8000) == 0)
        return;
    counter        = 0;
    const int moved = level + next.step;
    if (!decreasing)
        level = saturate(moved);
    else if ((level < 0) != (moved < 0)) // no further than zero
        level = 0;
    else
        level = saturate(moved);
}

void SPU::runNoise() {
    const p_half control = reg(Control);
    const p_word period  = 0x20000u >> (control >> 10 & 0xF);
    // Counted up, so that another rate counts at once.
    noiseTimer_ += 4 + (control >> 8 & 3);
    if (noiseTimer_ < period)
        return;
    const p_word level = noiseLevel_;
    noiseLevel_        = static_cast<p_half>(level << 1 | ((level >> 15 ^ level >> 12 ^ level >> 11 ^ level >> 10 ^ 1) & 1));
    noiseTimer_ -= period;
    if (noiseTimer_ >= period)
        noiseTimer_ = 0;
}

// ── Reverb ───────────────────────────────────────────────────────────────────

/// @p distance from where the reverb is now, in units of 8 bytes, and @p more
/// halfwords; from the end of RAM it goes on at the start of the work area.
p_word SPU::reverbAddress(p_half distance, int more) const {
    const p_word address = reverbAt_ + ((distance * 4u + static_cast<p_word>(more)) & kRAMMask);
    return address <= kRAMMask ? address : (address + reg(ReverbStart) * 4u) & kRAMMask;
}

std::array<int, 2> SPU::runReverb(const std::array<int, 2> &input) {
    // The sides take turns, so each runs at half the rate.
    const auto     at    = static_cast<unsigned>(samples_);
    const unsigned turn  = (at & 1) != 0 ? 0 : 1;
    const unsigned outAt = at / 2;
    for (unsigned side = 0; side < 2; ++side)
        reverb_[side].input[at % 64] = static_cast<std::int16_t>(input[side]);

    ReverbSide &now = reverb_[turn];
    int         sum = 0x4000 * now.input[(at - 19) % 64];
    for (unsigned i = 0; i < kResample.size(); ++i)
        sum += kResample[i] * now.input[(at - 38 + 2 * i) % 64];
    now.output[outAt % 32] = reverbSide(turn, saturate(sum >> 15));
    if (turn == 1) {
        reverbAt_ = (reverbAt_ + 1) & kRAMMask;
        if (reverbAt_ == 0)
            reverbAt_ = reg(ReverbStart) * 4u & kRAMMask;
    }

    std::array<int, 2> result{};
    sum = 0;
    for (unsigned i = 0; i < kResample.size(); ++i)
        sum += kResample[i] * now.output[(outAt - 19 + i) % 32];
    result[turn]     = saturate(sum >> 14);
    result[turn ^ 1] = reverb_[turn ^ 1].output[(outAt - 10) % 32];
    return result;
}

std::int16_t SPU::reverbSide(unsigned side, int input) {
    enum : p_word { // in the order of the registers; those with a left and a right are two apart
        APFOffset1, APFOffset2, IIR, Comb1, Comb2, Comb3, Comb4, Wall, APF1, APF2,
        SameTo = 10, CombFrom1 = 12, CombFrom2 = 14, SameFrom = 16, DifferentTo = 18, CombFrom3 = 20,
        CombFrom4 = 22, DifferentFrom = 24, APFTo1 = 26, APFTo2 = 28, Input = 30,
    };
    const auto raw    = [this](p_word which) { return reg(ReverbRegisters + 2 * which); };
    const auto volume = [&raw](p_word which) { return static_cast<std::int16_t>(raw(which)); };
    // Products keep one bit more than the result until they are added up.
    const auto times    = [](int a, int b) { return a * b >> 14; };
    const auto negative = [](int value) { return std::min(-value, 0x7FFF); };
    const auto read     = [&](p_word which) { return static_cast<std::int16_t>(load(reverbAddress(raw(which)))); };
    const auto write    = [&](p_word which, std::int16_t value) {
        if ((reg(Control) & ReverbWrites) != 0)
            store(reverbAddress(raw(which)), static_cast<p_half>(value));
    };

    // Reflections, from the same side and from the other one.
    const int  iir      = volume(IIR);
    const int  in       = times(input, volume(Input + side));
    const auto reflect  = [&](int from, int before) {
        const int  sound = saturate((times(from, volume(Wall)) + in) >> 1);
        const auto old   = static_cast<int>(std::int64_t{before} * (0x8000 - iir) >> 14);
        const auto value = saturate((times(sound, iir) + old) >> 1);
        return iir == -0x8000 ? saturate(-value) : value; // an oddity of the hardware
    };
    const auto before = [&](p_word which) {
        return static_cast<std::int16_t>(load(reverbAddress(raw(which), -1)));
    };
    const int sameFrom      = read(SameFrom + side);
    const int differentFrom = read(DifferentFrom + (side ^ 1));
    const int sameBefore    = before(SameTo + side);
    const int otherBefore   = before(DifferentTo + side);
    write(SameTo + side, reflect(sameFrom, sameBefore));
    write(DifferentTo + side, reflect(differentFrom, otherBefore));

    // Early echo: four taps.
    const int echo = times(read(CombFrom1 + side), volume(Comb1)) + times(read(CombFrom2 + side), volume(Comb2)) +
                     times(read(CombFrom3 + side), volume(Comb3)) + times(read(CombFrom4 + side), volume(Comb4));

    // Late reverb: two all-pass filters.
    const auto tap = [&](p_word to, p_word offset) {
        return static_cast<std::int16_t>(load(reverbAddress(static_cast<p_half>(raw(to) - raw(offset)))));
    };
    const int  tap1   = tap(APFTo1 + side, APFOffset1);
    const int  tap2   = tap(APFTo2 + side, APFOffset2);
    const auto first  = saturate((echo + times(tap1, negative(volume(APF1)))) >> 1);
    const auto second = saturate(tap1 + ((times(first, volume(APF1)) + times(tap2, negative(volume(APF2)))) >> 1));
    write(APFTo1 + side, first);
    write(APFTo2 + side, second);
    return saturate(tap2 + (second * volume(APF2) >> 15));
}

// ── Sound RAM ────────────────────────────────────────────────────────────────

/// Any access to the interrupt address raises the interrupt.
void SPU::touch(p_word address) {
    constexpr p_half kBoth = Enable | InterruptEnable;
    if ((reg(Control) & kBoth) != kBoth || interrupt_ || address != (reg(InterruptAddress) * 4u & kRAMMask))
        return;
    interrupt_ = true;
    interrupts_.raise(Interrupt::SPU);
}

void SPU::store(p_word address, p_half value) {
    touch(address);
    ram_[address] = value;
}

p_half SPU::load(p_word address) {
    touch(address);
    return ram_[address];
}

void SPU::transferWrite(p_half value) {
    store(transfer_, value);
    transfer_ = (transfer_ + 1) & kRAMMask;
    touch(transfer_);
}

p_half SPU::transferRead() {
    const p_half value = load(transfer_);
    transfer_          = (transfer_ + 1) & kRAMMask;
    touch(transfer_);
    return value;
}

void SPU::flushFifo() {
    if (fifo_.empty())
        return;
    for (const p_half value : fifo_)
        transferWrite(value);
    fifo_.clear();
    busyUntil_ = std::max(busyUntil_, (samples_ + 1) * kCyclesPerSample);
}

/// The data is there at once; the time it takes comes after.
void SPU::dmaBusy(std::size_t words) {
    busyUntil_ = std::max(busyUntil_, scheduler_.now()) + words * dmaCyclesPerWord();
}

void SPU::dmaWrite(std::span<const p_word> words) {
    update();
    flushFifo();
    dmaBusy(words.size());
    for (const p_word word : words) {
        transferWrite(static_cast<p_half>(word));
        transferWrite(static_cast<p_half>(word >> 16));
    }
}

void SPU::dmaRead(std::span<p_word> words) {
    update();
    dmaBusy(words.size());
    for (p_word &word : words) {
        word = transferRead();
        word |= p_word{transferRead()} << 16;
    }
}

// ── Registers ────────────────────────────────────────────────────────────────

p_word SPU::readRegister(p_word address, unsigned width) {
    update();
    const p_word offset = (address - kBase) & ~1u;
    if (width == 4)
        return readHalf(offset) | p_word{readHalf(offset + 2)} << 16;
    return p_word{readHalf(offset)} >> (8 * (address & 1));
}

void SPU::writeRegister(p_word address, p_word value, unsigned width) {
    if (width == 1 && (address & 1) != 0)
        return; // the SPU has no byte writes
    update();
    const p_word offset = address - kBase;
    writeHalf(offset, static_cast<p_half>(value));
    if (width == 4)
        writeHalf(offset + 2, static_cast<p_half>(value >> 16));
}

SPU::State SPU::state() {
    update();
    State state;
    for (p_word offset = 0; offset < 2 * state.registers.size(); offset += 2)
        state.registers[offset / 2] = offset == TransferData ? reg(offset) : readHalf(offset);
    for (std::size_t i = 0; i < voices_.size(); ++i)
        state.voices[i] = {voices_[i].address * 2, static_cast<p_byte>(voices_[i].phase)};
    return state;
}

p_half SPU::readHalf(p_word offset) {
    if (offset >= End)
        return 0xFFFF;
    if (offset >= VoiceVolumeNow && offset < Unused)
        return static_cast<p_half>(voices_[(offset - VoiceVolumeNow) / 4].volume[offset >> 1 & 1].level);
    if (offset < MainVolume) {
        const Voice &voice = voices_[offset / 0x10];
        switch (offset & 0xF) {
            case EnvelopeLevel: return static_cast<p_half>(voice.level);
            case Loop:          return static_cast<p_half>(voice.loop / 4);
            default:            return reg(offset);
        }
    }
    switch (offset) {
        case Ended:             return static_cast<p_half>(ended_);
        case Ended + 2:         return static_cast<p_half>(ended_ >> 16);
        case MainVolumeNow:
        case MainVolumeNow + 2: return static_cast<p_half>(mainVolume_[offset >> 1 & 1].level);
        case TransferData:      return transferRead();
        case Status: {
            const p_word mode   = applied_ >> 4 & 3;
            p_word       status = applied_;
            status |= interrupt_ ? 1u << 6 : 0;
            status |= (mode & 2) << 6;
            status |= mode == 2 ? 1u << 8 : mode == 3 ? 1u << 9 : 0;
            status |= scheduler_.now() < busyUntil_ ? 1u << 10 : 0;
            status |= secondHalf_ && (reg(TransferControl) & 0xC) != 0 ? 1u << 11 : 0;
            return static_cast<p_half>(status);
        }
        default: return reg(offset);
    }
}

void SPU::writeHalf(p_word offset, p_half value) {
    if (offset >= End)
        return;
    if (offset >= VoiceVolumeNow && offset < Unused) {
        voices_[(offset - VoiceVolumeNow) / 4].volume[offset >> 1 & 1].level = static_cast<std::int16_t>(value);
        return;
    }
    const p_half before = std::exchange(reg(offset), value);
    if (offset < MainVolume) {
        Voice &voice = voices_[offset / 0x10];
        if ((offset & 0xF) == EnvelopeLevel) {
            voice.level = static_cast<std::int16_t>(value);
        } else if ((offset & 0xF) == Loop) {
            voice.loop      = value * 4u & kRAMMask;
            voice.loopFixed = true;
        }
        return;
    }
    switch (offset) {
        case KeyOn:      keyOn_ |= value; break;
        case KeyOn + 2:  keyOn_ |= p_word{value} << 16; break;
        case KeyOff:     keyOff_ |= value; break;
        case KeyOff + 2: keyOff_ |= p_word{value} << 16; break;
        case Ended:      ended_ = (ended_ & 0xFFFF0000) | value; break;
        case Ended + 2:  ended_ = (ended_ & 0xFFFF) | p_word{value} << 16; break;
        case MainVolumeNow:
        case MainVolumeNow + 2: mainVolume_[offset >> 1 & 1].level = static_cast<std::int16_t>(value); break;
        case ReverbStart:       reverbAt_ = value * 4u & kRAMMask; break;
        case InterruptAddress:  touch(transfer_); break;
        case TransferAddress:
            transfer_ = value * 4u & kRAMMask;
            touch(transfer_);
            break;
        case TransferData:
            if (fifo_.size() < kFifoSize)
                fifo_.push_back(value);
            if ((reg(Control) & TransferMode) == kManualWrite)
                flushFifo();
            break;
        case Control:
            if ((value & InterruptEnable) == 0)
                interrupt_ = false;
            if ((value & TransferMode) == kManualWrite)
                flushFifo();
            touch(transfer_);
            if (((before ^ value) & InterruptEnable) != 0)
                scheduleNext();
            break;
        default: break;
    }
}
