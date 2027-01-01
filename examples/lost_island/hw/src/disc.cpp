#include "hw/disc.hpp"

namespace disc {

namespace {

constexpr u32 kSectorWords = kSector / 4;
constexpr u32 kFiles       = 0xA0; ///< mode: twice the speed, sectors with their headers

enum Name : u8 { kSetLocation = 0x02, kRead = 0x06, kPause = 0x09, kInit = 0x0A, kMode = 0x0E };

struct Command {
    u8 name, count, parameters[3];
};

struct State {
    Command       queue[16];
    volatile u32  first, last;     ///< of the queue: sent, and written
    volatile bool waiting;         ///< for the answer to one
    volatile u32  completions;     ///< second answers
    volatile bool failed;

    Part         parts[kParts];    ///< that are being read
    volatile u32 part;             ///< the one that arrives now
    u32          count;
    u8          *to;
    u32          partLeft;         ///< sectors of this part
    volatile u32 sectorsLeft;      ///< of all parts
    volatile bool pausing;         ///< all is there, and the drive is about to stop
    u32          expected;         ///< the next one of it
    u32          strangers;        ///< others that came instead, since the drive was sent back

    u32 *header;
    u8 *directory;
} state;

u8 decimal(u32 value) { return static_cast<u8>(value / 10 << 4 | value % 10); }

void send() {
    if (state.waiting || state.first == state.last)
        return;
    const Command &command = state.queue[state.first & 15];
    state.waiting          = true;
    hw::write8(hw::kDrive, 0);
    for (u32 i = 0; i < command.count; ++i)
        hw::write8(hw::kDrive + 2, command.parameters[i]);
    hw::write8(hw::kDrive + 1, command.name);
}

void put(u8 name, u8 count = 0, u32 a = 0, u32 b = 0, u32 c = 0) {
    const hw::Quiet quiet;
    state.queue[state.last & 15] = {name, count, {static_cast<u8>(a), static_cast<u8>(b), static_cast<u8>(c)}};
    state.last                   = state.last + 1;
    send();
}
void putLocation(u32 sector) {
    const u32 at = sector + 150;
    put(kSetLocation, 3, decimal(at / 4500), decimal(at / 75 % 60), decimal(at % 75));
}
void settle() {
    while (state.waiting || state.first != state.last)
        hw::breathe();
}
/// For commands that answer twice.
void complete(u8 name) {
    settle();
    const u32 before = state.completions;
    put(name);
    settle();
    while (state.completions == before && !state.failed)
        hw::breathe();
}

void take(void *to, u32 words) {
    hw::startDMA(3, hw::address(to), 0x00010000 | words, 0x11000000);
    while (hw::dmaBusy(3)) {
    }
    hw::refresh(to, words * 4);
}

void goBack() {
    putLocation(state.expected);
    put(kRead);
}

void onSector() {
    if (state.sectorsLeft == 0)
        return;
    hw::write8(hw::kDrive, 0);
    hw::write8(hw::kDrive + 3, 0);
    hw::write8(hw::kDrive + 3, 0x80);
    while ((hw::read8(hw::kDrive) & 0x40) == 0) {
    }
    // Files are read with the sectors' headers, which tell where they are from. If one came while
    // nobody listened it is lost, and the drive has to go back.
    take(state.header, 3);
    const u8 *const time = reinterpret_cast<const u8 *>(state.header);
    const auto      number = [](u32 value) { return (value >> 4) * 10 + (value & 15); };
    if ((number(time[0]) * 60 + number(time[1])) * 75 + number(time[2]) != state.expected + 150) {
        if (state.strangers++ % 32 == 0)
            goBack();
        return;
    }
    state.strangers = 0;
    ++state.expected;
    take(state.to, kSectorWords);
    state.to += kSector;
    if (--state.partLeft == 0) {
        state.part = state.part + 1;
        if (state.part < state.count) {
            state.to       = static_cast<u8 *>(state.parts[state.part].to);
            state.partLeft = state.parts[state.part].sectors;
        }
    }
    state.sectorsLeft = state.sectorsLeft - 1;
    if (state.sectorsLeft == 0) {
        state.pausing = true;
        put(kPause);
    }
}

void read(u32 sector, u32 count, void *to) {
    settle();
    const Part part = {to, count};
    begin(sector, &part, 1);
    while (busy())
        hw::breathe();
}

u32 word(const u8 *at) { return at[0] | at[1] << 8 | at[2] << 16 | static_cast<u32>(at[3]) << 24; }

} // namespace

bool find(const char *name, File &file) {
    for (const u8 *at = state.directory; at[0] != 0; at += at[0]) {
        u32 i = 0;
        while (name[i] != 0 && i < at[32] && at[33 + i] == static_cast<u8>(name[i]))
            ++i;
        if (name[i] == 0 && at[33 + i] == ';') {
            file = {word(at + 2), word(at + 10)};
            return true;
        }
    }
    return false;
}

void begin(u32 sector, const Part *parts, u32 count) {
    const hw::Quiet quiet;
    u32             all = 0;
    for (u32 i = 0; i < count; ++i) {
        state.parts[i] = parts[i];
        all += parts[i].sectors;
    }
    state.part        = 0;
    state.count       = count;
    state.to          = static_cast<u8 *>(parts[0].to);
    state.partLeft    = parts[0].sectors;
    state.expected    = sector;
    state.strangers   = 0;
    state.sectorsLeft = all;
    goBack();
}
u32  arrived() { return state.part; }
bool busy() { return state.sectorsLeft != 0 || state.pausing || state.waiting || state.first != state.last; }

void start() {
    state           = {};
    state.directory = hw::allocate<u8>(2048);
    state.header    = hw::allocate<u32>(8);
    hw::write8(hw::kDrive, 1);
    hw::write8(hw::kDrive + 3, 0x1F);
    hw::write8(hw::kDrive + 2, 0x1F);
    complete(kInit);
    put(kMode, 1, kFiles);
    // The root directory, which the volume descriptor points to.
    read(16, 1, state.directory);
    read(word(state.directory + 156 + 2), 1, state.directory);
}

void onInterrupt() {
    hw::write8(hw::kDrive, 1);
    const u32 kind = hw::read8(hw::kDrive + 3) & 7;
    if (kind == 0)
        return;
    while ((hw::read8(hw::kDrive) & 0x20) != 0)
        hw::read8(hw::kDrive + 1);
    hw::write8(hw::kDrive + 3, 0x1F);
    hw::write8(hw::kDrive, 0);
    switch (kind) {
        case 1: onSector(); break;
        case 5: // a command did not work, or a sector could not be read: once more
            state.failed  = true;
            state.pausing = false;
            if (state.sectorsLeft != 0 && state.last - state.first < 8)
                goBack();
            [[fallthrough]];
        case 3:
            if (state.waiting) {
                state.waiting = false;
                state.first   = state.first + 1;
            }
            break;
        case 2:
            state.completions = state.completions + 1;
            state.pausing     = false;
            break;
        case 4: // the end of the disc: once more
            if (state.sectorsLeft != 0)
                goBack();
            break;
        default: break;
    }
    send();
}

void *load(const char *name, u32 *size) {
    File file{};
    if (!find(name, file))
        return nullptr;
    const u32 sectors = (file.size + kSector - 1) / kSector;
    void     *to      = hw::allocate(sectors * kSector);
    read(file.sector, sectors, to);
    if (size)
        *size = file.size;
    return to;
}

} // namespace disc
