/**
 * @file BiosCards.cpp
 * @brief Kernel calls: memory cards.
 *
 * As in the real kernel, each slot is looked at every second VBlank, one sector at
 * a time, and events tell the program what came of it: the ones of the hardware
 * after each sector, and the others when a whole job is done. The card is read
 * directly instead of through the serial port.
 */

#include "system/RecompiledEnvironment.hpp"
#include "system/bios/Bios.hpp"

#include <algorithm>

namespace {

constexpr p_word   kBlockSize    = 0x2000;
constexpr p_word   kBlockSectors = kBlockSize / MemoryCard::kSectorSize;
constexpr int      kBlocks       = 15; ///< besides the one of the directory
constexpr unsigned kTestSector   = 0x3F;
constexpr unsigned kBrokenList   = 16; ///< sectors that say which ones are broken
constexpr unsigned kReplacements = 36; ///< and the ones used instead
constexpr unsigned kBrokenCount  = 20;

constexpr p_word kClassCard = 0xF0000011; ///< the hardware's
constexpr p_word kClassUnit = 0xF4000001;
enum : p_word { SpecDone = 0x0004, SpecTimeout = 0x0100, SpecNewCard = 0x2000, SpecError = 0x8000 };
constexpr std::array<p_word, 4> kSpecs = {SpecDone, SpecTimeout, SpecNewCard, SpecError};

/// What _card_status() gives. Bit 0 is set when nothing is under way.
enum : p_byte { Ready = 0x01, Reading = 0x02, Writing = 0x04, Looking = 0x08, NoAnswer = 0x11, Failed = 0x21 };

enum FileError : p_word {
    NotFound = 0x02, IOError = 0x10, Exists = 0x11, OtherDevice = 0x12, UnknownDevice = 0x13, BadPosition = 0x16, NoSpace = 0x1C,
};

// Accessmode of open()
constexpr p_word kCreate = 1u << 9, kAsynchronous = 1u << 15;

/// A block's entry in the directory.
enum State : p_byte { First = 0x51, Middle = 0x52, Last = 0x53, Free = 0xA0 };
constexpr p_byte kDeleted = 0xF0; ///< XORed with the state of a used one

constexpr unsigned slotOf(p_word port) {
    return port >> 4 & 1;
}

p_word wordAt(const MemoryCard::Sector &sector, std::size_t at) {
    return p_word{sector[at]} | p_word{sector[at + 1]} << 8 | p_word{sector[at + 2]} << 16 | p_word{sector[at + 3]} << 24;
}

/// "?" stands for any character, and "*" for all the rest.
bool matches(const std::string &pattern, const std::string &name) {
    for (std::size_t i = 0;; ++i) {
        const char wanted = i < pattern.size() ? pattern[i] : '\0', is = i < name.size() ? name[i] : '\0';
        if (wanted == '*')
            return true;
        if (wanted != '?' && wanted != is)
            return false;
        if (is == '\0')
            return true;
    }
}

} // namespace

MemoryCard::Sector Bios::CardEntry::sector() const {
    MemoryCard::Sector bytes{};
    bytes[0] = state;
    for (unsigned i = 0; i < 4; ++i)
        bytes[4 + i] = static_cast<p_byte>(size >> (8 * i));
    bytes[8] = static_cast<p_byte>(next);
    bytes[9] = static_cast<p_byte>(next >> 8);
    std::copy_n(name.begin(), std::min<std::size_t>(name.size(), 20), bytes.begin() + 0x0A);
    MemoryCard::seal(bytes);
    return bytes;
}

// ── One sector at a time ─────────────────────────────────────────────────────

void Bios::resetCards() {
    cards_.fill({});
    cardTurn_     = 0;
    cardFrame_    = 0;
    cardPort_     = 0;
    allowNewCard_ = false;
    cardFormat_   = false;
    cardPads_     = false;
    cardsStarted_ = false;
    findDeleted_  = false;
    searchCard_.reset();
}

