#include "StartingPlacement.hpp"
#include "board/BoardTopology.hpp"
#include "board/BoardValidator.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <set>

std::vector<board::VertexCoord> startingLaunchSites(const board::BoardDefinition& definition,
    const board::BoardTopology& topology, board::VertexCoord spaceport)
{
    return spaceportLaunchSites(definition, topology, spaceport);
}

std::vector<board::VertexCoord> spaceportLaunchSites(const board::BoardDefinition& definition,
    const board::BoardTopology& topology, board::VertexCoord spaceport)
{
    const auto* port = topology.findNode(spaceport);
    if (!port) return {};
    std::set<board::VertexCoord> centers;
    const board::BoardNode* owner = nullptr;
    for (const auto& sector : definition.sectors)
    {
        centers.insert(sector.node);
        const auto* center = topology.findNode(sector.node);
        if (!center || center->hexes.size() != 3
            || std::find(port->neighbors.begin(), port->neighbors.end(), center->id) == port->neighbors.end()) continue;
        const auto shared = std::count_if(port->hexes.begin(), port->hexes.end(), [&](auto hex) {
            return std::find(center->hexes.begin(), center->hexes.end(), hex) != center->hexes.end();
        });
        if (shared != 2) continue;
        if (owner) return {}; // Ambiguous overlapping planetary systems.
        owner = center;
    }
    if (!owner || centers.contains(spaceport)) return {};
    std::vector<board::VertexCoord> result;
    for (auto neighbor : port->neighbors)
    {
        const auto& node = topology.nodes()[neighbor];
        if (neighbor != owner->id && !centers.contains(node.coord)) result.push_back(node.coord);
    }
    std::sort(result.begin(), result.end());
    return result;
}

StartingPlacementResult calculateStartingPlacementPlan(const board::BoardDefinition& definition,
    const GameSettings& settings, int playerCount)
{
    StartingPlacementResult result;
    result.mode = settings.startingPlacementMode;
    result.playerCount = playerCount;
    const auto fail = [&](std::string error) {
        result.error = std::move(error);
        return result;
    };
    if (!validGameSettings(settings)) return fail("Invalid placement mode or numeric match settings.");
    for (const auto& issue : board::BoardValidator::validate(definition))
        if (issue.severity == board::Severity::Error) return fail("Invalid starting board: " + issue.message);

    const board::BoardTopology topology(definition);
    std::set<board::VertexCoord> centers;
    for (const auto& sector : definition.sectors) centers.insert(sector.node);
    std::set<board::VertexCoord> sites;
    for (const auto& sector : definition.sectors)
    {
        if (sector.type != board::SectorType::StartingPlanet) continue;
        ++result.startingSectorCount;
        const auto* center = topology.findNode(sector.node);
        if (!center || center->hexes.size() != 3) return fail("Starting sectors require three planet hexes.");
        int sectorSites = 0;
        // neighbors contains only ordinary board edges, never special connections.
        for (const auto id : center->neighbors)
        {
            const auto& node = topology.nodes()[id];
            const auto shared = std::count_if(node.hexes.begin(), node.hexes.end(), [&](auto hex) {
                return std::find(center->hexes.begin(), center->hexes.end(), hex) != center->hexes.end();
            });
            if (shared != 2 || centers.contains(node.coord)) continue;
            if (!sites.insert(node.coord).second) return fail("Starting sectors contain duplicate colony sites.");
            ++sectorSites;
        }
        if (sectorSites != 3) return fail("Each starting sector must have three distinct ordinary colony sites.");
    }
    result.sites.assign(sites.begin(), sites.end());
    if (sites.empty()) return fail("This board has no eligible starting colony sites.");
    if (playerCount < 2 || playerCount > 6) return fail("Starting setup requires 2 to 6 connected players.");
    const auto launchable = std::count_if(sites.begin(), sites.end(), [&](auto site) {
        return !startingLaunchSites(definition, topology, site).empty();
    });
    if (launchable < playerCount)
        return fail("Setup error: too few starting colonies have outward ship launch sites.");
    const auto capacity = static_cast<int>(sites.size()); // BoardValidator bounds board size.
    switch (settings.startingPlacementMode)
    {
    case StartingPlacementMode::Classic:
        result.roundsPerPlayer = playerCount <= 4 ? 3 : 2;
        break;
    case StartingPlacementMode::FillEvenly:
        if (capacity % playerCount != 0)
            return fail("Fill Evenly requires the starting sites to divide equally among "
                + std::to_string(playerCount) + " players.");
        result.roundsPerPlayer = capacity / playerCount;
        break;
    case StartingPlacementMode::CustomRounds:
        result.roundsPerPlayer = settings.customStartingPlacementRounds;
        break;
    }
    const auto total = static_cast<std::int64_t>(playerCount) * result.roundsPerPlayer;
    if (total > std::numeric_limits<int>::max()) return fail("Starting placement count exceeds the integer limit.");
    result.totalPlacements = static_cast<int>(total);
    if (total > capacity)
        return fail(std::string(startingPlacementModeName(result.mode)) + " setup requires "
            + std::to_string(total) + " colony sites, but this board has " + std::to_string(capacity) + ".");
    result.unusedSites = capacity - result.totalPlacements;
    result.projectedStartingVictoryPoints = result.roundsPerPlayer + 1 + (playerCount >= 5 ? 1 : 0);
    if (result.roundsPerPlayer == 1)
        result.warnings.emplace_back("Upgrading the only colony would leave no ordinary starting colonies.");
    if (result.projectedStartingVictoryPoints >= settings.victoryPointsToWin)
        result.warnings.emplace_back("Estimated starting victory points meet or exceed the victory target.");
    result.valid = true;
    return result;
}
