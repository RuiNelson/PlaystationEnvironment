#pragma once

#include "data_types.hpp"

#include <array>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// A place on a disc as minute, second and sector (75 a second), in BCD.
struct DiscTime {
    p_byte minute = 0, second = 0, sector = 0;

    bool operator==(const DiscTime &) const = default;
};

constexpr p_byte toBCD(unsigned value) {
    return static_cast<p_byte>(value / 10 % 10 << 4 | value % 10);
}
constexpr bool isBCD(p_byte value) {
    return (value & 0xF) < 10 && value < 0xA0;
}
constexpr unsigned fromBCD(p_byte value) {
    return (value >> 4) * 10u + (value & 0xF);
}

/**
 * @brief A disc as image files on the host: a CUE sheet with its BINs, or one BIN
 *        or ISO file.
 *
 * Sectors are numbered from the start of the first track, which is at 00:02:00.
 * Any thread may read.
 */
class DiscImage {
    public:
    static constexpr std::size_t kSectorSize = 2352; ///< whole, with sync bytes and header
    static constexpr std::size_t kDataSize   = 2048; ///< what a sector holds of an ordinary file
    static constexpr int         kPerSecond  = 75;
    static constexpr int         kFirst      = 2 * kPerSecond; ///< from 00:00:00 to sector 0

    using Sector = std::array<p_byte, kSectorSize>;

    struct Track {
        unsigned number = 1;
        bool     audio  = false;
        int      pregap = 0; ///< where its index 0 starts, or the same as start
        int      start  = 0; ///< index 1
        int      end    = 0; ///< the sector after its last
    };

    /// What subchannel Q says about a sector.
    struct Position {
        unsigned track = 0; ///< 0 for the lead-out
        unsigned index = 1;
        bool     audio = false;
        DiscTime inTrack; ///< counts down in index 0
        DiscTime onDisc;
    };

    struct File {
        std::string name; ///< without the version, ";1"
        int         sector    = 0;
        p_word      size      = 0;
        bool        directory = false;
    };

    /// Logs why and gives null when it cannot be used.
    static std::shared_ptr<DiscImage> open(const std::string &path);

    const std::vector<Track> &tracks() const {
        return tracks_;
    }
    /// The sector after the last track.
    int leadOut() const {
        return tracks_.back().end;
    }
    Position position(int sector) const;

    static DiscTime timeOf(int sector);
    /// The inverse; @p time must be BCD.
    static int sectorOf(DiscTime time);

    /// A whole sector. False, and all zero, outside the disc.
    bool read(int sector, Sector &to) const;
    /// The data of an ordinary sector.
    bool readData(int sector, std::span<p_byte, kDataSize> to) const;

    /// The last letter of the licence, SCEx: 'A' for America, 'E' for Europe, 'I'
    /// for Japan; 0 without one.
    char region() const {
        return region_;
    }

    // ── File system ──────────────────────────────────────────────────────────

    /// A file or directory by its path, such as "DATA\\LEVEL.BIN": either slash,
    /// any case, with or without a version. A '?' stands for any character.
    std::optional<File> find(std::string_view path) const;
    /// What a directory holds, in the disc's order. "" is the root.
    std::vector<File> list(std::string_view path) const;
    /// The contents of an ordinary file.
    std::optional<std::vector<p_byte>> readFile(std::string_view path) const;

    /// Whether a file name matches one looked for, with '?' and an ending '*'.
    static bool matches(std::string_view wanted, std::string_view name);

    private:
    /// Sectors that lie in a row in one file.
    struct Extent {
        int            start  = 0;
        int            count  = 0;
        int            source = -1; ///< index into files_; -1 for silence that no file holds
        std::streamoff offset = 0;
        unsigned       size   = kSectorSize; ///< bytes of each in the file
        bool           audio  = false;
    };
    struct Source {
        std::ifstream  stream;
        std::streamoff first = 0; ///< past the header of a WAV
        std::streamoff size  = 0;
    };

    bool openCue(const std::string &path);
    bool openSingle(const std::string &path);
    int  addSource(const std::string &path, bool wave);
    void add(const Extent &extent);
    void readRegion();

    std::vector<File> listAt(int sector, p_word size) const;

    mutable std::mutex          mutex_;
    mutable std::vector<Source> sources_;
    std::vector<Extent>         extents_;
    std::vector<Track>          tracks_;
    char                        region_ = 0;
};
