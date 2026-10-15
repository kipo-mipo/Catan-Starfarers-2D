#pragma once

#include "board/HexCoord.hpp"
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
    bool operator==(const BoardState&) const = default;
private:
    friend class StartingColonyDraft;
    std::map<board::VertexCoord, Settlement> settlements_;
};
