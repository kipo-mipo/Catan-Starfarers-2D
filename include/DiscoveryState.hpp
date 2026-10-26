#pragma once
#include "MatchSetup.hpp"

struct DiscoveryRecord
{
    board::VertexCoord center;
    int player = 0;
    std::uint32_t ship = 0;
    int turn = 0;
    std::uint64_t revision = 0;
    board::VertexCoord reached;
    bool operator==(const DiscoveryRecord&) const = default;
};

// Starting visibility comes from immutable slots. At most one arrival per other slot.
class DiscoveryState
{
public:
    DiscoveryState() = default;
    explicit DiscoveryState(const board::BoardDefinition&);
    bool discovered(board::VertexCoord) const;
    bool reveal(const DiscoveryRecord&);
    std::vector<board::VertexCoord> adjacentHidden(const board::BoardTopology&, board::VertexCoord) const;
    const std::map<board::VertexCoord, board::SectorType>& slots() const { return slots_; }
    const std::map<board::VertexCoord, DiscoveryRecord>& records() const { return records_; }
    bool extends(const DiscoveryState&) const;
    bool operator==(const DiscoveryState&) const = default;
private:
    std::map<board::VertexCoord, board::SectorType> slots_;
    std::map<board::VertexCoord, DiscoveryRecord> records_;
};

bool sectorAdjacent(const board::BoardTopology&, board::VertexCoord center, board::VertexCoord reached);

// There are no placeholder ResolvedSectors: the list contains only public contents.
// Absence from sectors means unknown, never empty space. No generation seed exists here.
struct PublicMatchSetup
{
    DiscoveryState discovery;
    std::vector<ResolvedSector> sectors;
    operator SectorContentsView() const { return SectorContentsView{std::span<const ResolvedSector>{sectors}}; }
    bool extends(const PublicMatchSetup&) const;
    bool operator==(const PublicMatchSetup&) const = default;
};
PublicMatchSetup publicMatchSetup(const ResolvedMatchSetup&, const DiscoveryState&);

class PublicMatchSetupSerializer
{
public:
    static constexpr std::size_t maxBytes = 128 * 1024;
    static void validate(const PublicMatchSetup&, const board::BoardDefinition&);
    static std::string toJson(const PublicMatchSetup&, const board::BoardDefinition&);
    static PublicMatchSetup fromJson(const std::string&, const board::BoardDefinition&);
};

inline SectorContentsView::SectorContentsView(const PublicMatchSetup* setup) : sectors(setup->sectors) {}
