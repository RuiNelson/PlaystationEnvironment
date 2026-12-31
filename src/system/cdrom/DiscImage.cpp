/**
 * @file DiscImage.cpp
 * @brief Disc images: CUE sheets, sectors and the ISO 9660 file system.
 */

#include "system/cdrom/DiscImage.hpp"

#include "util/Logger.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <sstream>

namespace {

constexpr std::array<p_byte, 12> kSync = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
constexpr int                    kVolumeDescriptor = 16;

p_word little32(const p_byte *at) {
    return at[0] | at[1] << 8 | at[2] << 16 | p_word{at[3]} << 24;
}

char upper(char c) {
    return static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
}

std::string upper(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), [](char c) { return upper(c); });
    return result;
}

/// "MM:SS:FF" in a CUE sheet as a number of sectors; -1 when it is not one.
int parseTime(const std::string &text) {
    int minute = 0, second = 0, sector = 0;
    if (std::sscanf(text.c_str(), "%d:%d:%d", &minute, &second, &sector) != 3)
        return -1;
    return (minute * 60 + second) * DiscImage::kPerSecond + sector;
}

} // namespace

// ── Opening ──────────────────────────────────────────────────────────────────

std::shared_ptr<DiscImage> DiscImage::open(const std::string &path) {
    auto disc = std::make_shared<DiscImage>();
    if (!(upper(std::filesystem::path(path).extension().string()) == ".CUE" ? disc->openCue(path) : disc->openSingle(path)))
        return nullptr;
    disc->readRegion();
    return disc;
}

int DiscImage::addSource(const std::string &path, bool wave) {
    Source source;
    source.stream.open(path, std::ios::binary);
    source.stream.seekg(0, std::ios::end);
    source.size = source.stream.tellg();
    if (!source.stream) {
        Logger::log("[disc] cannot read %s", path.c_str());
        return -1;
    }
    if (wave) {
        std::array<p_byte, 12> riff{};
        source.stream.seekg(0);
        source.stream.read(reinterpret_cast<char *>(riff.data()), riff.size());
        std::streamoff at = 12;
        for (bool found = false; !found; ) {
            std::array<p_byte, 24> chunk{};
            source.stream.seekg(at);
            source.stream.read(reinterpret_cast<char *>(chunk.data()), 8);
            if (!source.stream || std::memcmp(riff.data(), "RIFF", 4) != 0) {
                Logger::log("[disc] %s is not a WAV file", path.c_str());
                return -1;
            }
            const std::streamoff size = little32(&chunk[4]);
            if (std::memcmp(chunk.data(), "fmt ", 4) == 0) {
                source.stream.read(reinterpret_cast<char *>(&chunk[8]), 16);
                if (chunk[8] != 1 || chunk[10] != 2 || little32(&chunk[12]) != 44100 || chunk[22] != 16) {
                    Logger::log("[disc] %s must be 16-bit stereo at 44100 Hz", path.c_str());
                    return -1;
                }
            }
            found = std::memcmp(chunk.data(), "data", 4) == 0;
            at += 8;
            if (found) {
                source.first = at;
                source.size  = std::min(source.size - at, size);
            }
            at += size + (size & 1);
        }
    }
    source.stream.clear();
    sources_.push_back(std::move(source));
    return static_cast<int>(sources_.size()) - 1;
}

void DiscImage::add(const Extent &extent) {
    if (extent.count > 0)
        extents_.push_back(extent);
}

/// One data track: whole sectors if the file starts with the sync bytes, or else
/// only their data.
bool DiscImage::openSingle(const std::string &path) {
    if (addSource(path, false) < 0)
        return false;
    std::array<p_byte, 12> start{};
    sources_[0].stream.seekg(0);
    sources_[0].stream.read(reinterpret_cast<char *>(start.data()), start.size());
    sources_[0].stream.clear();
    const unsigned size  = start == kSync ? kSectorSize : kDataSize;
    const int      count = static_cast<int>(sources_[0].size / size);
    if (count <= kVolumeDescriptor) {
        Logger::log("[disc] %s is no disc image", path.c_str());
        return false;
    }
    add({0, count, 0, 0, size, false});
    tracks_.push_back({1, false, 0, 0, count});
    return true;
}

