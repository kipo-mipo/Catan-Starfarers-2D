#include "MatchSetup.hpp"
#include "DiscoveryState.hpp"
#include "SetupJson.hpp"
#include "board/BoardValidator.hpp"

using namespace setupJson;

static void validateContents(const ResolvedMatchSetup& setup, const board::BoardDefinition& definition, bool complete)
{
    string(setup.catalogId);
    require((!complete || setup.sectors.size() == definition.sectors.size()) && setup.sectors.size() <= 64,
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

static std::string encodeContents(const ResolvedMatchSetup& setup, const board::BoardDefinition& definition, bool complete)
{
    validateContents(setup, definition, complete);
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
    require(text.size() <= MatchSetupSerializer::maxBytes, "Resolved match setup exceeds 128 KiB.");
    return text;
}

static ResolvedMatchSetup decodeContents(const std::string& text, const board::BoardDefinition& definition, bool complete)
{
    std::string context = "match setup";
    try
    {
        const auto root = parse(text, MatchSetupSerializer::maxBytes);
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
        validateContents(result, definition, complete);
        return result;
    }
    catch (const std::exception& e) { throw std::runtime_error(context + ": " + e.what()); }
}

void MatchSetupSerializer::validate(const ResolvedMatchSetup& s, const board::BoardDefinition& b) { validateContents(s, b, true); }
std::string MatchSetupSerializer::toJson(const ResolvedMatchSetup& s, const board::BoardDefinition& b) { return encodeContents(s, b, true); }
ResolvedMatchSetup MatchSetupSerializer::fromJson(const std::string& s, const board::BoardDefinition& b) { return decodeContents(s, b, true); }

void PublicMatchSetupSerializer::validate(const PublicMatchSetup& view, const board::BoardDefinition& board)
{
    require(view.discovery.slots() == DiscoveryState(board).slots(), "Public slots differ from board.");
    validateContents(ResolvedMatchSetup{0, "public", view.sectors}, board, false);
    std::set<board::VertexCoord> visible;
    for (const auto& sector : view.sectors) visible.insert(sector.node);
    for (const auto& [center, type] : view.discovery.slots())
        require(visible.contains(center) == view.discovery.discovered(center), "Missing or premature revealed contents.");
    const board::BoardTopology topology(board);
    for (const auto& [center, record] : view.discovery.records())
        require(sectorAdjacent(topology, center, record.reached), "Discovery does not touch sector footprint.");
}
std::string PublicMatchSetupSerializer::toJson(const PublicMatchSetup& view, const board::BoardDefinition& board)
{
    validate(view, board);
    // Reuse the strict sector codec, but never serialize its full-setup seed/catalog envelope.
    const auto contents = Json::parse(encodeContents({0, "public", view.sectors}, board, false));
    Json root{{"version", 1}, {"sectors", contents.at("sectors")}, {"discoveries", Json::array()}};
    for (const auto& [center, r] : view.discovery.records())
        root["discoveries"].push_back(Json::array({center.x, center.y, r.player, r.ship, r.turn, r.revision, r.reached.x, r.reached.y}));
    auto text = root.dump();
    require(text.size() <= maxBytes, "Public setup exceeds bound.");
    return text;
}
PublicMatchSetup PublicMatchSetupSerializer::fromJson(const std::string& text, const board::BoardDefinition& board)
{
    const auto root = parse(text, maxBytes);
    require(root.is_object() && root.size() == 3 && root.contains("version") && root.contains("sectors")
        && root.contains("discoveries"), "Unexpected public setup fields.");
    integer(root.at("version"), 1, 1);
    PublicMatchSetup result{DiscoveryState(board), {}};
    Json contents{{"version", 1}, {"seed", 0}, {"catalogId", "public"}, {"sectors", root.at("sectors")}};
    result.sectors = decodeContents(contents.dump(), board, false).sectors;
    const auto& records = root.at("discoveries"); array(records, 0, 64);
    constexpr int limit = 3 * board::MaxHexCoordinate + 2;
    for (const auto& r : records)
    {
        array(r, 8, 8);
        DiscoveryRecord record{{integer(r[0], -limit, limit), integer(r[1], -limit, limit)}, integer(r[2], 1, 6),
            static_cast<std::uint32_t>(integer(r[3], 1, 114)), integer(r[4], 1, 1000000),
            static_cast<std::uint64_t>(integer(r[5], 1, 20000000)), {integer(r[6], -limit, limit), integer(r[7], -limit, limit)}};
        require(result.discovery.reveal(record), "Duplicate or starting discovery record.");
    }
    validate(result, board);
    return result;
}
