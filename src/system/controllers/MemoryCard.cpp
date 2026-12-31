/**
 * @file MemoryCard.cpp
 * @brief The memory card and its image files.
 */

#include "system/controllers/MemoryCard.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numeric>

namespace {

constexpr p_byte kAddress = 0x81;
constexpr p_byte kFresh   = 0x08; ///< in the flag byte

enum Command : p_byte { Read = 'R', Write = 'W', GetSize = 'S' };

// The ends of a command
constexpr p_byte kGood        = 'G';
constexpr p_byte kBadChecksum = 'N';
constexpr p_byte kBadSector   = 0xFF;

/// Bytes before the data: address, command, two for the card's kind, and the sector.
constexpr std::size_t kWriteData = 6;
/// And in reading four more, which confirm it.
constexpr std::size_t kReadData = 10;

/// From the end of a byte until the card asks for the next: a console sees it some 1500
/// cycles after the byte began, which takes 1088.
constexpr Scheduler::Cycles kDelay = 400;
/// A Sony card looks for the sector first.
constexpr Scheduler::Cycles kSeekDelay = 31'000;

p_byte checksumOf(std::span<const p_byte> bytes) {
    return std::accumulate(bytes.begin(), bytes.end(), p_byte{0}, std::bit_xor<p_byte>{});
}

} // namespace

// ── Contents ─────────────────────────────────────────────────────────────────

void MemoryCard::seal(Sector &sector) {
    sector.back() = checksumOf(std::span(sector).first(kSectorSize - 1));
}

bool MemoryCard::sealed(const Sector &sector) {
    return checksumOf(sector) == 0;
}

MemoryCard::Image MemoryCard::formatted() {
    Image      image(kSize, 0);
    const auto put = [&image](unsigned number, Sector sector) {
        seal(sector);
        std::ranges::copy(sector, image.begin() + static_cast<std::ptrdiff_t>(number * kSectorSize));
    };
    const Sector header{'M', 'C'};
    put(0, header);
    for (unsigned i = 1; i < 16; ++i) // the directory: free blocks, with none after them
        put(i, {0xA0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF});
    for (unsigned i = 16; i < 36; ++i) // broken sectors: none
        put(i, {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0xFF, 0xFF});
    std::fill(image.begin() + 36 * kSectorSize, image.begin() + 63 * kSectorSize, p_byte{0xFF});
    put(63, header); // for writing tests
    return image;
}

std::optional<MemoryCard::Image> MemoryCard::load(const std::string &path) {
    std::error_code error;
    if (std::filesystem::file_size(path, error) != kSize || error)
        return std::nullopt;
    Image         image(kSize);
    std::ifstream in(path, std::ios::binary);
    if (!in.read(reinterpret_cast<char *>(image.data()), static_cast<std::streamsize>(image.size())))
        return std::nullopt;
    return image;
}

bool MemoryCard::save(const std::string &path, const Image &image) {
    std::error_code error;
    // What a link points to, not the link.
    std::filesystem::path to = std::filesystem::weakly_canonical(path, error);
    if (error)
        to = path;
    std::filesystem::path unfinished = to;
    unfinished += ".new";
    {
        std::ofstream out(unfinished, std::ios::binary);
        out.write(reinterpret_cast<const char *>(image.data()), static_cast<std::streamsize>(image.size()));
        out.close();
        if (!out) {
            std::filesystem::remove(unfinished, error);
            return false;
        }
    }
    std::filesystem::rename(unfinished, to, error);
    if (!error)
        return true;
    std::filesystem::remove(unfinished, error);
    return false;
}

void MemoryCard::insert(Image image) {
    image.resize(kSize);
    image_ = std::move(image);
    reset();
}

void MemoryCard::remove() {
    image_.clear();
    reset();
}

void MemoryCard::reset() {
    fresh_  = true;
    active_ = false;
}

