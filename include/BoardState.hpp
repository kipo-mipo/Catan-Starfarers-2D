#pragma once

#include "board/HexCoord.hpp"
#include <map>

enum class SettlementType { Colony }; // Future upgrades retain the node and owner.
struct Settlement
{
    int ownerPlayerId = 0; // Stable LAN roster ID, never a vector index.
    SettlementType type = SettlementType::Colony;
    bool operator==(const Settlement&) const = default;
};

class BoardState
{
public:
    const std::map<board::VertexCoord, Settlement>& colonies() const { return colonies_; }
    bool occupied(board::VertexCoord node) const { return colonies_.contains(node); }
    int colonyCount(int playerId) const;
    bool operator==(const BoardState&) const = default;
private:
    friend class StartingColonyDraft;
    std::map<board::VertexCoord, Settlement> colonies_;
};
