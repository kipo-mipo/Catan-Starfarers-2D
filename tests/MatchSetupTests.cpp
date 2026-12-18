#include "MatchSetup.hpp"
#include "BoardRenderer.hpp"
#include "SpaceArt.hpp"
#include "board/BoardSerializer.hpp"
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

namespace
{
int checks = 0;
void check(bool ok, const char* message)
{
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
template<class F> void rejects(F operation, const char* message)
{
    try { operation(); }
    catch (const std::exception& e) { check(std::string(e.what()).size() > 5, "Useful error diagnostic"); return; }
    throw std::runtime_error(message);
}
using Json = nlohmann::json;

void catalogChecks(const std::filesystem::path& path, const SectorCatalog& catalog)
{
    std::array<int, 4> kinds{};
    std::array<int, 2> ratings{};
    std::set<std::string> ids;
    for (const auto& sector : catalog.sectors)
    {
        ++kinds[static_cast<int>(sector.type)];
        if (sector.stars) ++ratings[static_cast<int>(*sector.stars)];
        check(ids.insert(sector.id).second, "Unique catalog IDs");
    }
    check(kinds == std::array{8, 4, 4, 4}, "Eight exploration systems, four starts/outposts/empties");
    check(ratings == std::array{9, 7}, "Nine one-star, seven two-star entries");
    for (const auto& [pool, discs] : catalog.discs)
        check(discs.size() == (pool <= DiscPool::Delta ? 3 : pool == DiscPool::Reserve ? 5 : 8), "Verified disc-pool counts");
    check(std::get<ProductionDisc>(catalog.discs.at(DiscPool::Beta)[2].content).rolls == std::vector{3, 12}, "Multi-roll disc remains one physical component");
    check(std::get<PirateBaseDisc>(catalog.discs.at(DiscPool::Hexagon)[2].content).cannonStrength == 4, "Pirate requirement");
    check(std::get<IcePlanetDisc>(catalog.discs.at(DiscPool::Hexagon)[4].content).requirement == 3, "Ice requirement");
    check(catalog.discs.at(DiscPool::Triangle)[1] != catalog.discs.at(DiscPool::Triangle)[2], "Identical printed values retain distinct identities");

    std::ifstream file(path); Json source; file >> source;
    const auto bad = [&](auto edit) {
        auto j = source; edit(j);
        rejects([&] { SectorCatalogLoader::fromJson(j.dump()); }, "Invalid catalog accepted");
    };
    bad([](auto& j) { j.erase("schemaVersion"); });
    bad([](auto& j) { j["schemaVersion"] = 2; });
    bad([](auto& j) { j["schemaVersion"] = 3.0; });
    bad([](auto& j) { j["planetarySystems"][1]["id"] = j["planetarySystems"][0]["id"]; });
    bad([](auto& j) { j["planetarySystems"][0]["type"] = "unknown"; });
    bad([](auto& j) { j["planetarySystems"][0]["starBack"] = "threeStars"; });
    bad([](auto& j) { j["planetarySystems"][0]["planetsClockwise"].erase(0); });
    bad([](auto& j) { j["planetarySystems"][0]["planetsClockwise"][0]["resource"] = "water"; });
    bad([](auto& j) { j["planetarySystems"][0]["planetsClockwise"][0]["numberDiscSymbol"] = "circle"; });
    bad([](auto& j) { j["planetarySystems"][0]["planetsClockwise"][0]["slot"] = 2; });
    bad([](auto& j) { j["startingSystems"][1]["startingTag"] = "alpha"; });
    bad([](auto& j) { j["numberDiscs"]["greekStartingPools"]["alpha"].erase(0); });
    bad([](auto& j) { j["numberDiscs"]["explorationSymbolPools"]["triangle"][0]["kind"] = "unknown"; });
    bad([](auto& j) { j["numberDiscs"]["explorationSymbolPools"]["triangle"][0]["rolls"] = Json::array({13}); });
    bad([](auto& j) { j["numberDiscs"]["explorationSymbolPools"]["triangle"][0]["rolls"] = Json::array({4, 4}); });
    bad([](auto& j) { j["numberDiscs"]["explorationSymbolPools"]["hexagon"][2]["requirement"] = -1; });
    bad([](auto& j) { j["numberDiscs"]["explorationSymbolPools"]["hexagon"][2]["requirement"] = 1.5; });
    rejects([] { SectorCatalogLoader::fromJson(std::string(1024 * 1024 + 1, ' ')); }, "Oversized catalog accepted");
}

void geometryChecks()
{
    board::BoardDefinition up, down;
    up.hexes = {{{0, 0}}, {{0, 1}}, {{-1, 1}}};
    down.hexes = {{{1, -1}}, {{0, 0}}, {{0, -1}}};
    const auto a = physicalPlanetSlots(board::BoardTopology(up), {0, 2});
    const auto b = physicalPlanetSlots(board::BoardTopology(down), {0, -2});
    check(a == std::array<board::HexCoord, 3>{{{0, 0}, {0, 1}, {-1, 1}}}, "Apex up: top, bottom-right, bottom-left");
    check(b == std::array<board::HexCoord, 3>{{{0, 0}, {0, -1}, {1, -1}}}, "Apex down: bottom, upper-left, upper-right");
    for (auto positions : {a, b})
    {
        check(std::set<board::HexCoord>(positions.begin(), positions.end()).size() == 3, "Three distinct physical hexes");
        check(2 * (2 * positions[0].q + positions[0].r)
            == 2 * positions[1].q + positions[1].r + 2 * positions[2].q + positions[2].r, "Apex is horizontally centered");
    }
    std::reverse(up.hexes.begin(), up.hexes.end());
    check(physicalPlanetSlots(board::BoardTopology(up), {0, 2}) == a, "Geometry ignores insertion order");
    rejects([&] { physicalPlanetSlots(board::BoardTopology(up), {99, 99}); }, "Missing center accepted");
}

void generationChecks(const board::BoardDefinition& board, const SectorCatalog& catalog)
{
    const auto setup = generateMatchSetup(board, catalog, 42);
    check(setup == generateMatchSetup(board, catalog, 42), "Same seed reproduces complete data");
    check(setup != generateMatchSetup(board, catalog, 43), "Different seeds can differ");
    auto reordered = board;
    std::reverse(reordered.sectors.begin(), reordered.sectors.end());
    std::reverse(reordered.hexes.begin(), reordered.hexes.end());
    auto reorderedCatalog = catalog;
    std::reverse(reorderedCatalog.sectors.begin(), reorderedCatalog.sectors.end());
    for (auto& [pool, discs] : reorderedCatalog.discs) std::reverse(discs.begin(), discs.end());
    check(setup == generateMatchSetup(reordered, reorderedCatalog, 42), "Canonical ordering before random draws");

    std::set<int> rotations;
    for (std::uint32_t seed = 0; seed < 20; ++seed)
    {
        const auto match = generateMatchSetup(board, catalog, seed);
        std::array<int, 4> kinds{};
        std::array<int, 2> ratings{};
        std::set<std::string> sectors;
        std::set<std::pair<DiscPool, int>> discs;
        int startingDiscs = 0, explorationDiscs = 0, specials = 0, multi = 0;
        for (const auto& sector : match.sectors)
        {
            check(sectors.insert(sector.catalogId).second, "No repeated sector instances");
            ++kinds[static_cast<int>(sector.type)];
            if (sector.stars) ++ratings[static_cast<int>(*sector.stars)];
            const auto it = std::find_if(catalog.sectors.begin(), catalog.sectors.end(), [&](const auto& s) { return s.id == sector.catalogId; });
            check(it != catalog.sectors.end() && sector.stars == it->stars, "Correct catalog content and rating");
            if (sector.startingTag)
                check(sector.clockwiseOffset == 0 && sector.catalogId == std::string("starting-") + board::startingTagName(*sector.startingTag), "Fixed starting identity and orientation");
            else if (!sector.planets.empty()) rotations.insert(sector.clockwiseOffset);
            for (std::size_t slot = 0; slot < sector.planets.size(); ++slot)
            {
                const auto& planet = sector.planets[slot];
                check(planet.catalogPlanetIndex == (static_cast<int>(slot) + sector.clockwiseOffset) % 3, "Rotation is cyclic, never a reflection");
                check(planet.resource == it->planetsClockwise[planet.catalogPlanetIndex].resource
                    && planet.symbol == it->planetsClockwise[planet.catalogPlanetIndex].symbol, "Planet retains catalog identity");
                const auto& d = planet.disc;
                check(discs.emplace(d.pool, d.sourceIndex).second, "No repeated physical disc");
                check(d == catalog.discs.at(d.pool).at(d.sourceIndex), "Full original disc content retained");
                check(d.pool == (sector.startingTag ? startingDiscPool(*sector.startingTag) : explorationDiscPool(*planet.symbol)), "Compatible disc pool");
                if (sector.startingTag) ++startingDiscs; else ++explorationDiscs;
                if (const auto* p = std::get_if<ProductionDisc>(&d.content)) multi += p->rolls.size() > 1;
                else ++specials;
            }
        }
        check(kinds == std::array{8, 4, 4, 3} && ratings == std::array{8, 7}, "Classic fills 19 slots, excludes exactly one one-star empty");
        check(startingDiscs == 12 && explorationDiscs == 24 && specials == 5 && multi == 2, "Classic assigns all 36 discs including specials and multi-rolls");
    }
    check(rotations.size() == 3, "All three rotations exercised");
    auto custom = board;
    std::erase_if(custom.sectors, [](const auto& s) {
        return s.type == board::SectorType::TwoStar || s.tag == board::StartingTag::Gamma || s.tag == board::StartingTag::Delta;
    });
    check(generateMatchSetup(custom, catalog, 42).sectors.size() == 10, "Custom subset with omitted starts and discovery slots");
    for (auto& s : custom.sectors) if (s.type == board::SectorType::OneStar) s.type = board::SectorType::TwoStar;
    rejects([&] { generateMatchSetup(custom, catalog, 42); }, "Insufficient two-star inventory accepted");
    custom = board;
    for (auto& s : custom.sectors) if (s.type == board::SectorType::TwoStar) s.type = board::SectorType::OneStar;
    rejects([&] { generateMatchSetup(custom, catalog, 42); }, "Insufficient one-star inventory accepted");
    custom = board;
    for (auto& s : custom.sectors) if (s.tag == board::StartingTag::Alpha) s.tag = board::StartingTag::Epsilon;
    rejects([&] { generateMatchSetup(custom, catalog, 42); }, "Epsilon content fabricated");
    auto insufficient = catalog; insufficient.discs[DiscPool::Hexagon].clear();
    rejects([&] { generateMatchSetup(board, insufficient, 42); }, "Missing disc inventory accepted");
}

void serializationChecks(const board::BoardDefinition& board, const ResolvedMatchSetup& setup)
{
    const auto text = MatchSetupSerializer::toJson(setup, board);
    check(MatchSetupSerializer::fromJson(text, board) == setup, "Complete wire round-trip without catalog");
    const auto source = Json::parse(text);
    const auto bad = [&](auto edit) {
        auto j = source; edit(j);
        rejects([&] { MatchSetupSerializer::fromJson(j.dump(), board); }, "Invalid setup accepted");
    };
    bad([](auto& j) { j.erase("seed"); });
    bad([](auto& j) { j["seed"] = -1; });
    bad([](auto& j) { j["seed"] = 4294967296ULL; });
    bad([](auto& j) { j["version"] = 2; });
    bad([](auto& j) { j["sectors"].erase(0); });
    bad([](auto& j) { j["sectors"][1]["node"] = j["sectors"][0]["node"]; });
    bad([](auto& j) { j["sectors"][1]["catalogId"] = j["sectors"][0]["catalogId"]; });
    bad([](auto& j) { j["sectors"][0]["clockwiseOffset"] = 3; });
    bad([](auto& j) { j["sectors"][0]["type"] = "invalid"; });
    const auto badPlanet = [&](auto edit) {
        bad([&](auto& j) {
            for (auto& s : j["sectors"]) if (s["planets"].size() == 3) { edit(s); break; }
        });
    };
    badPlanet([](auto& s) { s["planets"][0]["hex"] = Json::array({100, 100}); });
    badPlanet([](auto& s) { std::swap(s["planets"][1], s["planets"][2]); });
    badPlanet([](auto& s) { s["planets"][0]["disc"]["pool"] = "reserve"; });
    badPlanet([](auto& s) { s["planets"][0]["disc"]["sourceIndex"] = 999; });
    badPlanet([](auto& s) { s["planets"][0]["disc"] = s["planets"][1]["disc"]; });
    badPlanet([](auto& s) { s["planets"][0]["resource"] = "unknown"; });
    rejects([&] { MatchSetupSerializer::fromJson(text.substr(0, text.size() / 2), board); }, "Incomplete data accepted");
    rejects([&] { MatchSetupSerializer::fromJson(std::string(MatchSetupSerializer::maxBytes + 1, ' '), board); }, "Oversized setup accepted");
    rejects([&] { MatchSetupSerializer::fromJson(std::string(100, '[') + std::string(100, ']'), board); }, "Deep JSON accepted");
}

void renderChecks(const board::BoardDefinition& board, const ResolvedMatchSetup& setup, const char* preview)
{
    SDL_Surface* surface = SDL_CreateSurface(1800, 1100, SDL_PIXELFORMAT_RGBA32);
    check(surface != nullptr, "Create SDL render surface");
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    check(renderer != nullptr, "Create software renderer");
    const SDL_FRect viewport{0, 0, 1800, 1100};
    const board::BoardTopology topology(board);
    BoardRenderer view; view.fit(topology, viewport);
    DiscoveryState discovered(board);
    for (const auto& sector : board.sectors) if (!discovered.discovered(sector.node))
        discovered.reveal({sector.node, 1, 1, 1, 1, topology.nodes()[topology.findNode(sector.node)->neighbors.front()].coord});
    const auto publicSetup = publicMatchSetup(setup, discovered);
    view.render(renderer, board, topology, viewport, &publicSetup);
    SDL_RenderPresent(renderer);
    const auto origin = view.toScreen({0, 0}, viewport);
    const double scale = view.toScreen({1, 0}, viewport).x - origin.x;
    const std::array<SDL_Color, 5> colors{{{205, 65, 68, 255}, {235, 145, 45, 255}, {65, 130, 225, 255}, {65, 180, 100, 255}, {191, 95, 215, 255}}};
    for (int i=0;i<5;++i)
        check(art::resources[i].r==colors[i].r && art::resources[i].g==colors[i].g && art::resources[i].b==colors[i].b,
            "Shared resource palette unchanged");
    const auto shaded=[](SDL_Color pixel,SDL_Color base) {
        // Terrain modifies brightness uniformly across the three channels.
        const double light=double(pixel.r+pixel.g+pixel.b)/(base.r+base.g+base.b);
        return light>.30 && light<1.10 && std::abs(pixel.r-light*base.r)<3 &&
            std::abs(pixel.g-light*base.g)<3 && std::abs(pixel.b-light*base.b)<3;
    };
    for (const auto& sector : setup.sectors)
        for (const auto& planet : sector.planets)
        {
            const auto position = view.toScreen(BoardRenderer::world({2 * planet.hex.q + planet.hex.r, 3 * planet.hex.r}), viewport);
            const bool ice=std::holds_alternative<IcePlanetDisc>(planet.disc.content);
            const bool pirate=std::holds_alternative<PirateBaseDisc>(planet.disc.content);
            for (double latitude : {-.6,(ice || pirate) ? .86 : .6})
            {
                SDL_Color pixel;
                check(SDL_ReadSurfacePixel(surface, int(position.x),int(position.y+scale*.55*latitude),
                    &pixel.r,&pixel.g,&pixel.b,&pixel.a),"Read planet pixel");
                if (ice || pirate)
                {
                    const auto expected=ice ? SDL_Color{115,200,235,255} : SDL_Color{105,25,40,255};
                    // The symbol above the label can cover the upper sample.
                    if (latitude>0) check(pixel.r==expected.r && pixel.g==expected.g && pixel.b==expected.b,
                        "Special artwork reaches the outer planet rim");
                }
                else check(shaded(pixel,colors[int(planet.resource)]),"Ordinary planets retain their resource hue");
            }
        }
    if (preview) check(SDL_SavePNG(surface, preview), "Save resolved board preview");
    // Changing the resource behind a locked token must not change even the rim.
    auto changed=publicSetup;
    bool hasIce=false, hasPirate=false;
    for (auto& sector:changed.sectors)
        for (auto& planet:sector.planets)
        {
            const bool ice=std::holds_alternative<IcePlanetDisc>(planet.disc.content);
            const bool pirate=std::holds_alternative<PirateBaseDisc>(planet.disc.content);
            hasIce|=ice;
            hasPirate|=pirate;
            if (ice || pirate)
                planet.resource=planet.resource==PlanetResource::Ore ? PlanetResource::Fuel : PlanetResource::Ore;
        }
    check(hasIce && hasPirate,"Render fixture includes both special planets");
    const auto* pixels=static_cast<const unsigned char*>(surface->pixels);
    const std::vector<unsigned char> original(pixels,pixels+surface->pitch*surface->h);
    view.render(renderer,board,topology,viewport,&changed);
    SDL_RenderPresent(renderer);
    check(std::memcmp(surface->pixels,original.data(),original.size())==0,"Locked planets conceal all resource pixels");

    const auto hidden = publicMatchSetup(setup, DiscoveryState(board));
    view.render(renderer, board, topology, viewport, &hidden);
    SDL_RenderPresent(renderer);
    for (const auto& sector : setup.sectors)
        if (sector.type == SectorContentType::PlanetarySystem)
        {
            const auto& planet = sector.planets[0];
            const auto position = view.toScreen(BoardRenderer::world({2 * planet.hex.q + planet.hex.r, 3 * planet.hex.r}), viewport);
            SDL_Color pixel;
            SDL_ReadSurfacePixel(surface, static_cast<int>(position.x), static_cast<int>(position.y), &pixel.r, &pixel.g, &pixel.b, &pixel.a);
            const auto expected = colors[static_cast<int>(planet.resource)];
            check(!shaded(pixel,expected), "Presentation option hides discovery content");
        }
    SDL_DestroyRenderer(renderer); SDL_DestroySurface(surface); SDL_Quit();
}
}

int main(int argc, char** argv)
{
    try
    {
        check(argc >= 3, "Supply classic map and catalog paths");
        const auto board = board::BoardSerializer::load(argv[1]);
        const auto catalog = SectorCatalogLoader::load(argv[2]);
        catalogChecks(argv[2], catalog);
        geometryChecks();
        generationChecks(board, catalog);
        const auto setup = generateMatchSetup(board, catalog, 42);
        serializationChecks(board, setup);
        renderChecks(board, setup, argc >= 4 ? argv[3] : nullptr);
        std::cout << "Passed " << checks << " catalog, geometry, setup, serialization and rendering checks.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
