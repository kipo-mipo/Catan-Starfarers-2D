#pragma once
#include "GameTypes.hpp"
#include <array>
#include <numeric>

using ResourceHand = std::array<int, 5>; // ResourceCard enum order.
inline int handSize(const ResourceHand& hand) { return std::accumulate(hand.begin(), hand.end(), 0); }
inline constexpr std::array<int, 3> equipmentCaps{6, 5, 6}; // ShipUpgrade enum order.
enum class StartingBonus { Pending, Skipped, Booster, Freightpod, Cannon };

// Public state only. Board piece counts and victory points are derived, not copied.
struct MatchPlayerState
{
    int playerId = 0;
    std::array<int, 3> equipment{};
    int resourceCount = 0;
    int fameMedalPieces = 0;
    StartingBonus bonus = StartingBonus::Pending;
    int fameVictoryPoints() const { return fameMedalPieces / 2; }
    bool operator==(const MatchPlayerState&) const = default;
};