/// Has a sector read to @p address or written from there, or from @p data without an
/// address. False if there is something under way.
bool Bios::startCard(p_word port, CardSlot::What what, p_word sector, p_word address, const MemoryCard::Sector &data) {
    CardSlot &slot = cards_[slotOf(port)];
    if ((slot.status & Ready) == 0 || sector > MemoryCard::kSectors)
        return false;
    slot.what    = what;
    slot.port    = port;
    slot.sector  = sector;
    slot.address = address;
    slot.data    = data;
    slot.anyCard = allowNewCard_;
    allowNewCard_ = false;
    slot.status  = what == CardSlot::What::Read ? Reading : what == CardSlot::What::Write ? Writing : Looking;
    return true;
}

/// Once a VBlank: does what one of the slots waits for.
void Bios::stepCards() {
    const std::uint64_t frame = environment_.gameUptimeFrames();
    if (frame == cardFrame_)
        return;
    cardFrame_ = frame;
    cardTurn_ ^= 1;
    CardSlot &slot = cards_[cardTurn_];
    if ((slot.status & Ready) != 0)
        return;
    for (const p_word spec : kSpecs)
        undeliverEvent(kClassCard, spec);

    p_word spec = SpecDone;
    {
        const auto  guard = environment_.scheduler().lock();
        MemoryCard &card  = environment_.memoryCard(cardTurn_);
        if (!card.inserted() || (slot.port & 0xF) != 0) // the others would be on a multitap
            spec = SpecTimeout;
        else if (card.fresh() && !slot.anyCard)
            spec = SpecNewCard;
        else if (slot.what != CardSlot::What::Look && slot.sector >= MemoryCard::kSectors)
            spec = SpecError;
        else if (slot.what == CardSlot::What::Read)
            slot.data = card.readSector(slot.sector);
        else if (slot.what == CardSlot::What::Write) {
            for (p_word i = 0; slot.address != 0 && i < slot.data.size(); ++i)
                slot.data[i] = memory_.readByte(slot.address + i);
            card.writeSector(slot.sector, slot.data);
        }
    }
    if (spec == SpecDone && slot.what == CardSlot::What::Read && slot.address != 0)
        for (p_word i = 0; i < slot.data.size(); ++i)
            memory_.writeByte(slot.address + i, slot.data[i]);
    cardPort_   = slot.port;
    slot.result = spec;
    slot.status = spec == SpecTimeout ? NoAnswer : spec == SpecError ? Failed : Ready;
    continueCardJob(slot);
    deliverEvent(kClassCard, spec);
}

/// Waits for a sector, and gives how it went. Works with the CPU's interrupts off too.
p_word Bios::waitForCard(p_word port) {
    CardSlot &slot = cards_[slotOf(port)];
    while ((slot.status & Ready) == 0) {
        if (environment_.shouldQuit())
            return SpecError;
        environment_.idle();
        stepCards();
    }
    return slot.result;
}

p_word Bios::readCard(p_word port, p_word sector, p_word address) {
    return startCard(port, CardSlot::What::Read, sector, address) ? waitForCard(port) : p_word{SpecError};
}

p_word Bios::writeCard(p_word port, p_word sector, const MemoryCard::Sector &data) {
    return startCard(port, CardSlot::What::Write, sector, 0, data) ? waitForCard(port) : p_word{SpecError};
}

// ── Jobs that go on by themselves ────────────────────────────────────────────

void Bios::clearCardEvents() {
    for (const p_word spec : kSpecs)
        undeliverEvent(kClassUnit, spec);
}

void Bios::endCardJob(CardSlot &slot, p_word spec) {
    slot.job = CardSlot::Job::None;
    deliverEvent(kClassUnit, spec);
}

