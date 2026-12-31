// Puts the game's disc together: files, films with their sound, and an audio track.
//
//   pelican_make_disc ASSETS OUTPUT_FOLDER [--music FILE.wav] [--program FILE.bin]
//
// Sounds are made here, and so is a waltz, from src/score.hpp. The music, 44100 samples a second in
// stereo and 16 bits, becomes the disc's audio track; without it the waltz does. The program is the
// game as machine code for the console, for address 80010000h; the disc then starts by itself.

#include "../src/score.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Byte   = std::uint8_t;
using Bytes  = std::vector<Byte>;
using Sector = std::array<Byte, 2352>;
using Sound  = std::vector<std::array<float, 2>>; ///< -1 to 1

constexpr double kTurn = 2 * std::numbers::pi;

// ── Sectors ─────────────────────────────────────────────────────────────────

Byte decimal(int value) { return static_cast<Byte>(value / 10 * 16 + value % 10); }

void checksum(Sector &sector, std::size_t from, std::size_t to) {
    std::uint32_t sum = 0;
    for (std::size_t i = from; i < to; ++i) {
        sum ^= sector[i];
        for (int bit = 0; bit < 8; ++bit)
            sum = sum >> 1 ^ ((sum & 1) != 0 ? 0xD8018001u : 0u);
    }
    for (std::size_t i = 0; i < 4; ++i)
        sector[to + i] = static_cast<Byte>(sum >> (8 * i));
}

/// The codes by which a drive repairs what it cannot read: ECMA-130's, over bytes as a field of 256
/// numbers. Each of `lines` ways through the data gets two bytes, one `lines` after the other.
void repairCodes(Sector &sector, std::size_t lines, std::size_t length, std::size_t apart, std::size_t step, std::size_t to) {
    static const auto kPowers = [] { // of 2
        std::array<Byte, 510> powers{};
        for (unsigned i = 0, value = 1; i < 510; ++i, value = value << 1 ^ (value >= 128 ? 0x11Du : 0u))
            powers[i] = static_cast<Byte>(value);
        return powers;
    }();
    static const auto kLogarithms = [] {
        std::array<std::size_t, 256> logarithms{};
        for (std::size_t i = 0; i < 255; ++i)
            logarithms[kPowers[i]] = i;
        return logarithms;
    }();
    const auto times = [](Byte value, std::size_t power) { return value == 0 ? Byte{0} : kPowers[kLogarithms[value] + power]; };
    for (std::size_t line = 0; line < lines; ++line) {
        // With the two bytes p and q at its end, the line's sum is 0, and so is the sum with the
        // last byte taken once, the one before it twice, the next four times and so on.
        Byte sum = 0, weighted = 0;
        for (std::size_t i = 0; i < length; ++i) {
            const Byte value = sector[12 + (line / 2 * apart + line % 2 + i * step) % (lines * length)];
            sum ^= value;
            weighted ^= times(value, length + 1 - i);
        }
        const Byte p              = times(sum ^ weighted, 255 - kLogarithms[3]);
        sector[to + line]         = p;
        sector[to + line + lines] = sum ^ p;
    }
}
void addRepairCodes(Sector &sector) {
    // The sector's place on the disc does not count in mode 2.
    std::array<Byte, 4> place;
    std::copy_n(sector.begin() + 12, 4, place.begin());
    std::fill_n(sector.begin() + 12, 4, Byte{0});
    repairCodes(sector, 86, 24, 2, 86, 2076);
    repairCodes(sector, 52, 43, 86, 88, 2248);
    std::ranges::copy(place, sector.begin() + 12);
}

/// Mode 2; its place on the disc is filled in later.
Sector makeSector(std::array<Byte, 4> kind) {
    Sector sector{};
    std::fill(sector.begin() + 1, sector.begin() + 11, Byte{0xFF});
    sector[15] = 2;
    std::ranges::copy(kind, sector.begin() + 16);
    std::ranges::copy(kind, sector.begin() + 20);
    return sector;
}
Sector dataSector(const Byte *data, std::size_t size, std::array<Byte, 4> kind = {0, 0, 0x08, 0}) {
    Sector sector = makeSector(kind);
    std::copy_n(data, std::min<std::size_t>(size, 2048), sector.begin() + 24);
    checksum(sector, 16, 2072);
    addRepairCodes(sector);
    return sector;
}
/// Nothing anybody listens to: the drive does not even mention it.
Sector gap() { return makeSector({1, 31, 0x64, 0}); }