bool DiscImage::openCue(const std::string &path) {
    struct Entry {
        unsigned number;
        int      source;
        bool     audio;
        unsigned size;
        int      gap    = 0;  ///< PREGAP: not in the file
        int      index0 = -1; ///< in the file
        int      index1 = -1;
    };
    std::ifstream in(path);
    if (!in) {
        Logger::log("[disc] cannot read %s", path.c_str());
        return false;
    }
    std::vector<Entry> entries;
    int                source = -1;
    int                line   = 0;
    const auto         bad    = [&](const char *what) {
        Logger::log("[disc] %s:%d: %s", path.c_str(), line, what);
        return false;
    };
    for (std::string text; std::getline(in, text);) {
        ++line;
        std::istringstream fields(text);
        std::string        word;
        if (!(fields >> word))
            continue;
        word = upper(word);
        if (word == "FILE") {
            const auto first = text.find('"'), last = text.rfind('"');
            std::string name;
            if (first != std::string::npos && last > first) {
                name = text.substr(first + 1, last - first - 1);
                fields.str(text.substr(last + 1));
                fields.clear();
            } else {
                fields >> name;
            }
            std::string type;
            fields >> type;
            type = upper(type);
            if (type != "BINARY" && type != "WAVE")
                return bad("only BINARY and WAVE files are supported");
            const auto beside = std::filesystem::path(path).parent_path() / name;
            source            = addSource(beside.string(), type == "WAVE");
            if (source < 0)
                return false;
        } else if (word == "TRACK") {
            unsigned    number = 0;
            std::string type;
            if (source < 0 || !(fields >> number >> type))
                return bad("a track without a file, number or type");
            type                = upper(type);
            const bool     audio = type == "AUDIO";
            const auto     slash = type.find('/');
            const unsigned size  = audio ? kSectorSize : slash == std::string::npos ? 0 : static_cast<unsigned>(std::strtoul(&type[slash + 1], nullptr, 10));
            if (size != kSectorSize && size != kDataSize && size != 2336)
                return bad("unknown kind of track");
            entries.push_back({number, source, audio, size});
        } else if (word == "INDEX" || word == "PREGAP") {
            unsigned    number = 0;
            std::string time;
            if (word == "INDEX")
                fields >> number;
            fields >> time;
            const int at = parseTime(time);
            if (entries.empty() || at < 0)
                return bad("not a time in a track");
            if (word == "PREGAP")
                entries.back().gap = at;
            else if (number == 0)
                entries.back().index0 = at;
            else if (number == 1)
                entries.back().index1 = at;
        }
    }
    int            sector = 0;
    std::streamoff offset = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const Entry &entry = entries[i];
        if (entry.index1 < 0)
            return bad("a track without INDEX 01");
        const bool sameAsLast = i != 0 && entries[i - 1].source == entry.source;
        const bool sameAsNext = i + 1 < entries.size() && entries[i + 1].source == entry.source;
        const auto firstOf    = [](const Entry &of) { return of.index0 >= 0 ? of.index0 : of.index1; };
        if (!sameAsLast)
            offset = std::streamoff{firstOf(entry)} * entry.size;
        const std::streamoff left  = sources_[static_cast<std::size_t>(entry.source)].size - offset;
        const int            count = sameAsNext ? firstOf(entries[i + 1]) - firstOf(entry) : static_cast<int>(left / entry.size);
        // The first track's gap is the two seconds before sector 0.
        const int gap = i == 0 ? 0 : entry.gap;
        if (count <= 0 || left < std::streamoff{count} * entry.size)
            return bad("the file is too short for its tracks");
        Track track{entry.number, entry.audio, sector, 0, 0};
        add({sector, gap, -1, 0, kSectorSize, entry.audio});
        sector += gap;
        add({sector, count, entry.source, offset, entry.size, entry.audio});
        track.start = sector + entry.index1 - firstOf(entry);
        sector += count;
        track.end = sector;
        offset += std::streamoff{count} * entry.size;
        tracks_.push_back(track);
    }
    if (tracks_.empty())
        return bad("no tracks");
    return true;
}

void DiscImage::readRegion() {
    std::array<p_byte, kDataSize> data{};
    if (tracks_.front().audio || !readData(4, data))
        return;
    // Words are cut up with spaces, differently in each region.
    std::string text;
    for (std::size_t i = 0; i < 0x50; ++i)
        if (data[i] > ' ' && data[i] < 0x7F)
            text += upper(static_cast<char>(data[i]));
    if (!text.starts_with("LICENSEDBY"))
        return;
    region_ = text.contains("AMERICA") ? 'A' : text.contains("EUROPE") ? 'E' : text.contains("INC.") ? 'I' : char{0};
}

// ── Sectors ──────────────────────────────────────────────────────────────────

DiscTime DiscImage::timeOf(int sector) {
    const auto at = static_cast<unsigned>(std::max(sector + kFirst, 0));
    return {toBCD(at / (60 * kPerSecond)), toBCD(at / kPerSecond % 60), toBCD(at % kPerSecond)};
}

int DiscImage::sectorOf(DiscTime time) {
    const unsigned seconds = fromBCD(time.minute) * 60 + fromBCD(time.second);
    return static_cast<int>(seconds * kPerSecond + fromBCD(time.sector)) - kFirst;
}

DiscImage::Position DiscImage::position(int sector) const {
    Position result;
    result.onDisc   = timeOf(sector);
    const auto time = [](int length) { return timeOf(length - kFirst); };
    const auto track = std::ranges::find_if(tracks_, [sector](const Track &each) { return sector < each.end; });
    if (track == tracks_.end()) {
        result.audio   = tracks_.back().audio;
        result.inTrack = time(sector - leadOut());
        return result;
    }
    result.track   = track->number;
    result.audio   = track->audio;
    result.index   = sector < track->start ? 0 : 1;
    result.inTrack = time(sector < track->start ? track->start - sector : sector - track->start);
    return result;
}

