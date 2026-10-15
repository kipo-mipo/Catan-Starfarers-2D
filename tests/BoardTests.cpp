#include "board/BoardSerializer.hpp"
#include "board/BoardTopology.hpp"
#include "board/BoardValidator.hpp"
#include "EditorGeometry.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
int checks = 0;
void check(bool condition, const char* message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
template<class Function>
void rejects(Function operation, const char* message)
{
    bool rejected = false;
    try { operation(); }
    catch (const std::exception&) { rejected = true; }
    check(rejected, message);
}
board::BoardDefinition makeBoard(std::initializer_list<board::HexCoord> coordinates)
{
    board::BoardDefinition result;
    for (const auto coord : coordinates) result.hexes.push_back({coord});
    return result;
}
bool hasError(const board::BoardDefinition& definition)
{
    // Geometry tests intentionally use unfinished boards. Completeness has
    // separate tests below and is always required by the serializer.
    return board::BoardValidator::hasErrors(board::BoardValidator::validate(definition, board::ValidationMode::Editing));
}

board::BoardDefinition completeBoard(board::BoardDefinition definition)
{
    using namespace board;
    std::set<StartingTag> tags;
    for (auto& sector : definition.sectors)
        if (sector.type == SectorType::StartingPlanet)
        {
            if (!sector.tag)
                for (const auto tag : StartingTags)
                    if (!tags.contains(tag)) { sector.tag = tag; break; }
            tags.insert(*sector.tag);
        }
    // Add remote, separated starts to persistence fixtures without changing
    // the local geometry that each test is investigating.
    while (tags.size() < 2)
    {
        const int q = 100 + 3 * static_cast<int>(tags.size());
        definition.hexes.push_back({{q, 100}});
        definition.hexes.push_back({{q + 1, 100}});
        definition.hexes.push_back({{q + 1, 99}});
        const auto tag = *std::find_if(StartingTags.begin(), StartingTags.end(), [&](auto value) { return !tags.contains(value); });
        definition.sectors.push_back({{2 * q + 101, 299}, SectorType::StartingPlanet, tag});
        tags.insert(tag);
    }
    return definition;
}

bool roundTrips(const board::BoardDefinition& definition)
{
    const auto complete = completeBoard(definition);
    return board::BoardSerializer::fromJson(board::BoardSerializer::toJson(complete)) == complete;
}

void testStartingTags()
{
    using namespace board;
    const auto completeError = [](const BoardDefinition& definition)
        { return BoardValidator::hasErrors(BoardValidator::validate(definition)); };
    BoardDefinition definition;
    check(completeError(definition), "Zero starts fail complete-map validation");
    check(!hasError(definition), "Empty map can still be edited");
    rejects([&] { BoardSerializer::toJson(definition); }, "Cannot save a map with zero starts");
    for (std::size_t i = 0; i < StartingTags.size(); ++i)
    {
        const int q = static_cast<int>(i) * 3;
        definition.hexes.push_back({{q, 0}});
        definition.hexes.push_back({{q + 1, 0}});
        definition.hexes.push_back({{q + 1, -1}});
        definition.sectors.push_back({{2 * q + 1, -1}, SectorType::StartingPlanet, StartingTags[i]});
        check(!hasError(definition), "Placing each unique tag is legal while editing");
        check(completeError(definition) == (i == 0), "Minimum two starting planets required");
        if (i == 0) rejects([&] { BoardSerializer::toJson(definition); }, "Cannot save a map with one start");
        else check(BoardSerializer::fromJson(BoardSerializer::toJson(definition)) == definition, "Each unique tag survives save/load");
    }
    auto invalid = definition;
    invalid.sectors.back().tag = StartingTag::Alpha;
    check(completeError(invalid) && hasError(invalid), "Duplicate tags are errors in complete and editing validation");
    rejects([&] { BoardSerializer::toJson(invalid); }, "Duplicate tags cannot be saved");
    invalid.sectors.back().tag = static_cast<StartingTag>(999);
    check(completeError(invalid) && hasError(invalid), "Invalid tag enum rejected");
    invalid = definition;
    invalid.sectors.back().tag.reset();
    check(completeError(invalid) && !hasError(invalid), "Missing legacy tags can be repaired but do not validate");
    invalid = definition;
    invalid.sectors.back().type = SectorType::OneStar;
    check(completeError(invalid) && hasError(invalid), "Non-starting sectors cannot carry starting tags");
    const auto original = BoardSerializer::toJson(definition);
    auto replace = [](std::string text, const std::string& from, const std::string& to)
    {
        const auto pos = text.find(from);
        check(pos != std::string::npos, "JSON tag test fixture field exists");
        text.replace(pos, from.size(), to);
        return text;
    };
    for (const auto* bad : {"alpha", "omega", "Alpha"})
    {
        const auto json = replace(original, "\"tag\": \"beta\"", std::string("\"tag\": \"") + bad + "\"");
        rejects([&] { BoardSerializer::fromJson(json); }, "Duplicate and unsupported tag strings rejected on load");
    }
    const auto missing = replace(original, "\"tag\": \"alpha\",", "");
    rejects([&] { BoardSerializer::fromJson(missing); }, "V3 requires a starting tag");
    auto legacy = replace(missing, "\"version\": 3", "\"version\": 2");
    auto repaired = BoardSerializer::fromJson(legacy);
    check(!repaired.sectors.front().tag && completeError(repaired), "V2 missing tag preserved for explicit repair");
    repaired.sectors.front().tag = StartingTag::Alpha;
    check(repaired == definition && !completeError(repaired), "Selecting the missing tag repairs the old map");
    auto fewerStarts = original;
    for (const auto tag : {StartingTag::Beta, StartingTag::Gamma, StartingTag::Delta, StartingTag::Epsilon, StartingTag::Zeta})
    {
        const auto field = std::string("\"tag\": \"") + startingTagName(tag) + "\",\n      \"type\": \"StartingPlanet\"";
        fewerStarts = replace(fewerStarts, field, "\"type\": \"OneStar\"");
    }
    rejects([&] { BoardSerializer::fromJson(fewerStarts); }, "V3 loader rejects fewer than two starts");
    // Six available unique tags also imply a maximum of six starting planets.
    definition.hexes.push_back({{18, 0}});
    definition.hexes.push_back({{19, 0}});
    definition.hexes.push_back({{19, -1}});
    definition.sectors.push_back({{37, -1}, SectorType::StartingPlanet, StartingTag::Alpha});
    check(completeError(definition), "A seventh start cannot reuse a tag");
}

void testSectors()
{
    using namespace board;
    BoardDefinition layout;
    for (int q = -6; q <= 6; ++q)
        for (int r = -6; r <= 6; ++r)
            if (std::abs(q + r) <= 6) layout.hexes.push_back({{q, r}});
    const BoardTopology topology(layout);
    const VertexCoord origin{1, -1};
    const auto* center = topology.findNode(origin);
    check(center && center->hexes.size() == 3, "Sector fixture has an interior node");
    for (const auto type : {SectorType::StartingPlanet, SectorType::OneStar, SectorType::TwoStar})
    {
        auto definition = layout;
        definition.sectors.push_back({origin, type});
        check(!hasError(definition), "All three sector types can occupy interior nodes");
        check(roundTrips(definition), "Sector type and stable node persist");
        auto incomplete = makeBoard({{0, 0}});
        incomplete.sectors.push_back({origin, type});
        check(hasError(incomplete), "A one-hex boundary node cannot hold a sector");
        incomplete.hexes.push_back({{1, 0}});
        check(hasError(incomplete), "A two-hex boundary node cannot hold a sector");
        incomplete.hexes.push_back({{1, -1}});
        check(!hasError(incomplete), "Adding the third surrounding hex enables sector placement");
        incomplete.hexes.pop_back();
        check(hasError(incomplete), "Removing a supporting hex invalidates a sector even if its node remains");
        incomplete.sectors.clear();
        check(!hasError(incomplete), "Removing the sector permits supporting-hex deletion");
        const auto blocked = BoardValidator::blockedWormholeNodes(definition, topology);
        check(blocked.size() == 4 && blocked.contains(origin), "Sector blocks its occupied node and exactly three neighbors");
        for (const auto id : center->neighbors) check(blocked.contains(topology.nodes()[id].coord), "Every directly connected node is blocked");
        for (const auto& node : topology.nodes())
        {
            auto wormhole = definition;
            const VertexCoord remote{12, 2}; // Boundary node, outside this sector's exclusion zone.
            check(topology.findNode(remote) != nullptr, "Remote test endpoint exists");
            if (node.coord == remote) continue;
            wormhole.connections.push_back({ConnectionType::Wormhole, node.coord, remote});
            check(hasError(wormhole) == blocked.contains(node.coord), "Only sector node and direct neighbors block wormholes");
            std::swap(wormhole.connections.back().from, wormhole.connections.back().to);
            check(hasError(wormhole) == blocked.contains(node.coord), "Restrictions apply to both wormhole endpoints");
        }
        for (const auto otherType : {SectorType::StartingPlanet, SectorType::OneStar, SectorType::TwoStar})
        {
            auto pair = definition;
            pair.sectors.push_back({origin, otherType});
            check(hasError(pair), "Two sectors cannot share a node");
            pair.sectors.back().node = {3, -1};
            check(hasError(pair), "Overlapping sector footprints rejected for every type pair");
            pair.sectors.back().node = {5, -1};
            check(hasError(pair), "Edge-adjacent sector footprints rejected for every type pair");
            pair.sectors.back().node = {7, -1};
            check(!hasError(pair), "Exactly one empty hex of separation is sufficient");
            std::reverse(pair.sectors.begin(), pair.sectors.end());
            check(!hasError(pair), "Sector validation does not depend on placement order");
        }
    }
    auto definition = layout;
    definition.sectors = {{origin, SectorType::StartingPlanet}};
    // Compare every interior candidate around the origin to the axial-distance
    // definition, independently of the validator's neighbor-set implementation.
    for (const auto& node : topology.nodes())
    {
        if (node.hexes.size() != 3) continue;
        int nearest = 100;
        for (const auto a : center->hexes)
            for (const auto b : node.hexes)
                nearest = std::min(nearest, std::max({std::abs(a.q - b.q), std::abs(a.r - b.r), std::abs(a.q - b.q + a.r - b.r)}));
        auto candidate = definition;
        candidate.sectors.push_back({node.coord, SectorType::TwoStar});
        check(hasError(candidate) == (nearest < 2), "Sector spacing works in every direction and both vertex orientations");
    }
    auto separated = makeBoard({{0, 0}, {1, 0}, {1, -1}, {3, 0}, {4, 0}, {4, -1}});
    separated.sectors = {{origin, SectorType::StartingPlanet}, {{7, -1}, SectorType::OneStar}};
    check(!hasError(separated), "Missing hexes count as empty separation");
    definition.sectors.push_back({{7, -1}, SectorType::OneStar});
    definition.sectors.push_back({{-5, -1}, SectorType::TwoStar});
    check(roundTrips(definition), "Mixed sectors round trip together");
    auto malformed = definition;
    malformed.sectors.front().node = {999, 999};
    check(hasError(malformed), "Nonexistent sector node rejected");
    malformed.sectors.front() = {origin, static_cast<SectorType>(99)};
    check(hasError(malformed), "Invalid sector enum rejected");
    malformed = definition;
    malformed.connections.push_back({ConnectionType::Wormhole, origin, {12, 2}});
    check(hasError(malformed), "Placing a sector on an existing wormhole is also rejected");
    rejects([&] { BoardSerializer::toJson(completeBoard(malformed)); }, "Saving a sector-wormhole conflict rejected");
    malformed.sectors.clear();
    auto json = BoardSerializer::toJson(completeBoard(malformed));
    const auto at = json.find("\"sectors\": [") + std::string("\"sectors\": [").size();
    json.insert(at, "{\"node\":{\"x\":1,\"y\":-1},\"type\":\"StartingPlanet\",\"tag\":\"gamma\"},");
    rejects([&] { BoardSerializer::fromJson(json); }, "Loading a sector-wormhole conflict rejected");
    json = BoardSerializer::toJson(completeBoard(definition));
    const auto typeAt = json.find("StartingPlanet");
    json.replace(typeAt, std::string("StartingPlanet").size(), "UnknownSector");
    rejects([&] { BoardSerializer::fromJson(json); }, "Unknown sector JSON type rejected");

    const std::string legacy = R"({"version":1,"name":"Legacy","hexes":[{"coord":{"q":0,"r":0},"type":"sector","name":"","startingSector":true}],"vertices":[],"edges":[],"connections":[]})";
    const auto loaded = BoardSerializer::fromJson(legacy);
    check(loaded.sectors.empty() && loaded.hexes.front().startingSector, "V1 data retained without guessing a node for legacy start flags");
    rejects([&] { BoardSerializer::toJson(loaded); }, "Legacy boards must be completed before saving");
    check(roundTrips(loaded), "Completed legacy boards retain legacy metadata");
    for (const auto* kind : {"hex", "edge"})
    {
        auto legacyEndpoint = BoardSerializer::toJson(completeBoard(makeBoard({{0, 0}})));
        const auto connectionsAt = legacyEndpoint.find("\"connections\": []");
        legacyEndpoint.replace(connectionsAt, std::string("\"connections\": []").size(),
            std::string("\"connections\": [{\"type\":\"Wormhole\",\"from\":{\"kind\":\"") + kind
            + "\"},\"to\":{\"kind\":\"vertex\",\"coord\":{\"x\":0,\"y\":-2}}}]");
        rejects([&] { BoardSerializer::fromJson(legacyEndpoint); }, "Non-node wormhole JSON endpoints rejected");
    }
}
}