void put(Bytes &to, std::size_t at, std::uint32_t value, std::size_t count = 4) {
    for (std::size_t i = 0; i < count; ++i)
        to[at + i] = static_cast<Byte>(value >> (8 * i));
}
std::uint32_t get(const Bytes &from, std::size_t at, std::size_t count = 4) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < count; ++i)
        value |= std::uint32_t{from[at + i]} << (8 * i);
    return value;
}

// ── ADPCM, the SPU's and the disc's ─────────────────────────────────────────

struct Packed {
    int                 filter = 0, shift = 0;
    std::array<int, 28> values{}; ///< -8 to 7
};
struct Memory {
    int last = 0, before = 0;
};

/// Tries everything and keeps what comes closest.
Packed pack(const std::array<int, 28> &samples, Memory &memory, int filters) {
    static constexpr int kFirst[5] = {0, 60, 115, 98, 122}, kSecond[5] = {0, 0, -52, -55, -60};
    Packed               best;
    Memory               bestMemory = memory;
    double               bestError  = 1e300;
    for (int filter = 0; filter < filters; ++filter)
        for (int shift = 0; shift <= 12; ++shift) {
            Packed one{filter, shift, {}};
            Memory now   = memory;
            double error = 0;
            for (std::size_t i = 0; i < 28 && error < bestError; ++i) {
                const int guess = (now.last * kFirst[filter] + now.before * kSecond[filter] + 32) >> 6;
                const int step  = 4096 >> shift;
                const int value = std::clamp(static_cast<int>(std::lround(static_cast<double>(samples[i] - guess) / step)), -8, 7);
                const int out   = std::clamp(value * step + guess, -32768, 32767);
                one.values[i]   = value;
                error += static_cast<double>(out - samples[i]) * (out - samples[i]);
                now = {out, now.last};
            }
            if (error < bestError) {
                best       = one;
                bestMemory = now;
                bestError  = error;
            }
        }
    memory = bestMemory;
    return best;
}

/// For sound RAM. With @p loop it goes on for ever, else it ends.
Bytes packSample(std::vector<float> samples, bool loop) {
    samples.resize((samples.size() + 27) / 28 * 28);
    Bytes        out;
    Memory       memory;
    const size_t blocks = samples.size() / 28;
    // A loop is gone through twice, so that its beginning follows its end.
    for (std::size_t round = 0; round < (loop ? 2u : 1u); ++round) {
        out.clear();
        for (std::size_t block = 0; block < blocks; ++block) {
            std::array<int, 28> now{};
            for (std::size_t i = 0; i < 28; ++i)
                now[i] = static_cast<int>(std::lround(std::clamp(samples[block * 28 + i], -1.0f, 1.0f) * 32000));
            const Packed packed = pack(now, memory, 5);
            const bool   last   = block + 1 == blocks;
            out.push_back(static_cast<Byte>(packed.filter << 4 | packed.shift));
            out.push_back(static_cast<Byte>(loop ? (block == 0 ? 4 : 0) | (last ? 3 : 2) : last ? 1 : 0));
            for (std::size_t i = 0; i < 28; i += 2)
                out.push_back(static_cast<Byte>((packed.values[i] & 15) | (packed.values[i + 1] & 15) << 4));
        }
    }
    return out;
}

