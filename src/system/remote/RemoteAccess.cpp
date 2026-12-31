/**
 * @file RemoteAccess.cpp
 * @brief The remote access server: sockets, framing and commands.
 */

#include "system/remote/RemoteAccess.hpp"

#include "system/PlaystationEnvironment.hpp"
#include "util/Logger.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

// ── Sockets ──────────────────────────────────────────────────────────────────

#if defined(_WIN32)
using Handle                 = SOCKET;
constexpr Handle kNone       = INVALID_SOCKET;
constexpr int    kNoSignal   = 0;
constexpr int    kBothWays   = SD_BOTH;
void             closeHandle(Handle handle) { closesocket(handle); }
#else
using Handle                 = int;
constexpr Handle kNone       = -1;
#if defined(MSG_NOSIGNAL)
constexpr int    kNoSignal   = MSG_NOSIGNAL;
#else
constexpr int    kNoSignal   = 0; // macOS has SO_NOSIGPIPE instead
#endif
constexpr int    kBothWays   = SHUT_RDWR;
void             closeHandle(Handle handle) { ::close(handle); }
#endif

/// Whether there is something to read, or the end of the connection.
bool readable(Handle handle, std::chrono::microseconds wait) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(handle, &set);
    timeval timeout{0, static_cast<decltype(timeval::tv_usec)>(wait.count())};
    return select(static_cast<int>(handle) + 1, &set, nullptr, nullptr, &timeout) > 0;
}

bool receiveAll(Handle handle, std::span<p_byte> bytes) {
    while (!bytes.empty()) {
        const auto count = recv(handle, reinterpret_cast<char *>(bytes.data()), static_cast<int>(bytes.size()), 0);
        if (count <= 0)
            return false;
        bytes = bytes.subspan(static_cast<std::size_t>(count));
    }
    return true;
}

bool sendAll(Handle handle, std::span<const p_byte> bytes) {
    while (!bytes.empty()) {
        const auto count = send(handle, reinterpret_cast<const char *>(bytes.data()), static_cast<int>(bytes.size()), kNoSignal);
        if (count <= 0)
            return false;
        bytes = bytes.subspan(static_cast<std::size_t>(count));
    }
    return true;
}

// ── Format ───────────────────────────────────────────────────────────────────

constexpr p_byte      kRequest  = 0x01; ///< SOH
constexpr p_byte      kEnd      = 0x03; ///< ETX
constexpr p_byte      kDone     = 0x06; ///< ACK
constexpr p_byte      kRefused  = 0x15; ///< NAK
constexpr p_byte      kVersion  = 1;
constexpr std::size_t kHeader   = 12;

enum class Command : p_byte {
    Ping                = 0x00,
    RestartGame         = 0x01,
    GetGameUptime       = 0x02,
    GetExecutionData    = 0x03,
    SetExecutionData    = 0x04,
    GetGameUptimeFrames = 0x05,
    TriggerOptionHotkey = 0x06,
    GetFlags            = 0x07,
    GetGameData         = 0x08,
    PressButtons        = 0x10,
    ReleaseButtons      = 0x11,
    SetLockstep         = 0x12,
    StepInput           = 0x13,
    HoldButtons         = 0x14,
    QueuePressButtons   = 0x15,
    PressAnalog         = 0x16,
    ReadMemory          = 0x20,
    WriteMemory         = 0x21,
    WaitMemoryChanged   = 0x22,
    WaitMemoryEquals    = 0x23,
    ReadFramebuffer     = 0x30,
    ReadGPUState        = 0x31,
    ReadVRAM            = 0x32,
    ReadGTE             = 0x33,
    ReadSPUState        = 0x34,
    ReadSoundRAM        = 0x35,
    WaitVSyncCount      = 0x40,
    WaitHSyncCount      = 0x41,
    WaitHSyncReachLine  = 0x42,
};

