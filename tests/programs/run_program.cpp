// Runs a PS1 program on the library through the test interpreter.
//
//   run_program PROGRAM.exe|DISC.cue [--disc DISC.cue] [--frames N] [--picture FILE.png] [--find FILE.rgb] [--delay CYCLES]
//       [--card FILE] [--analog] [--pad BUTTON+BUTTON[:LX,LY,RX,RY]] [--sound FILE.wav]
//
// Prints what the program wrote to its console. --find looks for a picture of
// Beetle PSX's among the frames (tools/beetle/compare.py makes and passes it):
// exit status 0 if one is the same, 3 if none is. --delay lets the console run
// that long before the program starts. Both ports have a digital pad, or port 0 a
// DualShock with --analog; --pad holds buttons on it, and sticks (-1 to 1). --sound
// keeps what was heard. There is a new memory card in slot 0, or the one in the
// file that --card names, which then keeps what is saved.

#include "support/Interpreter.hpp"
#include "support/RegisterScript.hpp"
#include "system/graphics/Capture.hpp"
#include "util/Logger.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace {

void writeWAV(const std::string &path, const std::vector<StereoSample> &samples) {
    const auto                   size   = static_cast<std::uint32_t>(samples.size() * sizeof(StereoSample));
    const std::array<p_word, 11> header = {0x46464952, 36 + size, 0x45564157, 0x20746D66, 16, 0x00020001,
                                           SPU::kSampleRate, SPU::kSampleRate * 4, 0x00100004, 0x61746164, size};
    std::ofstream                out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(header.data()), sizeof header);
    out.write(reinterpret_cast<const char *>(samples.data()), size);
}

/// width, height as 32-bit words, then five bits a channel in three bytes a pixel.
struct Wanted {
    std::uint32_t       width = 0, height = 0;
    std::vector<p_byte> pixels;

    bool load(const char *path) {
        std::ifstream       in(path, std::ios::binary);
        std::vector<p_byte> file{std::istreambuf_iterator<char>(in), {}};
        if (file.size() < 8)
            return false;
        std::memcpy(&width, file.data(), 4);
        std::memcpy(&height, file.data() + 4, 4);
        pixels.assign(file.begin() + 8, file.end());
        return pixels.size() == std::size_t{width} * height * 3;
    }
    /// Interlaced pictures are compared field by field: Beetle joins two that it
    /// showed one after the other, so they need not be from the same moment.
    std::size_t fields() const {
        return height > 300 ? 2 : 1;
    }
    /// Pixels of a field that differ, wherever the picture lies across the wanted
    /// one, which has the television's border around it.
    std::size_t differences(const Picture &picture, std::size_t field) const {
        if (picture.width > static_cast<int>(width) || picture.height != static_cast<int>(height))
            return pixels.size();
        std::size_t best = pixels.size();
        for (std::uint32_t left = 0; left + static_cast<std::uint32_t>(picture.width) <= width; ++left) {
            std::size_t count = 0;
            for (std::size_t y = field; y < height && count < best; y += fields())
                for (std::size_t x = 0; x < static_cast<std::size_t>(picture.width); ++x) {
                    const std::uint32_t pixel = picture.pixels[y * static_cast<std::size_t>(picture.width) + x];
                    const p_byte       *at    = &pixels[(y * width + left + x) * 3];
                    if ((pixel >> 19 & 31) != at[0] || (pixel >> 11 & 31) != at[1] || (pixel >> 3 & 31) != at[2])
                        ++count;
                }
            best = std::min(best, count);
        }
        return best;
    }
};

} // namespace

