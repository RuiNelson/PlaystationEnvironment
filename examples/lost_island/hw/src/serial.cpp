#include "serial.hpp"

#include "hw/card.hpp"
#include "hw/pads.hpp"

#include "clib/memory.h"
#include "clib/text.h"

namespace serial {

using card::News;
using pads::Pad;

namespace {

/// One exchange of bytes. The device asks for each next byte by an interrupt, and not after the last one.
struct Exchange {
    u8            out[144], in[144];
    u32           size;
    volatile u32  at;
    volatile bool running;
    u32           seen; ///< at, when last looked at
};

enum class Task : u8 { None, Scan, ReadData, WriteTitle, WriteIcon, WriteData, WriteEntry };

struct State {
    Exchange line;
    bool     forCard;

    Pad  pad;
    u16  pressed;
    u32  configure; ///< the next step of setting up a DualShock
    u32  shakeLeft, shakeStrength;

    Task  task;
    bool  saving;
    u32   frame;     ///< of the directory, while looking through it
    u32   block, freeBlock;
    u32   tries;
    u32   saved[card::kMost / 4]; ///< what is written, or was read
    News  news;
    char  file[21], title[17];
    u32   sector[32];
} state;

u8 *sectorBytes() { return reinterpret_cast<u8 *>(state.sector); }
s32 distance(s32 a) { return a < 0 ? -a : a; }

void begin(const u8 *bytes, u32 given, u32 size, bool forCard) {
    Exchange &line = state.line;
    for (u32 i = 0; i < size; ++i)
        line.out[i] = i < given ? bytes[i] : 0;
    line.size     = size;
    line.at       = 0;
    line.seen     = 0;
    line.running  = true;
    state.forCard = forCard;
    hw::write16(hw::kPadControl, 0x1013); // select it, and tell of its answers
    for (u32 i = 0; i < 40; ++i) // it needs a moment to notice
        hw::read16(hw::kPadControl);
    hw::write8(hw::kPadData, line.out[0]);
}

// ── The pad ─────────────────────────────────────────────────────────────────

void askPad() {
    static constexpr u8 kSetUp[4][9] = {
        {0x01, 0x43, 0, 1}, {0x01, 0x44, 0, 1, 2}, {0x01, 0x4D, 0, 0, 1, 0xFF, 0xFF, 0xFF, 0xFF}, {0x01, 0x43, 0, 0}};
    if (state.configure >= 1 && state.configure <= 4) {
        begin(kSetUp[state.configure - 1], 9, state.configure == 1 ? 5 : 9, false);
        return;
    }
    const u32 strength = state.shakeLeft != 0 ? state.shakeStrength : 0;
    if (state.shakeLeft != 0)
        --state.shakeLeft;
    const u8 bytes[] = {0x01, 0x42, 0, static_cast<u8>(strength > 60), static_cast<u8>(strength)};
    begin(bytes, 5, 9, false);
}

void padAnswered() {
    const Exchange &line = state.line;
    const u8       *in   = line.in;
    if (state.configure >= 1 && state.configure <= 4) {
        // A digital pad does not know these commands, and stays what it is.
        state.configure = line.at < 5 || in[2] != 0x5A ? 5 : state.configure + 1;
        return;
    }
    if (line.at < 5 || in[2] != 0x5A) {
        state.pad.there = false;
        state.configure = 0;
        return;
    }
    Pad &pad   = state.pad;
    pad.there  = true;
    pad.analog = in[1] == 0x73;
    if (state.configure == 0) { // new: is it a DualShock? Then its sticks and motors are wanted.
        state.configure = 1;
        return;
    }
    const u16 held = static_cast<u16>(~(in[3] | in[4] << 8));
    state.pressed |= static_cast<u16>(held & ~pad.held);
    pad.held = held;
    const auto stick = [](u32 value) {
        const s32 v = static_cast<s32>(value) - 128;
        return distance(v) < 24 ? 0 : v;
    };
    if (pad.analog && line.at >= 9) {
        pad.rightX = stick(in[5]);
        pad.rightY = stick(in[6]);
        pad.leftX  = stick(in[7]);
        pad.leftY  = stick(in[8]);
    } else {
        pad.rightX = pad.rightY = pad.leftX = pad.leftY = 0;
    }
}

// ── The card ────────────────────────────────────────────────────────────────

void askRead(u32 frame) {
    const u8 bytes[] = {0x81, 0x52, 0, 0, static_cast<u8>(frame >> 8), static_cast<u8>(frame)};
    begin(bytes, 6, 140, true);
}
void askWrite(u32 frame) {
    u8 bytes[135] = {0x81, 0x57, 0, 0, static_cast<u8>(frame >> 8), static_cast<u8>(frame)};
    u8 sum        = static_cast<u8>(bytes[4] ^ bytes[5]);
    for (u32 i = 0; i < 128; ++i)
        sum ^= bytes[6 + i] = sectorBytes()[i];
    bytes[134] = sum;
    begin(bytes, 135, 138, true);
}

void finish(News news) {
    state.task = Task::None;
    state.news = news;
}

void clearSector() { memset(state.sector, 0, sizeof state.sector); }

void makeTitle() {
    clearSector();
    u8 *const s = sectorBytes();
    s[0] = 'S', s[1] = 'C', s[2] = 0x11, s[3] = 1;
    // Letters of double width, in Shift-JIS.
    for (u32 i = 0; state.title[i] != 0; ++i) {
        const u32 code = state.title[i] == ' ' ? 0x8140u : 0x8260u + static_cast<u32>(state.title[i] - 'A');
        s[4 + 2 * i]   = static_cast<u8>(code >> 8);
        s[5 + 2 * i]   = static_cast<u8>(code);
    }
    static constexpr u16 kColors[] = {0x6F31, 0x7FFF, 0x4A00, 0x1A7F, 0x0D04, 0x0A48, 0x127F, 0x2D6B};
    for (u32 i = 0; i < 8; ++i) {
        s[0x60 + 2 * i] = static_cast<u8>(kColors[i]);
        s[0x61 + 2 * i] = static_cast<u8>(kColors[i] >> 8);
    }
}

void makeIcon() {
    // An island with a palm, 16 by 16.
    static constexpr char kIcon[16][17] = {
        "0000000000000660", "0005500555000660", "0055555555500000", "0550055555550000", "0500555555055000", "0005550440005500", "0005500440000500",
        "0055000440000000", "0050000440000000", "0000000440000000", "0000003443000000", "0000333333330000", "0033333333333300", "2222222222222222",
        "2222122222212222", "2222222122222222"};
    clearSector();
    for (u32 y = 0; y < 16; ++y)
        for (u32 x = 0; x < 16; ++x)
            sectorBytes()[y * 8 + x / 2] |= static_cast<u8>((kIcon[y][x] - '0') << (x % 2 * 4));
}

u32 checkOf(const u32 *saved) {
    u32 sum = 0x49534C41; // "ISLA"
    for (u32 i = 0; i < card::kMost / 4; ++i)
        sum = (sum << 5 | sum >> 27) ^ saved[i];
    return sum;
}

void makeEntry() {
    clearSector();
    u8 *const s = sectorBytes();
    s[0] = 0x51, s[5] = 0x20; // in use, first and only block; 8192 bytes
    s[8] = s[9] = 0xFF;
    for (u32 i = 0; state.file[i] != 0; ++i)
        s[10 + i] = static_cast<u8>(state.file[i]);
    for (u32 i = 0; i < 127; ++i)
        s[127] ^= s[i];
}

void askCard() {
    switch (state.task) {
        case Task::Scan:       askRead(state.frame); break;
        case Task::ReadData:   askRead(state.block * 64 + 2); break;
        case Task::WriteTitle: makeTitle(); askWrite(state.block * 64); break;
        case Task::WriteIcon:  makeIcon(); askWrite(state.block * 64 + 1); break;
        case Task::WriteData:
            memcpy(state.sector, state.saved, card::kMost);
            state.sector[card::kMost / 4] = checkOf(state.saved);
            askWrite(state.block * 64 + 2);
            break;
        case Task::WriteEntry: makeEntry(); askWrite(state.block); break;
        case Task::None:       break;
    }
}

void scanned() {
    const u8 *const entry = &state.line.in[10];
    if (state.frame == 0) {
        if (entry[0] != 'M' || entry[1] != 'C')
            return finish(News::Unformatted);
    } else if (entry[0] == 0x51) {
        u32 i = 0;
        while (state.file[i] != 0 && entry[10 + i] == static_cast<u8>(state.file[i]))
            ++i;
        if (state.file[i] == 0 && entry[10 + i] == 0) {
            state.block = state.frame;
            state.task  = state.saving ? Task::WriteData : Task::ReadData;
            return;
        }
    } else if ((entry[0] & 0xF0) == 0xA0 && state.freeBlock == 0) {
        state.freeBlock = state.frame;
    }
    if (++state.frame < 16)
        return;
    if (!state.saving)
        return finish(News::Empty);
    if (state.freeBlock == 0)
        return finish(News::Full);
    state.block = state.freeBlock;
    state.task  = Task::WriteTitle;
}

void cardAnswered() {
    const Exchange &line  = state.line;
    const bool      read  = line.out[1] == 0x52;
    bool            right = line.at == line.size && line.in[line.size - 1] == 'G';
    if (read && right) {
        u8 sum = static_cast<u8>(line.in[8] ^ line.in[9]);
        for (u32 i = 0; i < 128; ++i)
            sum ^= line.in[10 + i];
        right = sum == line.in[138];
    }
    if (!right) {
        if (line.at < 4)
            return finish(News::NoCard);
        if (++state.tries == 4)
            finish(News::Failed);
        return; // once more
    }
    state.tries = 0;
    switch (state.task) {
        case Task::Scan: scanned(); break;
        case Task::ReadData: {
            for (u32 i = 0; i < 128; ++i)
                sectorBytes()[i] = line.in[10 + i];
            if (checkOf(state.sector) != state.sector[card::kMost / 4])
                return finish(News::Failed);
            memcpy(state.saved, state.sector, card::kMost);
            finish(News::Loaded);
            break;
        }
        case Task::WriteTitle: state.task = Task::WriteIcon; break;
        case Task::WriteIcon:  state.task = Task::WriteData; break;
        // The entry goes last: until then the block counts as free, whatever happens.
        case Task::WriteData:
            if (state.freeBlock == state.block)
                state.task = Task::WriteEntry;
            else
                finish(News::Saved);
            break;
        case Task::WriteEntry: finish(News::Saved); break;
        case Task::None:       break;
    }
}

void beginTask(bool saving) {
    state.saving    = saving;
    state.frame     = 0;
    state.freeBlock = 0;
    state.tries     = 0;
    state.news      = News::Busy;
    state.task      = Task::Scan;
}

} // namespace

void start() {
    state = {};
    hw::write16(hw::kPadControl, 0x40);
    hw::write16(hw::kPadMode, 0x0D);
    hw::write16(hw::kPadBaud, 0x88);
    hw::write16(hw::kPadControl, 0);
}

void onInterrupt() {
    Exchange &line = state.line;
    if (line.running && line.at + 1 < line.size) {
        line.in[line.at] = hw::read8(hw::kPadData);
        line.at          = line.at + 1;
        hw::write16(hw::kPadControl, 0x1013); // seen
        hw::write8(hw::kPadData, line.out[line.at]);
    } else {
        hw::write16(hw::kPadControl, 0x1013);
    }
}

void onVBlank() {
    Exchange &line = state.line;
    if (line.running) {
        // Nobody asks for more: either that was the last byte, or there is nobody.
        if (line.at != line.seen) {
            line.seen = line.at;
            if (state.forCard && line.at + 1 != line.size)
                return; // a card takes its time
        }
        if ((hw::read32(hw::kPadStatus) & 2) != 0) {
            line.in[line.at] = hw::read8(hw::kPadData);
            line.at          = line.at + 1;
        }
        line.running = false;
        hw::write16(hw::kPadControl, 0);
        if (state.forCard)
            cardAnswered();
        else
            padAnswered();
    }
    // They take turns, while the card has something to do.
    if (state.task != Task::None && !state.forCard)
        askCard();
    else
        askPad();
}

} // namespace serial