/// Why a request is refused. Thrown.
struct Refusal {
    enum Code : p_half {
        MalformedPayload = 1,
        UnknownCommand   = 2,
        Timeout          = 3,
        InvalidArgument  = 4,
        Unavailable      = 5,
        TooLarge         = 6,
        Internal         = 7,
    };
    Code        code;
    std::string why;
};

/// Integers go with the highest byte first.
class Writer {
    public:
    std::vector<p_byte> bytes;

    template <typename T>
    void number(T value) {
        for (std::size_t i = sizeof(T); i-- != 0;)
            bytes.push_back(static_cast<p_byte>(value >> (8 * i)));
    }
    void append(std::span<const p_byte> more) {
        bytes.insert(bytes.end(), more.begin(), more.end());
    }
};

/// Takes a payload apart. Too short, or anything left over at the end(), is refused.
class Reader {
    public:
    explicit Reader(std::span<const p_byte> bytes) : left_(bytes) {
    }
    template <typename T>
    T number() {
        T value = 0;
        for (const p_byte byte : take(sizeof(T)))
            value = static_cast<T>(static_cast<std::uint64_t>(value) << 8 | byte);
        return value;
    }
    /// Bytes that mean nothing yet, and must be 0.
    void reserved(std::size_t count) {
        if (std::ranges::any_of(take(count), [](p_byte byte) { return byte != 0; }))
            throw Refusal{Refusal::MalformedPayload, "reserved bytes must be zero"};
    }
    std::span<const p_byte> rest() {
        return take(left_.size());
    }
    void end() const {
        if (!left_.empty())
            throw Refusal{Refusal::MalformedPayload, "the payload is too long"};
    }

    private:
    std::span<const p_byte> take(std::size_t count) {
        if (count > left_.size())
            throw Refusal{Refusal::MalformedPayload, "the payload is too short"};
        const auto taken = left_.first(count);
        left_            = left_.subspan(count);
        return taken;
    }
    std::span<const p_byte> left_;
};

p_word require(p_word value, const char *what) {
    if (value == 0)
        throw Refusal{Refusal::InvalidArgument, std::string(what) + " must not be zero"};
    return value;
}

/// What is held on a pad: buttons as in PadState, then the sticks.
PadState readPad(Reader &in) {
    PadState pad;
    pad.connected = true;
    pad.buttons   = in.number<p_half>();
    for (p_byte *axis : {&pad.leftX, &pad.leftY, &pad.rightX, &pad.rightY})
        *axis = in.number<p_byte>();
    return pad;
}

unsigned readPlayer(Reader &in) {
    const auto player = in.number<p_byte>();
    if (player != 1 && player != 2)
        throw Refusal{Refusal::InvalidArgument, "the player must be 1 or 2"};
    return player - 1u;
}

/// Whether there is something in all of the console's address space from @p address on.
bool inMemory(p_word address, p_word length) {
    struct Region {
        p_word start, size;
    };
    static constexpr std::array<Region, 4> kRegions = {{
        {0x00000000, SystemMemory::kRAMWindow},
        {0x1F000000, 0x00800400}, // expansion region and scratchpad
        {SystemMemory::kIOBase, SystemMemory::kIOEnd - SystemMemory::kIOBase},
        {0x1FC00000, 0x00080000},
    }};
    if (address >= 0xC0000000)
        return address == 0xFFFE0130 && length <= 4;
    const p_word physical = address & 0x1FFFFFFF;
    return std::ranges::any_of(kRegions, [&](const Region &region) {
        return physical - region.start < region.size && length <= region.size - (physical - region.start);
    });
}

/// The widest access that fits, so that registers are read and written as a program would.
unsigned widthAt(p_word address, p_word left) {
    return address % 4 == 0 && left >= 4 ? 4 : address % 2 == 0 && left >= 2 ? 2 : 1;
}

