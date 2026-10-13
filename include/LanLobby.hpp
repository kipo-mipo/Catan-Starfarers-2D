#pragma once

#include "GameSettings.hpp"
#include "GameTypes.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct LobbyPlayer
{
    int id = 0;
    std::string name = "Player";
    PlayerColor color{255, 255, 255};
    bool operator==(const LobbyPlayer&) const = default;
};

// LAN transport, host-owned membership and settings. No SDL or gameplay logic.
class LanLobby
{
public:
    static constexpr int minPlayers = 2;
    static constexpr int maxPlayers = 6;
    static constexpr std::uint16_t defaultDiscoveryPort = 45873;
    enum class State { Idle, Searching, Connecting, Hosting, Joined, Error };

    explicit LanLobby(std::uint16_t discoveryPort = defaultDiscoveryPort);
    ~LanLobby();
    LanLobby(const LanLobby&) = delete;
    LanLobby& operator=(const LanLobby&) = delete;

    void begin();
    void leave();
    void update(); // Nonblocking; call once per frame.
    bool startMatch();
    // Only the host may change settings, and only before starting a match.
    bool setSettings(const GameSettings& settings);
    const GameSettings& settings() const;
    bool canStart() const;
    bool matchStarted() const;
    State state() const;
    int localPlayerId() const;
    std::vector<int> players() const;
    std::vector<LobbyPlayer> roster() const;
    // Names use the current ASCII font, up to 24 characters. Preferences survive leave/rejoin.
    static constexpr std::size_t maxNameLength = 24;
    bool setIdentity(const std::string& name, PlayerColor color);
    const std::string& status() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
