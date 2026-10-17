#include "BoardState.hpp"
#include <algorithm>

const Ship* BoardState::findShip(std::uint32_t id) const
{
    const auto found = ships_.find(id);
    return found == ships_.end() ? nullptr : &found->second;
}
const Ship* BoardState::shipAt(board::VertexCoord node) const
{
    for (const auto& [id, ship] : ships_)
        if (ship.position == node) return &ship;
    return nullptr;
}
int BoardState::shipCount(int playerId) const
{
    return static_cast<int>(std::count_if(ships_.begin(), ships_.end(),
        [playerId](const auto& entry) { return entry.second.ownerPlayerId == playerId; }));
}
int BoardState::shipCount(int playerId, ShipType type) const
{
    return static_cast<int>(std::count_if(ships_.begin(), ships_.end(),
        [=](const auto& entry) { return entry.second.ownerPlayerId == playerId && entry.second.type == type; }));
}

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
