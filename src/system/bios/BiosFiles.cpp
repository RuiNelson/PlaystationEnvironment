/**
 * @file BiosFiles.cpp
 * @brief Kernel calls: files, programs and the disc drive.
 *
 * Names are looked up in the disc image directly, but data comes through the
 * drive, a command at a time, so that loading takes as long as on the console and
 * the drive ends up where a program expects it.
 */

#include "system/RecompiledEnvironment.hpp"
#include "system/bios/Bios.hpp"
#include "util/Logger.hpp"

#include <algorithm>
#include <cstring>

namespace {

constexpr p_word kDrive           = 0x1F801800;
constexpr p_word kInterruptStatus = 0x1F801070;
constexpr p_word kInterruptMask   = 0x1F801074;
constexpr p_word kDriveInterrupt  = interruptBit(Interrupt::CDROM);
constexpr p_word kSectorSize      = DiscImage::kDataSize;
constexpr p_word kFailed          = 0xFFFFFFFF;
/// Where LoadExec keeps the header of the program it starts.
constexpr p_word kHeaderBuffer = 0x8000C200;

// Commands of the drive
enum : p_byte { Nop = 0x01, Setloc = 0x02, ReadN = 0x06, Pause = 0x09, Setmode = 0x0E, SeekL = 0x15, ReadS = 0x1B };

constexpr p_word kClassDisc = 0xF0000003;
enum : p_word { SpecComplete = 0x0020, SpecDataEnd = 0x0080, SpecError = 0x8000 };

enum FileError : p_word { NotFound = 0x02, BadHandle = 0x09, IOError = 0x10, UnknownDevice = 0x13, BadPosition = 0x16, NoHandles = 0x18 };

} // namespace

std::string Bios::text(p_word address) const {
    std::string result;
    for (; result.size() < 256; ++address) {
        const p_byte c = memory_.readByte(address);
        if (c == 0)
            break;
        result += static_cast<char>(c);
    }
    return result;
}

