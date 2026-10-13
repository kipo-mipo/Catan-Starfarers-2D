#pragma once

#include "board/BoardDefinition.hpp"

#include <set>

namespace board
{
struct BoardNode
{
    NodeId id = 0;
    VertexCoord coord;
    std::vector<HexCoord> hexes;
    std::vector<NodeId> neighbors;
    bool operator==(const BoardNode&) const = default;
};

struct BoardEdge
{
    EdgeId id = 0;
    EdgeKey key;
    std::array<NodeId, 2> nodes{};
    std::vector<HexCoord> hexes;
    bool operator==(const BoardEdge&) const = default;
};

class BoardTopology
{
public:
    // Throws invalid_argument for duplicate/out-of-range hexes.
    explicit BoardTopology(const BoardDefinition& definition);
    const std::vector<BoardNode>& nodes() const { return nodes_; }
    const std::vector<BoardEdge>& edges() const { return edges_; }
    const std::vector<SpecialConnection>& connections() const { return connections_; }
    const BoardNode* findNode(VertexCoord coord) const;
    const BoardEdge* findEdge(EdgeKey key) const;
    bool contains(const BoardLocation& location) const;

private:
    std::set<HexCoord> hexes_;
    std::vector<BoardNode> nodes_;
    std::vector<BoardEdge> edges_;
    std::map<VertexCoord, NodeId> nodeIds_;
    std::map<EdgeKey, EdgeId> edgeIds_;
    std::vector<SpecialConnection> connections_;
};
}
