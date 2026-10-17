#pragma once

#include "board/HexCoord.hpp"
#include "GameTypes.hpp"
#include <map>

enum class SettlementType { Colony, Spaceport };
struct Settlement
{
    int ownerPlayerId = 0; // Stable LAN roster ID, never a vector index.
    SettlementType type = SettlementType::Colony;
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
    bool operator==(const BoardState&) const = default;
private:
    friend class StartingColonyDraft;
    std::map<board::VertexCoord, Settlement> settlements_;
    std::map<std::uint32_t, Ship> ships_;
};