p_word readValue(SystemMemory &memory, p_word address, unsigned width) {
    return width == 4 ? memory.readWord(address) : width == 2 ? memory.readHalf(address) : memory.readByte(address);
}

} // namespace

class RemoteAccess::Server {
    public:
    explicit Server(PlaystationEnvironment &environment) : environment_(environment) {
#if defined(_WIN32)
        WSADATA data{};
        ready_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#endif
    }
    ~Server() {
        stop();
#if defined(_WIN32)
        if (ready_)
            WSACleanup();
#endif
    }

    void start(std::uint16_t port) {
        stop();
        if (port == 0 || !ready_)
            return;
        const Handle listener = listen(port);
        if (listener == kNone) {
            Logger::log("[remote] cannot listen on TCP port %u; another program may have it", unsigned{port});
            return;
        }
        Logger::log("[remote] listening on TCP port %u, on all interfaces", unsigned{port});
        running_ = true;
        thread_  = std::thread([this, listener] {
            serve(listener);
            closeHandle(listener);
        });
    }

    void stop() {
        running_ = false; // seen within some milliseconds
        {
            const std::lock_guard guard(clientMutex_);
            if (client_ != kNone)
                shutdown(client_, kBothWays);
        }
        if (thread_.joinable())
            thread_.join();
    }

    bool connected() const {
        const std::lock_guard guard(clientMutex_);
        return client_ != kNone;
    }

    // What game and client share
    mutable std::mutex              dataMutex;
    std::vector<p_byte>             executionData, gameData;
    std::array<p_byte, kFlags / 8>  flags{};

    private:
    using Clock = std::chrono::steady_clock;

    static Handle listen(std::uint16_t port) {
        const Handle listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == kNone)
            return kNone;
#if !defined(_WIN32) // there it would let two programs have the same port
        const int yes = 1;
        setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
#endif
        sockaddr_in address{};
        address.sin_family      = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        address.sin_port        = htons(port);
        if (bind(listener, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0 || ::listen(listener, 1) != 0) {
            closeHandle(listener);
            return kNone;
        }
        return listener;
    }

    void serve(Handle listener) {
        while (running_) {
            if (!readable(listener, std::chrono::milliseconds(20)))
                continue;
            const Handle client = accept(listener, nullptr, nullptr);
            if (client == kNone)
                continue;
#if defined(SO_NOSIGPIPE)
            const int yes = 1;
            setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
            {
                const std::lock_guard guard(clientMutex_);
                client_ = client;
            }
            while (running_ && answer(client)) {
            }
            // Nothing it was doing outlives it.
            environment_.controllers().clearRemoteState();
            environment_.setLockstep(false, [] { return false; });
            {
                const std::lock_guard guard(clientMutex_);
                client_ = kNone;
            }
            closeHandle(client);
        }
    }

    /// Takes a request and answers it. False when the connection is over.
    bool answer(Handle client) {
        std::array<p_byte, kHeader> header{};
        if (!receiveAll(client, header) || header[0] != kRequest || header[1] != kVersion || header[3] != 0)
            return false;
        const p_word length = Reader(std::span(header).subspan(8)).number<p_word>();
        if (length > kMostData)
            return false;
        std::vector<p_byte> payload(length);
        p_byte              end = 0;
        if (!receiveAll(client, payload) || !receiveAll(client, {&end, 1}) || end != kEnd)
            return false;

        Writer out;
        header[0] = kDone;
        try {
            Reader in(payload);
            execute(static_cast<Command>(header[2]), in, out);
        } catch (const Refusal &refusal) {
            header[0] = kRefused;
            out.bytes.clear();
            out.number(static_cast<p_half>(refusal.code));
            out.append({reinterpret_cast<const p_byte *>(refusal.why.data()), refusal.why.size()});
        } catch (const std::exception &error) {
            header[0] = kRefused;
            out.bytes = {0, Refusal::Internal};
            out.append({reinterpret_cast<const p_byte *>(error.what()), std::string_view(error.what()).size()});
        }
        Writer size;
        size.number(static_cast<p_word>(out.bytes.size()));
        std::ranges::copy(size.bytes, header.begin() + 8);
        std::vector<p_byte> response(header.begin(), header.end());
        response.insert(response.end(), out.bytes.begin(), out.bytes.end());
        response.push_back(kEnd);
        return sendAll(client, response);
    }

