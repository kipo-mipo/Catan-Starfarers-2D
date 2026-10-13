#include "board/BoardTopology.hpp"

#include <algorithm>
#include <stdexcept>

namespace board
{
bool isValid(HexCoord hex)
{
    return hex.q >= -MaxHexCoordinate && hex.q <= MaxHexCoordinate
        && hex.r >= -MaxHexCoordinate && hex.r <= MaxHexCoordinate;
}

std::array<VertexCoord, 6> corners(HexCoord hex)
{
    if (!isValid(hex)) throw std::invalid_argument("Hex coordinate exceeds supported range (+/-1000000).");
    constexpr std::array<VertexCoord, 6> offsets{{{0, -2}, {1, -1}, {1, 1}, {0, 2}, {-1, 1}, {-1, -1}}};
    auto result = offsets;
    for (auto& corner : result)
    {
        corner.x += 2 * hex.q + hex.r;
        corner.y += 3 * hex.r;
    }
    return result;
}

std::array<HexCoord, 6> neighbors(HexCoord hex)
{
    if (!isValid(hex)) throw std::invalid_argument("Invalid hex coordinate.");
    return {{{hex.q + 1, hex.r}, {hex.q, hex.r + 1}, {hex.q - 1, hex.r + 1},
             {hex.q - 1, hex.r}, {hex.q, hex.r - 1}, {hex.q + 1, hex.r - 1}}};
}

BoardTopology::BoardTopology(const BoardDefinition& definition) : connections_(definition.connections)
{
    if (definition.hexes.size() > MaxHexCount) throw std::invalid_argument("Board exceeds 10000 hexes.");
    for (const auto& hex : definition.hexes)
    {
        if (!isValid(hex.coord)) throw std::invalid_argument("Hex coordinate exceeds supported range (+/-1000000).");
        if (!hexes_.insert(hex.coord).second) throw std::invalid_argument("Duplicate hex coordinate.");
    }

    std::map<VertexCoord, std::vector<HexCoord>> nodeHexes;
    std::map<EdgeKey, std::vector<HexCoord>> edgeHexes;
    for (const auto hex : hexes_)
    {
        const auto vertices = corners(hex);
        for (std::size_t i = 0; i < vertices.size(); ++i)
        {
            nodeHexes[vertices[i]].push_back(hex);
            edgeHexes[EdgeKey{vertices[i], vertices[(i + 1) % 6]}].push_back(hex);
        }
    }

    // Ordered maps make IDs and adjacency independent of insertion order.
    for (const auto& [coord, hexes] : nodeHexes)
    {
        const auto id = static_cast<NodeId>(nodes_.size());
        nodeIds_.emplace(coord, id);
        nodes_.push_back({id, coord, hexes, {}});
    }
    for (const auto& [key, hexes] : edgeHexes)
    {
        const auto id = static_cast<EdgeId>(edges_.size());
        const auto a = nodeIds_.at(key.a);
        const auto b = nodeIds_.at(key.b);
        edgeIds_.emplace(key, id);
        edges_.push_back({id, key, {a, b}, hexes});
        nodes_[a].neighbors.push_back(b);
        nodes_[b].neighbors.push_back(a);
    }
    for (auto& node : nodes_) std::sort(node.neighbors.begin(), node.neighbors.end());
}

const BoardNode* BoardTopology::findNode(VertexCoord coord) const
{
    const auto it = nodeIds_.find(coord);
    return it == nodeIds_.end() ? nullptr : &nodes_[it->second];
}

const BoardEdge* BoardTopology::findEdge(EdgeKey key) const
{
    const auto it = edgeIds_.find(key);
    return it == edgeIds_.end() ? nullptr : &edges_[it->second];
}

bool BoardTopology::contains(const BoardLocation& location) const
{
    if (const auto* hex = std::get_if<HexCoord>(&location)) return hexes_.contains(*hex);
    if (const auto* vertex = std::get_if<VertexCoord>(&location)) return findNode(*vertex) != nullptr;
    return findEdge(std::get<EdgeKey>(location)) != nullptr;
}
}
