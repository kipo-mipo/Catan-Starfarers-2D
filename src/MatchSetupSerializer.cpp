#include "MatchSetup.hpp"
#include "SetupJson.hpp"
#include "board/BoardValidator.hpp"

using namespace setupJson;

void MatchSetupSerializer::validate(const ResolvedMatchSetup& setup, const board::BoardDefinition& definition)
{
    string(setup.catalogId);
    require(setup.sectors.size() == definition.sectors.size() && setup.sectors.size() <= 64,
            "Resolved setup must fill every board sector (maximum 64).");
    for (const auto& issue : board::BoardValidator::validate(definition))
        require(issue.severity != board::Severity::Error, issue.message);
    const board::BoardTopology topology(definition);
    std::map<board::VertexCoord, const board::SectorDefinition*> slots;
    for (const auto& slot : definition.sectors) slots.emplace(slot.node, &slot);
    std::set<std::string> sectorIds;
    std::set<std::pair<DiscPool, int>> discIds;
    for (const auto& sector : setup.sectors)
    {
        string(sector.catalogId);
        require(sectorIds.insert(sector.catalogId).second, "Repeated catalog sector ID in resolved setup.");
        const auto found = slots.find(sector.node);
        require(found != slots.end(), "Repeated or unknown resolved sector center.");
        const auto& slot = *found->second;
        const bool starting = slot.type == board::SectorType::StartingPlanet;
        require(sector.type >= SectorContentType::PlanetarySystem && sector.type <= SectorContentType::Empty, "Invalid sector content type.");
        require(sector.startingTag == slot.tag, "Resolved starting tag differs from the board.");
        require((sector.type == SectorContentType::StartingSystem) == starting, "Starting/exploration type mismatch.");
        if (starting)
        {
            startingDiscPool(*slot.tag);
            require(!sector.stars && sector.clockwiseOffset == 0
                && sector.catalogId == std::string("starting-") + board::startingTagName(*slot.tag),
                "Starting system identity/orientation must match its tag.");
        }
        else require(sector.stars == (slot.type == board::SectorType::OneStar ? StarRating::One : StarRating::Two),
                     "Resolved sector star rating differs from the board slot.");
        require(sector.clockwiseOffset >= 0 && sector.clockwiseOffset <= 2, "Clockwise offset must be 0..2.");
        const bool planetary = starting || sector.type == SectorContentType::PlanetarySystem;
        require(sector.planets.size() == (planetary ? 3 : 0), "Planetary sectors need exactly three planets; other sectors need none.");
        if (sector.type == SectorContentType::AlienOutpost) string(sector.civilization, 32);
        else require(sector.civilization.empty(), "Only outposts have civilization names.");
        if (!planetary) require(sector.clockwiseOffset == 0, "Nonplanetary sectors cannot rotate planets.");
        const auto positions = physicalPlanetSlots(topology, sector.node);
        for (std::size_t i = 0; i < sector.planets.size(); ++i)
        {
            const auto& planet = sector.planets[i];
            require(planet.hex == positions[i] && planet.catalogPlanetIndex == (static_cast<int>(i) + sector.clockwiseOffset) % 3,
                    "Planet position/index does not follow apex-first clockwise geometry.");
            require(planet.resource >= PlanetResource::Ore && planet.resource <= PlanetResource::Goods, "Unknown resource.");
            require(starting ? !planet.symbol : planet.symbol.has_value(), "Incorrect planet disc symbol.");
            const auto expected = starting ? startingDiscPool(*slot.tag) : explorationDiscPool(*planet.symbol);
            const auto& disc = planet.disc;
            require(disc.pool == expected && disc.sourceIndex >= 0 && disc.sourceIndex < (starting ? 3 : 64),
                    "Disc instance is outside its compatible pool.");
            require(discIds.emplace(disc.pool, disc.sourceIndex).second, "A physical number disc was assigned twice.");
            discContent(discJson(disc.content)); // Validate content even for non-JSON callers.
            require(!starting || std::holds_alternative<ProductionDisc>(disc.content), "Starting planets require production discs.");
        }
        slots.erase(found);
    }
}

