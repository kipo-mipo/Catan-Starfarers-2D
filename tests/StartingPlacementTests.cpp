#include "StartingPlacement.hpp"
#include "board/BoardTopology.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>

void check(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}
board::BoardDefinition makeBoard(int count)
{
    board::BoardDefinition result;
    for (int i = 0; i < count; ++i)
    {
        board::BoardDefinition system;
        for (auto hex : {board::HexCoord{i * 10, 0}, {i * 10 + 1, 0}, {i * 10, 1}})
            system.hexes.push_back({hex});
        const board::BoardTopology topology(system);
        for (const auto& node : topology.nodes())
            if (node.hexes.size() == 3)
                result.sectors.push_back({node.coord, board::SectorType::StartingPlanet, board::StartingTags[i]});
        result.hexes.insert(result.hexes.end(), system.hexes.begin(), system.hexes.end());
    }
    return result;
}
int main()
{
    using Mode = StartingPlacementMode;
    struct Case { int sectors, players; Mode mode; int custom, expected; };
    const Case cases[]{
        {2,2,Mode::Classic,3,3}, {2,3,Mode::Classic,3,0},
        {2,3,Mode::FillEvenly,3,2}, {3,3,Mode::FillEvenly,3,3},
        {3,2,Mode::FillEvenly,3,0}, {4,3,Mode::FillEvenly,3,4},
        {4,4,Mode::FillEvenly,3,3}, {4,5,Mode::FillEvenly,3,0},
        {4,6,Mode::FillEvenly,3,2}, {4,3,Mode::CustomRounds,2,2},
        {4,3,Mode::CustomRounds,4,4}, {4,3,Mode::CustomRounds,5,0},
        {4,4,Mode::Classic,3,3}, {4,5,Mode::Classic,3,2}, {4,6,Mode::Classic,3,2},
        {2,6,Mode::CustomRounds,1,1}, {6,2,Mode::CustomRounds,9,9}};
    for (const auto& c : cases)
    {
        GameSettings settings;
        settings.startingPlacementMode = c.mode;
        settings.customStartingPlacementRounds = c.custom;
        const auto board = makeBoard(c.sectors);
        const auto p = calculateStartingPlacementPlan(board, settings, c.players);
        check(p.valid == (c.expected != 0), "Expected placement validity");
        check(p.startingSectorCount == c.sectors && p.sites.size() == c.sectors * 3, "Actual topology capacity");
        check(std::set<board::VertexCoord>(p.sites.begin(), p.sites.end()).size() == p.sites.size(), "Unique coordinates");
        if (!p.valid) { check(!p.error.empty(), "Invalid plan explains incompatibility"); continue; }
        check(p.roundsPerPlayer == c.expected && p.totalPlacements == c.players * c.expected, "Equal rounds and total");
        check(p.unusedSites == c.sectors * 3 - p.totalPlacements, "Unused sites");
        check(p.projectedStartingVictoryPoints == c.expected + 1 + (c.players >= 5 ? 1 : 0), "Projected victory points including fame");
        const board::BoardTopology topology(board);
        for (const auto& sector : board.sectors)
        {
            check(std::find(p.sites.begin(), p.sites.end(), sector.node) == p.sites.end(), "Exclude centers");
            const auto* center = topology.findNode(sector.node);
            // Independent expectation: pairwise planet corners share center + colony site.
            for (int a = 0; a < 3; ++a)
                for (int b = a + 1; b < 3; ++b)
                {
                    const auto first = board::corners(center->hexes[a]), second = board::corners(center->hexes[b]);
                    for (const auto corner : first)
                        if (corner != sector.node && std::find(second.begin(), second.end(), corner) != second.end())
                            check(std::find(p.sites.begin(), p.sites.end(), corner) != p.sites.end(), "Correct shared planet corner");
                }
        }
    }
    auto board = makeBoard(4);
    GameSettings settings;
    for (int value : {0, -1, maxCustomStartingPlacementRounds + 1, std::numeric_limits<int>::max()})
    {
        settings.customStartingPlacementRounds = value;
        check(!validGameSettings(settings) && !calculateStartingPlacementPlan(board, settings, 3).valid, "Invalid rounds rejected");
    }
    settings = {};
    settings.startingPlacementMode = static_cast<Mode>(99);
    check(!validGameSettings(settings) && !calculateStartingPlacementPlan(board, settings, 3).valid, "Invalid enum rejected");
    settings = {};
    settings.customStartingPlacementRounds = maxCustomStartingPlacementRounds;
    settings.startingPlacementMode = Mode::CustomRounds;
    check(validGameSettings(settings) && !calculateStartingPlacementPlan(board, settings, 6).valid,
        "Transport upper bound is structurally valid but fails capacity safely");
    settings = {};
    for (int count : {0, 1, 7, std::numeric_limits<int>::max()})
        check(!calculateStartingPlacementPlan(board, settings, count).valid, "Invalid player counts rejected");
    settings.startingPlacementMode = Mode::CustomRounds;
    settings.customStartingPlacementRounds = 4;
    settings.victoryPointsToWin = 5;
    const auto saved = settings;
    check(calculateStartingPlacementPlan(board, settings, 3).valid, "Custom four fits three players");
    check(!calculateStartingPlacementPlan(board, settings, 4).valid, "Join can invalidate setup");
    check(!calculateStartingPlacementPlan(makeBoard(2), settings, 3).valid && settings == saved, "Board changes preserve choices");
    check(!calculateStartingPlacementPlan(board, settings, 3).warnings.empty(), "Victory target advisory");
    settings.customStartingPlacementRounds = 1;
    check(!calculateStartingPlacementPlan(board, settings, 3).warnings.empty(), "One-colony advisory");
    auto malformed = board;
    malformed.sectors.push_back(malformed.sectors.front());
    check(!calculateStartingPlacementPlan(malformed, settings, 3).valid, "Duplicate sector rejected");
    malformed = board; malformed.sectors[0].node = {999,999};
    check(!calculateStartingPlacementPlan(malformed, settings, 3).valid, "Missing node rejected");
    malformed = board; malformed.hexes.pop_back();
    check(!calculateStartingPlacementPlan(malformed, settings, 3).valid, "Incomplete footprint rejected");
    malformed = board; malformed.sectors.clear();
    check(!calculateStartingPlacementPlan(malformed, settings, 3).valid, "No starting sites rejected");
    malformed = board; malformed.hexes.push_back(malformed.hexes.front());
    check(!calculateStartingPlacementPlan(malformed, settings, 3).valid, "Duplicate hex rejected");
    const auto before = calculateStartingPlacementPlan(board, settings, 3);
    std::reverse(board.hexes.begin(), board.hexes.end());
    std::reverse(board.sectors.begin(), board.sectors.end());
    check(calculateStartingPlacementPlan(board, settings, 3) == before, "Stable sites independent of input order");
    const board::BoardTopology topology(board);
    const auto blocked = [&] (board::VertexCoord v) {
        return std::find(before.sites.begin(), before.sites.end(), v) != before.sites.end()
            || std::any_of(board.sectors.begin(), board.sectors.end(), [&](const auto& s) { return s.node == v; });
    };
    std::vector<board::VertexCoord> endpoints;
    for (const auto& node : topology.nodes()) if (!blocked(node.coord)) endpoints.push_back(node.coord);
    board.connections.push_back({board::ConnectionType::Wormhole, endpoints.front(), endpoints.back()});
    check(calculateStartingPlacementPlan(board, settings, 3) == before, "Wormholes never add colony sites");
    std::cout << "Starting placement topology, modes, bounds and advisories passed\n";
}