/// For the disc: stereo, 37800 a second. A sector holds 2016 of each side.
std::vector<Sector> packXA(const Sound &sound) {
    std::vector<Sector>   sectors;
    std::array<Memory, 2> memory;
    for (std::size_t start = 0; start < sound.size(); start += 2016) {
        const bool last   = start + 2016 >= sound.size();
        Sector     sector = makeSector({1, 0, static_cast<Byte>(last ? 0xE4 : 0x64), 0x01});
        for (std::size_t portion = 0; portion < 18; ++portion) {
            Byte *const at = &sector[24 + 128 * portion];
            for (std::size_t unit = 0; unit < 8; ++unit) {
                std::array<int, 28> samples{};
                for (std::size_t i = 0; i < 28; ++i) {
                    const std::size_t which = start + portion * 112 + unit / 2 * 28 + i;
                    if (which < sound.size())
                        samples[i] = static_cast<int>(std::lround(std::clamp(sound[which][unit % 2], -1.0f, 1.0f) * 32000));
                }
                const Packed packed = pack(samples, memory[unit % 2], 4);
                at[(unit & 4) * 2 + (unit & 3)] = at[(unit & 4) * 2 + (unit & 3) + 4] = static_cast<Byte>(packed.filter << 4 | packed.shift);
                for (std::size_t i = 0; i < 28; ++i)
                    at[16 + 4 * i + unit / 2] |= static_cast<Byte>((packed.values[i] & 15) << (unit % 2 * 4));
            }
        }
        sectors.push_back(sector);
    }
    return sectors;
}

// ── Instruments ─────────────────────────────────────────────────────────────

double frequency(int note) { return 440 * std::pow(2, (note - 69) / 12.0); }

/// An accordion's reed: many overtones, the odd ones stronger.
double reed(double phase, int overtones) {
    double sum = 0;
    for (int k = 1; k <= overtones; ++k)
        sum += std::sin(kTurn * phase * k + k * k * 0.4) * (k % 2 != 0 ? 1.0 : 0.55) / std::pow(k, 1.15);
    return sum * 0.45;
}
double bellAt(double time) {
    double sum = 0;
    for (const auto &[ratio, level, fade] : {std::array{1.0, 0.6, 5.0}, {2.76, 0.35, 8.0}, {5.40, 0.2, 13.0}, {8.93, 0.1, 22.0}})
        sum += std::sin(kTurn * 2093 * ratio / 1.5 * time) * level * std::exp(-fade * time);
    return sum * 0.75;
}
/// "Krrr-oak": pulses of a throat, through a big bill.
std::vector<float> croak(int rate) {
    std::vector<float> out(static_cast<std::size_t>(rate * 0.42));
    double             phase = 0;
    std::array<double, 4> filter{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double time = static_cast<double>(i) / rate, part = time / 0.42;
        phase += (52 + 60 * std::sin(part * 3.1)) / rate;
        const double pulse = std::exp(-14 * (phase - std::floor(phase))) * (0.8 + 0.2 * std::sin(i * 12.9898 * i));
        const double middle = 520 + 480 * std::sin(part * std::numbers::pi), width = 0.965;
        const auto   resonate = [&](std::size_t at, double hertz, double in) {
            const double value = in + 2 * width * std::cos(kTurn * hertz / rate) * filter[at] - width * width * filter[at + 1];
            filter[at + 1]     = filter[at];
            return filter[at] = value;
        };
        const double voice = resonate(0, middle, pulse) * 0.10 + resonate(2, middle * 2.3, pulse) * 0.06;
        out[i] = static_cast<float>(std::clamp(voice * std::min(1.0, part * 12) * std::min(1.0, (1 - part) * 6), -0.95, 0.95));
    }
    return out;
}