    // ── Waiting ──────────────────────────────────────────────────────────────

    /// Until when a command may wait. Also ends when the client leaves.
    struct Limit {
        const Server     &server;
        Clock::time_point until;

        bool operator()() const {
            return server.running_ && Clock::now() < until && !server.clientLeft();
        }
    };
    Limit limit(p_word milliseconds) const {
        return {*this, Clock::now() + std::chrono::milliseconds(milliseconds)};
    }
    Limit readTimeout(Reader &in) const {
        return limit(require(in.number<p_word>(), "the timeout"));
    }
    bool clientLeft() const {
        // Only this thread changes client_. One that has sent its next request already
        // is still there.
        char byte = 0;
        return readable(client_, std::chrono::microseconds(0)) && recv(client_, &byte, 1, MSG_PEEK) <= 0;
    }
    [[noreturn]] static void timedOut(const char *what) {
        throw Refusal{Refusal::Timeout, std::string("timed out ") + what};
    }

    // ── Commands ─────────────────────────────────────────────────────────────

    void execute(Command command, Reader &in, Writer &out) {
        switch (command) {
            case Command::Ping: in.end(); return;
            case Command::RestartGame: {
                const p_word timeout = require(in.number<p_word>(), "the timeout");
                in.end();
                if (!environment_.restart(timeout))
                    timedOut("restarting the game");
                return;
            }
            case Command::GetGameUptime:
                in.end();
                out.number(environment_.gameUptimeMilliseconds());
                return;
            case Command::GetGameUptimeFrames:
                in.end();
                out.number(environment_.gameUptimeFrames());
                return;
            case Command::GetExecutionData:
            case Command::GetGameData: {
                in.end();
                const std::lock_guard guard(dataMutex);
                out.append(command == Command::GetGameData ? gameData : executionData);
                return;
            }
            case Command::SetExecutionData: {
                const auto            data = in.rest();
                const std::lock_guard guard(dataMutex);
                executionData.assign(data.begin(), data.end());
                return;
            }
            case Command::GetFlags: {
                in.end();
                const std::lock_guard guard(dataMutex);
                out.append(flags);
                return;
            }
            case Command::TriggerOptionHotkey: optionHotkey(in); return;
            case Command::PressButtons:        pressButtons(in); return;
            case Command::ReleaseButtons:
                in.end();
                environment_.controllers().clearRemoteState();
                return;
            case Command::HoldButtons: {
                const PadState first = readPad(in), second = readPad(in);
                in.end();
                const auto lock = environment_.scheduler().lock(); // both from the same frame on
                environment_.controllers().setRemoteState(0, first);
                environment_.controllers().setRemoteState(1, second);
                return;
            }
            case Command::QueuePressButtons: {
                const unsigned player = readPlayer(in);
                in.reserved(1);
                const PadState pad    = readPad(in);
                const p_word   frames = require(in.number<p_word>(), "the number of frames");
                in.end();
                out.number(environment_.controllers().queueRemotePress(player, pad, frames));
                return;
            }
            case Command::PressAnalog: {
                const unsigned player = readPlayer(in);
                in.end();
                const auto lock = environment_.scheduler().lock();
                environment_.pad(player).pressAnalog();
                return;
            }
            case Command::SetLockstep: {
                const auto enabled = in.number<p_byte>();
                in.reserved(3);
                const Limit goOn = readTimeout(in);
                in.end();
                if (enabled > 1)
                    throw Refusal{Refusal::InvalidArgument, "lockstep is 0 or 1"};
                environment_.controllers().clearRemoteState();
                if (!environment_.setLockstep(enabled != 0, goOn))
                    timedOut("waiting for the end of the frame");
                return;
            }
            case Command::StepInput:          stepInput(in, out); return;
            case Command::ReadMemory:         readMemory(in, out); return;
            case Command::WriteMemory:        writeMemory(in); return;
            case Command::WaitMemoryChanged:
            case Command::WaitMemoryEquals:   waitMemory(command, in, out); return;
            case Command::ReadFramebuffer:    readFramebuffer(in, out); return;
            case Command::ReadGPUState:       readGPUState(in, out); return;
            case Command::ReadVRAM:           readVRAM(in, out); return;
            case Command::ReadGTE:            readGTE(in, out); return;
            case Command::ReadSPUState:       readSPUState(in, out); return;
            case Command::ReadSoundRAM:       readSoundRAM(in, out); return;
            case Command::WaitVSyncCount: {
                const p_word count = require(in.number<p_word>(), "the count");
                const Limit  goOn  = readTimeout(in);
                in.end();
                waitForFrame(environment_.gameUptimeFrames() + count, goOn);
                return;
            }
            case Command::WaitHSyncCount:
            case Command::WaitHSyncReachLine: waitHSync(command, in); return;
        }
        throw Refusal{Refusal::UnknownCommand, "there is no such command"};
    }