namespace pads {

using serial::state;

Pad read() {
    const hw::Quiet quiet;
    Pad             pad = state.pad;
    pad.pressed         = state.pressed;
    state.pressed       = 0;
    if (!pad.there)
        pad = {};
    return pad;
}

void shake(u32 strength, u32 fields) {
    const hw::Quiet quiet;
    state.shakeStrength = strength;
    state.shakeLeft     = fields;
}

} // namespace pads

namespace card {

using serial::state;

void name(const char *file, const char *title) {
    ec_copy(state.file, file, sizeof state.file);
    ec_copy(state.title, title, sizeof state.title);
}

void save(const void *what, u32 size) {
    const hw::Quiet quiet;
    if (state.task != serial::Task::None)
        return;
    memset(state.saved, 0, sizeof state.saved);
    memcpy(state.saved, what, size < kMost ? size : kMost);
    serial::beginTask(true);
}

void load() {
    const hw::Quiet quiet;
    if (state.task == serial::Task::None)
        serial::beginTask(false);
}

News news() {
    const hw::Quiet quiet;
    const News      news = state.news;
    if (news != News::Busy)
        state.news = News::Idle;
    return news;
}

void take(void *to, u32 size) { memcpy(to, state.saved, size < kMost ? size : kMost); }

} // namespace card
