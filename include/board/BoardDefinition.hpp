#pragma once

#include "board/HexCoord.hpp"

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace board
{
struct HexDefinition
{
    HexCoord coord;
    std::string type = "sector";
    std::string name;
    bool startingSector = false; // Legacy v1 metadata; node sectors live in BoardDefinition::sectors.
    bool operator==(const HexDefinition&) const = default;
};

struct CustomProperties
{
    std::string label;
    bool operator==(const CustomProperties&) const = default;
};

// The variant stores exactly one kind of location; no ambiguous numeric IDs.
using BoardLocation = std::variant<HexCoord, VertexCoord, EdgeKey>;
enum class ConnectionType { Wormhole };

struct SpecialConnection
{
    ConnectionType type = ConnectionType::Wormhole;
    // Wormholes can only join nodes. Persist coordinates, never generated IDs.
    VertexCoord from;
    VertexCoord to;
    bool operator==(const SpecialConnection&) const = default;
};

enum class SectorType { StartingPlanet, OneStar, TwoStar };
enum class StartingTag { Alpha, Beta, Gamma, Delta, Epsilon, Zeta };
inline constexpr std::array<StartingTag, 6> StartingTags{
    StartingTag::Alpha, StartingTag::Beta, StartingTag::Gamma,
    StartingTag::Delta, StartingTag::Epsilon, StartingTag::Zeta};

inline const char* startingTagName(StartingTag tag)
{
    switch (tag)
    {
    case StartingTag::Alpha: return "alpha";
    case StartingTag::Beta: return "beta";
    case StartingTag::Gamma: return "gamma";
    case StartingTag::Delta: return "delta";
    case StartingTag::Epsilon: return "epsilon";
    case StartingTag::Zeta: return "zeta";
    }
    return "Unknown tag";
}

inline const char* sectorName(SectorType type)
{
    switch (type)
    {
    case SectorType::StartingPlanet: return "Starting planet sector";
    case SectorType::OneStar: return "One-star sector";
    case SectorType::TwoStar: return "Two-star sector";
    }
    return "Unknown sector";
}

struct SectorDefinition
{
    VertexCoord node;
    SectorType type = SectorType::StartingPlanet;
    // Empty only for non-starting sectors or older maps awaiting a tag.
    std::optional<StartingTag> tag;
    bool operator==(const SectorDefinition&) const = default;
};

// Setup data, not runtime gameplay state. Adjacency is deliberately not saved.
struct BoardDefinition
{
    static constexpr int FormatVersion = 3;
    std::string name = "Untitled board";
    std::vector<HexDefinition> hexes;
    std::map<VertexCoord, CustomProperties> vertexProperties;
    std::map<EdgeKey, CustomProperties> edgeProperties;
    std::vector<SpecialConnection> connections;
    std::vector<SectorDefinition> sectors;
    bool operator==(const BoardDefinition&) const = default;
};
}