    void optionHotkey(Reader &in) {
        const auto key = in.number<p_byte>();
        in.end();
        if (key < 0x20 || key > 0x7E)
            throw Refusal{Refusal::InvalidArgument, "the key must be a printable ASCII character"};
        PlaystationEnvironment::OptionHotkeyCode code;
        code.keyboardKey = static_cast<SDL_Keycode>(key >= 'A' && key <= 'Z' ? key + 0x20 : key);
        if (!environment_.pressOptionHotkey(code, limit(2000)))
            timedOut("waiting for the main thread");
    }

    void waitForFrame(std::uint64_t frame, const Limit &goOn) {
        std::uint64_t last = environment_.gameUptimeFrames();
        const bool    came = environment_.waitFor([&] {
            const std::uint64_t now = environment_.gameUptimeFrames();
            if (now < last) // the player has restarted the game
                throw Refusal{Refusal::Unavailable, "the game was restarted"};
            last = now;
            return now >= frame;
        }, goOn);
        if (!came)
            timedOut("waiting for VBlank");
    }

    void pressButtons(Reader &in) {
        const PadState first = readPad(in), second = readPad(in);
        const p_word   frames = require(in.number<p_word>(), "the number of frames");
        const Limit    goOn   = readTimeout(in);
        in.end();
        Controllers &controllers = environment_.controllers();
        struct Release {
            Controllers &controllers;
            ~Release() {
                controllers.clearRemoteState();
            }
        } release{controllers};
        std::uint64_t end = 0;
        {
            const auto lock = environment_.scheduler().lock(); // both from the same frame on
            controllers.clearRemoteState();
            end = controllers.queueRemotePress(0, first, frames);
            controllers.queueRemotePress(1, second, frames);
        }
        waitForFrame(end, goOn);
    }

    void stepInput(Reader &in, Writer &out) {
        const PadState first = readPad(in), second = readPad(in);
        const auto     held    = in.number<p_word>();
        const p_word   total   = require(in.number<p_word>(), "the number of frames");
        const auto     address = in.number<p_word>(), length = in.number<p_word>();
        const Limit    goOn    = readTimeout(in);
        in.end();
        if (held > total)
            throw Refusal{Refusal::InvalidArgument, "more frames held than there are"};
        checkRange(address, length);
        if (!environment_.lockstep())
            throw Refusal{Refusal::Unavailable, "lockstep is off"};
        Controllers &controllers = environment_.controllers();
        controllers.clearRemoteState();
        if (held != 0) {
            controllers.setRemoteState(0, first);
            controllers.setRemoteState(1, second);
        }
        for (p_word frame = 0; frame < total; ++frame) {
            if (frame == held)
                controllers.clearRemoteState();
            if (!environment_.stepFrame(goOn)) {
                controllers.clearRemoteState();
                timedOut("while stepping");
            }
        }
        controllers.clearRemoteState();
        out.number(environment_.gameUptimeFrames());
        copyMemory(address, length, out);
    }

