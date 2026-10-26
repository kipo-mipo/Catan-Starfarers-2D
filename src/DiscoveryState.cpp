#include "DiscoveryState.hpp"
#include <algorithm>
#include <stdexcept>

DiscoveryState::DiscoveryState(const board::BoardDefinition& board)
{
    for (const auto& slot : board.sectors) slots_.emplace(slot.node, slot.type);
}
bool DiscoveryState::discovered(board::VertexCoord center) const
{
    const auto slot = slots_.find(center);
    return slot != slots_.end() && (slot->second == board::SectorType::StartingPlanet || records_.contains(center));
}
bool DiscoveryState::reveal(const DiscoveryRecord& record)
{
    if (!slots_.contains(record.center)) throw std::invalid_argument("Unknown discovery slot.");
    if (discovered(record.center)) return false;
    if (record.player < 1 || record.player > 6 || !record.ship || record.ship > 114
        || record.turn < 1 || record.turn > 1000000 || !record.revision || record.revision > 20000000)
        throw std::invalid_argument("Invalid discovery provenance.");
    records_.emplace(record.center, record);
    return true;
}
bool sectorAdjacent(const board::BoardTopology& topology, board::VertexCoord center, board::VertexCoord reached)
{
    const auto* node = topology.findNode(reached);
    if (!node || reached == center) return false;
    const auto slots = physicalPlanetSlots(topology, center);
    return std::any_of(slots.begin(), slots.end(), [&](auto hex) {
        return std::find(node->hexes.begin(), node->hexes.end(), hex) != node->hexes.end();
    });
}
std::vector<board::VertexCoord> DiscoveryState::adjacentHidden(const board::BoardTopology& topology, board::VertexCoord reached) const
{
    std::vector<board::VertexCoord> result;
    for (const auto& [center, type] : slots_)
        if (!discovered(center) && sectorAdjacent(topology, center, reached)) result.push_back(center);
    return result; // std::map gives stable coordinate order, independent of node IDs.
}
bool DiscoveryState::extends(const DiscoveryState& previous) const
{
    if (slots_ != previous.slots_) return false;
    for (const auto& [center, record] : previous.records_)
        if (!records_.contains(center) || records_.at(center) != record) return false;
    return true;
}
PublicMatchSetup publicMatchSetup(const ResolvedMatchSetup& full, const DiscoveryState& discovery)
{
    PublicMatchSetup result{discovery, {}};
    for (const auto& sector : full.sectors)
        if (discovery.discovered(sector.node)) result.sectors.push_back(sector);
    return result;
}
bool PublicMatchSetup::extends(const PublicMatchSetup& previous) const
{
    if (!discovery.extends(previous.discovery)) return false;
    for (const auto& old : previous.sectors)
        if (std::find(sectors.begin(), sectors.end(), old) == sectors.end()) return false;
    return true;
}
