#include "TradeStationRules.hpp"

const ResolvedSector* visibleOutpost(SectorContentsView setup, board::VertexCoord center)
{
    for (const auto& sector : setup.sectors)
        if (sector.node == center && sector.type == SectorContentType::AlienOutpost && !sector.civilization.empty()) return &sector;
    return nullptr;
}
int requiredFreightPods(const BoardState& board, board::VertexCoord center)
{ return board.outpostStationCount(center) + 1; }
std::string tradeStationRejection(const Ship& ship, TradeStationDock dock, const StartingColonyDraft& state,
    const board::BoardTopology& topology, SectorContentsView setup)
{
    if (!visibleOutpost(setup, dock.outpostCenter) || !topology.findNode(dock.outpostCenter))
        return "Select a publicly discovered outpost docking point.";
    if (ship.type != ShipType::Trade) return "Only a Trade Ship can establish a Trade Station.";
    if (dock.dockIndex < 0 || dock.dockIndex >= stationDockCount) return "Choose a station dock from 1 to 5.";
    const auto& board = state.boardState();
    if (board.outpostStationCount(dock.outpostCenter) >= stationDockCount) return "This outpost already has five Trade Stations.";
    if (board.tradeStations().contains(dock)) return "That station dock is occupied.";
    const auto player = state.players().find(ship.ownerPlayerId);
    if (player == state.players().end()) return "Unknown station owner.";
    const int required = requiredFreightPods(board, dock.outpostCenter);
    const int owned = player->second.equipment[static_cast<int>(ShipUpgrade::Freightpod)];
    if (owned < required) return "Freight Pods: " + std::to_string(required) + " required / " + std::to_string(owned) + " owned.";
    // This ship already carries its station piece; conversion needs no eighth piece.
    if (board.shipCount(ship.ownerPlayerId, ShipType::Trade) + board.tradeStationCount(ship.ownerPlayerId) > tradeStationStock)
        return "Trade-station piece stock exceeded.";
    return {};
}