/// After each sector: what comes next, if it belongs to a job.
void Bios::continueCardJob(CardSlot &slot) {
    using Job = CardSlot::Job;
    if (slot.job == Job::None)
        return;
    OpenFile *const open = slot.job == Job::File ? file(slot.handle) : nullptr;
    if (slot.result != SpecDone) {
        if (open)
            open->error = IOError;
        endCardJob(slot, slot.result);
        return;
    }
    switch (slot.job) {
        case Job::Load:
            if (slot.sector == 0 && (slot.data[0] != 'M' || slot.data[1] != 'C')) {
                if (cardFormat_) {
                    slot.job      = Job::Format;
                    allowNewCard_ = true;
                    startCard(slot.port, CardSlot::What::Write, 0, 0, formattedSector(0));
                } else {
                    endCardJob(slot, SpecNewCard);
                }
            } else if (slot.sector + 1 < kReplacements) {
                startCard(slot.port, CardSlot::What::Read, slot.sector + 1, 0);
            } else {
                endCardJob(slot, SpecDone);
            }
            break;
        case Job::Format:
            if (slot.sector + 1 < kReplacements)
                startCard(slot.port, CardSlot::What::Write, slot.sector + 1, 0, formattedSector(slot.sector + 1));
            else
                endCardJob(slot, SpecDone);
            break;
        case Job::File:
            open->position += MemoryCard::kSectorSize;
            if (--slot.left != 0) {
                startCard(slot.port, slot.what, cardSector(*open), slot.address + MemoryCard::kSectorSize);
                break;
            }
            endCardJob(slot, SpecDone);
            deliverEvent(slot.handle, SpecDone);
            break;
        default: endCardJob(slot, SpecDone); break;
    }
}

/// _card_info: whether there is a card, and a new one.
bool Bios::lookAtCard(p_word port) {
    CardSlot &slot = cards_[slotOf(port)];
    clearCardEvents();
    if (slot.job != CardSlot::Job::None || !startCard(port, CardSlot::What::Look, 0, 0))
        return false;
    slot.job = CardSlot::Job::Look;
    return true;
}

/// _card_load: reads the directory, for the program to know that the card is good. A
/// new one is not, before _card_clear().
bool Bios::loadCard(p_word port) {
    CardSlot &slot = cards_[slotOf(port)];
    clearCardEvents();
    if (slot.job != CardSlot::Job::None || !startCard(port, CardSlot::What::Read, 0, 0))
        return false;
    slot.job = CardSlot::Job::Load;
    return true;
}

// ── The directory ────────────────────────────────────────────────────────────

MemoryCard::Sector Bios::formattedSector(unsigned number) {
    static const MemoryCard::Image image = MemoryCard::formatted();
    MemoryCard::Sector             sector;
    std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(number * MemoryCard::kSectorSize), sector.size(), sector.begin());
    return sector;
}

/// The blocks' entries. One that belongs to no file is free, whatever it says.
Bios::CardDirectory Bios::cardDirectory(p_word port) {
    CardDirectory entries;
    {
        const auto        guard = environment_.scheduler().lock();
        const MemoryCard &card  = environment_.memoryCard(slotOf(port));
        for (int i = 0; card.inserted() && i < kBlocks; ++i) {
            const MemoryCard::Sector sector = card.readSector(static_cast<unsigned>(i) + 1);
            if (!MemoryCard::sealed(sector))
                continue;
            CardEntry &entry = entries[static_cast<std::size_t>(i)];
            entry.state      = sector[0];
            entry.size       = wordAt(sector, 4);
            entry.next       = static_cast<p_half>(wordAt(sector, 8));
            for (std::size_t at = 0x0A; at < 0x1E && sector[at] != 0; ++at)
                entry.name += static_cast<char>(sector[at]);
        }
    }
    std::array<bool, kBlocks> owned{};
    for (int i = 0; i < kBlocks; ++i)
        if (const p_byte state = entries[static_cast<std::size_t>(i)].state; state == First || state == (First ^ kDeleted))
            for (const int block : cardBlocks(entries, i))
                owned[static_cast<std::size_t>(block)] = true;
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (!owned[i])
            entries[i] = {};
    return entries;
}

