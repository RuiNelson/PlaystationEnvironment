#pragma once

#include "data_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

class PlaystationEnvironment;

/**
 * @brief The TCP server through which other programs watch and drive the console:
 *        tests, tools and automatic players.
 *
 * One client at a time, which sends a request and gets an answer; nothing is sent
 * unasked. docs/remote-access-protocol.md describes the format, and python/ has a
 * client.
 *
 * It listens on all network interfaces and asks nobody who they are: whoever can
 * reach the port can read and change everything in the console, though nothing else
 * on the host. PlaystationEnvironment::setRemotePort(0) turns it off.
 *
 * All functions may be called from any thread.
 */
class RemoteAccess {
    public:
    static constexpr std::uint16_t kDefaultPort = 6970;
    static constexpr std::size_t   kMostData    = 16u * 1024u * 1024u;
    static constexpr std::size_t   kFlags       = 1024;

    explicit RemoteAccess(PlaystationEnvironment &environment);
    ~RemoteAccess();

    RemoteAccess(const RemoteAccess &)            = delete;
    RemoteAccess &operator=(const RemoteAccess &) = delete;

    /// boot() starts and stops it. Port 0 does nothing.
    void start(std::uint16_t port);
    void stop();

    bool clientConnected() const;

    // What the game and its client tell each other is theirs to define. All of it
    // stays across restarts and connections.

    /// Written by the client, and by the game if it likes. False when it is more than
    /// kMostData.
    bool                setExecutionData(std::span<const p_byte> data);
    std::vector<p_byte> executionData() const;
    /// Written by the game only.
    bool                setGameData(std::span<const p_byte> data);
    std::vector<p_byte> gameData() const;
    /// Set by the game only. False when there is no such flag.
    bool setFlag(std::size_t index, bool value);
    bool flag(std::size_t index) const;
    /// Flag n is bit n % 8 of byte n / 8.
    std::array<p_byte, kFlags / 8> flags() const;

    private:
    class Server;
    std::unique_ptr<Server> server_;
};