Bytes makeSounds() {
    std::array<Bytes, score::kSamples>         samples;
    std::array<std::uint32_t, score::kSamples> pitches{};
    const auto wave = [&](score::Sample which, int period, auto shape) {
        std::vector<float> one(static_cast<std::size_t>(period));
        for (int i = 0; i < period; ++i)
            one[static_cast<std::size_t>(i)] = static_cast<float>(shape(static_cast<double>(i) / period));
        samples[which] = packSample(one, true);
        pitches[which] = static_cast<std::uint32_t>(std::lround(4096 * 440.0 * period / 44100));
    };
    const auto once = [&](score::Sample which, const std::vector<float> &sound, int rate) {
        samples[which] = packSample(sound, false);
        pitches[which] = static_cast<std::uint32_t>(4096.0 * rate / 44100);
    };
    wave(score::kReed, 56, [](double at) { return reed(at, 12); });
    wave(score::kLowReed, 112, [](double at) { return reed(at, 20); });
    wave(score::kBass, 336, [](double at) { return 0.75 * std::sin(kTurn * at) + 0.28 * std::sin(2 * kTurn * at) + 0.12 * std::sin(3 * kTurn * at); });
    std::vector<float> ring(22050 * 9 / 10), tick(700);
    for (std::size_t i = 0; i < ring.size(); ++i) // struck twice, as with a thumb
        ring[i] = static_cast<float>(0.75 * bellAt(i / 22050.0) + (i > 3300 ? 0.6 * bellAt((i - 3300.0) / 22050) : 0));
    for (std::size_t i = 0; i < tick.size(); ++i)
        tick[i] = static_cast<float>(0.8 * std::sin(i * 0.9) * std::sin(i * 0.37) * std::exp(-static_cast<double>(i) / 90));
    once(score::kBell, ring, 22050);
    once(score::kCroak, croak(22050), 22050);
    once(score::kTick, tick, 22050);

    Bytes out(score::kSamples * sizeof(score::SampleInfo));
    out.resize((out.size() + 63) & ~std::size_t{63});
    for (std::size_t i = 0; i < samples.size(); ++i) {
        put(out, i * 12, static_cast<std::uint32_t>(out.size()));
        put(out, i * 12 + 4, static_cast<std::uint32_t>(samples[i].size()));
        put(out, i * 12 + 8, pitches[i]);
        out.insert(out.end(), samples[i].begin(), samples[i].end());
    }
    out.resize((out.size() + 127) & ~std::size_t{63});
    return out;
}

/// The waltz by a small band in a big room.
Sound playWaltz(double from, double seconds, int rate) {
    Sound      out(static_cast<std::size_t>(seconds * rate));
    const auto add = [&](double start, double length, double left, double right, auto voice) {
        const double before = 0.012, after = 0.08;
        for (auto i = static_cast<long>(std::max(0.0, (start - from) * rate)); i < static_cast<long>(out.size()); ++i) {
            const double time = static_cast<double>(i) / rate + from - start;
            if (time > length + after)
                break;
            const double level = std::min(1.0, time / before) * (time > length ? 1 - (time - length) / after : 1.0);
            const double value = voice(time) * level;
            out[static_cast<std::size_t>(i)][0] += static_cast<float>(value * left);
            out[static_cast<std::size_t>(i)][1] += static_cast<float>(value * right);
        }
    };
    const double eighth = score::kSecondsPerEighth;
    double       at     = 0;
    for (const score::Note &note : score::kMelody) {
        const double hertz = frequency(note.pitch), length = note.eighths * eighth - 0.03;
        if (note.pitch != 0 && at + length + 0.1 > from) {
            const double shake = 0.0016;
            add(at, length, 0.20, 0.11, [&](double t) { return reed(hertz * t * (1 + shake), 9); });
            add(at, length, 0.11, 0.20, [&](double t) { return reed(hertz * t * (1 - shake), 9); });
            add(at, length, 0.06, 0.06, [&](double t) { return reed(hertz / 2 * t, 6); });
        }
        at += note.eighths * eighth;
    }
    for (int bar = 0; bar < score::kBars; ++bar) {
        const double start = bar * 6 * eighth, bass = frequency(score::bassOf(bar));
        add(start, 0.7, 0.34, 0.34, [&](double t) {
            return (std::sin(kTurn * bass * t) + 0.5 * std::sin(2 * kTurn * bass * t) + 0.2 * std::sin(3 * kTurn * bass * t)) * std::exp(-3.2 * t);
        });
        for (const int beat : {2, 4})
            for (std::size_t i = 0; i < 3; ++i) {
                const double hertz = frequency(score::kChords[bar].chord[i]);
                add(start + beat * eighth, 0.10, 0.10 + 0.02 * static_cast<double>(i), 0.14 - 0.02 * static_cast<double>(i),
                    [&](double t) { return reed(hertz * t, 12); });
            }
        if (bar >= 16 && bar % 2 == 0)
            add(start, 0.8, 0.05, 0.09, [&](double t) {
                return std::sin(kTurn * frequency(score::kChords[bar].chord[2] + 24) * t) * std::exp(-5 * t);
            });
    }
    // The room: echoes that go back and forth.
    const std::array<std::size_t, 3> delays = {static_cast<std::size_t>(rate * 0.0297), static_cast<std::size_t>(rate * 0.0411), static_cast<std::size_t>(rate * 0.0737)};
    Sound wet(out.size());
    for (const std::size_t delay : delays) {
        Sound line = out;
        for (std::size_t i = delay; i < line.size(); ++i)
            for (std::size_t side = 0; side < 2; ++side)
                line[i][side] += 0.68f * line[i - delay][1 - side];
        for (std::size_t i = 0; i < wet.size(); ++i)
            for (std::size_t side = 0; side < 2; ++side)
                wet[i][side] += (line[i][side] - out[i][side]) * 0.10f;
    }
    for (std::size_t i = 0; i < out.size(); ++i)
        for (std::size_t side = 0; side < 2; ++side)
            out[i][side] = std::tanh((out[i][side] + wet[i][side]) * 1.1f) * 0.85f;
    return out;
}

