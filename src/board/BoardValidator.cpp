#include "board/BoardValidator.hpp"
#include "board/BoardTopology.hpp"

#include <algorithm>
#include <exception>
#include <set>

namespace board
{
namespace
{
bool validVertex(VertexCoord coord)
{
    constexpr int limit = 3 * MaxHexCoordinate + 2;
    return coord.x >= -limit && coord.x <= limit && coord.y >= -limit && coord.y <= limit;
}
bool validEdge(EdgeKey key)
{
    return validVertex(key.a) && validVertex(key.b) && key.a < key.b;
}
}

std::set<VertexCoord> BoardValidator::blockedWormholeNodes(const BoardDefinition& definition, const BoardTopology& topology)
{
    std::set<VertexCoord> blocked;
    for (const auto& sector : definition.sectors)
    {
        blocked.insert(sector.node);
        if (const auto* node = topology.findNode(sector.node))
            for (const auto neighbor : node->neighbors) blocked.insert(topology.nodes()[neighbor].coord);
    }
    return blocked;
}

bool BoardValidator::hasErrors(const std::vector<ValidationIssue>& issues)
{
    return std::any_of(issues.begin(), issues.end(), [](const auto& issue) { return issue.severity == Severity::Error; });
}

std::vector<ValidationIssue> BoardValidator::validate(const BoardDefinition& definition, ValidationMode mode)
{
    std::vector<ValidationIssue> issues;
    const auto error = [&](std::string message) { issues.push_back({Severity::Error, std::move(message)}); };
    const auto warning = [&](std::string message) { issues.push_back({Severity::Warning, std::move(message)}); };
    std::set<HexCoord> seen;
    if (definition.hexes.size() > MaxHexCount) error("Board exceeds 10000 hexes.");
    for (const auto& hex : definition.hexes)
    {
        const auto position = "(" + std::to_string(hex.coord.q) + ", " + std::to_string(hex.coord.r) + ")";
        if (!isValid(hex.coord)) error("Out-of-range hex " + position);
        if (!seen.insert(hex.coord).second) error("Duplicate hex " + position);
    }
    if (hasErrors(issues)) return issues;
    const BoardTopology topology(definition);
    for (const auto& [coord, properties] : definition.vertexProperties)
    {
        (void)properties;
        if (!validVertex(coord)) error("Out-of-range vertex property coordinate.");
        else if (!topology.findNode(coord)) warning("Unused vertex properties at (" + std::to_string(coord.x) + ", " + std::to_string(coord.y) + ").");
    }
    for (const auto& [key, properties] : definition.edgeProperties)
    {
        (void)properties;
        if (!validEdge(key)) error("Invalid or noncanonical edge property key.");
        else if (!topology.findEdge(key)) warning("Unused edge properties.");
    }
    std::set<VertexCoord> sectorNodes;
    std::set<HexCoord> sectorHexes;
    std::set<StartingTag> usedTags;
    std::size_t startingCount = 0;
    for (const auto& sector : definition.sectors)
    {
        const auto prefix = std::string(sectorName(sector.type)) + " at (" + std::to_string(sector.node.x)
            + ", " + std::to_string(sector.node.y) + "): ";
        if (sector.type != SectorType::StartingPlanet && sector.type != SectorType::OneStar && sector.type != SectorType::TwoStar)
            error(prefix + "unsupported sector type.");
        if (sector.type == SectorType::StartingPlanet)
        {
            ++startingCount;
            if (!sector.tag)
            {
                if (mode == ValidationMode::Complete) error(prefix + "select a starting tag (alpha through zeta).");
            }
            else if (std::find(StartingTags.begin(), StartingTags.end(), *sector.tag) == StartingTags.end())
                error(prefix + "unsupported starting tag.");
            else if (!usedTags.insert(*sector.tag).second)
                error(prefix + "duplicate starting tag '" + startingTagName(*sector.tag) + "'.");
        }
        else if (sector.tag) error(prefix + "only starting planet sectors may have starting tags.");
        if (!sectorNodes.insert(sector.node).second) error(prefix + "a node can hold only one sector.");
        const auto* node = topology.findNode(sector.node);
        if (!validVertex(sector.node) || !node || node->hexes.size() != 3)
        {
            error(prefix + "sectors require a node surrounded by exactly three hexagons.");
            continue;
        }
        bool tooClose = false;
        // Compare this footprint to earlier footprints before inserting its
        // own hexes. A ring of unoccupied hex coordinates must separate them.
        for (const auto hex : node->hexes)
        {
            if (sectorHexes.contains(hex)) tooClose = true;
            for (const auto adjacent : neighbors(hex))
                if (sectorHexes.contains(adjacent)) tooClose = true;
        }
        if (tooClose) error(prefix + "sector footprints must not overlap or share an edge; leave at least one empty hex between them.");
        sectorHexes.insert(node->hexes.begin(), node->hexes.end());
    }
    const auto blockedNodes = blockedWormholeNodes(definition, topology);
    std::set<std::pair<VertexCoord, VertexCoord>> connectionKeys;
    for (std::size_t i = 0; i < definition.connections.size(); ++i)
    {
        const auto& connection = definition.connections[i];
        const auto prefix = "Connection " + std::to_string(i + 1) + ": ";
        if (connection.type != ConnectionType::Wormhole) error(prefix + "unsupported connection type.");
        if (!validVertex(connection.from) || !validVertex(connection.to)
            || !topology.findNode(connection.from) || !topology.findNode(connection.to))
            error(prefix + "wormhole endpoints must identify existing nodes.");
        if (blockedNodes.contains(connection.from) || blockedNodes.contains(connection.to))
            error(prefix + "wormholes cannot occupy a sector node or any of its three directly connected nodes.");
        if (connection.from == connection.to) error(prefix + "endpoints must be distinct.");
        // Reversed endpoint pairs represent the same explicit link.
        const auto key = std::minmax(connection.from, connection.to);
        if (!connectionKeys.emplace(key.first, key.second).second) error(prefix + "duplicate special connection.");
    }
    if (mode == ValidationMode::Complete && startingCount < 2)
        error("A map requires at least 2 starting planet sectors with unique tags (currently " + std::to_string(startingCount) + ").");

    // Ordinary edge-sharing regions only. Wormholes do not imply movement rules.
    int regions = 0;
    while (!seen.empty())
    {
        ++regions;
        std::vector<HexCoord> pending{*seen.begin()};
        seen.erase(seen.begin());
        while (!pending.empty())
        {
            const auto hex = pending.back();
            pending.pop_back();
            for (const auto adjacent : neighbors(hex))
                if (seen.erase(adjacent)) pending.push_back(adjacent);
        }
    }
    if (regions > 1) warning("Board has " + std::to_string(regions) + " disconnected ordinary hex regions (allowed).");
    return issues;
}
}
