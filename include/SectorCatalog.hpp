#pragma once

#include "board/BoardDefinition.hpp"

#include <array>
#include <filesystem>
#include <map>
#include <variant>

enum class PlanetResource { Ore, Fuel, Carbon, Food, Goods };
enum class DiscSymbol { Triangle, Square, Hexagon };
enum class SectorContentType { PlanetarySystem, StartingSystem, AlienOutpost, Empty };
enum class StarRating { One, Two };
enum class DiscPool { Alpha, Beta, Gamma, Delta, Triangle, Square, Hexagon, Reserve };

struct ProductionDisc
{
    std::vector<int> rolls;
    bool operator==(const ProductionDisc&) const = default;
};
struct PirateBaseDisc
{
    int cannonStrength = 0;
    bool operator==(const PirateBaseDisc&) const = default;
};
struct IcePlanetDisc
{
    int requirement = 0;
    bool operator==(const IcePlanetDisc&) const = default;
};
using DiscContent = std::variant<ProductionDisc, PirateBaseDisc, IcePlanetDisc>;

// Pool + sourceIndex identifies a physical disc, even when face values repeat.
struct NumberDisc
{
    DiscPool pool = DiscPool::Reserve;
    int sourceIndex = 0;
    DiscContent content;
    bool operator==(const NumberDisc&) const = default;
};
struct CatalogPlanet
{
    PlanetResource resource = PlanetResource::Ore;
    std::optional<DiscSymbol> symbol;
    bool operator==(const CatalogPlanet&) const = default;
};
struct SectorTemplate
{
    std::string id;
    SectorContentType type = SectorContentType::Empty;
    std::optional<StarRating> stars;
    std::optional<board::StartingTag> startingTag;
    std::vector<CatalogPlanet> planetsClockwise;
    std::string civilization;
};
struct SectorCatalog
{
    std::string id;
    std::vector<SectorTemplate> sectors;
    std::map<DiscPool, std::vector<NumberDisc>> discs;
};

class SectorCatalogLoader
{
public:
    static SectorCatalog load(const std::filesystem::path& path);
    static SectorCatalog fromJson(const std::string& text);
};

DiscPool startingDiscPool(board::StartingTag tag);
DiscPool explorationDiscPool(DiscSymbol symbol);
std::string discLabel(const NumberDisc& disc);
