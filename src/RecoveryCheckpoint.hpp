#pragma once

#include "LanLobby.hpp"
#include <array>

// This is never the client-facing replica. During replication only the host
// and its single designated successor hold these private values.
struct RecoveryGame
{
    StartingColonyDraft draft;
    std::optional<MatchTurnController> turn;
    HostResourceReserve reserve;
    PublicMatchSetup view;
};

struct RecoverySeat
{
    std::string key;
    std::uint64_t lastAction = 0;
    int skippedTurn = 0;
};

struct RecoveryCheckpoint
{
    RecoveryGame game;
    std::array<RecoverySeat, LanLobby::maxPlayers> seats{};
    std::uint32_t publicSeed = 0, encounterSeed = 0;
    std::uint64_t epoch = 0;
    unsigned offline = 0;
    int paused = 0;
    bool waiting = false;
};

struct RecoveryCodec
{
    static std::string write(const RecoveryCheckpoint&, const std::string& viewJson);
    static RecoveryCheckpoint read(std::istream&, const board::BoardDefinition&, const board::BoardTopology&,
        const StartingColonyDraft& confirmed, const GameSettings&, const ResolvedMatchSetup&,
        const PublicMatchSetup& view, const std::string& viewJson);
};
