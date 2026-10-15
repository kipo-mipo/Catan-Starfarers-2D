#pragma once

// Private JSON helpers shared by catalog and resolved-setup parsing.
#include "SectorCatalog.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <stdexcept>
#include <set>
#include <string_view>

namespace setupJson
{
using Json = nlohmann::json;
inline void require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}
inline Json parse(const std::string& text, std::size_t limit)
{
    require(text.size() <= limit, "JSON exceeds the allowed byte limit.");
    return Json::parse(text, [](int depth, Json::parse_event_t, Json&) {
        require(depth <= 24, "JSON nesting exceeds 24 levels.");
        return true;
    });
}
inline int integer(const Json& j, int low, int high)
{
    require(j.is_number_integer(), "Expected an integer.");
    require(j >= low && j <= high, "Integer outside allowed range " + std::to_string(low) + ".." + std::to_string(high));
    return j.get<int>();
}
inline std::string string(const Json& j, std::size_t limit = 80)
{
    require(j.is_string(), "Expected text.");
    auto s = j.get<std::string>();
    require(!s.empty() && s.size() <= limit && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return c >= 32 && c <= 126;
    }), "Text must be nonempty printable ASCII within " + std::to_string(limit) + " characters.");
    return s;
}
inline void array(const Json& j, std::size_t low, std::size_t high)
{
    require(j.is_array() && j.size() >= low && j.size() <= high, "Array size must be " + std::to_string(low) + ".." + std::to_string(high));
}
template<class T, std::size_t N>
T enumValue(const Json& j, const std::array<std::string_view, N>& names)
{
    const auto s = string(j);
    const auto it = std::find(names.begin(), names.end(), s);
    require(it != names.end(), "Unknown value '" + s + "'.");
    return static_cast<T>(it - names.begin());
}
inline constexpr std::array<std::string_view, 5> resources{"ore", "fuel", "carbon", "food", "goods"};
inline constexpr std::array<std::string_view, 3> symbols{"triangle", "square", "hexagon"};
inline constexpr std::array<std::string_view, 4> types{"planetarySystem", "startingPlanetarySystem", "alienOutpost", "empty"};
inline constexpr std::array<std::string_view, 2> stars{"oneStar", "twoStars"};
inline constexpr std::array<std::string_view, 8> pools{"alpha", "beta", "gamma", "delta", "triangle", "square", "hexagon", "reserve"};
inline constexpr std::array<std::string_view, 4> tags{"alpha", "beta", "gamma", "delta"};

inline DiscContent discContent(const Json& j)
{
    const auto kind = string(j.at("kind"));
    if (kind == "production")
    {
        require(!j.contains("requirement"), "Production discs cannot have a special requirement.");
        const auto& rolls = j.at("rolls");
        array(rolls, 1, 11);
        ProductionDisc d;
        std::set<int> seen;
        for (const auto& roll : rolls)
        {
            const int value = integer(roll, 2, 12);
            require(seen.insert(value).second, "Repeated roll on one production disc.");
            d.rolls.push_back(value);
        }
        return d;
    }
    require(!j.contains("rolls"), "Special discs cannot contain production rolls.");
    const int value = integer(j.at("requirement"), 1, 100);
    if (kind == "pirateBase") return PirateBaseDisc{value};
    if (kind == "icePlanet") return IcePlanetDisc{value};
    throw std::runtime_error("Unknown disc kind '" + kind + "'.");
}
inline Json discJson(const DiscContent& content)
{
    if (const auto* d = std::get_if<ProductionDisc>(&content)) return {{"kind", "production"}, {"rolls", d->rolls}};
    if (const auto* d = std::get_if<PirateBaseDisc>(&content)) return {{"kind", "pirateBase"}, {"requirement", d->cannonStrength}};
    return {{"kind", "icePlanet"}, {"requirement", std::get<IcePlanetDisc>(content).requirement}};
}
}
