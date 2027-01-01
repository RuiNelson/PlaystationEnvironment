// Every sound of the game, worked out from sums: nothing is recorded, and nothing is anybody else's.

#include "make_sounds.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <numbers>
#include <random>
#include <string>

namespace {

using Byte  = std::uint8_t;
using Bytes = std::vector<Byte>;
using Wave  = std::vector<double>;

constexpr double kTurn = 2 * std::numbers::pi;

// ── ADPCM ───────────────────────────────────────────────────────────────────

struct Packed {
    int                 filter = 0, shift = 0;
    std::array<int, 28> values{}; ///< -8 to 7
};
struct Memory {
    int last = 0, before = 0;
};

/// Tries everything and keeps what comes closest.
Packed pack(const std::array<int, 28> &samples, Memory &memory) {
    static constexpr int kFirst[5] = {0, 60, 115, 98, 122}, kSecond[5] = {0, 0, -52, -55, -60};
    Packed               best;
    Memory               bestMemory = memory;
    double               bestError  = 1e300;
    for (int filter = 0; filter < 5; ++filter)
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

/// With @p loop it goes on for ever, else it ends.
Bytes packSample(Wave samples, bool loop) {
    samples.resize((samples.size() + 27) / 28 * 28);
    Bytes             out;
    Memory            memory;
    const std::size_t blocks = samples.size() / 28;
    // A loop is gone through twice, so that its beginning follows its end.
    for (int round = 0; round < (loop ? 2 : 1); ++round) {
        out.clear();
        for (std::size_t block = 0; block < blocks; ++block) {
            std::array<int, 28> now{};
            for (std::size_t i = 0; i < 28; ++i)
                now[i] = static_cast<int>(std::lround(std::clamp(samples[block * 28 + i], -1.0, 1.0) * 31000));
            const Packed packed = pack(now, memory);
            const bool   last   = block + 1 == blocks;
            out.push_back(static_cast<Byte>(packed.filter << 4 | packed.shift));
            out.push_back(static_cast<Byte>(loop ? (block == 0 ? 4 : 0) | (last ? 3 : 2) : last ? 1 : 0));
            for (std::size_t i = 0; i < 28; i += 2)
                out.push_back(static_cast<Byte>((packed.values[i] & 15) | (packed.values[i + 1] & 15) << 4));
        }
    }
    return out;
}

// ── Building blocks ─────────────────────────────────────────────────────────

/// A sound that is being made: so many samples a second, and random numbers of its own.
struct Maker {
    double          rate;
    std::mt19937    dice;
    explicit Maker(double rate, unsigned seed) : rate(rate), dice(seed) {}

    double any(double low = -1, double high = 1) { return low + (high - low) * (dice() / 4294967296.0); }

    Wave make(double seconds, const std::function<double(double)> &at) const {
        Wave wave(static_cast<std::size_t>(seconds * rate));
        for (std::size_t i = 0; i < wave.size(); ++i)
            wave[i] = at(static_cast<double>(i) / rate);
        return wave;
    }
    Wave noise(double seconds) {
        return make(seconds, [&](double) { return any(); });
    }
    /// Lets through what is around a frequency; a small width rings. Both may change with time.
    Wave band(const Wave &in, const std::function<double(double)> &frequency, double width) const {
        Wave   out(in.size());
        double low = 0, middle = 0;
        for (std::size_t i = 0; i < in.size(); ++i) {
            const double f = 2 * std::sin(std::numbers::pi * std::min(frequency(static_cast<double>(i) / rate), rate * 0.22) / rate);
            low += f * middle;
            middle += f * (in[i] - low - width * middle);
            out[i] = middle * width;
        }
        return out;
    }
    Wave band(const Wave &in, double frequency, double width) const {
        return band(in, [=](double) { return frequency; }, width);
    }
    Wave below(const Wave &in, double frequency) const {
        Wave         out(in.size());
        const double part = 1 - std::exp(-kTurn * frequency / rate);
        double       one = 0, two = 0;
        for (std::size_t i = 0; i < in.size(); ++i) {
            one += part * (in[i] - one);
            two += part * (one - two);
            out[i] = two;
        }
        return out;
    }
    Wave above(const Wave &in, double frequency) const {
        Wave out = below(in, frequency);
        for (std::size_t i = 0; i < in.size(); ++i)
            out[i] = in[i] - out[i];
        return out;
    }
    /// A tone whose frequency changes, with overtones of the given strengths.
    Wave tone(double seconds, const std::function<double(double)> &frequency, std::initializer_list<double> overtones = {1.0}) const {
        double phase = 0;
        return make(seconds, [&](double t) {
            const double f = frequency(t);
            phase += f / rate;
            double sum = 0;
            int    n   = 1;
            for (const double strength : overtones) {
                if (f * n < rate * 0.45)
                    sum += strength * std::sin(kTurn * phase * n);
                ++n;
            }
            return sum;
        });
    }
    void shape(Wave &wave, const std::function<double(double)> &by) const {
        for (std::size_t i = 0; i < wave.size(); ++i)
            wave[i] *= by(static_cast<double>(i) / rate);
    }
    /// The last part goes over into what comes before the first, so that it can be repeated.
    void loop(Wave &wave, double seconds) const {
        const auto over = static_cast<std::size_t>(seconds * rate), size = wave.size() - over;
        for (std::size_t i = 0; i < over; ++i) {
            const double part = static_cast<double>(i) / static_cast<double>(over);
            wave[i]           = wave[i] * std::sqrt(part) + wave[size + i] * std::sqrt(1 - part);
        }
        wave.resize(size / 28 * 28);
    }
};

void add(Wave &to, const Wave &what, double volume, std::size_t at = 0) {
    if (to.size() < what.size() + at)
        to.resize(what.size() + at);
    for (std::size_t i = 0; i < what.size(); ++i)
        to[at + i] += what[i] * volume;
}
void level(Wave &wave, double most) {
    double loudest = 1e-9;
    for (const double value : wave)
        loudest = std::max(loudest, std::abs(value));
    for (double &value : wave)
        value *= most / loudest;
}
void squash(Wave &wave, double drive) {
    for (double &value : wave)
        value = std::tanh(value * drive);
}

/// Loud at once, or after @p rise, and then less and less.
std::function<double(double)> fall(double time, double rise = 0.002) {
    return [=](double t) { return std::min(t / rise, 1.0) * std::exp(-t / time); };
}

struct Made {
    Wave     wave;
    double   rate;
    bool     loop    = false;
    double   volume  = 1;     ///< in the game
    bool     echo    = false;
    unsigned release = 0x1FC8; ///< see psx-spx: how fast it fades when its key is let go
};

// ── The sounds ──────────────────────────────────────────────────────────────

Made step(unsigned seed, double frequency, double width, double time, double grit, double thump) {
    Maker m(11025, seed);
    Wave  out = m.band(m.noise(0.16), frequency, width);
    m.shape(out, fall(time, 0.006));
    Wave second = m.band(m.noise(0.10), frequency * 1.4, width); // heel, then toes
    m.shape(second, fall(time * 0.7, 0.01));
    add(out, second, 0.6, static_cast<std::size_t>(0.05 * m.rate));
    for (int i = 0; i < static_cast<int>(grit); ++i) {
        Wave grain = m.noise(0.006);
        m.shape(grain, fall(0.002, 0.0005));
        add(out, grain, m.any(0.1, 0.4) * 0.5, static_cast<std::size_t>(m.any(0, 0.11) * m.rate));
    }
    Wave low = m.tone(0.08, [](double t) { return 95 - 400 * t; });
    m.shape(low, fall(0.02));
    add(out, low, thump);
    level(out, 0.9);
    return {out, m.rate, false, 0.5};
}

Made swing(unsigned seed, double low, double high, double seconds, double volume) {
    Maker m(16000, seed);
    Wave  out = m.band(m.noise(seconds), [=](double t) { return low + (high - low) * std::sin(std::numbers::pi * std::min(t / seconds * 1.2, 1.0)); }, 0.45);
    m.shape(out, [=](double t) { return std::pow(std::sin(std::numbers::pi * std::min(t / seconds, 1.0)), 2); });
    level(out, 0.9);
    return {out, m.rate, false, volume};
}

/// A bird's or an animal's call: glides between frequencies, each (seconds, from, to, loudness), with some breath.
struct Glide {
    double seconds, from, to, volume;
};
Made call(unsigned seed, double rate, const std::vector<Glide> &glides, std::initializer_list<double> overtones, double breath, double shake, double volume) {
    Maker m(rate, seed);
    Wave  out;
    for (const Glide &g : glides) {
        if (g.volume == 0) {
            out.resize(out.size() + static_cast<std::size_t>(g.seconds * rate));
            continue;
        }
        Wave one = m.tone(g.seconds, [&](double t) { return g.from + (g.to - g.from) * t / g.seconds + shake * g.from * std::sin(kTurn * 28 * t); }, overtones);
        if (breath != 0)
            add(one, m.band(m.noise(g.seconds), [&](double t) { return g.from + (g.to - g.from) * t / g.seconds; }, 0.4), breath);
        m.shape(one, [&](double t) { return g.volume * std::pow(std::sin(std::numbers::pi * std::min(t / g.seconds, 1.0)), 0.6); });
        add(out, one, 1, out.size());
    }
    level(out, 0.85);
    return {out, rate, false, volume, true};
}

/// A throat: pulses through three resonances.
Made throat(unsigned seed, double seconds, const std::function<double(double)> &pitch, std::array<double, 3> around, double rough, const std::function<double(double)> &loud, double volume) {
    Maker  m(11025, seed);
    double phase = 0, jitter = 1;
    Wave   source = m.make(seconds, [&](double t) {
        phase += pitch(t) * jitter / m.rate;
        if (phase >= 1) {
            phase -= 1;
            jitter = 1 + m.any() * rough;
        }
        return (1 - 2 * phase) * 0.7 + m.any() * 0.35;
    });
    Wave out;
    add(out, m.band(source, around[0], 0.35), 1.0);
    add(out, m.band(source, around[1], 0.3), 0.7);
    add(out, m.band(source, around[2], 0.3), 0.35);
    squash(out, 2.2);
    m.shape(out, loud);
    level(out, 0.92);
    return {out, m.rate, false, volume, true};
}

/// Water, wind and rain: noise that never quite repeats.
Made bed(unsigned seed, double rate, double seconds, double volume, const std::function<Wave(Maker &, Wave)> &make) {
    Maker m(rate, seed);
    Wave  out = make(m, m.noise(seconds + 0.5));
    m.loop(out, 0.5);
    level(out, 0.8);
    return {out, rate, true, volume};
}

std::map<std::string, Made> all() {
    std::map<std::string, Made> s;

    // ── The island ──
    s["Surf"] = bed(1, 11025, 2.6, 0.62, [](Maker &m, Wave n) {
        Wave out = m.below(n, 420), foam = m.band(n, 2400, 0.9);
        m.shape(foam, [](double t) { return 0.6 + 0.4 * std::sin(kTurn * t / 2.6); });
        level(out, 1);
        level(foam, 1);
        add(out, foam, 0.2);
        return out;
    });
    s["Wind"] = bed(2, 8000, 2.8, 0.5, [](Maker &m, Wave n) {
        Wave out = m.band(n, [](double t) { return 380 + 130 * std::sin(kTurn * t / 1.4) + 60 * std::sin(kTurn * t / 0.7); }, 0.22);
        add(out, m.below(n, 160), 0.8);
        return out;
    });
    s["Leaves"] = bed(3, 13000, 1.8, 0.35, [](Maker &m, Wave n) {
        Wave out = m.band(n, 3600, 0.8);
        // It rustles: many small bursts.
        Wave gusts(out.size());
        for (int i = 0; i < 70; ++i) {
            const double at = m.any(0, 2.2), wide = m.any(0.02, 0.09), strong = m.any(0.3, 1);
            for (std::size_t k = 0; k < gusts.size(); ++k) {
                const double d = (static_cast<double>(k) / m.rate - at) / wide;
                if (std::abs(d) < 3)
                    gusts[k] += strong * std::exp(-d * d);
            }
        }
        for (std::size_t k = 0; k < out.size(); ++k)
            out[k] *= 0.25 + gusts[k];
        return out;
    });
    s["Insects"] = bed(4, 16000, 1.5, 0.22, [](Maker &m, Wave n) {
        Wave out = m.band(n, 5200, 0.06);
        m.shape(out, [](double t) { return 0.55 + 0.45 * std::sin(kTurn * 42 * t) * std::sin(kTurn * 2 * t / 1.5); });
        add(out, m.band(n, 3900, 0.05), 0.5);
        return out;
    });
    s["Stream"] = bed(5, 13000, 1.9, 0.5, [](Maker &m, Wave n) {
        Wave out = m.band(n, 900, 1.0);
        for (double &v : out)
            v *= 0.35;
        for (int i = 0; i < 190; ++i) { // drops and bubbles, each a rising tone
            const double f = m.any(420, 1900), time = m.any(0.012, 0.05);
            Wave         drop = m.tone(time * 4, [=](double t) { return f * (1 + 2.2 * t); });
            m.shape(drop, fall(time, 0.003));
            add(out, drop, m.any(0.03, 0.16), static_cast<std::size_t>(m.any(0, 2.15) * m.rate));
        }
        out.resize(n.size());
        return out;
    });
    s["Crickets"] = bed(6, 16000, 1.6, 0.24, [](Maker &m, Wave n) {
        Wave out = m.tone(static_cast<double>(n.size()) / m.rate, [](double) { return 4300.0; });
        m.shape(out, [](double t) { // three chirps in each 0.4 seconds
            const double in = std::fmod(t, 0.4), beat = std::fmod(in, 0.045);
            return in < 0.135 && beat < 0.034 ? std::sin(std::numbers::pi * beat / 0.034) : 0.0;
        });
        Wave other = m.tone(static_cast<double>(n.size()) / m.rate, [](double) { return 3650.0; });
        m.shape(other, [](double t) {
            const double in = std::fmod(t + 0.17, 0.8), beat = std::fmod(in, 0.06);
            return in < 0.30 && beat < 0.04 ? std::sin(std::numbers::pi * beat / 0.04) : 0.0;
        });
        add(out, other, 0.45);
        add(out, n, 0.012);
        return out;
    });
    s["Rain"] = bed(7, 13000, 1.6, 0.42, [](Maker &m, Wave n) {
        Wave out = m.above(m.below(n, 4200), 700);
        for (int i = 0; i < 260; ++i) {
            Wave drop = m.noise(0.008);
            m.shape(drop, fall(0.002, 0.0003));
            add(out, drop, m.any(0.2, 0.9), static_cast<std::size_t>(m.any(0, 2) * m.rate));
        }
        out.resize(n.size());
        return out;
    });

    // ── Its animals ──
    s["Bird"] = call(10, 16000, {{0.09, 2600, 3500, 0.9}, {0.05, 0, 0, 0}, {0.07, 3600, 2900, 1}, {0.05, 0, 0, 0}, {0.07, 3600, 2900, 0.9}, {0.05, 0, 0, 0}, {0.2, 3000, 2100, 0.8}}, {1, 0.12}, 0.05, 0, 0.32);
    s["Gull"] = call(11, 13000, {{0.10, 900, 1500, 0.8}, {0.34, 1500, 1050, 1}, {0.10, 0, 0, 0}, {0.26, 1450, 1000, 0.8}, {0.08, 0, 0, 0}, {0.22, 1400, 950, 0.6}}, {1, 0.6, 0.45, 0.2, 0.1}, 0.15, 0.006, 0.3);
    s["Parrot"] = call(12, 13000, {{0.14, 1100, 1700, 1}, {0.07, 0, 0, 0}, {0.16, 1700, 1200, 0.9}, {0.05, 0, 0, 0}, {0.24, 1300, 800, 0.9}}, {1, 0.8, 0.7, 0.5, 0.3}, 0.7, 0.04, 0.3);
    s["Frog"] = call(13, 8000, {{0.045, 480, 560, 1}, {0.03, 0, 0, 0}, {0.045, 480, 570, 1}, {0.03, 0, 0, 0}, {0.05, 480, 600, 0.9}, {0.16, 0, 0, 0}, {0.045, 480, 560, 0.7}, {0.03, 0, 0, 0}, {0.05, 480, 580, 0.7}}, {1, 0.5, 0.3}, 0.1, 0.08, 0.3);
    s["Owl"] = call(14, 8000, {{0.18, 380, 400, 0.8}, {0.16, 0, 0, 0}, {0.14, 390, 400, 0.6}, {0.05, 0, 0, 0}, {0.5, 410, 350, 1}}, {1, 0.12, 0.05}, 0.08, 0.004, 0.4);

    // ── Maria Beatriz ──
    s["StepSand"]  = step(20, 1500, 0.9, 0.035, 14, 0.25);
    s["StepGrass"] = step(21, 2600, 0.8, 0.030, 20, 0.2);
    s["StepEarth"] = step(22, 700, 0.8, 0.022, 6, 0.7);
    s["StepWood"]  = step(23, 420, 0.25, 0.030, 0, 1.2);
    {
        Maker m(13000, 24);
        Wave  out = m.band(m.noise(0.3), [](double t) { return 700 + 1500 * std::exp(-t * 14); }, 0.7);
        m.shape(out, fall(0.06, 0.012));
        for (int i = 0; i < 7; ++i) {
            const double f = m.any(500, 1300);
            Wave drop = m.tone(0.05, [=](double t) { return f * (1 + 7 * t); });
            m.shape(drop, fall(0.014));
            add(out, drop, 0.12, static_cast<std::size_t>(m.any(0.03, 0.22) * m.rate));
        }
        level(out, 0.9);
        s["StepWater"] = {out, m.rate, false, 0.45};
    }
    s["Swing"]      = swing(25, 500, 2100, 0.20, 0.55);
    s["HeavySwing"] = swing(26, 260, 1300, 0.32, 0.75);
    {
        Maker m(16000, 27); // wood on something soft
        Wave  out = m.noise(0.14);
        out       = m.below(out, 1800);
        m.shape(out, fall(0.018, 0.0008));
        Wave knock = m.tone(0.16, [](double t) { return 330 - 500 * t; }, {1, 0.5, 0.25});
        m.shape(knock, fall(0.03, 0.0008));
        add(out, knock, 0.8);
        Wave low = m.tone(0.2, [](double t) { return 130 * std::exp(-t * 8) + 45; });
        m.shape(low, fall(0.05, 0.001));
        add(out, low, 1.0);
        squash(out, 1.6);
        level(out, 0.95);
        s["Hit"] = {out, m.rate, false, 0.95};
    }
    s["Through"] = swing(28, 1600, 300, 0.5, 0.6);
    s["Through"].echo = true;
    s["Cloth"]   = swing(29, 900, 1600, 0.30, 0.4);
    {
        Maker m(16000, 30); // a blow, and breath let out
        Wave  out = m.tone(0.22, [](double t) { return 150 * std::exp(-t * 9) + 50; });
        m.shape(out, fall(0.06, 0.001));
        Wave breath = m.noise(0.26), voice;
        add(voice, m.band(breath, 780, 0.25), 1);
        add(voice, m.band(breath, 1700, 0.2), 0.8);
        add(voice, m.band(breath, 3000, 0.25), 0.4);
        m.shape(voice, [](double t) { return std::sin(std::numbers::pi * std::min(t / 0.26, 1.0)); });
        level(voice, 0.8);
        add(out, voice, 0.8, static_cast<std::size_t>(0.02 * m.rate));
        level(out, 0.95);
        s["Hurt"] = {out, m.rate, false, 0.95};
    }
    s["Take"] = swing(31, 1200, 2600, 0.16, 0.5);
    {
        Maker m(13000, 32);
        Wave  out;
        for (int i = 0; i < 3; ++i) { // three bites
            Wave crunch = m.band(m.noise(0.09), 1900 - 250 * i, 0.7);
            for (std::size_t k = 0; k < crunch.size(); ++k)
                crunch[k] *= m.any(0, 1) > 0.6 ? 1 : 0.25;
            m.shape(crunch, fall(0.03, 0.004));
            add(out, crunch, 1 - 0.2 * i, static_cast<std::size_t>(0.2 * i * m.rate));
        }
        level(out, 0.9);
        s["Eat"] = {out, m.rate, false, 0.6};
    }
    {
        Maker m(13000, 33);
        Wave  out;
        for (int i = 0; i < 4; ++i) {
            Wave gulp = m.tone(0.11, [=](double t) { return 260 + 40 * i + 2600 * t; }, {1, 0.3});
            m.shape(gulp, fall(0.03, 0.01));
            add(out, gulp, 0.8, static_cast<std::size_t>((0.05 + 0.23 * i) * m.rate));
        }
        Wave water = m.band(m.noise(1.0), 1300, 0.8);
        m.shape(water, [](double t) { return std::sin(std::numbers::pi * t); });
        add(out, water, 0.25);
        level(out, 0.85);
        s["Drink"] = {out, m.rate, false, 0.6};
    }

    // ── Magic ──
    const auto chime = [](Maker &m, double f, double time) {
        Wave out = m.tone(time * 3, [=](double) { return f; });
        m.shape(out, fall(time));
        Wave second = m.tone(time * 1.6, [=](double) { return f * 2.76; });
        m.shape(second, fall(time * 0.4));
        add(out, second, 0.35);
        return out;
    };
    {
        Maker m(18000, 40);
        Wave  out;
        for (int i = 0; i < 8; ++i)
            add(out, chime(m, 880 * std::pow(2, (std::array{0, 4, 7, 11, 12, 16, 19, 23}[static_cast<std::size_t>(i)]) / 12.0), 0.22), 0.5, static_cast<std::size_t>(0.028 * i * m.rate));
        Wave rush = m.band(m.noise(0.8), [](double t) { return 500 + 3600 * std::exp(-t * 4); }, 0.5);
        m.shape(rush, fall(0.2, 0.05));
        add(out, rush, 1.4);
        level(out, 0.95);
        s["Flash"] = {out, m.rate, false, 0.8, true};
    }
    {
        Maker m(18000, 41);
        Wave  out;
        for (int i = 0; i < 5; ++i)
            add(out, chime(m, 1760 * std::pow(2, (std::array{0, 7, 4, 12, 16}[static_cast<std::size_t>(i)]) / 12.0), 0.08), 0.6, static_cast<std::size_t>(0.06 * i * m.rate));
        level(out, 0.8);
        s["Firefly"] = {out, m.rate, false, 0.5, true};
    }
    {
        Maker m(13000, 42); // stems creak, petals unfold
        Wave  out = m.band(m.noise(1.1), [](double t) { return 500 + 1700 * t; }, 0.5);
        m.shape(out, [](double t) { return std::sin(std::numbers::pi * std::min(t / 1.1, 1.0)) * 0.7; });
        for (int i = 0; i < 4; ++i)
            add(out, chime(m, 520 * std::pow(2, i * 5 / 12.0), 0.2), 0.25, static_cast<std::size_t>((0.2 + 0.17 * i) * m.rate));
        level(out, 0.9);
        s["Bloom"] = {out, m.rate, false, 0.7, true};
    }
    {
        Maker m(18000, 43);
        Wave  out;
        for (const auto &[at, f] : {std::pair{0.0, 587.0}, {0.12, 740.0}, {0.24, 880.0}, {0.36, 1175.0}})
            add(out, chime(m, f, 0.3), 0.6, static_cast<std::size_t>(at * m.rate));
        level(out, 0.9);
        s["Amber"] = {out, m.rate, false, 0.6, true};
    }

    // ── Creatures ──
    {
        Maker m(16000, 50);
        Wave  out;
        for (const double at : {0.0, 0.035, 0.09}) {
            Wave click = m.band(m.noise(0.02), 3200, 0.3);
            m.shape(click, fall(0.004, 0.0005));
            add(out, click, 1, static_cast<std::size_t>(at * m.rate));
        }
        level(out, 0.8);
        s["Click"] = {out, m.rate, false, 0.45};
    }
    {
        Maker m(16000, 51);
        Wave  out = m.band(m.noise(0.75), 4600, 0.5);
        m.shape(out, [](double t) { return (0.25 + 0.75 * std::pow(std::abs(std::sin(kTurn * 21 * t)), 3)) * std::sin(std::numbers::pi * std::min(t / 0.75, 1.0)); });
        level(out, 0.85);
        s["Rattle"] = {out, m.rate, false, 0.7};
    }
    {
        Maker m(16000, 52);
        Wave  out = m.band(m.noise(0.22), [](double t) { return 5200 - 14000 * t; }, 0.6);
        m.shape(out, fall(0.05, 0.02));
        Wave snap = m.noise(0.03);
        m.shape(snap, fall(0.005, 0.0005));
        add(out, snap, 1.2, static_cast<std::size_t>(0.07 * m.rate));
        level(out, 0.9);
        s["Bite"] = {out, m.rate, false, 0.7};
    }
    {
        Maker m(11025, 53);
        Wave  out = m.band(m.noise(0.11), 520, 0.7);
        m.shape(out, fall(0.03, 0.012));
        level(out, 0.9);
        s["Flap"] = {out, m.rate, false, 0.5};
    }
    s["Screech"] = call(54, 18000, {{0.10, 4200, 5600, 0.9}, {0.03, 0, 0, 0}, {0.22, 5800, 3600, 1}}, {1, 0.4}, 0.5, 0.05, 0.45);
    s["Growl"]   = throat(55, 0.9, [](double t) { return 42 + 8 * std::sin(kTurn * 1.2 * t); }, {210, 560, 1250}, 0.25, [](double t) { return std::sin(std::numbers::pi * std::min(t / 0.9, 1.0)); }, 0.85);
    s["Roar"]    = throat(56, 1.5, [](double t) { return 66 + 62 * std::exp(-std::pow((t - 0.35) / 0.35, 2)); }, {420, 980, 2100}, 0.18,
                          [](double t) { return std::min(t / 0.12, 1.0) * std::exp(-std::max(0.0, t - 0.6) * 2.4); }, 1.0);
    s["Yelp"]    = throat(57, 0.42, [](double t) { return 210 - 260 * t; }, {620, 1300, 2500}, 0.12, fall(0.16, 0.012), 0.85);
    {
        Maker m(11025, 58);
        Wave  out = m.below(m.noise(0.2), 380);
        m.shape(out, fall(0.045, 0.003));
        Wave low = m.tone(0.2, [](double t) { return 85 * std::exp(-t * 6) + 35; });
        m.shape(low, fall(0.06));
        level(out, 0.6);
        add(out, low, 0.8);
        level(out, 0.95);
        s["Paws"] = {out, m.rate, false, 0.7};
    }
    // Lips drawn back: a short breath, and then the voice.
    s["Snarl"] = throat(80, 0.75, [](double t) { return 92 + 46 * std::exp(-std::pow((t - 0.16) / 0.12, 2)) + 9 * std::sin(kTurn * 13 * t); }, {520, 1250, 2600}, 0.42,
                        [](double t) { return std::min(t / 0.05, 1.0) * std::exp(-std::max(0.0, t - 0.3) * 6); }, 0.9);
    {
        Maker m(11025, 81); // something very heavy comes down
        Wave  out = m.below(m.noise(0.55), 260), low = m.tone(0.55, [](double t) { return 95 * std::exp(-t * 9) + 31; }), grit = m.band(m.noise(0.3), 1100, 0.8);
        m.shape(out, fall(0.10, 0.003));
        m.shape(low, fall(0.17, 0.002));
        m.shape(grit, fall(0.05, 0.004));
        level(out, 0.6);
        level(grit, 0.25);
        add(out, low, 1.0);
        add(out, grit, 1.0);
        squash(out, 1.6);
        level(out, 0.97);
        s["Thud"] = {out, m.rate, false, 1.0, true};
    }
    {
        Maker m(11025, 82); // claws over stony ground
        Wave  out = m.band(m.noise(0.32), [](double t) { return 1500 + 2600 * t; }, 0.5);
        m.shape(out, [](double t) { return std::sin(std::numbers::pi * std::min(t / 0.32, 1.0)) * (0.55 + 0.45 * std::sin(kTurn * 38 * t)); });
        level(out, 0.9);
        s["Scrape"] = {out, m.rate, false, 0.6};
    }
    {
        Maker m(8000, 83); // into the ground, or out of it
        Wave  out = m.band(m.noise(1.1), [](double t) { return 160 + 420 * std::sin(std::numbers::pi * std::min(t / 1.1, 1.0)); }, 0.7), low = m.tone(1.1, [](double t) { return 70 - 32 * t; }, {1, 0.4});
        m.shape(out, [](double t) { return std::pow(std::sin(std::numbers::pi * std::min(t / 1.1, 1.0)), 1.5); });
        m.shape(low, [](double t) { return std::sin(std::numbers::pi * std::min(t / 1.1, 1.0)); });
        level(out, 0.7);
        add(out, low, 0.5);
        level(out, 0.92);
        s["Sink"] = {out, m.rate, false, 0.8, true};
    }

    // ── The storm ──
    {
        Maker m(8000, 60);
        Wave  n = m.noise(2.6), out = m.below(n, 130), crack = m.band(n, 900, 0.9);
        m.shape(crack, fall(0.12, 0.004));
        level(out, 0.9);
        m.shape(out, [](double t) { return std::min(t / 0.05, 1.0) * std::exp(-t / 0.9) * (0.75 + 0.25 * std::sin(kTurn * 3.1 * t) * std::sin(kTurn * 1.3 * t)); });
        add(out, crack, 0.8);
        squash(out, 1.7);
        level(out, 0.95);
        s["Thunder"] = {out, m.rate, false, 0.95, true};
    }
    {
        Maker m(11025, 61); // timber
        Wave  out;
        for (int i = 0; i < 9; ++i) {
            const double f = m.any(180, 620);
            Wave snap = m.band(m.noise(0.2), f, 0.15);
            m.shape(snap, fall(0.045, 0.001));
            level(snap, 1);
            add(out, snap, m.any(0.4, 1), static_cast<std::size_t>((i < 3 ? 0.03 * i : m.any(0.1, 0.9)) * m.rate));
        }
        Wave low = m.tone(0.6, [](double t) { return 75 * std::exp(-t * 3) + 30; });
        m.shape(low, fall(0.2, 0.002));
        add(out, low, 1.0);
        squash(out, 1.5);
        level(out, 0.97);
        s["Crack"] = {out, m.rate, false, 1.0, true};
    }

    // ── Menus and notes: at their own height they are a C ──
    {
        Maker m(16000, 70);
        Wave  out = chime(m, 660, 0.02);
        level(out, 0.7);
        s["Move"] = {out, m.rate, false, 0.4};
        Wave pick = chime(m, 523, 0.06);
        add(pick, chime(m, 784, 0.08), 0.9, static_cast<std::size_t>(0.06 * m.rate));
        level(pick, 0.8);
        s["Pick"] = {pick, m.rate, false, 0.5};
    }
    constexpr double kC = 261.6256;
    {
        Maker m(16000, 71); // a string: what comes back from its end is a little duller each time
        const auto  size = static_cast<std::size_t>(std::lround(m.rate / kC));
        const double rate = kC * static_cast<double>(size); // exactly in tune
        Wave string(size), out;
        for (double &v : string)
            v = m.any();
        for (std::size_t i = 1; i < size; ++i)
            string[i] = 0.5 * string[i] + 0.5 * string[i - 1];
        for (std::size_t i = 0; i < static_cast<std::size_t>(1.6 * rate); ++i) {
            const std::size_t at = i % size;
            out.push_back(string[at]);
            string[at] = 0.4985 * (string[at] + string[(at + 1) % size]);
        }
        const std::size_t end = out.size();
        for (std::size_t i = 0; i < end; ++i)
            out[i] *= std::min(1.0, static_cast<double>(end - i) / (0.3 * rate));
        level(out, 0.9);
        s["Pluck"] = {out, rate, false, 0.62, true, 0x1FCC};
    }
    {
        Maker m(16000, 72);
        const double rate = kC * 60;
        m.rate            = rate;
        Wave out = m.tone(1.5, [](double t) { return kC * (1 + 0.004 * std::sin(kTurn * 5.2 * t) * std::min(t / 0.5, 1.0)); }, {1, 0.32, 0.14, 0.05});
        add(out, m.band(m.noise(1.5), kC * 2, 0.3), 0.18);
        m.shape(out, [](double t) { return std::min(t / 0.09, 1.0) * std::min(1.0, (1.5 - t) / 0.7); });
        level(out, 0.85);
        s["Flute"] = {out, rate, false, 0.45, true, 0x1FCE};
    }
    {
        Maker m(20000, 73);
        Wave  out = chime(m, kC * 2, 0.45);
        level(out, 0.85);
        s["Bell"] = {out, m.rate * 0.5, false, 0.42, true, 0x1FCE}; // an octave down, so that high notes are possible
    }
    {
        Maker m(11025, 74);
        Wave  out = m.tone(0.5, [](double t) { return kC / 2 * (0.75 + 0.6 * std::exp(-t * 26)); }, {1, 0.3});
        m.shape(out, fall(0.12, 0.002));
        Wave skin = m.below(m.noise(0.06), 1600);
        m.shape(skin, fall(0.012));
        add(out, skin, 0.7);
        level(out, 0.95);
        s["Drum"] = {out, m.rate, false, 0.9, true};
    }
    return s;
}

void put(Bytes &to, std::uint32_t value, int count) {
    for (int i = 0; i < count; ++i)
        to.push_back(static_cast<Byte>(value >> (8 * i)));
}

} // namespace

std::vector<std::uint8_t> makeSounds(const std::string &listen) {
    enum Set : unsigned { kAlways, kCoast, kDay, kNight, kStorm, kJaguar, kSets }; // in the order of game/src/sounds.hpp
    struct Named {
        const char *name;
        Set         set;
    };
    static constexpr Named kNames[] = {
#define SOUND(name, set) {#name, k##set},
#include "../game/src/sounds.def"
#undef SOUND
    };
    constexpr std::size_t       kCount = std::size(kNames), kSector = 2048;
    std::map<std::string, Made> made = all();
    std::array<Bytes, kSets>    sets;
    Bytes                       entries;
    for (const auto &[name, set] : kNames) {
        const auto found = made.find(name);
        if (found == made.end()) {
            std::fprintf(stderr, "there is no sound %s\n", name);
            return {};
        }
        const Made &one   = found->second;
        Bytes       bytes = packSample(one.wave, one.loop);
        if (!listen.empty()) { // each as a WAV file, to be looked at
            std::ofstream file(listen + "/" + name + ".wav", std::ios::binary);
            Bytes         wave = {'R', 'I', 'F', 'F'};
            put(wave, static_cast<std::uint32_t>(36 + one.wave.size() * 2), 4);
            for (const char c : std::string("WAVEfmt "))
                wave.push_back(static_cast<Byte>(c));
            put(wave, 16, 4), put(wave, 1, 2), put(wave, 1, 2), put(wave, static_cast<std::uint32_t>(one.rate), 4), put(wave, static_cast<std::uint32_t>(one.rate) * 2, 4), put(wave, 2, 2), put(wave, 16, 2);
            for (const char c : std::string("data"))
                wave.push_back(static_cast<Byte>(c));
            put(wave, static_cast<std::uint32_t>(one.wave.size() * 2), 4);
            for (const double value : one.wave)
                put(wave, static_cast<std::uint32_t>(std::lround(std::clamp(value, -1.0, 1.0) * 32000)), 2);
            file.write(reinterpret_cast<const char *>(wave.data()), static_cast<long>(wave.size()));
        }
        put(entries, static_cast<std::uint32_t>(sets[set].size()), 4);
        put(entries, static_cast<std::uint32_t>(bytes.size()), 4);
        put(entries, static_cast<std::uint32_t>(std::lround(one.rate / 44100 * 4096)), 2);
        put(entries, static_cast<std::uint32_t>(std::lround(one.volume * 4096)), 2);
        put(entries, 0x00FF, 2);
        put(entries, one.release, 2);
        put(entries, one.echo ? 1 : 0, 1);
        put(entries, set, 3);
        bytes.resize((bytes.size() + 63) & ~std::size_t{63}); // as DMA wants it
        sets[set].insert(sets[set].end(), bytes.begin(), bytes.end());
    }
    // The first sector has the numbers and all entries; then comes one set after the other.
    Bytes bank, data;
    put(bank, kCount, 4);
    put(bank, kSets, 4);
    for (const Bytes &set : sets) {
        put(bank, static_cast<std::uint32_t>(1 + data.size() / kSector), 4);
        put(bank, static_cast<std::uint32_t>(set.size()), 4);
        data.insert(data.end(), set.begin(), set.end());
        data.resize((data.size() + kSector - 1) / kSector * kSector);
    }
    bank.insert(bank.end(), entries.begin(), entries.end());
    if (bank.size() > kSector) {
        std::fprintf(stderr, "too many sounds for one sector\n");
        return {};
    }
    bank.resize(kSector);
    bank.insert(bank.end(), data.begin(), data.end());
    return bank;
}
