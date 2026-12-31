/**
 * @file beetle_run.cpp
 * @brief Runs a PS1 program on Beetle PSX without a window and writes out what it did.
 *
 * A minimal libretro frontend. It loads the core with dlopen, runs a PS-X EXE or
 * a disc image for a number of frames with scripted pad input, and writes the
 * last picture, main RAM, the scratchpad and the sound. Beetle does not expose
 * VRAM, so a program that wants it compared reads it back into RAM itself.
 */

#include <libretro.h>

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct PadEvent {
    unsigned              frame   = 0;
    std::uint16_t         buttons = 0;
    std::array<double, 4> sticks{}; ///< left x, left y, right x, right y, each -1 to 1
};

struct Marker {
    std::uint32_t address = 0;
    std::uint32_t value   = 0;
};

struct Settings {
    std::string                        core = BEETLE_CORE_PATH;
    std::string                        content;
    std::filesystem::path              output = "beetle-out";
    unsigned                           frames = 300;
    std::optional<Marker>              until;
    std::vector<PadEvent>              pad;
    std::string                        card; ///< an image to put in slot 0
    bool                               analog  = false;
    bool                               verbose = false;
    std::map<std::string, std::string> options;
};

Settings                           settings;
std::map<std::string, std::string> coreOptions;
std::string                        outputPath;

std::vector<std::uint8_t> picture; ///< RGB, 8 bits per channel
unsigned                  pictureWidth  = 0;
unsigned                  pictureHeight = 0;
std::vector<std::int16_t> sound; ///< interleaved stereo

std::vector<retro_memory_descriptor> memoryMap;
PadEvent                             padNow;

void log(retro_log_level level, const char *format, ...) {
    if (!settings.verbose && level < RETRO_LOG_ERROR)
        return;
    va_list arguments;
    va_start(arguments, format);
    std::vfprintf(stderr, format, arguments);
    va_end(arguments);
}

void readOptionDefaults(const retro_core_option_v2_definition *definition) {
    for (; definition && definition->key; ++definition)
        if (definition->default_value)
            coreOptions[definition->key] = definition->default_value;
}

bool environment(unsigned command, void *data) {
    switch (command) {
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
            static_cast<retro_log_callback *>(data)->log = log;
            return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:
            *static_cast<bool *>(data) = true;
            return true;
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
            return *static_cast<const retro_pixel_format *>(data) == RETRO_PIXEL_FORMAT_XRGB8888;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            *static_cast<const char **>(data) = outputPath.c_str();
            return true;
        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
            *static_cast<unsigned *>(data) = 2;
            return true;
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
            readOptionDefaults(static_cast<const retro_core_options_v2 *>(data)->definitions);
            return true;
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
            readOptionDefaults(static_cast<const retro_core_options_v2_intl *>(data)->us->definitions);
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            auto *variable = static_cast<retro_variable *>(data);
            for (const auto *options : {&settings.options, &coreOptions}) {
                if (const auto found = options->find(variable->key); found != options->end()) {
                    variable->value = found->second.c_str();
                    return true;
                }
            }
            variable->value = nullptr;
            return false;
        }
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
            *static_cast<bool *>(data) = false;
            return true;
        case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: {
            const auto *map = static_cast<const retro_memory_map *>(data);
            memoryMap.assign(map->descriptors, map->descriptors + map->num_descriptors);
            return true;
        }
        case RETRO_ENVIRONMENT_SET_GEOMETRY:
        case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
            return true;
        default:
            return false;
    }
}

void videoRefresh(const void *data, unsigned width, unsigned height, std::size_t pitch) {
    if (!data || data == RETRO_HW_FRAME_BUFFER_VALID)
        return; // the last picture again
    pictureWidth  = width;
    pictureHeight = height;
    picture.resize(std::size_t{width} * height * 3);
    auto *out = picture.data();
    for (unsigned y = 0; y < height; ++y) {
        const auto *row = static_cast<const std::uint8_t *>(data) + y * pitch;
        for (unsigned x = 0; x < width; ++x) {
            std::uint32_t pixel;
            std::memcpy(&pixel, row + x * 4, 4);
            *out++ = static_cast<std::uint8_t>(pixel >> 16);
            *out++ = static_cast<std::uint8_t>(pixel >> 8);
            *out++ = static_cast<std::uint8_t>(pixel);
        }
    }
}

