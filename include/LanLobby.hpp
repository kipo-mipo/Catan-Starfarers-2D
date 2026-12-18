#pragma once

#include "GameSettings.hpp"
#include "GameTypes.hpp"
#include "board/BoardDefinition.hpp"
#include "MatchSetup.hpp"
#include "StartingPlacement.hpp"
#include "StartingColonyDraft.hpp"
#include "MatchTurnController.hpp"

#include <cstdint>
#include <memory>
#include <optional>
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
    enum class State { Idle, Searching, Connecting, Hosting, Joined, Reconnecting, Error };

    using CatalogReader=SectorCatalog (*)(const std::filesystem::path&);
    explicit LanLobby(std::uint16_t discoveryPort = defaultDiscoveryPort,
                      std::filesystem::path catalogPath = "assets/sectors/starfarers_sector_catalog.json",
                      CatalogReader reader=SectorCatalogLoader::load);
    ~LanLobby();
    LanLobby(const LanLobby&) = delete;
    LanLobby& operator=(const LanLobby&) = delete;

    void setMobileDevice(bool mobile); // Before connecting. Desktop is preferred for backup duty.
    int hostPlayerId() const;
    int backupPlayerId() const;
    bool migrating() const;
    bool backupReady() const;
    void begin();
    void hostGame(); // Listen immediately, without election.
    void hostParty(); // The authority has no player seat. All players join over LAN.
    enum class Interface { Standard, Display, Controller };
    Interface interfaceMode() const;
    void joinDirect(const std::string& ipv4, const std::string& port);
    static constexpr const char* protocol = "CSF25";
    std::uint16_t listeningPort() const;
    const std::vector<std::string>& hostAddresses() const;
    const std::string& discoveryError() const;
    void leave();
    void suspend(); // Main thread, after an actual OS background transition.
    bool canRejoin() const;
    bool rejoining() const;
    bool rejoinLastLobby();
    bool connected(int player) const;
    int pausedFor() const; // Zero while running. Each absent seat needs its own decision.
    bool waiting() const;
    bool waitForPlayer();
    bool canSkipPlayer() const;
    bool skipPlayerTurn();
    bool returnToLobby(); // Host explicitly abandons a paused or completed match.
    void update();
    void update(float elapsedSeconds); // Nonblocking; call once per frame.
    bool startMatch(std::optional<std::uint32_t> fixedSeed = std::nullopt);
    const std::optional<PublicMatchSetup>& matchSetup() const;
    const std::string& setupError() const;
    // Only the host may change settings, and only before starting a match.
    bool setSettings(const GameSettings& settings);
    const GameSettings& settings() const;
    // Transfers the definition, never a host filesystem path. Invalid edits preserve the selection.
    static constexpr std::size_t maxBoardBytes = 2 * 1024 * 1024;
    bool setBoard(const board::BoardDefinition& definition);
    const std::optional<board::BoardDefinition>& selectedBoard() const;
    const std::string& boardError() const;
    bool canStart() const;
    StartingPlacementResult startingPlacementPlan() const;
    bool matchStarted() const;
    const std::optional<StartingColonyDraft>& colonyDraft() const;
    std::uint64_t matchId() const;
    bool requestColony(board::VertexCoord node);
    bool requestStartingSpaceport(board::VertexCoord node);
    bool requestStartingShip(ShipType type, board::VertexCoord node);
    bool requestStartingBonus(ShipUpgrade upgrade);
    bool requestSkipBonus();
    const std::optional<MatchTurnController>& turn() const;
    bool requestTurnAction(TurnAction action, int target = 0, const ResourceHand& discard = {});
    bool requestTurnAction(const TurnRequest&);
    bool placementPending() const;
    const std::string& placementError() const;
    State state() const;
    int localPlayerId() const;
    std::vector<int> players() const;
    std::vector<LobbyPlayer> roster() const;
    // Names use the current ASCII font, up to 24 characters. Preferences survive leave/rejoin.
    static constexpr std::size_t maxNameLength = 24;
    bool setIdentity(const std::string& name, PlayerColor color);
    const std::string& status() const;

private:
    enum class SetupAction { Colony, Spaceport, Ship, Bonus, Skip };
    bool requestSetupAction(SetupAction action, board::VertexCoord node = {}, int value = 0);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