    // ── Memory ───────────────────────────────────────────────────────────────

    static void checkRange(p_word address, p_word length) {
        if (!inMemory(address, length))
            throw Refusal{Refusal::InvalidArgument, "that is not all memory"};
    }

    void copyMemory(p_word address, p_word length, Writer &out) {
        SystemMemory &memory = environment_.memory();
        const p_word  end    = address + length;
        while (address != end) {
            const unsigned width = widthAt(address, end - address);
            const p_word   value = readValue(memory, address, width);
            for (unsigned i = 0; i < width; ++i)
                out.bytes.push_back(static_cast<p_byte>(value >> (8 * i)));
            address += width;
        }
    }

    void readMemory(Reader &in, Writer &out) {
        const auto address = in.number<p_word>(), length = in.number<p_word>();
        in.end();
        checkRange(address, length);
        out.bytes.reserve(length);
        copyMemory(address, length, out);
    }

    void writeMemory(Reader &in) {
        auto       address = in.number<p_word>();
        const auto data    = in.rest();
        checkRange(address, static_cast<p_word>(data.size()));
        SystemMemory &memory = environment_.memory();
        for (std::size_t at = 0; at < data.size();) {
            const unsigned width = widthAt(address, static_cast<p_word>(data.size() - at));
            p_word         value = 0;
            for (unsigned i = 0; i < width; ++i)
                value |= p_word{data[at + i]} << (8 * i);
            if (width == 4)
                memory.writeWord(address, value);
            else if (width == 2)
                memory.writeHalf(address, static_cast<p_half>(value));
            else
                memory.writeByte(address, static_cast<p_byte>(value));
            at += width;
            address += width;
        }
    }

    void waitMemory(Command command, Reader &in, Writer &out) {
        const auto     address = in.number<p_word>();
        const unsigned width   = in.number<p_byte>();
        in.reserved(3);
        p_word expected = 0, mask = 0xFFFFFFFF;
        if (command == Command::WaitMemoryEquals) {
            expected = in.number<p_word>();
            mask     = in.number<p_word>();
        }
        const Limit goOn = readTimeout(in);
        in.end();
        if ((width != 1 && width != 2 && width != 4) || address % width != 0)
            throw Refusal{Refusal::InvalidArgument, "the width must be 1, 2 or 4, and the address a multiple of it"};
        checkRange(address, width);
        if (command == Command::WaitMemoryEquals && width != 4 && ((expected | mask) >> (8 * width)) != 0)
            throw Refusal{Refusal::InvalidArgument, "the expected value or the mask is wider than that"};
        SystemMemory &memory = environment_.memory();
        const p_word  before = readValue(memory, address, width);
        p_word        value  = before;
        const bool    came   = environment_.waitFor([&] {
            value = readValue(memory, address, width);
            return command == Command::WaitMemoryEquals ? ((value ^ expected) & mask) == 0 : value != before;
        }, goOn);
        if (!came)
            timedOut("waiting for memory");
        out.number(value);
    }

    // ── Hardware ─────────────────────────────────────────────────────────────