void audioSample(std::int16_t left, std::int16_t right) {
    sound.push_back(left);
    sound.push_back(right);
}

std::size_t audioBatch(const std::int16_t *data, std::size_t frames) {
    sound.insert(sound.end(), data, data + frames * 2);
    return frames;
}

void inputPoll() {
}

std::int16_t inputState(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port != 0)
        return 0;
    if ((device & RETRO_DEVICE_MASK) == RETRO_DEVICE_ANALOG) {
        if (index > RETRO_DEVICE_INDEX_ANALOG_RIGHT || id > RETRO_DEVICE_ID_ANALOG_Y)
            return 0;
        return static_cast<std::int16_t>(padNow.sticks[index * 2 + id] * 32767.0);
    }
    if ((device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD || id > RETRO_DEVICE_ID_JOYPAD_R3)
        return 0;
    return (padNow.buttons >> id) & 1;
}

/// PS1 button names, as bits of libretro's pad.
const std::map<std::string, unsigned, std::less<>> kButtons = {
    {"cross", RETRO_DEVICE_ID_JOYPAD_B},   {"circle", RETRO_DEVICE_ID_JOYPAD_A},
    {"square", RETRO_DEVICE_ID_JOYPAD_Y},  {"triangle", RETRO_DEVICE_ID_JOYPAD_X},
    {"select", RETRO_DEVICE_ID_JOYPAD_SELECT}, {"start", RETRO_DEVICE_ID_JOYPAD_START},
    {"up", RETRO_DEVICE_ID_JOYPAD_UP},     {"down", RETRO_DEVICE_ID_JOYPAD_DOWN},
    {"left", RETRO_DEVICE_ID_JOYPAD_LEFT}, {"right", RETRO_DEVICE_ID_JOYPAD_RIGHT},
    {"l1", RETRO_DEVICE_ID_JOYPAD_L},      {"r1", RETRO_DEVICE_ID_JOYPAD_R},
    {"l2", RETRO_DEVICE_ID_JOYPAD_L2},     {"r2", RETRO_DEVICE_ID_JOYPAD_R2},
    {"l3", RETRO_DEVICE_ID_JOYPAD_L3},     {"r3", RETRO_DEVICE_ID_JOYPAD_R3},
};

[[noreturn]] void fail(const std::string &message) {
    std::fprintf(stderr, "beetle_run: %s\n", message.c_str());
    std::exit(1);
}

[[noreturn]] void usage(int status) {
    std::fprintf(status == 0 ? stdout : stderr,
                 "usage: beetle_run [options] PROGRAM.exe|DISC.cue\n"
                 "  --frames N              frames to run (default 300)\n"
                 "  --until ADDRESS=VALUE   stop at the first frame where that RAM word has that value;\n"
                 "                          exit status 3 if it never does\n"
                 "  --pad FRAME:BUTTONS     hold these buttons from FRAME on: names joined with +, or none.\n"
                 "                          Add :LX,LY,RX,RY (-1 to 1) for the sticks. Repeatable\n"
                 "  --analog                plug in a DualShock instead of a digital pad\n"
                 "  --card FILE             put this memory card image in slot 0 instead of a new card.\n"
                 "                          The file stays as it is: see card.bin in the output\n"
                 "  --option KEY=VALUE      set a core option, for example beetle_psx_region=pal\n"
                 "  --output DIR            where to write (default beetle-out)\n"
                 "  --core PATH             another build of the core\n"
                 "  --verbose               show the core's log\n");
    std::exit(status);
}

