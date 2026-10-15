#pragma once

#include "GameSettings.hpp"
#include "board/BoardDefinition.hpp"

// Setup instructions only. Coordinates remain stable across topology rebuilds.
struct StartingPlacementResult
{
    bool valid = false;
    StartingPlacementMode mode = StartingPlacementMode::Classic;
    int playerCount = 0;
    int startingSectorCount = 0;
    std::vector<board::VertexCoord> sites;
    int roundsPerPlayer = 0;
    int totalPlacements = 0;
    int unusedSites = 0;
    int projectedStartingVictoryPoints = 0; // Preview assumes one future spaceport upgrade.
    std::string error;
    std::vector<std::string> warnings;
    bool operator==(const StartingPlacementResult&) const = default;
};

StartingPlacementResult calculateStartingPlacementPlan(const board::BoardDefinition& definition,
    const GameSettings& settings, int playerCount);
