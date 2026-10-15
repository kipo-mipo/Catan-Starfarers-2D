#include "SectorCatalog.hpp"
#include "SetupJson.hpp"

#include <fstream>

using namespace setupJson;

DiscPool startingDiscPool(board::StartingTag tag)
{
    require(tag >= board::StartingTag::Alpha && tag <= board::StartingTag::Delta,
            std::string("Starting system '") + board::startingTagName(tag) + "' is not yet supplied in the base-game catalog.");
    return static_cast<DiscPool>(tag);
}

DiscPool explorationDiscPool(DiscSymbol symbol)
{
    require(symbol >= DiscSymbol::Triangle && symbol <= DiscSymbol::Hexagon, "Unknown planet symbol.");
    return static_cast<DiscPool>(static_cast<int>(DiscPool::Triangle) + static_cast<int>(symbol));
}

std::string discLabel(const NumberDisc& disc)
{
    if (const auto* d = std::get_if<ProductionDisc>(&disc.content))
    {
        std::string label;
        for (const int roll : d->rolls) { if (!label.empty()) label += '/'; label += std::to_string(roll); }
        return label;
    }
    if (const auto* d = std::get_if<PirateBaseDisc>(&disc.content)) return "P" + std::to_string(d->cannonStrength);
    return "I" + std::to_string(std::get<IcePlanetDisc>(disc.content).requirement);
}

SectorCatalog SectorCatalogLoader::load(const std::filesystem::path& path)
{
    try
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        require(file.is_open(), "Cannot open catalog.");
        const auto size = file.tellg();
        require(size >= 0 && size <= 1024 * 1024, "Catalog exceeds 1 MiB.");
        std::string text(static_cast<std::size_t>(size), '\0');
        file.seekg(0);
        require(static_cast<bool>(file.read(text.data(), static_cast<std::streamsize>(text.size()))), "Cannot read catalog.");
        return fromJson(text);
    }
    catch (const std::exception& e) { throw std::runtime_error(path.generic_string() + ": " + e.what()); }
}

SectorCatalog SectorCatalogLoader::fromJson(const std::string& text)
{
    std::string context = "catalog";
    try
    {
        const auto root = parse(text, 1024 * 1024);
        require(integer(root.at("schemaVersion"), 3, 3) == 3, "Unsupported catalog schemaVersion (expected 3).");
        SectorCatalog result;
        result.id = string(root.at("catalogId"));
        std::set<std::string> ids;
        std::set<board::StartingTag> startingTags;
        const std::array collections{"planetarySystems", "startingSystems", "alienOutposts", "emptySectors"};
        for (std::size_t group = 0; group < collections.size(); ++group)
        {
            context = collections[group];
            const auto& entries = root.at(collections[group]);
            array(entries, 0, 64);
            for (const auto& entry : entries)
            {
                SectorTemplate sector;
                sector.id = string(entry.at("id"));
                context = std::string(collections[group]) + "/" + sector.id;
                require(ids.insert(sector.id).second, "Duplicate sector ID.");
                sector.type = enumValue<SectorContentType>(entry.at("type"), types);
                require(static_cast<std::size_t>(sector.type) == group, "Sector type does not match its collection.");
                if (sector.type == SectorContentType::StartingSystem)
                {
                    sector.startingTag = enumValue<board::StartingTag>(entry.at("startingTag"), tags);
                    require(startingTags.insert(*sector.startingTag).second, "Duplicate starting tag.");
                    const std::string tag = board::startingTagName(*sector.startingTag);
                    require(sector.id == "starting-" + tag && string(entry.at("numberDiscPool")) == tag,
                            "Starting ID and numberDiscPool must match the starting tag.");
                    require(!entry.contains("starBack"), "Starting systems cannot have an exploration star rating.");
                }
                else
                {
                    sector.stars = enumValue<StarRating>(entry.at("starBack"), stars);
                    require(!entry.contains("startingTag"), "Exploration sectors cannot have a starting tag.");
                }
                if (sector.type == SectorContentType::PlanetarySystem || sector.type == SectorContentType::StartingSystem)
                {
                    const auto& planets = entry.at("planetsClockwise");
                    array(planets, 3, 3);
                    for (int i = 0; i < 3; ++i)
                    {
                        context = sector.id + "/planetsClockwise/" + std::to_string(i);
                        const auto& planet = planets.at(i);
                        require(integer(planet.at("slot"), 0, 2) == i, "Planet slots must be ordered 0, 1, 2.");
                        CatalogPlanet p;
                        p.resource = enumValue<PlanetResource>(planet.at("resource"), resources);
                        if (sector.type == SectorContentType::PlanetarySystem)
                            p.symbol = enumValue<DiscSymbol>(planet.at("numberDiscSymbol"), symbols);
                        else require(!planet.contains("numberDiscSymbol"), "Starting planets use their Greek disc pool.");
                        sector.planetsClockwise.push_back(p);
                    }
                }
                else require(!entry.contains("planetsClockwise"), "Nonplanetary sectors cannot have planets.");
                if (sector.type == SectorContentType::AlienOutpost) sector.civilization = string(entry.at("civilization"), 32);
                result.sectors.push_back(std::move(sector));
            }
        }
        require(result.sectors.size() <= 64, "Catalog exceeds 64 sectors.");
        const auto& numbers = root.at("numberDiscs");
        for (const auto* name : {"greekStartingPools", "explorationSymbolPools"})
        {
            context = std::string("numberDiscs/") + name;
            const auto& groups = numbers.at(name);
            require(groups.is_object(), "Expected a disc-pool object.");
            const bool starting = std::string_view(name) == "greekStartingPools";
            require(groups.size() == (starting ? 4 : 3), "Incorrect number of disc pools.");
            for (const auto& [key, entries] : groups.items())
            {
                context = std::string("numberDiscs/") + name + "/" + key;
                const auto pool = enumValue<DiscPool>(key, pools);
                require(starting ? pool <= DiscPool::Delta : pool >= DiscPool::Triangle && pool <= DiscPool::Hexagon,
                        "Disc pool is in the wrong collection.");
                array(entries, starting ? 3 : 1, starting ? 3 : 64);
                auto& discs = result.discs[pool];
                for (std::size_t i = 0; i < entries.size(); ++i)
                {
                    context = std::string("numberDiscs/") + key + "/" + std::to_string(i);
                    auto content = discContent(entries[i]);
                    require(!starting || std::holds_alternative<ProductionDisc>(content), "Starting discs must be production discs.");
                    discs.push_back({pool, static_cast<int>(i), std::move(content)});
                }
            }
        }
        context = "numberDiscs/reserveAfterClearingSpecialPlanet";
        const auto& reserve = numbers.at("reserveAfterClearingSpecialPlanet");
        array(reserve, 0, 64);
        for (std::size_t i = 0; i < reserve.size(); ++i)
            result.discs[DiscPool::Reserve].push_back({DiscPool::Reserve, static_cast<int>(i), ProductionDisc{{integer(reserve[i], 2, 12)}}});
        return result;
    }
    catch (const std::exception& e) { throw std::runtime_error(context + ": " + e.what()); }
}