std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> parts;
    for (;;) {
        const auto at = text.find(separator);
        parts.emplace_back(text.substr(0, at));
        if (at == std::string_view::npos)
            return parts;
        text.remove_prefix(at + 1);
    }
}

unsigned long number(const std::string &text) {
    char               *end   = nullptr;
    const unsigned long value = std::strtoul(text.c_str(), &end, 0);
    if (text.empty() || *end != '\0')
        fail("not a number: " + text);
    return value;
}

PadEvent parsePad(const std::string &text) {
    const auto parts = split(text, ':');
    if (parts.size() < 2 || parts.size() > 3)
        fail("bad --pad: " + text);
    PadEvent event;
    event.frame = static_cast<unsigned>(number(parts[0]));
    if (parts[1] != "none") {
        for (const auto &name : split(parts[1], '+')) {
            const auto found = kButtons.find(name);
            if (found == kButtons.end())
                fail("unknown button: " + name);
            event.buttons |= static_cast<std::uint16_t>(1u << found->second);
        }
    }
    if (parts.size() == 3) {
        const auto axes = split(parts[2], ',');
        if (axes.size() != 4)
            fail("bad sticks in --pad: " + text);
        for (std::size_t i = 0; i < 4; ++i)
            event.sticks[i] = std::clamp(std::strtod(axes[i].c_str(), nullptr), -1.0, 1.0);
    }
    return event;
}

void parseArguments(int argc, char **argv) {
    // The most faithful settings: software renderer at native size, the whole
    // picture, no BIOS file and no boot logo.
    settings.options = {
        {"beetle_psx_override_bios", "openbios"},
        {"beetle_psx_skip_bios", "enabled"},
        {"beetle_psx_renderer", "software"},
        {"beetle_psx_internal_resolution", "1x(native)"},
        {"beetle_psx_crop_overscan", "disabled"},
        {"beetle_psx_display_osd", "disabled"},
    };
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        const auto        value    = [&]() -> std::string {
            if (++i >= argc)
                usage(2);
            return argv[i];
        };
        if (argument == "--help")
            usage(0);
        else if (argument == "--frames")
            settings.frames = static_cast<unsigned>(number(value()));
        else if (argument == "--until") {
            const auto parts = split(value(), '=');
            if (parts.size() != 2)
                usage(2);
            settings.until = Marker{static_cast<std::uint32_t>(number(parts[0])),
                                    static_cast<std::uint32_t>(number(parts[1]))};
        } else if (argument == "--pad")
            settings.pad.push_back(parsePad(value()));
        else if (argument == "--analog")
            settings.analog = true;
        else if (argument == "--card")
            settings.card = value();
        else if (argument == "--option") {
            const std::string text = value();
            const auto        at   = text.find('=');
            if (at == std::string::npos)
                usage(2);
            settings.options[text.substr(0, at)] = text.substr(at + 1);
        } else if (argument == "--output")
            settings.output = value();
        else if (argument == "--core")
            settings.core = value();
        else if (argument == "--verbose")
            settings.verbose = true;
        else if (argument.starts_with("--") || !settings.content.empty())
            usage(2);
        else
            settings.content = argument;
    }
    if (settings.content.empty())
        usage(2);
    std::ranges::stable_sort(settings.pad, {}, &PadEvent::frame);
}

// ── Output files ─────────────────────────────────────────────────────────────

void writeFile(const std::string &name, const void *data, std::size_t size) {
    const auto    path = settings.output / name;
    std::ofstream out(path, std::ios::binary);
    out.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
    out.close();
    if (!out)
        fail("could not write " + path.string());
}

void appendBE32(std::vector<std::uint8_t> &out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(value >> shift));
}

