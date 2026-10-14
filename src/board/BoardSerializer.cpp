#include "board/BoardSerializer.hpp"
#include "board/BoardValidator.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <fstream>
#include <limits>
#include <set>
#include <stdexcept>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace board
{
namespace
{
using Json = nlohmann::json;
constexpr std::size_t MaxFileBytes = 16 * 1024 * 1024;

int integer(const Json& value)
{
    if (!value.is_number_integer()) throw std::runtime_error("Expected an integer coordinate or version.");
    if (value.is_number_unsigned())
    {
        if (value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
            throw std::runtime_error("Integer exceeds supported range.");
    }
    else if (value.get<std::int64_t>() < std::numeric_limits<int>::min()
          || value.get<std::int64_t>() > std::numeric_limits<int>::max())
        throw std::runtime_error("Integer exceeds supported range.");
    return value.get<int>();
}

void requireArray(const Json& value)
{
    if (!value.is_array()) throw std::runtime_error("Expected a JSON array.");
}
HexCoord readHex(const Json& value) { return {integer(value.at("q")), integer(value.at("r"))}; }
VertexCoord readVertex(const Json& value) { return {integer(value.at("x")), integer(value.at("y"))}; }
EdgeKey readEdge(const Json& value) { return {readVertex(value.at("a")), readVertex(value.at("b"))}; }
Json writeHex(HexCoord coord) { return {{"q", coord.q}, {"r", coord.r}}; }
Json writeVertex(VertexCoord coord) { return {{"x", coord.x}, {"y", coord.y}}; }
Json writeEdge(EdgeKey key) { return {{"a", writeVertex(key.a)}, {"b", writeVertex(key.b)}}; }

VertexCoord readWormholeEndpoint(const Json& value)
{
    const auto kind = value.at("kind").get<std::string>();
    if (kind == "vertex") return readVertex(value.at("coord"));
    throw std::runtime_error("Wormholes require vertex endpoints. Replace the legacy '" + kind + "' endpoint with a node coordinate.");
}
Json writeWormholeEndpoint(VertexCoord coord)
{
    return {{"kind", "vertex"}, {"coord", writeVertex(coord)}};
}
SectorType readSectorType(const Json& value)
{
    const auto type = value.get<std::string>();
    if (type == "StartingPlanet") return SectorType::StartingPlanet;
    if (type == "OneStar") return SectorType::OneStar;
    if (type == "TwoStar") return SectorType::TwoStar;
    throw std::runtime_error("Unknown sector type: " + type);
}
const char* writeSectorType(SectorType type)
{
    switch (type)
    {
    case SectorType::StartingPlanet: return "StartingPlanet";
    case SectorType::OneStar: return "OneStar";
    case SectorType::TwoStar: return "TwoStar";
    }
    throw std::runtime_error("Unsupported sector type.");
}
StartingTag readStartingTag(const Json& value)
{
    const auto name = value.get<std::string>();
    for (const auto tag : StartingTags)
        if (name == startingTagName(tag)) return tag;
    throw std::runtime_error("Unknown starting tag: " + name + ". Expected alpha, beta, gamma, delta, epsilon, or zeta.");
}
void requireValid(const BoardDefinition& definition, ValidationMode mode = ValidationMode::Complete)
{
    std::string errors;
    for (const auto& issue : BoardValidator::validate(definition, mode))
        if (issue.severity == Severity::Error) errors += issue.message + "\n";
    if (!errors.empty()) throw std::runtime_error(errors);
}
}

BoardDefinition BoardSerializer::fromJson(std::string_view text)
{
    if (text.size() > MaxFileBytes) throw std::runtime_error("Board file exceeds 16 MiB.");
    try
    {
        // Do not silently let a later JSON object key replace an earlier one.
        std::vector<std::set<std::string>> objectKeys;
        const auto root = Json::parse(text, [&](int depth, Json::parse_event_t event, Json& parsed)
        {
            if (depth > 32) throw std::runtime_error("JSON nesting exceeds 32 levels.");
            if (event == Json::parse_event_t::object_start) objectKeys.emplace_back();
            if (event == Json::parse_event_t::object_end) objectKeys.pop_back();
            if (event == Json::parse_event_t::key && !objectKeys.back().insert(parsed.get<std::string>()).second)
                throw std::runtime_error("Duplicate JSON object key: " + parsed.get<std::string>());
            return true;
        });
        const int version = integer(root.at("version"));
        if (version < 1 || version > BoardDefinition::FormatVersion)
            throw std::runtime_error("Unsupported board format version (expected 1, 2, or 3).");
        BoardDefinition result;
        result.name = root.at("name").get<std::string>();
        requireArray(root.at("hexes"));
        if (root.at("hexes").size() > MaxHexCount) throw std::runtime_error("Board exceeds 10000 hexes.");
        for (const auto& item : root.at("hexes"))
            result.hexes.push_back({readHex(item.at("coord")), item.at("type").get<std::string>(),
                                   item.at("name").get<std::string>(), item.at("startingSector").get<bool>()});
        requireArray(root.at("vertices"));
        for (const auto& item : root.at("vertices"))
            if (!result.vertexProperties.emplace(readVertex(item.at("coord")), CustomProperties{item.at("label").get<std::string>()}).second)
                throw std::runtime_error("Duplicate/conflicting vertex properties.");
        requireArray(root.at("edges"));
        for (const auto& item : root.at("edges"))
            if (!result.edgeProperties.emplace(readEdge(item), CustomProperties{item.at("label").get<std::string>()}).second)
                throw std::runtime_error("Duplicate/conflicting edge properties.");
        requireArray(root.at("connections"));
        for (const auto& item : root.at("connections"))
        {
            if (item.at("type").get<std::string>() != "Wormhole") throw std::runtime_error("Unsupported connection type.");
            result.connections.push_back({ConnectionType::Wormhole, readWormholeEndpoint(item.at("from")), readWormholeEndpoint(item.at("to"))});
        }
        // V1 had no node sectors. Preserve its layout/labels without guessing
        // which corner a legacy hex starting flag was meant to represent.
        if (version >= 2 || root.contains("sectors"))
        {
            requireArray(root.at("sectors"));
            for (const auto& item : root.at("sectors"))
            {
                SectorDefinition sector{readVertex(item.at("node")), readSectorType(item.at("type"))};
                if (item.contains("tag")) sector.tag = readStartingTag(item.at("tag"));
                else if (version >= 3 && sector.type == SectorType::StartingPlanet)
                    throw std::runtime_error("Starting planet sector is missing its tag.");
                result.sectors.push_back(sector);
            }
        }
        // Old maps may need additional starts/tags. Let the editor open them
        // for repair; saves and v3 input must satisfy the complete-map rules.
        requireValid(result, version < 3 ? ValidationMode::Editing : ValidationMode::Complete);
        return result;
    }
    catch (const Json::exception& exception)
    {
        throw std::runtime_error(std::string("Malformed board JSON: ") + exception.what());
    }
}

std::string BoardSerializer::toJson(const BoardDefinition& definition)
{
    requireValid(definition);
    Json root{{"version", BoardDefinition::FormatVersion}, {"name", definition.name},
              {"hexes", Json::array()}, {"vertices", Json::array()}, {"edges", Json::array()}, {"connections", Json::array()}, {"sectors", Json::array()}};
    for (const auto& hex : definition.hexes)
        root["hexes"].push_back({{"coord", writeHex(hex.coord)}, {"type", hex.type}, {"name", hex.name}, {"startingSector", hex.startingSector}});
    for (const auto& [coord, properties] : definition.vertexProperties)
        root["vertices"].push_back({{"coord", writeVertex(coord)}, {"label", properties.label}});
    for (const auto& [key, properties] : definition.edgeProperties)
    {
        auto value = writeEdge(key);
        value["label"] = properties.label;
        root["edges"].push_back(value);
    }
    for (const auto& connection : definition.connections)
        root["connections"].push_back({{"type", "Wormhole"}, {"from", writeWormholeEndpoint(connection.from)}, {"to", writeWormholeEndpoint(connection.to)}});
    for (const auto& sector : definition.sectors)
    {
        Json item{{"node", writeVertex(sector.node)}, {"type", writeSectorType(sector.type)}};
        if (sector.tag) item["tag"] = startingTagName(*sector.tag);
        root["sectors"].push_back(item);
    }
    auto text = root.dump(2) + "\n";
    if (text.size() > MaxFileBytes) throw std::runtime_error("Serialized board exceeds 16 MiB.");
    return text;
}

BoardDefinition BoardSerializer::load(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
    {
        const auto name = path.u8string();
        throw std::runtime_error("Cannot open board file: " + std::string(name.begin(), name.end()));
    }
    const auto size = file.tellg();
    if (size < 0 || size > static_cast<std::streamoff>(MaxFileBytes)) throw std::runtime_error("Invalid file size or board exceeds 16 MiB.");
    std::string text(static_cast<std::size_t>(size), '\0');
    file.seekg(0);
    if (!text.empty() && !file.read(text.data(), static_cast<std::streamsize>(text.size())))
        throw std::runtime_error("Failed to read complete board file.");
    return fromJson(text);
}

void BoardSerializer::save(const BoardDefinition& definition, const std::filesystem::path& path)
{
    const auto text = toJson(definition); // Validate before touching any file.
    auto temporary = path;
    temporary += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) throw std::runtime_error("Cannot create board file. Check the path and directory.");
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.close();
        if (!file) throw std::runtime_error("Failed to write board file; original was preserved.");
        // Windows rename does not replace existing files. Both branches replace
        // only after a complete sibling file has been written successfully.
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace board file (Windows error " + std::to_string(GetLastError()) + ").");
#else
        std::filesystem::rename(temporary, path);
#endif
    }
    catch (...)
    {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw;
    }
}
}
