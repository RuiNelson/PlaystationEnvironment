#pragma once

#include "data_types.hpp"
#include "system/controllers/SerialPort.hpp"

#include <array>
#include <atomic>
#include <optional>
#include <span>
#include <string>
#include <vector>

/**
 * @brief A memory card, as the console sees it on the wire, and its contents.
 *
 * Answers the commands that read and write a sector and the one that asks for its
 * size, as Sony's cards do. Needs the scheduler's lock, except for the functions
 * about files.
 */
class MemoryCard final : public SerialDevice {
    public:
    static constexpr std::size_t kSectorSize = 0x80;
    static constexpr unsigned    kSectors    = 0x400;
    static constexpr std::size_t kSize       = kSectorSize * kSectors;

    using Image  = std::vector<p_byte>; ///< kSize bytes, without a header
    using Sector = std::array<p_byte, kSectorSize>;

    /// An empty card, ready to use.
    static Image formatted();
    /// Puts the checksum in the last byte of a sector of the directory.
    static void seal(Sector &sector);
    static bool sealed(const Sector &sector);

    /// A raw image: 128 KiB and nothing else. Nothing if it is not one.
    static std::optional<Image> load(const std::string &path);
    /// Writes the whole image, and replaces an older file only once that is done.
    static bool save(const std::string &path, const Image &image);

    void insert(Image image);
    void remove();
    bool inserted() const {
        return !image_.empty();
    }
    const Image &image() const {
        return image_;
    }
    /// Goes up when the contents change. Any thread.
    std::uint64_t changes() const {
        return changes_.load(std::memory_order_acquire);
    }

    /// Power-on. The contents stay.
    void reset();

    /// Nothing has been written since it was put in, or since power-on: how software
    /// notices another card.
    bool fresh() const {
        return fresh_;
    }
    /// For the kernel's functions, which do not go through the serial port. With a
    /// card inserted, and @p number below kSectors.
    Sector readSector(unsigned number) const;
    void   writeSector(unsigned number, const Sector &data);

    void  select(bool selected) override;
    Reply exchange(p_byte sent) override;

    private:
    Reply answerRead(p_byte sent);
    Reply answerWrite(p_byte sent);

    Image                      image_; ///< empty without a card
    std::atomic<std::uint64_t> changes_{0};
    bool                       fresh_ = true;

    // The exchange under way
    bool        active_   = false; ///< it is for the card, and not over
    std::size_t position_ = 0;     ///< bytes so far
    p_byte      command_  = 0;
    p_byte      last_     = 0; ///< sent before
    p_half      sector_   = 0;
    p_byte      checksum_ = 0;
    p_byte      claimed_  = 0; ///< the checksum that came with the data
    Sector      data_{};
};
