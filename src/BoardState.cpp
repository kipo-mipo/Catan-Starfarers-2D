#include "BoardState.hpp"
#include <algorithm>

int BoardState::colonyCount(int playerId) const
{
    return static_cast<int>(std::count_if(settlements_.begin(), settlements_.end(),
        [playerId](const auto& entry) { return entry.second.ownerPlayerId == playerId
            && entry.second.type == SettlementType::Colony; }));
}

int BoardState::spaceportCount(int playerId) const
{
    return static_cast<int>(std::count_if(settlements_.begin(), settlements_.end(),
        [playerId](const auto& entry) { return entry.second.ownerPlayerId == playerId
            && entry.second.type == SettlementType::Spaceport; }));
}

int BoardState::settlementCount(int playerId) const
{
    return colonyCount(playerId) + spaceportCount(playerId);
}
