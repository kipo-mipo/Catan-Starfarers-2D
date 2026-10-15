#include "BoardState.hpp"
#include <algorithm>

int BoardState::colonyCount(int playerId) const
{
    return static_cast<int>(std::count_if(colonies_.begin(), colonies_.end(),
        [playerId](const auto& entry) { return entry.second.ownerPlayerId == playerId; }));
}