std::string MatchSetupSerializer::toJson(const ResolvedMatchSetup& setup, const board::BoardDefinition& definition)
{
    validate(setup, definition);
    Json root{{"version", 1}, {"seed", setup.seed}, {"catalogId", setup.catalogId}, {"sectors", Json::array()}};
    for (const auto& sector : setup.sectors)
    {
        Json s{{"node", {sector.node.x, sector.node.y}}, {"catalogId", sector.catalogId},
               {"type", types[static_cast<std::size_t>(sector.type)]}, {"clockwiseOffset", sector.clockwiseOffset},
               {"civilization", sector.civilization}, {"planets", Json::array()}};
        s["stars"] = sector.stars ? Json(stars[static_cast<std::size_t>(*sector.stars)]) : Json(nullptr);
        s["startingTag"] = sector.startingTag ? Json(board::startingTagName(*sector.startingTag)) : Json(nullptr);
        for (const auto& planet : sector.planets)
        {
            auto disc = discJson(planet.disc.content);
            disc["pool"] = pools[static_cast<std::size_t>(planet.disc.pool)];
            disc["sourceIndex"] = planet.disc.sourceIndex;
            Json p{{"hex", {planet.hex.q, planet.hex.r}}, {"catalogPlanetIndex", planet.catalogPlanetIndex},
                   {"resource", resources[static_cast<std::size_t>(planet.resource)]}, {"disc", disc}};
            p["symbol"] = planet.symbol ? Json(symbols[static_cast<std::size_t>(*planet.symbol)]) : Json(nullptr);
            s["planets"].push_back(std::move(p));
        }
        root["sectors"].push_back(std::move(s));
    }
    auto text = root.dump();
    require(text.size() <= maxBytes, "Resolved match setup exceeds 128 KiB.");
    return text;
}

ResolvedMatchSetup MatchSetupSerializer::fromJson(const std::string& text, const board::BoardDefinition& definition)
{
    std::string context = "match setup";
    try
    {
        const auto root = parse(text, maxBytes);
        integer(root.at("version"), 1, 1);
        const auto& seed = root.at("seed");
        require(seed.is_number_integer() && seed >= 0 && seed <= UINT32_MAX, "Seed must be a 32-bit unsigned integer.");
        ResolvedMatchSetup result{seed.get<std::uint32_t>(), string(root.at("catalogId")), {}};
        const auto& sectors = root.at("sectors");
        array(sectors, 0, 64);
        constexpr int coordinateLimit = 3 * board::MaxHexCoordinate + 2;
        for (const auto& s : sectors)
        {
            ResolvedSector sector;
            sector.catalogId = string(s.at("catalogId"));
            context = "match setup/" + sector.catalogId;
            const auto& node = s.at("node"); array(node, 2, 2);
            sector.node = {integer(node[0], -coordinateLimit, coordinateLimit), integer(node[1], -coordinateLimit, coordinateLimit)};
            sector.type = enumValue<SectorContentType>(s.at("type"), types);
            if (!s.at("stars").is_null()) sector.stars = enumValue<StarRating>(s.at("stars"), stars);
            if (!s.at("startingTag").is_null()) sector.startingTag = enumValue<board::StartingTag>(s.at("startingTag"), tags);
            sector.clockwiseOffset = integer(s.at("clockwiseOffset"), 0, 2);
            require(s.at("civilization").is_string(), "Expected civilization text.");
            sector.civilization = s.at("civilization").get<std::string>();
            const auto& planets = s.at("planets"); array(planets, 0, 3);
            for (const auto& p : planets)
            {
                ResolvedPlanet planet;
                const auto& hex = p.at("hex"); array(hex, 2, 2);
                planet.hex = {integer(hex[0], -board::MaxHexCoordinate, board::MaxHexCoordinate),
                              integer(hex[1], -board::MaxHexCoordinate, board::MaxHexCoordinate)};
                planet.catalogPlanetIndex = integer(p.at("catalogPlanetIndex"), 0, 2);
                planet.resource = enumValue<PlanetResource>(p.at("resource"), resources);
                if (!p.at("symbol").is_null()) planet.symbol = enumValue<DiscSymbol>(p.at("symbol"), symbols);
                const auto& d = p.at("disc");
                planet.disc = {enumValue<DiscPool>(d.at("pool"), pools), integer(d.at("sourceIndex"), 0, 63), discContent(d)};
                sector.planets.push_back(std::move(planet));
            }
            result.sectors.push_back(std::move(sector));
        }
        validate(result, definition);
        return result;
    }
    catch (const std::exception& e) { throw std::runtime_error(context + ": " + e.what()); }
}