// ── Films ───────────────────────────────────────────────────────────────────

/// Each picture is spread over seven sectors, and an eighth is for sound.
std::vector<Sector> makeFilm(const Bytes &pictures, const Sound &sound) {
    constexpr std::size_t chunks = 7;
    const std::uint32_t width = get(pictures, 0, 2), height = get(pictures, 2, 2), count = get(pictures, 4);
    const auto          voices = packXA(sound);
    std::vector<Sector> film;
    std::size_t         at = 8 + 4 * std::size_t{count};
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t size = get(pictures, 8 + 4 * std::size_t{i}), number = i + 1;
        for (std::size_t chunk = 0; chunk < chunks; ++chunk) {
            Bytes data(2048);
            put(data, 0x00, 0x80010160);
            put(data, 0x04, static_cast<std::uint32_t>(chunk), 2);
            put(data, 0x06, static_cast<std::uint32_t>(chunks), 2);
            put(data, 0x08, static_cast<std::uint32_t>(number));
            put(data, 0x0C, size);
            put(data, 0x10, width, 2);
            put(data, 0x12, height, 2);
            std::copy_n(pictures.begin() + static_cast<long>(at), 8, data.begin() + 0x14);
            const std::size_t start = chunk * 2016;
            if (start < size)
                std::copy_n(pictures.begin() + static_cast<long>(at + start), std::min<std::size_t>(2016, size - start), data.begin() + 32);
            film.push_back(dataSector(data.data(), data.size(), {1, 0, 0x48, 0}));
        }
        film.push_back(i < voices.size() ? voices[i] : gap());
        at += size;
    }
    return film;
}

// ── The disc ────────────────────────────────────────────────────────────────

struct File {
    std::string         name;
    std::size_t         size = 0; ///< in bytes; of films, whole sectors
    std::vector<Sector> sectors;
    bool                film = false;
};

File plain(std::string name, const Bytes &data) {
    File file{std::move(name), data.size(), {}, false};
    for (std::size_t at = 0; at < data.size(); at += 2048)
        file.sectors.push_back(dataSector(&data[at], data.size() - at));
    return file;
}