int main(int argc, char **argv) {
    std::string   program, output, find, sound, disc, card, held = "none";
    bool          analog = false;
    std::uint64_t frames = 120, delay = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        const char            *value  = i + 1 < argc ? argv[i + 1] : "";
        if (option == "--frames")
            frames = std::strtoull(value, nullptr, 10), ++i;
        else if (option == "--analog")
            analog = true;
        else if (option == "--pad")
            held = value, ++i;
        else if (option == "--sound")
            sound = value, ++i;
        else if (option == "--disc")
            disc = value, ++i;
        else if (option == "--card")
            card = value, ++i;
        else if (option == "--delay")
            delay = std::strtoull(value, nullptr, 10), ++i;
        else if (option == "--picture")
            output = value, ++i;
        else if (option == "--find")
            find = value, ++i;
        else
            program = option;
    }
    std::vector<StereoSample> heard;
    Interpreter               console;
    if (!sound.empty())
        console.spu().setOutput([&heard](std::span<const StereoSample> samples) {
            heard.insert(heard.end(), samples.begin(), samples.end());
        });
    const bool fromDisc = program.ends_with(".cue") || program.ends_with(".bin") || program.ends_with(".iso");
    if (fromDisc)
        disc = program;
    if (!disc.empty() && !console.loadDisc(disc)) {
        Logger::flush();
        return 2;
    }
    if (card.empty()) {
        const auto guard = console.scheduler().lock();
        console.memoryCard(0).insert(MemoryCard::formatted());
    } else if (!console.insertMemoryCard(0, card)) {
        Logger::flush();
        return 2;
    }
    plugIn(console, analog);
    console.powerCycle(); // so that they were there from the start
    hold(console, held.substr(0, held.find(':')), held.find(':') == std::string::npos ? "" : held.substr(held.find(':') + 1));
    {
        const auto guard = console.scheduler().lock();
        console.scheduler().advance(delay);
    }
    if (program.empty() || !(fromDisc ? console.loadFromDisc() : console.load(program))) {
        Logger::flush();
        std::fprintf(stderr, "cannot load %s\n", program.c_str());
        return 2;
    }
    Wanted wanted;
    if (!find.empty() && !wanted.load(find.c_str())) {
        std::fprintf(stderr, "cannot read %s\n", find.c_str());
        return 2;
    }
    std::array<std::size_t, 2>   best{wanted.pixels.size(), wanted.fields() == 2 ? wanted.pixels.size() : 0};
    std::array<std::uint64_t, 2> bestFrame{};
    Picture                      picture, bestPicture;
    const auto                   found = [&] { return !find.empty() && best[0] == 0 && best[1] == 0; };
    console.onFrame = [&] {
        if (find.empty() || found())
            return;
        const auto guard = console.scheduler().lock();
        console.gpu().compose(picture);
        for (std::size_t field = 0; field < wanted.fields(); ++field)
            if (const std::size_t count = wanted.differences(picture, field); count < best[field]) {
                best[field]      = count;
                bestFrame[field] = console.gameUptimeFrames();
                bestPicture      = picture;
            }
    };
    for (std::uint64_t frame = 0; frame < frames && !console.ended && !found(); ++frame)
        console.runFrames(1);
    Logger::flush();
    for (const std::string &line : console.console)
        std::printf("| %s\n", line.c_str());
    std::printf("%llu frames, pc %08X%s%s\n", static_cast<unsigned long long>(console.gameUptimeFrames()),
                static_cast<unsigned>(console.cpu().pc), console.fault.empty() ? "" : ", crashed: ", console.fault.c_str());
    if (!sound.empty())
        writeWAV(sound, heard);
    if (!output.empty()) {
        if (find.empty()) {
            const auto guard = console.scheduler().lock();
            console.gpu().compose(bestPicture);
        }
        pictureImage(bestPicture).printToPNG(output);
    }
    if (!find.empty()) {
        for (std::size_t field = 0; field < wanted.fields(); ++field)
            std::printf("%s%s frame %llu, %zu pixels differ", field == 0 ? "" : "; ",
                        wanted.fields() == 1 ? "closest:" : field == 0 ? "even lines:" : "odd lines:",
                        static_cast<unsigned long long>(bestFrame[field]), best[field]);
        std::printf("\n");
        return found() ? 0 : 3;
    }
    return console.fault.empty() ? 0 : 1;
}