/// Writes the picture as a PNG with an uncompressed body, so that no library is needed.
void writePicture() {
    std::vector<std::uint8_t> rows;
    for (unsigned y = 0; y < pictureHeight; ++y) {
        rows.push_back(0); // no filter
        const auto *row = picture.data() + std::size_t{y} * pictureWidth * 3;
        rows.insert(rows.end(), row, row + std::size_t{pictureWidth} * 3);
    }
    std::vector<std::uint8_t> body{0x78, 0x01};
    for (std::size_t at = 0; at < rows.size();) {
        const std::size_t size = std::min<std::size_t>(rows.size() - at, 0xFFFF);
        body.push_back(at + size == rows.size() ? 1 : 0);
        for (const std::size_t field : {size, ~size}) {
            body.push_back(static_cast<std::uint8_t>(field));
            body.push_back(static_cast<std::uint8_t>(field >> 8));
        }
        body.insert(body.end(), rows.begin() + static_cast<std::ptrdiff_t>(at),
                    rows.begin() + static_cast<std::ptrdiff_t>(at + size));
        at += size;
    }
    std::uint32_t a = 1, b = 0;
    for (const auto byte : rows) {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    appendBE32(body, b << 16 | a);

    std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    const auto                chunk = [&png](const char *type, const std::vector<std::uint8_t> &data) {
        appendBE32(png, static_cast<std::uint32_t>(data.size()));
        const std::size_t start = png.size();
        png.insert(png.end(), type, type + 4);
        png.insert(png.end(), data.begin(), data.end());
        std::uint32_t crc = ~0u;
        for (std::size_t i = start; i < png.size(); ++i) {
            crc ^= png[i];
            for (int bit = 0; bit < 8; ++bit)
                crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0u);
        }
        appendBE32(png, ~crc);
    };
    std::vector<std::uint8_t> header;
    appendBE32(header, pictureWidth);
    appendBE32(header, pictureHeight);
    header.insert(header.end(), {8, 2, 0, 0, 0});
    chunk("IHDR", header);
    chunk("IDAT", body);
    chunk("IEND", {});
    writeFile("picture.png", png.data(), png.size());
}

void writeSound(double sampleRate) {
    std::vector<std::uint8_t> wav;
    const auto                le = [&wav](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i)
            wav.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    };
    const auto text = [&wav](const char *four) { wav.insert(wav.end(), four, four + 4); };
    const auto rate = static_cast<std::uint32_t>(sampleRate + 0.5);
    const auto size = static_cast<std::uint32_t>(sound.size() * 2);
    text("RIFF"), le(36 + size, 4), text("WAVE");
    text("fmt "), le(16, 4), le(1, 2), le(2, 2), le(rate, 4), le(rate * 4, 4), le(4, 2), le(16, 2);
    text("data"), le(size, 4);
    for (const auto sample : sound)
        le(static_cast<std::uint16_t>(sample), 2);
    writeFile("sound.wav", wav.data(), wav.size());
}

/// PSn00bSDK leaves the stack pointer in the PS-X EXE header at 0, for "keep the
/// BIOS's". Beetle's EXE loader sets it to 0 literally, and the program is lost at
/// its first return. Such a program is loaded from a copy that names the stack the
/// BIOS would have given it (STACK=801FFFF0h).
std::string prepareContent() {
    const auto        content = std::filesystem::absolute(settings.content);
    std::vector<char> file;
    {
        std::ifstream in(content, std::ios::binary);
        if (!in)
            fail("could not read " + content.string());
        char magic[8]{};
        in.read(magic, sizeof magic);
        if (std::memcmp(magic, "PS-X EXE", 8) != 0)
            return content.string(); // a disc
        in.clear();
        in.seekg(0);
        file.assign(std::istreambuf_iterator<char>(in), {});
    }
    if (file.size() < 0x800)
        fail("not a whole PS-X EXE: " + content.string());
    constexpr std::size_t kStackField = 0x30;
    std::uint32_t         stack;
    std::memcpy(&stack, file.data() + kStackField, 4);
    if (stack != 0)
        return content.string();
    stack = 0x801FFFF0;
    std::memcpy(file.data() + kStackField, &stack, 4);
    writeFile("program.exe", file.data(), file.size());
    return std::filesystem::absolute(settings.output / "program.exe").string();
}