    void readFramebuffer(Reader &in, Writer &out) {
        in.end();
        const Picture picture = environment_.nextPicture(limit(100));
        out.number(static_cast<p_half>(picture.width));
        out.number(static_cast<p_half>(picture.height));
        out.number(static_cast<p_half>(picture.width * 3));
        out.number(p_byte{1}); // red, green, blue, 8 bits each
        out.number(p_byte{0});
        out.bytes.reserve(out.bytes.size() + picture.pixels.size() * 3);
        for (const std::uint32_t pixel : picture.pixels)
            for (const int shift : {16, 8, 0})
                out.bytes.push_back(static_cast<p_byte>(pixel >> shift));
    }

    void readGPUState(Reader &in, Writer &out) {
        in.end();
        const auto lock = environment_.scheduler().lock();
        environment_.scheduler().sync();
        const GPU             &gpu      = environment_.gpu();
        const VideoTiming     &video    = environment_.videoTiming();
        const GPU::DisplayArea area     = gpu.displayArea();
        const GPU::Settings    settings = gpu.settings();
        const DrawSettings    &draw     = gpu.drawSettings();
        out.number(gpu.status());
        for (const unsigned value : {area.x, area.y, area.width, area.height})
            out.number(static_cast<p_half>(value));
        out.number(static_cast<p_half>(video.line()));
        out.number(static_cast<p_half>(video.linesPerFrame()));
        const auto &mode = video.mode();
        out.number(static_cast<p_byte>((area.enabled ? 1 : 0) | (area.trueColor ? 2 : 0) | (mode.interlaced ? 4 : 0) |
                                       (video.oddField() ? 8 : 0) | (mode.standard == VideoStandard::PAL ? 16 : 0) |
                                       (video.inVBlank() ? 32 : 0)));
        out.number(p_byte{0});
        for (const int value : {draw.left, draw.top, draw.right, draw.bottom, draw.offsetX, draw.offsetY})
            out.number(static_cast<p_half>(value));
        for (const p_word word : settings.drawing)
            out.number(word);
        for (const p_word word : {settings.start, settings.across, settings.down, settings.mode})
            out.number(word);
    }

    void readVRAM(Reader &in, Writer &out) {
        const unsigned x = in.number<p_half>(), y = in.number<p_half>();
        const unsigned width = in.number<p_half>(), height = in.number<p_half>();
        in.end();
        if (x + width > VRAM::kWidth || y + height > VRAM::kHeight)
            throw Refusal{Refusal::InvalidArgument, "VRAM is 1024 by 512 pixels"};
        out.bytes.reserve(std::size_t{2} * width * height);
        const auto  lock = environment_.scheduler().lock();
        const VRAM &vram = environment_.gpu().vram();
        for (unsigned row = y; row < y + height; ++row)
            for (unsigned column = x; column < x + width; ++column) {
                const p_half pixel = vram.at(column, row);
                out.bytes.push_back(static_cast<p_byte>(pixel));
                out.bytes.push_back(static_cast<p_byte>(pixel >> 8));
            }
    }

    void readGTE(Reader &in, Writer &out) {
        const Limit goOn = readTimeout(in);
        in.end();
        GTE gte;
        if (!environment_.copyGTE(gte, goOn))
            timedOut("waiting for the program to call pace()");
        for (unsigned i = 0; i < 32; ++i)
            out.number(gte.readData(i));
        for (unsigned i = 0; i < 32; ++i)
            out.number(gte.readControl(i));
    }

    void readSPUState(Reader &in, Writer &out) {
        in.end();
        const auto lock = environment_.scheduler().lock();
        environment_.scheduler().sync();
        const SPU::State state = environment_.spu().state();
        for (const p_half value : state.registers)
            out.number(value);
        for (const SPU::State::Voice &voice : state.voices) {
            out.number(voice.address);
            out.number(voice.phase);
            for (int i = 0; i < 3; ++i)
                out.number(p_byte{0});
        }
    }

