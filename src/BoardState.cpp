#include "BoardState.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>

const ColonyFounding* BoardState::founding(std::uint32_t id) const
{
    for (const auto& [node, settlement] : settlements_)
        if (settlement.founding && settlement.founding->ship.id == id) return &*settlement.founding;
    return nullptr;
}
const Ship* BoardState::historicalShip(std::uint32_t id) const
{
    if (const auto* ship = findShip(id)) return ship;
    if (const auto* station = tradeStationFounding(id)) return &station->ship;
    const auto* record = founding(id);
    return record ? &record->ship : nullptr;
}
std::vector<Ship> BoardState::shipHistory() const
{
    std::vector<Ship> result;
    for (const auto& [id, ship] : ships_) result.push_back(ship);
    for (const auto& [dock, station] : tradeStations_) result.push_back(station.ship);
    for (const auto& [node, settlement] : settlements_)
        if (settlement.founding) result.push_back(settlement.founding->ship);
    std::sort(result.begin(), result.end(), [](const Ship& a, const Ship& b) { return a.id < b.id; });
    return result;
}
const TradeStation* BoardState::tradeStationFounding(std::uint32_t id) const
{
    for (const auto& [dock, station] : tradeStations_)
        if (station.ship.id == id) return &station;
    return nullptr;
}
int BoardState::tradeStationCount(int player) const
{
    return static_cast<int>(std::count_if(tradeStations_.begin(), tradeStations_.end(), [player](const auto& entry) {
        return !player || entry.second.ship.ownerPlayerId == player;
    }));
}
int BoardState::outpostStationCount(board::VertexCoord center) const
{
    return static_cast<int>(std::count_if(tradeStations_.begin(), tradeStations_.end(), [center](const auto& entry) {
        return entry.first.outpostCenter == center;
    }));
}
std::map<std::string, int> BoardState::friendshipMarkers(int beforeTurn) const
{
    std::vector<const TradeStation*> history;
    for (const auto& [dock, station] : tradeStations_)
        if (station.foundedTurn < beforeTurn) history.push_back(&station);
    std::sort(history.begin(), history.end(), [](const auto* a, const auto* b) { return a->foundingRevision < b->foundingRevision; });
    std::map<std::string, std::map<int, int>> counts;
    std::map<std::string, int> markers;
    for (const auto* station : history)
    {
        auto& owners = counts[station->civilization];
        auto& holder = markers[station->civilization];
        const int owner = station->ship.ownerPlayerId;
        ++owners[owner];
        if (!holder || owners[owner] > owners[holder]) holder = owner;
    }
    return markers;
}
int BoardState::friendshipVictoryPoints(int player, int beforeTurn) const
{
    int points = 0;
    for (const auto& [civilization, owner] : friendshipMarkers(beforeTurn)) if (owner == player) points += 2;
    return points;
}
std::vector<FriendshipCardEntitlement> BoardState::friendshipCardEntitlements() const
{
    std::vector<FriendshipCardEntitlement> result;
    for (const auto& [dock, station] : tradeStations_)
        result.push_back({dock, station.civilization, station.ship.ownerPlayerId, station.ship.id, station.friendshipCardClaimed});
    return result;
}
int BoardState::foundedCount(int player) const
{
    return static_cast<int>(std::count_if(settlements_.begin(), settlements_.end(), [player](const auto& entry) {
        return entry.second.founding && (!player || entry.second.ownerPlayerId == player);
    }));
}
void BoardState::addShip(int owner, ShipType type, board::VertexCoord node, int turn, std::uint64_t revision)
{
    if (nextShipId_ == std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error("Ship identity limit reached.");
    if (occupied(node) || shipOccupied(node)) throw std::runtime_error("That node is already occupied.");
    if (!ships_.emplace(nextShipId_, Ship{nextShipId_, owner, type, node, turn, revision, node}).second)
        throw std::runtime_error("Duplicate ship identity.");
    ++nextShipId_;
}

const Ship* BoardState::findShip(std::uint32_t id) const
{
    const auto found = ships_.find(id);
    return found == ships_.end() ? nullptr : &found->second;
}
const Ship* BoardState::shipAt(board::VertexCoord node) const
{
    for (const auto& [id, ship] : ships_)
        if (ship.position == node) return &ship;
    return nullptr;
}
int BoardState::shipCount(int playerId) const
{
    return static_cast<int>(std::count_if(ships_.begin(), ships_.end(),
        [playerId](const auto& entry) { return entry.second.ownerPlayerId == playerId; }));
}
int BoardState::shipCount(int playerId, ShipType type) const
{
    return static_cast<int>(std::count_if(ships_.begin(), ships_.end(),
        [=](const auto& entry) { return entry.second.ownerPlayerId == playerId && entry.second.type == type; }));
}

int BoardState::colonyCount(int playerId) const
{
    return static_cast<int>(std::count_if(settlements_.begin(), settlements_.end(),
        [playerId](const auto& entry) { return entry.second.ownerPlayerId == playerId
            && entry.second.type == SettlementType::Colony; }));
}

int BoardState::spaceportCount(int playerId) const
{
    return static_cast<int>(std::count_if(settlements_.begin(), settlements_.end(),
        [playerId](const auto& entry) { return entry.second.ownerPlayerId == playerId
            && entry.second.type == SettlementType::Spaceport; }));
}

int BoardState::paidSpaceportCount() const
{
    return static_cast<int>(std::count_if(settlements_.begin(), settlements_.end(),
        [](const auto& entry) { return entry.second.upgrade.has_value(); }));
}

int BoardState::settlementCount(int playerId) const
{
    return colonyCount(playerId) + spaceportCount(playerId);
}