template <typename Function>
Function symbol(void *library, const char *name) {
    auto *address = dlsym(library, name);
    if (!address)
        fail(std::string("the core has no ") + name);
    return reinterpret_cast<Function>(address);
}

} // namespace

#define CORE(name) const auto name = symbol<decltype(&::name)>(library, #name)

int main(int argc, char **argv) {
    parseArguments(argc, argv);
    std::filesystem::create_directories(settings.output);
    outputPath = std::filesystem::absolute(settings.output).string();

    void *library = dlopen(settings.core.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!library)
        fail(dlerror());
    CORE(retro_set_environment);
    CORE(retro_set_video_refresh);
    CORE(retro_set_audio_sample);
    CORE(retro_set_audio_sample_batch);
    CORE(retro_set_input_poll);
    CORE(retro_set_input_state);
    CORE(retro_init);
    CORE(retro_deinit);
    CORE(retro_load_game);
    CORE(retro_unload_game);
    CORE(retro_get_system_av_info);
    CORE(retro_set_controller_port_device);
    CORE(retro_run);
    CORE(retro_get_memory_data);
    CORE(retro_get_memory_size);

    retro_set_environment(environment);
    retro_set_video_refresh(videoRefresh);
    retro_set_audio_sample(audioSample);
    retro_set_audio_sample_batch(audioBatch);
    retro_set_input_poll(inputPoll);
    retro_set_input_state(inputState);
    retro_init();

    const std::string content = prepareContent();
    retro_game_info   game{};
    game.path = content.c_str();
    if (!retro_load_game(&game))
        fail("Beetle could not load " + content);
    auto *const       card     = static_cast<char *>(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    const std::size_t cardSize = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!settings.card.empty()) {
        std::ifstream in(settings.card, std::ios::binary);
        if (!card || !in.read(card, static_cast<std::streamsize>(cardSize)))
            fail("not a memory card image: " + settings.card);
    }
    // Beetle's DualShock, from the pads it lists; a plain RetroPad is the digital one.
    retro_set_controller_port_device(
        0, settings.analog ? RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 1) : unsigned{RETRO_DEVICE_JOYPAD});

    const auto memory = [](std::uint32_t start) -> const retro_memory_descriptor * {
        const auto found = std::ranges::find(memoryMap, std::size_t{start}, &retro_memory_descriptor::start);
        return found == memoryMap.end() ? nullptr : &*found;
    };
    const auto *ram        = memory(0);
    const auto *scratchpad = memory(0x1F800000);
    if (!ram || !scratchpad)
        fail("the core did not expose RAM and the scratchpad");

    bool     reached = false;
    unsigned frame   = 0;
    auto     nextPad = settings.pad.begin();
    for (; frame < settings.frames && !reached; ++frame) {
        for (; nextPad != settings.pad.end() && nextPad->frame <= frame; ++nextPad)
            padNow = *nextPad;
        retro_run();
        if (settings.until) {
            const std::uint32_t offset = settings.until->address & 0x1FFFFC;
            std::uint32_t       word;
            std::memcpy(&word, static_cast<const std::uint8_t *>(ram->ptr) + offset, 4);
            reached = word == settings.until->value;
        }
    }

    retro_system_av_info info{};
    retro_get_system_av_info(&info);
    if (!picture.empty())
        writePicture();
    writeFile("ram.bin", ram->ptr, ram->len);
    writeFile("scratchpad.bin", scratchpad->ptr, scratchpad->len);
    if (card)
        writeFile("card.bin", card, cardSize);
    writeSound(info.timing.sample_rate);
    std::printf("frames=%u picture=%ux%u sound=%zu rate=%.0f%s\n", frame, pictureWidth, pictureHeight,
                sound.size() / 2, info.timing.sample_rate,
                !settings.until ? "" : reached ? " marker=reached" : " marker=missed");

    retro_unload_game();
    retro_deinit();
    return settings.until && !reached ? 3 : 0;
}
