#pragma once

#include "GameSettings.hpp"
#include "board/BoardDefinition.hpp"
#include "board/BoardTopology.hpp"

// Ordinary outward neighbors of a planetary colony site. No wormhole edges.
std::vector<board::VertexCoord> spaceportLaunchSites(const board::BoardDefinition& definition,
    const board::BoardTopology& topology, board::VertexCoord spaceport);
std::vector<board::VertexCoord> startingLaunchSites(const board::BoardDefinition& definition,
    const board::BoardTopology& topology, board::VertexCoord spaceport);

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
    int projectedStartingVictoryPoints = 0; // One spaceport upgrade plus starting fame medals.
    std::string error;
    std::vector<std::string> warnings;
    bool operator==(const StartingPlacementResult&) const = default;
};

StartingPlacementResult calculateStartingPlacementPlan(const board::BoardDefinition& definition,
    const GameSettings& settings, int playerCount);