/// The blocks of the file that starts in @p first, in their order.
std::vector<int> Bios::cardBlocks(const CardDirectory &entries, int first) {
    std::vector<int> blocks;
    for (int block = first; block >= 0 && block < kBlocks && blocks.size() < kBlocks;) {
        blocks.push_back(block);
        const p_half next = entries[static_cast<std::size_t>(block)].next;
        block             = next < kBlocks ? next : -1;
    }
    return blocks;
}

int Bios::findOnCard(const CardDirectory &entries, const std::string &name, bool deleted, int from) {
    for (int i = from; i < kBlocks; ++i) {
        const CardEntry &entry = entries[static_cast<std::size_t>(i)];
        if (entry.state == (deleted ? First ^ kDeleted : First) && !entry.name.empty() && matches(name, entry.name))
            return i;
    }
    return -1;
}

bool Bios::writeCardEntries(p_word port, const CardDirectory &entries, const std::vector<int> &blocks) {
    return std::ranges::all_of(blocks, [&](int block) {
        return writeCard(port, static_cast<p_word>(block) + 1, entries[static_cast<std::size_t>(block)].sector()) == SpecDone;
    });
}

/// Where on the card the file's position is: files need not be in one piece, and a
/// broken sector is somewhere else.
p_word Bios::cardSector(const OpenFile &open) {
    const auto   blocks = cardBlocks(cardDirectory(open.port), open.sector);
    const p_word index  = open.position / kBlockSize;
    if (index >= blocks.size())
        return MemoryCard::kSectors; // which fails
    const p_word sector = (static_cast<p_word>(blocks[index]) + 1) * kBlockSectors + open.position / MemoryCard::kSectorSize % kBlockSectors;
    const auto   guard  = environment_.scheduler().lock();
    const MemoryCard &card = environment_.memoryCard(slotOf(open.port));
    for (unsigned i = 0; card.inserted() && i < kBrokenCount; ++i)
        if (const auto entry = card.readSector(kBrokenList + i); MemoryCard::sealed(entry) && wordAt(entry, 0) == sector)
            return kReplacements + i;
    return sector;
}

// ── Files ────────────────────────────────────────────────────────────────────

/// "bu00:NAME" is in slot 0, "bu10:NAME" in slot 1. Nothing for other devices.
std::optional<Bios::CardPath> Bios::cardPath(const std::string &name) {
    const auto colon = name.find(':');
    if (colon == std::string::npos || colon < 2 || (name[0] | 0x20) != 'b' || (name[1] | 0x20) != 'u')
        return std::nullopt;
    p_word port = 0;
    for (std::size_t i = 2; i < colon; ++i) {
        if (name[i] < '0' || name[i] > '9')
            return std::nullopt;
        port = port << 4 | static_cast<p_word>(name[i] - '0');
    }
    return CardPath{port, name.substr(colon + 1)};
}

/// Reads the whole directory, which tells the kernel about a new card.
bool Bios::openCard(p_word port) {
    allowNewCard_ = true;
    if (readCard(port, 0, 0) != SpecDone)
        return false;
    const auto &header = cards_[slotOf(port)].data;
    if (header[0] != 'M' || header[1] != 'C')
        return cardFormat_ && formatCard(port);
    allowNewCard_ = true;
    if (writeCard(port, kTestSector, formattedSector(0)) != SpecDone)
        return false;
    for (p_word sector = 1; sector < kReplacements; ++sector)
        if (readCard(port, sector, 0) != SpecDone)
            return false;
    return true;
}

/// Before anything is done with files. False when there is no usable card, or a file
/// is being read or written.
bool Bios::prepareCard(p_word port) {
    const CardSlot &slot = cards_[slotOf(port)];
    if (slot.job != CardSlot::Job::None)
        return false;
    clearCardEvents();
    const p_word result = readCard(port, 0, 0);
    if (result == SpecNewCard)
        return openCard(port);
    if (result != SpecDone)
        return false;
    return (slot.data[0] == 'M' && slot.data[1] == 'C') || (cardFormat_ && formatCard(port));
}