bool writeDisc(const std::filesystem::path &folder, std::vector<File> &files, const Sound &track) {
    std::ranges::sort(files, {}, &File::name);
    std::vector<Sector> disc(24, dataSector(nullptr, 0));
    std::vector<Bytes>  tables(24, Bytes(2048));
    std::size_t         next = 24;
    std::size_t         at   = 0;
    const auto          both = [&](Bytes &to, std::size_t where, std::uint32_t value) {
        for (std::size_t i = 0; i < 4; ++i)
            to[where + i] = to[where + 7 - i] = static_cast<Byte>(value >> (8 * i));
    };
    const auto record = [&](Bytes &to, std::size_t where, std::string_view name, std::size_t start, std::size_t size, bool directory, bool film, bool plainRoot) {
        const std::size_t extra = (33 + name.size() + 1) & ~std::size_t{1}, length = plainRoot ? extra : extra + 14;
        to[where] = static_cast<Byte>(length);
        both(to, where + 2, static_cast<std::uint32_t>(start));
        both(to, where + 10, static_cast<std::uint32_t>(size));
        to[where + 18] = 126, to[where + 19] = 12, to[where + 20] = 31;
        to[where + 25] = directory ? 2 : 0;
        to[where + 28] = to[where + 31] = 1;
        to[where + 32]                  = static_cast<Byte>(name.size());
        std::ranges::copy(name, to.begin() + static_cast<long>(where) + 33);
        if (!plainRoot) {
            Byte *const more = &to[where + extra];
            more[4] = directory ? 0x8D : film ? 0x3D : 0x0D, more[5] = 0x55, more[6] = 'X', more[7] = 'A', more[8] = film ? 1 : 0;
        }
        return where + length;
    };
    using namespace std::string_view_literals;
    Bytes &root = tables[22];
    at          = record(root, 0, "\0"sv, 22, 2048, true, false, false);
    at          = record(root, at, "\1"sv, 22, 2048, true, false, false);
    for (const File &file : files) {
        at = record(root, at, file.name + ";1", next, file.size, false, file.film, false);
        next += file.sectors.size();
    }
    const std::size_t end = next + 150;
    Bytes            &volume = tables[16];
    volume[0]                = 1;
    std::fill(volume.begin() + 8, volume.begin() + 72, Byte{' '});
    for (const auto &[where, text] : {std::pair{std::size_t{1}, "CD001\1"sv}, {8, "PLAYSTATION"sv}, {40, "PELICAN"sv}, {0x400, "CD-XA001"sv}})
        std::ranges::copy(text, volume.begin() + static_cast<long>(where));
    both(volume, 0x50, static_cast<std::uint32_t>(end));
    volume[0x78] = volume[0x7B] = volume[0x7C] = volume[0x7F] = 1;
    volume[0x81] = volume[0x82] = 8;
    both(volume, 0x84, 10);
    volume[0x8C] = 18, volume[0x90] = 19, volume[0x97] = 20, volume[0x9B] = 21;
    record(volume, 0x9C, "\0"sv, 22, 2048, true, false, true);
    volume[0x371] = 1;
    tables[17][0] = 0xFF;
    std::ranges::copy("CD001\1"sv, tables[17].begin() + 1);
    for (const std::size_t table : {18, 19, 20, 21}) {
        tables[table][0]                          = 1;
        tables[table][table < 20 ? 2 : 5]         = 22;
        tables[table][table < 20 ? 6 : 7]         = 1;
    }
    // The line by which a console tells its region.
    std::ranges::copy("          Licensed  by          Sony Computer Entertainment Amer  ica "sv, tables[4].begin());
    for (std::size_t i = 0; i < 24; ++i)
        disc[i] = dataSector(tables[i].data(), 2048);
    for (const File &file : files)
        disc.insert(disc.end(), file.sectors.begin(), file.sectors.end());
    disc.resize(end, dataSector(nullptr, 0));
    for (std::size_t i = 0; i < disc.size(); ++i) {
        const int time = static_cast<int>(i) + 150;
        disc[i][12] = decimal(time / 4500), disc[i][13] = decimal(time / 75 % 60), disc[i][14] = decimal(time % 75);
    }
    std::filesystem::create_directories(folder);
    std::ofstream bin(folder / "pelican.bin", std::ios::binary);
    bin.write(reinterpret_cast<const char *>(disc.data()), static_cast<long>(disc.size() * sizeof(Sector)));
    Bytes sound((track.size() * 4 + 2351) / 2352 * 2352 + 150 * 2352);
    for (std::size_t i = 0; i < track.size(); ++i)
        for (std::size_t side = 0; side < 2; ++side)
            put(sound, 150 * 2352 + i * 4 + side * 2, static_cast<std::uint32_t>(std::lround(track[i][side] * 32767)), 2);
    bin.write(reinterpret_cast<const char *>(sound.data()), static_cast<long>(sound.size()));
    const auto time = [](std::size_t sector) {
        char text[16];
        std::snprintf(text, sizeof text, "%02zu:%02zu:%02zu", sector / 4500, sector / 75 % 60, sector % 75);
        return std::string(text);
    };
    std::ofstream cue(folder / "pelican.cue");
    cue << "FILE \"pelican.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
        << "  TRACK 02 AUDIO\n    INDEX 00 " << time(end) << "\n    INDEX 01 " << time(end + 150) << "\n";
    bin.close();
    cue.close();
    return bin && cue;
}

