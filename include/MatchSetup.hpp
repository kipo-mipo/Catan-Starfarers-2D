#pragma once

#include "SectorCatalog.hpp"
#include "board/BoardTopology.hpp"
#include <span>

struct ResolvedPlanet
{
    board::HexCoord hex;
    int catalogPlanetIndex = 0;
    PlanetResource resource = PlanetResource::Ore;
    std::optional<DiscSymbol> symbol;
    NumberDisc disc;
    bool operator==(const ResolvedPlanet&) const = default;
};
struct ResolvedSector
{
    board::VertexCoord node;
    std::string catalogId;
    SectorContentType type = SectorContentType::Empty;
    std::optional<StarRating> stars;
    std::optional<board::StartingTag> startingTag;
    int clockwiseOffset = 0;
    // Indexed by physical slot, always apex first, then clockwise.
    std::vector<ResolvedPlanet> planets;
    std::string civilization;
    bool operator==(const ResolvedSector&) const = default;
};
struct ResolvedMatchSetup
{
    std::uint32_t seed = 0;
    std::string catalogId;
    std::vector<ResolvedSector> sectors;
    bool operator==(const ResolvedMatchSetup&) const = default;
};

// Slot 0 is the horizontally centered apex, for either orientation.
// catalogPlanetIndex = (physicalSlot + clockwiseOffset) % 3; never reflect.
std::array<board::HexCoord, 3> physicalPlanetSlots(const board::BoardTopology& topology,
                                               board::VertexCoord center);
ResolvedMatchSetup generateMatchSetup(const board::BoardDefinition& board,
                                     const SectorCatalog& catalog, std::uint32_t seed);

// Strict complete-setup codec for host/development use. Only the standby may receive this;
// DiscoveryState.hpp provides the separate public wire representation.
class MatchSetupSerializer
{
public:
    static constexpr std::size_t maxBytes = 128 * 1024;
    static std::string toJson(const ResolvedMatchSetup& setup, const board::BoardDefinition& board);
    static ResolvedMatchSetup fromJson(const std::string& text, const board::BoardDefinition& board);
    static void validate(const ResolvedMatchSetup& setup, const board::BoardDefinition& board);
};

// Read-only rules input. This view carries no seed and never owns hidden data.
struct PublicMatchSetup;
struct SectorContentsView
{
    std::span<const ResolvedSector> sectors;
    SectorContentsView(const ResolvedMatchSetup& setup) : sectors(setup.sectors) {}
    SectorContentsView(const ResolvedMatchSetup* setup) : sectors(setup->sectors) {}
    SectorContentsView(const PublicMatchSetup*);
    SectorContentsView(std::span<const ResolvedSector> visible) : sectors(visible) {}
};