bool Bios::formatCard(p_word port) {
    allowNewCard_ = true;
    for (unsigned sector = 0; sector < kReplacements; ++sector)
        if (writeCard(port, sector, formattedSector(sector)) != SpecDone)
            return false;
    return true;
}

p_word Bios::openCardFile(const CardPath &path, p_word mode) {
    if ((mode & kAsynchronous) == 0 && !prepareCard(path.port))
        return failFile(IOError);
    CardDirectory entries = cardDirectory(path.port);
    int           first   = findOnCard(entries, path.name, false);
    if ((mode & kCreate) != 0) {
        if (first >= 0)
            return failFile(Exists);
        const std::size_t count = std::max<p_word>(mode >> 16, 1);
        std::vector<int>  blocks;
        for (int i = 0; i < kBlocks && blocks.size() < count; ++i)
            if ((entries[static_cast<std::size_t>(i)].state & 0xF0) == Free)
                blocks.push_back(i);
        if (blocks.size() < count)
            return failFile(NoSpace);
        for (std::size_t i = 0; i < count; ++i) {
            CardEntry &entry = entries[static_cast<std::size_t>(blocks[i])];
            entry            = {};
            entry.state      = i == 0 ? First : i + 1 == count ? Last : Middle;
            entry.next       = i + 1 == count ? 0xFFFF : static_cast<p_half>(blocks[i + 1]);
        }
        first            = blocks[0];
        CardEntry &entry = entries[static_cast<std::size_t>(first)];
        entry.size       = static_cast<p_word>(count) * kBlockSize;
        entry.name       = path.name.substr(0, 20);
        if (!writeCardEntries(path.port, entries, blocks))
            return failFile(IOError);
    } else if (first < 0) {
        return failFile(NotFound);
    }
    OpenFile open;
    open.device       = OpenFile::Device::Card;
    open.port         = path.port;
    open.asynchronous = (mode & kAsynchronous) != 0;
    open.sector       = first;
    open.size         = entries[static_cast<std::size_t>(first)].size;
    return addFile(open);
}

/// Reads or writes whole sectors. An asynchronous file gives 0 at once; events tell
/// when it is done.
p_word Bios::transferCardFile(p_word handle, p_word address, p_word length, bool toCard) {
    OpenFile  &open = files_[handle];
    CardSlot  &slot = cards_[slotOf(open.port)];
    const auto fail = [&](p_word error) {
        open.error = error;
        return failFile(error);
    };
    if (slot.job != CardSlot::Job::None)
        return fail(IOError);
    if (length % MemoryCard::kSectorSize != 0 || open.position % MemoryCard::kSectorSize != 0 || open.position >= open.size)
        return fail(BadPosition);
    length                   = std::min(length, open.size - open.position);
    const CardSlot::What what = toCard ? CardSlot::What::Write : CardSlot::What::Read;
    clearCardEvents();
    if (open.asynchronous) {
        slot.handle = handle;
        slot.left   = length / static_cast<p_word>(MemoryCard::kSectorSize);
        if (length == 0) {
            endCardJob(slot, SpecDone);
            return 0;
        }
        if (!startCard(open.port, what, cardSector(open), address))
            return fail(IOError);
        slot.job = CardSlot::Job::File;
        return 0;
    }
    for (p_word done = 0; done < length; done += MemoryCard::kSectorSize) {
        if (!startCard(open.port, what, cardSector(open), address + done) || waitForCard(open.port) != SpecDone)
            return fail(IOError);
        open.position += MemoryCard::kSectorSize;
    }
    return length;
}