bool readWave(const Bytes &file, Sound &sound) {
    const auto named = [&](std::size_t at, std::string_view name) { return std::equal(name.begin(), name.end(), file.begin() + static_cast<long>(at)); };
    if (file.size() < 44 || !named(0, "RIFF") || !named(8, "WAVE"))
        return false;
    bool right = false;
    for (std::size_t at = 12; at + 8 <= file.size();) {
        const std::size_t size = std::min<std::size_t>(get(file, at + 4), file.size() - at - 8);
        if (named(at, "fmt ") && size >= 16)
            right = get(file, at + 10, 2) == 2 && get(file, at + 12) == 44100 && get(file, at + 22, 2) == 16;
        if (named(at, "data") && right) {
            sound.resize(size / 4);
            for (std::size_t i = 0; i < sound.size(); ++i)
                for (std::size_t side = 0; side < 2; ++side)
                    sound[i][side] = static_cast<float>(static_cast<std::int16_t>(get(file, at + 8 + i * 4 + side * 2, 2))) / 32768.0f;
            return true;
        }
        at += 8 + size + size % 2;
    }
    return false;
}

/// The console's kind of program file.
Bytes makeProgram(Bytes code) {
    code.resize((code.size() + 2047) / 2048 * 2048);
    Bytes program(2048);
    std::ranges::copy(std::string_view("PS-X EXE"), program.begin());
    put(program, 0x10, 0x80010000);
    put(program, 0x18, 0x80010000);
    put(program, 0x1C, static_cast<std::uint32_t>(code.size()));
    put(program, 0x30, 0x801FFFF0);
    program.insert(program.end(), code.begin(), code.end());
    return program;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s ASSETS OUTPUT_FOLDER [--music FILE.wav] [--program FILE.bin]\n", argv[0]);
        return 2;
    }
    std::string music, program;
    for (int i = 3; i + 1 < argc; i += 2)
        (std::string_view(argv[i]) == "--music" ? music : program) = argv[i + 1];
    const std::filesystem::path assets = argv[1];
    bool                        right  = true;
    const auto                  load   = [&](const std::filesystem::path &path) {
        std::ifstream in(path, std::ios::binary);
        Bytes         data(std::istreambuf_iterator<char>(in), {});
        if (data.empty()) {
            std::fprintf(stderr, "cannot read %s\n", path.string().c_str());
            right = false;
            data.resize(8);
        }
        return data;
    };
    std::vector<File> files;
    for (const char *name : {"CITY.MDL", "MOTION.BIN", "PELICAN.IDX", "PELICAN.MDL", "PELICAN2.IDX", "PELICAN2.MDL", "TEXTURES.BIN"})
        files.push_back(plain(name, load(assets / name)));
    files.push_back(plain("SOUND.BIN", makeSounds()));

    const double length  = score::kEighths * score::kSecondsPerEighth;
    const Bytes  opening = load(assets / "OPENING.BS");
    const auto   film    = makeFilm(opening, playWaltz(length / 2, get(opening, 4) / 18.75, 37800));
    files.push_back({"OPENING.STR", film.size() * 2048, film, true});
    if (!program.empty()) {
        files.push_back(plain("PSX.EXE", makeProgram(load(program))));
        constexpr std::string_view kBoot = "BOOT = cdrom:\\PSX.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n";
        files.push_back(plain("SYSTEM.CNF", Bytes(kBoot.begin(), kBoot.end())));
    }
    Sound track;
    if (!music.empty() && !readWave(load(music), track)) {
        std::fprintf(stderr, "%s is not a WAV file with 44100 Hz, stereo, 16 bits\n", music.c_str());
        return 1;
    }
    if (track.empty())
        track = playWaltz(0, length, 44100);
    if (!right || !writeDisc(argv[2], files, track)) {
        std::fprintf(stderr, "no disc made\n");
        return 1;
    }
}