    void readSoundRAM(Reader &in, Writer &out) {
        const auto address = in.number<p_word>(), length = in.number<p_word>();
        in.end();
        if (address > SPU::kRAMSize || length > SPU::kRAMSize - address)
            throw Refusal{Refusal::InvalidArgument, "sound RAM has 512 KiB"};
        const auto lock = environment_.scheduler().lock();
        environment_.spu().update();
        const auto ram = environment_.spu().ram();
        out.bytes.reserve(length);
        for (p_word at = address; at < address + length; ++at)
            out.bytes.push_back(static_cast<p_byte>(ram[at / 2] >> (8 * (at & 1))));
    }

    void waitHSync(Command command, Reader &in) {
        p_word count = 0, line = 0;
        if (command == Command::WaitHSyncCount) {
            count = require(in.number<p_word>(), "the count");
        } else {
            line = in.number<p_half>();
            in.reserved(2);
        }
        const Limit goOn = readTimeout(in);
        in.end();
        const auto now = [this] {
            environment_.scheduler().sync();
            return environment_.videoTiming().hblanksUntil(environment_.scheduler().now());
        };
        std::uint64_t until = 0;
        {
            const auto lock = environment_.scheduler().lock();
            until           = now() + count;
            if (command == Command::WaitHSyncReachLine) {
                const VideoTiming &video = environment_.videoTiming();
                const unsigned     lines = video.linesPerFrame();
                if (line >= lines)
                    throw Refusal{Refusal::InvalidArgument, "the picture does not have that line"};
                const unsigned away = (line + lines - video.line()) % lines;
                until += away == 0 ? lines : away;
            }
        }
        const bool came = environment_.waitFor([&] {
            const auto lock = environment_.scheduler().lock();
            return now() >= until;
        }, goOn);
        if (!came)
            timedOut("waiting for HBlank");
    }

    PlaystationEnvironment &environment_;
    std::atomic<bool>       running_{false};
    std::thread             thread_;
    mutable std::mutex      clientMutex_;
    Handle                  client_ = kNone; ///< only thread_ changes it
    bool                    ready_  = true;
};

RemoteAccess::RemoteAccess(PlaystationEnvironment &environment) : server_(std::make_unique<Server>(environment)) {
}
RemoteAccess::~RemoteAccess() = default;

void RemoteAccess::start(std::uint16_t port) {
    server_->start(port);
}
void RemoteAccess::stop() {
    server_->stop();
}
bool RemoteAccess::clientConnected() const {
    return server_->connected();
}

bool RemoteAccess::setExecutionData(std::span<const p_byte> data) {
    if (data.size() > kMostData)
        return false;
    const std::lock_guard guard(server_->dataMutex);
    server_->executionData.assign(data.begin(), data.end());
    return true;
}
std::vector<p_byte> RemoteAccess::executionData() const {
    const std::lock_guard guard(server_->dataMutex);
    return server_->executionData;
}
bool RemoteAccess::setGameData(std::span<const p_byte> data) {
    if (data.size() > kMostData)
        return false;
    const std::lock_guard guard(server_->dataMutex);
    server_->gameData.assign(data.begin(), data.end());
    return true;
}
std::vector<p_byte> RemoteAccess::gameData() const {
    const std::lock_guard guard(server_->dataMutex);
    return server_->gameData;
}
bool RemoteAccess::setFlag(std::size_t index, bool value) {
    if (index >= kFlags)
        return false;
    const std::lock_guard guard(server_->dataMutex);
    const auto            bit = static_cast<p_byte>(1u << (index % 8));
    p_byte               &byte = server_->flags[index / 8];
    byte                       = static_cast<p_byte>(value ? byte | bit : byte & ~bit);
    return true;
}
bool RemoteAccess::flag(std::size_t index) const {
    const std::lock_guard guard(server_->dataMutex);
    return index < kFlags && (server_->flags[index / 8] >> (index % 8) & 1) != 0;
}
std::array<p_byte, RemoteAccess::kFlags / 8> RemoteAccess::flags() const {
    const std::lock_guard guard(server_->dataMutex);
    return server_->flags;
}