/// erase, undelete and rename: 1 when it worked.
p_word Bios::changeCardFile(CardChange change, p_word name, p_word newName) {
    const auto refuse = [this](p_word error) {
        failFile(error);
        return p_word{0};
    };
    const auto path = cardPath(text(name));
    if (!path)
        return refuse(UnknownDevice);
    std::optional<CardPath> to;
    if (change == CardChange::Rename) {
        to = cardPath(text(newName));
        if (!to || to->port != path->port)
            return refuse(OtherDevice);
    }
    if (!prepareCard(path->port))
        return refuse(IOError);
    CardDirectory entries = cardDirectory(path->port);
    const int     first   = findOnCard(entries, path->name, change == CardChange::Undelete);
    if (first < 0)
        return refuse(NotFound);
    CardEntry &entry = entries[static_cast<std::size_t>(first)];
    if (to && findOnCard(entries, to->name, false) >= 0)
        return refuse(Exists);
    if (change == CardChange::Undelete && findOnCard(entries, entry.name, false) >= 0)
        return refuse(Exists);
    std::vector<int> blocks{first};
    if (to) {
        entry.name = to->name.substr(0, 20);
    } else {
        blocks = cardBlocks(entries, first);
        for (const int block : blocks)
            entries[static_cast<std::size_t>(block)].state ^= kDeleted;
    }
    return writeCardEntries(path->port, entries, blocks) ? 1 : refuse(IOError);
}

p_word Bios::formatDevice(p_word name) {
    const auto path = cardPath(text(name));
    if (!path) {
        failFile(UnknownDevice);
        return 0;
    }
    if (cards_[slotOf(path->port)].job != CardSlot::Job::None || !formatCard(path->port)) {
        failFile(IOError);
        return 0;
    }
    return 1;
}

p_word Bios::firstCardFile(const CardPath &path, p_word entry) {
    searchCard_.reset();
    if (!prepareCard(path.port))
        return 0;
    searchCard_ = path.port;
    searchName_ = path.name.empty() ? "*" : path.name;
    searchAt_   = 0;
    return nextCardFile(entry);
}

p_word Bios::nextCardFile(p_word entry) {
    const CardDirectory entries = cardDirectory(*searchCard_);
    const int           found   = findOnCard(entries, searchName_, findDeleted_, static_cast<int>(searchAt_));
    if (found < 0)
        return 0;
    searchAt_            = static_cast<std::size_t>(found) + 1;
    const CardEntry &one = entries[static_cast<std::size_t>(found)];
    fill(entry, 0, 0x28);
    writeText(entry, one.name.substr(0, 0x13));
    memory_.writeWord(entry + 0x14, one.state & 0xF0);
    memory_.writeWord(entry + 0x18, one.size);
    memory_.writeWord(entry + 0x20, (static_cast<p_word>(found) + 1) * kBlockSectors);
    return entry;
}

// ── Calls ────────────────────────────────────────────────────────────────────

/// _bu_init: gets to know both cards.
void Bios::initCards() {
    for (CardSlot &slot : cards_)
        slot = {};
    cardFormat_ = false;
    openCard(0x00);
    openCard(0x10);
    clearCardEvents();
}

/// StartCARD2: from now on the VBlank handler looks after the cards.
void Bios::startCards() {
    cardsStarted_  = true;
    padsStarted_   = padsStarted_ || cardPads_;
    clearTimer_[3] = false;
}

/// The functions of table B with the numbers 4Dh to 5Dh.
p_word Bios::cardFunction(unsigned number, p_word a0, p_word a1, p_word a2) {
    switch (number) {
        case 0x4D: return startCard(a0, CardSlot::What::Look, 0, 0) ? 1 : 0;
        case 0x4E: return startCard(a0, CardSlot::What::Write, a1, a2) ? 1 : 0;
        case 0x4F: return startCard(a0, CardSlot::What::Read, a1, a2) ? 1 : 0;
        case 0x50: allowNewCard_ = true; return 1;
        case 0x58: return cardPort_;
        case 0x5C: return cards_[a0 & 1].status;
        default:   waitForCard((a0 & 1) << 4); return cards_[a0 & 1].status;
    }
}

/// _card_clear: writes something, so that the card is no longer new.
p_word Bios::testCard(p_word port) {
    allowNewCard_ = true;
    return startCard(port, CardSlot::What::Write, kTestSector, 0, formattedSector(0)) ? 1 : 0;
}
