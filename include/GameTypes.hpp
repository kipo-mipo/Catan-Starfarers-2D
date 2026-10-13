/*
Stores data types for game features and pieces
*/

#pragma once
#include <cstdint>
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