bool DiscImage::read(int sector, Sector &to) const {
    to.fill(0);
    const auto extent = std::ranges::find_if(
        extents_, [sector](const Extent &each) { return sector >= each.start && sector < each.start + each.count; });
    if (extent == extents_.end())
        return false;
    const std::size_t skipped = extent->size == kSectorSize ? 0 : extent->size == kDataSize ? 24 : 16;
    if (extent->source >= 0) {
        const std::lock_guard guard(mutex_);
        Source               &source = sources_[static_cast<std::size_t>(extent->source)];
        source.stream.clear();
        source.stream.seekg(source.first + extent->offset + std::streamoff{sector - extent->start} * extent->size);
        source.stream.read(reinterpret_cast<char *>(&to[skipped]), extent->size);
        if (!source.stream)
            Logger::log("[disc] sector %d cannot be read", sector);
    }
    if (!extent->audio && (skipped != 0 || extent->source < 0)) { // what the file left out
        const DiscTime time = timeOf(sector);
        std::ranges::copy(kSync, to.begin());
        to[12] = time.minute;
        to[13] = time.second;
        to[14] = time.sector;
        to[15] = 2;
        if (skipped == 24)
            to[18] = to[22] = 0x08;
    }
    return true;
}

bool DiscImage::readData(int sector, std::span<p_byte, kDataSize> to) const {
    Sector     whole;
    const bool good = read(sector, whole);
    std::copy_n(whole.begin() + (whole[15] == 1 ? 16 : 24), kDataSize, to.begin());
    return good;
}

// ── File system ──────────────────────────────────────────────────────────────

std::vector<DiscImage::File> DiscImage::listAt(int sector, p_word size) const {
    std::vector<File>             files;
    std::array<p_byte, kDataSize> data;
    for (p_word done = 0; done < size && readData(sector, data); done += kDataSize, ++sector) {
        // Records do not cross sectors; a length of 0 ends the ones in this.
        for (std::size_t at = 0; at + 33 < kDataSize && data[at] != 0; at += data[at]) {
            const std::size_t length = data[at + 32];
            if (at + 33 + length > kDataSize)
                break;
            std::string name(reinterpret_cast<const char *>(&data[at + 33]), length);
            if (length == 1 && static_cast<p_byte>(name[0]) <= 1)
                continue; // this directory and the one above
            files.push_back({name.substr(0, name.find(';')), static_cast<int>(little32(&data[at + 2])),
                             little32(&data[at + 10]), (data[at + 25] & 2) != 0});
        }
    }
    return files;
}

std::vector<DiscImage::File> DiscImage::list(std::string_view path) const {
    const auto directory = find(path);
    return directory && directory->directory ? listAt(directory->sector, directory->size) : std::vector<File>{};
}

bool DiscImage::matches(std::string_view wanted, std::string_view name) {
    std::size_t i = 0;
    for (; i < wanted.size(); ++i) {
        if (wanted[i] == '*')
            return true;
        if (i >= name.size() || (wanted[i] != '?' && upper(wanted[i]) != upper(name[i])))
            return false;
    }
    return i == name.size();
}

std::optional<DiscImage::File> DiscImage::find(std::string_view path) const {
    std::array<p_byte, kDataSize> data;
    if (tracks_.front().audio || !readData(kVolumeDescriptor, data) || std::memcmp(&data[1], "CD001", 5) != 0)
        return std::nullopt;
    File found{"", static_cast<int>(little32(&data[0x9C + 2])), little32(&data[0x9C + 10]), true};
    while (!path.empty()) {
        const auto             slash = path.find_first_of("\\/");
        const std::string_view part  = path.substr(0, slash);
        path.remove_prefix(slash == std::string_view::npos ? path.size() : slash + 1);
        if (part.empty())
            continue;
        if (!found.directory)
            return std::nullopt;
        const auto entries = listAt(found.sector, found.size);
        const auto entry   = std::ranges::find_if(
            entries, [name = part.substr(0, part.find(';'))](const File &each) { return matches(name, each.name); });
        if (entry == entries.end())
            return std::nullopt;
        found = *entry;
    }
    return found;
}

std::optional<std::vector<p_byte>> DiscImage::readFile(std::string_view path) const {
    const auto file = find(path);
    if (!file || file->directory)
        return std::nullopt;
    std::vector<p_byte>           contents;
    std::array<p_byte, kDataSize> data;
    for (int sector = file->sector; contents.size() < file->size; ++sector) {
        if (!readData(sector, data))
            return std::nullopt;
        contents.insert(contents.end(), data.begin(),
                        data.begin() + static_cast<std::ptrdiff_t>(std::min(data.size(), file->size - contents.size())));
    }
    return contents;
}
