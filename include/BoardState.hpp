#pragma once

#include "board/HexCoord.hpp"
#include "GameTypes.hpp"
#include <map>
#include <optional>
#include <vector>

// Permanent, bounded provenance: each record belongs to a physical colony piece.
struct ColonyFounding
{
    Ship ship;
    int turn = 0;
    int arrivalTurn = 0;
    std::uint64_t revision = 0;
    bool operator==(const ColonyFounding&) const = default;
};

enum class SettlementType { Colony, Spaceport };
struct Settlement
{
    int ownerPlayerId = 0; // Stable LAN roster ID, never a vector index.
    SettlementType type = SettlementType::Colony;
    std::optional<ColonyFounding> founding;
    bool operator==(const Settlement&) const = default;
};

class BoardState
{
public:
    const std::map<board::VertexCoord, Settlement>& settlements() const { return settlements_; }
    bool occupied(board::VertexCoord node) const { return settlements_.contains(node); }
    int colonyCount(int playerId) const;
    int spaceportCount(int playerId) const;
    int settlementCount(int playerId) const;
    const std::map<std::uint32_t, Ship>& ships() const { return ships_; }
    const Ship* findShip(std::uint32_t id) const;
    const Ship* shipAt(board::VertexCoord node) const;
    bool shipOccupied(board::VertexCoord node) const { return shipAt(node) != nullptr; }
    int shipCount(int playerId) const;
    int shipCount(int playerId, ShipType type) const;
    std::uint32_t nextShipId() const { return nextShipId_; }
    const ColonyFounding* founding(std::uint32_t shipId) const;
    const Ship* historicalShip(std::uint32_t id) const;
    std::vector<Ship> shipHistory() const;
    int foundedCount(int playerId = 0) const;
    bool operator==(const BoardState&) const = default;
private:
    friend class StartingColonyDraft;
    friend class MatchTurnController;
    friend struct ShipConstructionTestAccess; // Tests for future stock release without adding gameplay actions.
    friend struct FlightTestAccess;
    std::map<board::VertexCoord, Settlement> settlements_;
    std::map<std::uint32_t, Ship> ships_;
    std::uint32_t nextShipId_ = 1; // Never derived from active occupancy, even after future removal.
    void addShip(int owner, ShipType type, board::VertexCoord node, int turn = 0, std::uint64_t revision = 0);
};
