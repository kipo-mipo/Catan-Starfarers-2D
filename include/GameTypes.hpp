/*
Stores data types for game features and pieces
*/

#pragma once
#include "board/HexCoord.hpp"
#include <cstdint>
#include <optional>
#include <vector>
using namespace std;


struct PlayerColor
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
    bool operator==(const PlayerColor&) const = default;
};

enum class ShipUpgrade
{
    Booster,
    Freightpod,
    Cannon
};

enum class ResourceCard
{
    Ore,
    Fuel,
    Carbon,
    Food,
    Goods
};

enum class TraderSpecies
{
    Greenfolk,
    Merchants,
    Diplomats,
    Scientists
};

enum class ShipType
{
    Colony,
    Trade
};

struct ShipFlight
{
    board::VertexCoord start;
    std::vector<board::VertexCoord> path;
    int turn = 0, speed = 0;
    std::uint64_t revision = 0;
    bool operator==(const ShipFlight&) const = default;
};
struct Ship
{
    std::uint32_t id = 0;
    int ownerPlayerId = 0;
    ShipType type = ShipType::Colony;
    board::VertexCoord position;
    // Zero identifies frozen starting deployment. Gameplay construction records
    // its authoritative turn/revision; this does not delay future flight eligibility.
    int builtTurn = 0;
    std::uint64_t builtRevision = 0;
    board::VertexCoord launchPosition; // Immutable setup/construction origin for full-snapshot validation.
    std::optional<ShipFlight> lastFlight; // Bounded arrival proof, retained when the transport is retired.
    bool operator==(const Ship&) const = default;
};