/// The part of a name after "cdrom:", from the root on; nothing for other devices.
std::optional<std::string> Bios::discPath(const std::string &name) const {
    const auto  colon  = name.find(':');
    std::string device = name.substr(0, colon == std::string::npos ? 0 : colon);
    while (!device.empty() && device.back() >= '0' && device.back() <= '9')
        device.pop_back();
    std::ranges::transform(device, device.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    if (device != "cdrom")
        return std::nullopt;
    const std::string path = name.substr(colon + 1);
    return path.starts_with('\\') || path.starts_with('/') ? path : directory_ + '\\' + path;
}

p_word Bios::failFile(p_word error) {
    fileError_ = error;
    return kFailed;
}

// ── The drive ────────────────────────────────────────────────────────────────

void Bios::sendToDrive(const std::vector<p_byte> &command) {
    while ((memory_.readByte(kDrive) & 0x80) != 0 && !environment_.shouldQuit())
        environment_.idle();
    memory_.writeByte(kDrive, 0);
    for (std::size_t i = 1; i < command.size(); ++i)
        memory_.writeByte(kDrive + 2, command[i]);
    memory_.writeByte(kDrive + 1, command[0]);
}

/// Starts carrying out @p work. False while something else is under way.
bool Bios::startDiscWork(DiscWork work) {
    if (discWork_ && !discWork_->over)
        return false;
    memory_.writeByte(kDrive, 1);
    memory_.writeByte(kDrive + 2, 0x1F);
    memory_.writeByte(kDrive + 3, 0x47); // forget answers and parameters from before
    memory_.writeWord(kInterruptStatus, ~kDriveInterrupt);
    if (!work.waitedFor)
        memory_.writeWord(kInterruptMask, memory_.readWord(kInterruptMask) | kDriveInterrupt);
    discWork_ = std::move(work);
    sendToDrive(discWork_->commands.front());
    return true;
}

/// Takes the drive's next answer, if there is one, and goes on from it.
void Bios::stepDiscWork() {
    if (!discWork_ || discWork_->over)
        return;
    const p_byte bank = memory_.readByte(kDrive) & 3;
    memory_.writeByte(kDrive, 1);
    const unsigned interrupt = memory_.readByte(kDrive + 3) & 7;
    if (interrupt == 0) {
        memory_.writeByte(kDrive, bank);
        return;
    }
    DiscWork             &work = *discWork_;
    std::array<p_byte, 2> answer{};
    for (p_byte &byte : answer)
        byte = memory_.readByte(kDrive + 1);

    if (interrupt == 1 && work.sectors != 0) {
        memory_.writeByte(kDrive, 0);
        memory_.writeByte(kDrive + 3, 0);
        memory_.writeByte(kDrive + 3, 0x80);
        std::vector<p_word> words(work.words);
        {
            const auto guard = environment_.scheduler().lock();
            environment_.cdrom().dmaRead(words);
        }
        for (const p_word word : words) {
            memory_.storeRAMWord(work.destination, word);
            work.destination += 4;
        }
        --work.sectors;
        memory_.writeByte(kDrive, 1);
    }
    memory_.writeByte(kDrive + 3, 7);
    memory_.writeByte(kDrive, bank);
    memory_.writeWord(kInterruptStatus, ~kDriveInterrupt);

    const p_byte command = work.commands[work.at][0];
    const bool   reading = command == ReadN || command == ReadS;
    const bool   twice   = command == SeekL || command == Pause;
    if (interrupt == 5 || interrupt == 4) {
        if (interrupt == 5)
            discError_ = answer;
        work.over   = true;
        work.failed = true;
        if (!work.waitedFor)
            deliverEvent(kClassDisc, SpecError);
        return;
    }
    if (command == Nop && work.statusTo != 0)
        memory_.writeByte(work.statusTo, answer[0]);
    const bool done = reading ? work.sectors == 0 : twice ? interrupt == 2 : interrupt == 3;
    if (!done)
        return;
    if (reading && !work.waitedFor)
        deliverEvent(kClassDisc, SpecDataEnd);
    if (++work.at < work.commands.size()) {
        sendToDrive(work.commands[work.at]);
        return;
    }
    work.over = true;
    if (!work.waitedFor)
        deliverEvent(kClassDisc, SpecComplete);
}

/// Carries @p work out while the program waits. It looks at the drive by itself,
/// so it works with the CPU's interrupts off too.
bool Bios::doDiscWork(DiscWork work) {
    work.waitedFor = true;
    while (!startDiscWork(work)) {
        if (environment_.shouldQuit())
            return false;
        stepDiscWork();
        environment_.idle();
    }
    while (!discWork_->over) {
        if (environment_.shouldQuit())
            return false;
        stepDiscWork();
        environment_.idle();
    }
    return !discWork_->failed;
}

bool Bios::readSectors(int sector, p_word count, p_word destination) {
    if (count == 0)
        return true;
    const DiscTime time = DiscImage::timeOf(sector);
    DiscWork       work;
    work.commands    = {{Setmode, 0x80}, {Setloc, time.minute, time.second, time.sector}, {ReadN}, {Pause}};
    work.destination = destination;
    work.sectors     = count;
    work.words       = kSectorSize / 4;
    return doDiscWork(std::move(work));
}

p_word Bios::discFunction(unsigned number, p_word a0, p_word a1, p_word a2) {
    DiscWork work;
    switch (number) {
        case 0x78: // CdAsyncSeekL
            work.commands = {{Setloc, memory_.readByte(a0), memory_.readByte(a0 + 1), memory_.readByte(a0 + 2)}, {SeekL}};
            return startDiscWork(std::move(work)) ? 1 : 0;
        case 0x7C: // CdAsyncGetStatus
            work.commands = {{Nop}};
            work.statusTo = a0;
            return startDiscWork(std::move(work)) ? 1 : 0;
        case 0x7E: // CdAsyncReadSector
            if (a0 == 0)
                return 0;
            work.commands    = {{Setmode, static_cast<p_byte>(a2)}, {(a2 & 0x100) != 0 ? ReadS : ReadN}, {Pause}};
            work.destination = a1;
            work.sectors     = a0;
            work.words       = (a2 & 0x10) != 0 ? 0x918 / 4 : (a2 & 0x20) != 0 ? 0x924 / 4 : kSectorSize / 4;
            return startDiscWork(std::move(work)) ? 1 : 0;
        case 0x81: // CdAsyncSetMode
            work.commands = {{Setmode, static_cast<p_byte>(a0)}};
            return startDiscWork(std::move(work)) ? 1 : 0;
        case 0x94: // CdromGetInt5errCode
            memory_.writeByte(a0, discError_[0]);
            memory_.writeByte(a1, discError_[1]);
            return 0;
        case 0xA4: { // CdGetLbn
            const auto disc = environment_.disc();
            const auto path = discPath(text(a0));
            const auto file = disc ? disc->find(path ? *path : text(a0)) : std::nullopt;
            return file ? static_cast<p_word>(file->sector) : kFailed;
        }
        case 0xA5: return readSectors(static_cast<int>(a1), a0, a2) ? a0 : kFailed; // CdReadSector
        default: // CdGetStatus
            work.commands = {{Nop}};
            work.statusTo = kHeaderBuffer - 4;
            return doDiscWork(std::move(work)) ? memory_.readByte(kHeaderBuffer - 4) : kFailed;
    }
}

// ── Files ────────────────────────────────────────────────────────────────────

Bios::OpenFile *Bios::file(p_word handle) {
    return handle < files_.size() && files_[handle].device != OpenFile::Device::None ? &files_[handle] : nullptr;
}

p_word Bios::addFile(const OpenFile &open) {
    // 0 and 1 are the console's.
    for (p_word handle = 2; handle < files_.size(); ++handle)
        if (files_[handle].device == OpenFile::Device::None) {
            files_[handle] = open;
            return handle;
        }
    return failFile(NoHandles);
}

p_word Bios::openFile(p_word name, p_word mode) {
    if (const auto card = cardPath(text(name)))
        return openCardFile(*card, mode);
    const auto path = discPath(text(name));
    if (!path) {
        const std::string wanted = text(name);
        if (reportedNames_.insert(wanted).second)
            Logger::log("[bios] open: there is no device for \"%s\"", wanted.c_str());
        return failFile(UnknownDevice);
    }
    const auto disc  = environment_.disc();
    const auto found = disc ? disc->find(*path) : std::nullopt;
    if (!found || found->directory) {
        if (reportedNames_.insert(*path).second)
            Logger::log("[bios] open: %s is not on the disc", path->c_str());
        return failFile(disc ? NotFound : IOError);
    }
    OpenFile open;
    open.device = OpenFile::Device::Disc;
    open.sector = found->sector;
    open.size   = found->size;
    return addFile(open);
}

p_word Bios::readFile(p_word handle, p_word to, p_word length) {
    OpenFile *const open = file(handle);
    if (!open)
        return failFile(BadHandle);
    if (open->device == OpenFile::Device::Card)
        return transferCardFile(handle, to, length, false);
    const auto fail = [&](p_word error) {
        open->error = error;
        return failFile(error);
    };
    if (length % kSectorSize != 0 || open->position % kSectorSize != 0 || open->position >= open->size)
        return fail(BadPosition);
    const p_word left    = open->size - open->position;
    const p_word sectors = std::min(length, (left + kSectorSize - 1) & ~(kSectorSize - 1)) / kSectorSize;
    if (!readSectors(open->sector + static_cast<int>(open->position / kSectorSize), sectors, to))
        return fail(IOError);
    const p_word done = std::min(length, left);
    open->position += done;
    return done;
}

p_word Bios::seekFile(p_word handle, p_word offset, p_word from) {
    OpenFile *const open = file(handle);
    if (!open)
        return failFile(BadHandle);
    if (from > 2)
        return failFile(open->error = BadPosition);
    open->position = offset + (from == 1 ? open->position : from == 2 ? open->size : 0);
    return open->position;
}

p_word Bios::closeFile(p_word handle) {
    OpenFile *const open = file(handle);
    if (!open)
        return failFile(BadHandle);
    if (const CardSlot &slot = cards_[open->port >> 4 & 1];
        open->device == OpenFile::Device::Card && slot.job == CardSlot::Job::File && slot.handle == handle)
        return failFile(open->error = IOError); // still being read or written
    open->device = OpenFile::Device::None;
    return handle;
}

/// Fills in the entry for the next file that matches; 0 when there are no more.
p_word Bios::nextFile(p_word entry) {
    if (searchCard_)
        return nextCardFile(entry);
    while (searchAt_ < search_.size()) {
        const DiscImage::File &found = search_[searchAt_++];
        if (!DiscImage::matches(searchName_, found.name))
            continue;
        fill(entry, 0, 0x28);
        const std::string name = (found.directory ? found.name : found.name + ";1").substr(0, 0x13);
        for (std::size_t i = 0; i < name.size(); ++i)
            memory_.writeByte(entry + static_cast<p_word>(i), static_cast<p_byte>(name[i]));
        memory_.writeWord(entry + 0x18, found.size);
        memory_.writeWord(entry + 0x20, static_cast<p_word>(found.sector));
        return entry;
    }
    return 0;
}

p_word Bios::firstFile(p_word name, p_word entry) {
    if (const auto card = cardPath(text(name)))
        return firstCardFile(*card, entry);
    searchCard_.reset();
    const auto disc = environment_.disc();
    const auto path = discPath(text(name));
    if (!disc || !path)
        return 0;
    const auto slash = path->find_last_of("\\/");
    searchName_      = path->substr(slash + 1);
    searchName_      = searchName_.substr(0, searchName_.find(';'));
    search_          = disc->list(path->substr(0, slash));
    searchAt_        = 0;
    return nextFile(entry);
}

// ── Programs ─────────────────────────────────────────────────────────────────

/// A PS-X EXE from the disc: its header without the first 10h bytes to @p header,
/// and with @p body the program itself to where it belongs.
bool Bios::loadProgram(p_word name, p_word header, bool body) {
    const p_word handle = discPath(text(name)) ? openFile(name, 1) : kFailed;
    if (handle == kFailed)
        return false;
    const OpenFile open = files_[handle];
    closeFile(handle);
    // The sector buffer is in the program's way nowhere else.
    constexpr p_word kSectorBuffer = 0x8000D000;
    if (!readSectors(open.sector, 1, kSectorBuffer) || compareText(kSectorBuffer, writeText(kHeaderBuffer - 0x10, "PS-X EXE"), 8) != 0)
        return false;
    copy(header, kSectorBuffer + 0x10, 0x3C);
    if (!body)
        return true;
    const p_word size = memory_.readWord(header + 0x0C);
    if (!readSectors(open.sector + 1, (size + kSectorSize - 1) / kSectorSize, memory_.readWord(header + 0x08)))
        return false;
    environment_.flushCache();
    return true;
}

p_word Bios::writeText(p_word to, std::string_view from) {
    for (std::size_t i = 0; i < from.size(); ++i)
        memory_.writeByte(to + static_cast<p_word>(i), static_cast<p_byte>(from[i]));
    memory_.writeByte(to + static_cast<p_word>(from.size()), 0);
    return to;
}

/// Runs a program from its header in RAM until it returns.
void Bios::execute(p_word header, p_word a0, p_word a1) {
    const p_word entry = memory_.readWord(header), globals = memory_.readWord(header + 0x04);
    const p_word bss = memory_.readWord(header + 0x18), size = memory_.readWord(header + 0x1C);
    const p_word stack = memory_.readWord(header + 0x20);
    const auto   saved = cpu_.r;
    if (size != 0)
        fill(bss, 0, size);
    cpu_.r[CpuState::GP] = globals;
    if (stack != 0) {
        cpu_.r[CpuState::SP] = stack + memory_.readWord(header + 0x24);
        cpu_.r[CpuState::FP] = cpu_.r[CpuState::SP];
    }
    callProgram(entry, a0, a1);
    cpu_.r = saved;
}

/// Another program instead of this one, which is over then.
void Bios::loadAndExecute(p_word name, p_word stack, p_word offset) {
    const std::string wanted = text(name);
    if (!loadProgram(name, kHeaderBuffer, true)) {
        Logger::log("[bios] LoadExec: %s cannot be loaded", wanted.c_str());
        environment_.exitProgram(-1);
    }
    memory_.writeWord(kHeaderBuffer + 0x20, stack);
    memory_.writeWord(kHeaderBuffer + 0x24, offset);
    cpu_.status |= CpuState::InterruptsEnabled | CpuState::HardwareInterrupt;
    execute(kHeaderBuffer, 1, 0);
    // The kernel would start the first program again, which does not work.
    environment_.exitProgram(static_cast<int>(cpu_.r[CpuState::V0]));
}