MemoryCard::Sector MemoryCard::readSector(unsigned number) const {
    Sector sector;
    std::copy_n(image_.begin() + static_cast<std::ptrdiff_t>(number * kSectorSize), kSectorSize, sector.begin());
    return sector;
}

void MemoryCard::writeSector(unsigned number, const Sector &data) {
    fresh_ = false;
    if (readSector(number) == data)
        return;
    std::ranges::copy(data, image_.begin() + static_cast<std::ptrdiff_t>(number * kSectorSize));
    changes_.fetch_add(1, std::memory_order_acq_rel);
}

// ── On the wire ──────────────────────────────────────────────────────────────

void MemoryCard::select(bool selected) {
    active_   = selected && inserted();
    position_ = 0;
}

/// What comes back with a byte was decided before it: it answers the ones until then.
SerialDevice::Reply MemoryCard::exchange(p_byte sent) {
    if (!active_)
        return {};
    const std::size_t at = position_++;
    Reply             reply{last_, true, kDelay};
    switch (at) {
        case 0:
            reply.data = 0xFF;
            active_    = sent == kAddress;
            break;
        case 1:
            command_   = sent;
            reply.data = fresh_ ? kFresh : 0;
            active_    = command_ == Read || command_ == Write || command_ == GetSize;
            break;
        case 2: reply.data = 0x5A; break;
        case 3: reply.data = 0x5D; break;
        default:
            if (command_ == GetSize) { // 400h sectors of 80h bytes
                static constexpr std::array<p_byte, 6> kAnswer = {0x5C, 0x5D, 0x04, 0x00, 0x00, 0x80};
                reply.data                                     = kAnswer[at - 4];
                active_                                        = at - 4 + 1 < kAnswer.size();
            } else if (at == 4) {
                sector_    = static_cast<p_half>(sent << 8);
                reply.data = 0;
            } else if (at == 5) {
                sector_ |= sent;
                checksum_ = static_cast<p_byte>(sector_ >> 8 ^ sector_);
            } else {
                reply = command_ == Read ? answerRead(sent) : answerWrite(sent);
            }
            break;
    }
    last_             = sent;
    reply.acknowledge = active_;
    return reply;
}

SerialDevice::Reply MemoryCard::answerRead(p_byte) {
    const std::size_t at     = position_ - 1;
    const bool        exists = sector_ < kSectors;
    Reply             reply{0, true, kDelay};
    if (at == 6) {
        reply.data  = 0x5C;
        reply.delay = kSeekDelay;
    } else if (at == 7) {
        reply.data = 0x5D;
        if (exists)
            data_ = readSector(sector_);
    } else if (at == 8) {
        reply.data = exists ? static_cast<p_byte>(sector_ >> 8) : 0xFF;
    } else if (at == 9) {
        reply.data = exists ? static_cast<p_byte>(sector_) : 0xFF;
        active_    = exists;
    } else if (at < kReadData + kSectorSize) {
        reply.data = data_[at - kReadData];
        checksum_ ^= reply.data;
    } else if (at == kReadData + kSectorSize) {
        reply.data = checksum_;
    } else {
        reply.data = kGood;
        active_    = false;
    }
    return reply;
}

SerialDevice::Reply MemoryCard::answerWrite(p_byte sent) {
    const std::size_t at = position_ - 1;
    Reply             reply{last_, true, kDelay};
    if (at < kWriteData + kSectorSize) {
        data_[at - kWriteData] = sent;
        checksum_ ^= sent;
    } else if (at == kWriteData + kSectorSize) {
        claimed_ = sent;
    } else if (at == kWriteData + kSectorSize + 1) {
        reply.data = 0x5C;
    } else if (at == kWriteData + kSectorSize + 2) {
        reply.data = 0x5D;
        if (claimed_ == checksum_ && sector_ < kSectors)
            writeSector(sector_, data_);
    } else {
        reply.data = claimed_ != checksum_ ? kBadChecksum : sector_ >= kSectors ? kBadSector : kGood;
        active_    = false;
    }
    return reply;
}