int main(int argc, char* argv[])
{
    using namespace board;
    try
    {
        auto definition = makeBoard({{0, 0}});
        const BoardTopology single(definition);
        check(single.nodes().size() == 6 && single.edges().size() == 6, "Single hex: 6 vertices, 6 edges");
        for (const auto& node : single.nodes()) check(node.hexes.size() == 1 && node.neighbors.size() == 2, "Boundary nodes are ordinary valid nodes");
        check(!hasError(definition), "An unfinished board remains editable");
        definition.hexes.push_back({{1, 0}});
        const BoardTopology pair(definition);
        check(pair.nodes().size() == 10 && pair.edges().size() == 11, "Two hexes: 10 vertices, 11 edges");
        check(std::count_if(pair.edges().begin(), pair.edges().end(), [](const auto& edge) { return edge.hexes.size() == 2; }) == 1,
              "One deduplicated shared edge");
        for (const auto adjacent : neighbors({0, 0}))
        {
            const BoardTopology direction(makeBoard({{0, 0}, adjacent}));
            check(direction.nodes().size() == 10 && direction.edges().size() == 11, "Sharing works in all six directions");
        }
        definition.hexes.push_back({{1, -1}});
        const BoardTopology triple(definition);
        const auto* shared = triple.findNode({1, -1});
        check(shared && shared->hexes.size() == 3 && shared->neighbors.size() == 3, "Three hexes meet at exactly one shared corner");
        check(std::count_if(triple.nodes().begin(), triple.nodes().end(), [](const auto& node) { return node.hexes.size() == 3; }) == 1,
              "Exactly one triple-shared vertex");
        for (const auto& edge : triple.edges())
        {
            check(triple.nodes().at(edge.nodes[0]).coord == edge.key.a && triple.nodes().at(edge.nodes[1]).coord == edge.key.b,
                  "Edge IDs resolve to the correct endpoints");
            const auto& from = triple.nodes()[edge.nodes[0]];
            const auto& to = triple.nodes()[edge.nodes[1]];
            check(std::count(from.neighbors.begin(), from.neighbors.end(), to.id) == 1
               && std::count(to.neighbors.begin(), to.neighbors.end(), from.id) == 1, "Adjacency is reciprocal and unique");
        }
        std::reverse(definition.hexes.begin(), definition.hexes.end());
        const BoardTopology reordered(definition);
        check(triple.nodes() == reordered.nodes() && triple.edges() == reordered.edges(), "Deterministic topology independent of insertion order");
        definition.hexes.erase(definition.hexes.begin());
        const BoardTopology deleted(definition);
        check(deleted.nodes() == pair.nodes() && deleted.edges() == pair.edges(), "Deleting a hex regenerates correct topology");
        definition.name = "Round-trip test";
        definition.hexes.front().type = "planet";
        definition.hexes.front().name = "Named sector";
        definition.hexes.front().startingSector = true;
        definition.vertexProperties[{1, -1}].label = "Shared corner";
        const EdgeKey edge{{1, 1}, {1, -1}};
        definition.edgeProperties[edge].label = "Shared boundary";
        definition.connections = {{ConnectionType::Wormhole, {1, -1}, {1, 1}},
                                  {ConnectionType::Wormhole, {0, -2}, {2, -2}}};
        check(!hasError(definition), "Node-to-node wormhole endpoints are valid");
        const BoardTopology withLinks(definition);
        check(withLinks.connections() == definition.connections && withLinks.edges() == pair.edges(), "Special connections stay separate from ordinary adjacency");
        definition = completeBoard(definition);
        const auto json = BoardSerializer::toJson(definition);
        const auto loaded = BoardSerializer::fromJson(json);
        check(loaded == definition && BoardSerializer::fromJson(BoardSerializer::toJson(loaded)) == loaded,
              "Load/save/load preserves all properties and locations");
        check(json.find("neighbors") == std::string::npos && json.find("NodeId") == std::string::npos, "Persistence excludes generated topology");
        auto invalid = definition;
        invalid.connections[0].to = VertexCoord{777, 777};
        check(hasError(invalid), "Invalid endpoint rejected by validator");
        rejects([&] { BoardSerializer::toJson(invalid); }, "Invalid endpoint rejected before saving");
        auto invalidJson = json;
        const auto replaceAt = invalidJson.find("\"x\": 1");
        check(replaceAt != std::string::npos, "Test fixture has vertex endpoint");
        invalidJson.replace(replaceAt, 6, "\"x\": 777");
        rejects([&] { BoardSerializer::fromJson(invalidJson); }, "Invalid endpoint rejected on loading");
        invalid = definition;
        auto reversedConnection = invalid.connections.front();
        std::swap(reversedConnection.from, reversedConnection.to);
        invalid.connections.push_back(reversedConnection);
        check(hasError(invalid), "Reversed duplicate connection rejected");
        invalid = definition;
        invalid.connections.front().to = invalid.connections.front().from;
        check(hasError(invalid), "Self-connection rejected");
        invalid = definition;
        invalid.hexes.push_back(invalid.hexes.front());
        check(hasError(invalid), "Duplicate hex coordinates rejected");
        rejects([&] { BoardTopology topology(invalid); }, "Topology itself rejects duplicate hexes");
        rejects([&] { corners({std::numeric_limits<int>::max(), 0}); }, "Coordinate overflow rejected before arithmetic");
        invalid = definition;
        invalid.vertexProperties[{999, 999}].label = "Unused";
        check(!hasError(invalid), "Unused properties warn without discarding data");
        check(BoardSerializer::fromJson(BoardSerializer::toJson(invalid)) == invalid, "Unused properties survive a round trip");
        check(!hasError(makeBoard({{-7, 2}, {20, -20}})), "Disconnected and negative-coordinate layouts are valid");
        rejects([] { BoardSerializer::fromJson("{"); }, "Malformed JSON rejected");
        rejects([] { BoardSerializer::fromJson("{\"version\":99}"); }, "Unsupported format rejected");
        rejects([] { BoardSerializer::fromJson("{\"version\":1.0}"); }, "Fractional numeric representation rejected");
        rejects([] { BoardSerializer::fromJson("{\"version\":18446744073709551615}"); }, "Oversized unsigned integer rejected");
        rejects([] { BoardSerializer::fromJson("{\"version\":1,\"version\":1}"); }, "Duplicate JSON keys rejected");
        rejects([] { BoardSerializer::fromJson("{\"version\":1,\"name\":\"Bad\",\"hexes\":{}}"); }, "Wrong container type rejected");

        const auto file = std::filesystem::temp_directory_path() / ("board-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
        BoardSerializer::save(definition, file);
        check(BoardSerializer::load(file) == definition, "Filesystem save/load");
        BoardSerializer::save(loaded, file);
        check(BoardSerializer::load(file) == loaded, "Saving over existing file");
        invalid = definition;
        invalid.hexes.push_back(invalid.hexes.front());
        rejects([&] { BoardSerializer::save(invalid, file); }, "Invalid save rejected");
        check(BoardSerializer::load(file) == loaded, "Invalid save preserves existing file");
        std::filesystem::remove(file);

        editor::Camera camera{{1732048, -1500000}, 73};
        const editor::Point origin{325, 40}, size{900, 740};
        const auto original = editor::world(HexCoord{999999, -999998});
        const auto screen = camera.toScreen(original, origin, size);
        const auto restored = camera.toWorld(screen, origin, size);
        check(std::hypot(original.x - restored.x, original.y - restored.y) < 1e-8, "Camera inverse at large coordinates");
        camera.zoomAt(1.7, screen, origin, size);
        const auto anchored = camera.toScreen(original, origin, size);
        check(std::hypot(screen.x - anchored.x, screen.y - anchored.y) < 1e-6, "Zoom keeps mouse world position fixed");
        for (int q = -5; q <= 5; ++q)
            for (int r = -5; r <= 5; ++r)
                check(editor::hexAt(editor::world(HexCoord{q, r})) == HexCoord{q, r}, "Hex center picking round trip");
        check(!editor::hexAt({std::numeric_limits<double>::infinity(), 0}), "Nonfinite picking input rejected");
        check(!editor::hexAt({1e30, 0}), "Out-of-range picking input rejected");
        check(std::abs(editor::distanceToSegment({1, 1}, {0, 0}, {2, 0}) - 1) < 1e-9, "Edge picking distance");
        if (argc > 1)
            for (const auto& entry : std::filesystem::directory_iterator(argv[1]))
            {
                if (entry.path().extension() != ".json") continue;
                const auto sample = BoardSerializer::load(entry.path());
                check(!sample.hexes.empty() && !hasError(sample), "Sample map loads and validates");
            }
        testSectors();
        testStartingTags();
        std::cout << "Passed " << checks << " board and geometry checks.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "BoardTests: " << exception.what() << '\n';
        return 1;
    }
}
