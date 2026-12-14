#include "FlightRules.hpp"
#include "TradeStationRules.hpp"
#include <algorithm>
#include <stdexcept>

int FlightState::spent(std::uint32_t id) const
{
    int cost = 0;
    for (const auto& move : moves) if (move.shipId == id) cost += move.cost();
    return cost;
}
bool FlightState::interrupted(std::uint32_t id) const
{
    for (auto it = moves.rbegin(); it != moves.rend(); ++it)
        if (it->shipId == id) return it->interrupted && !moved(id);
    return false;
}
bool FlightState::moved(std::uint32_t id) const
{
    if (stopped.contains(id)) return true;
    for (auto it = moves.rbegin(); it != moves.rend(); ++it)
        if (it->shipId == id) return !it->interrupted || spent(id) >= it->speed;
    return false;
}
int effectiveShipSpeed(int base, const MatchPlayerState& player)
{
    // Physical contribution. The controller adds revision-aware Scientist bonuses.
    return base + player.equipment[static_cast<int>(ShipUpgrade::Booster)];
}
FlightRules::FlightRules(const board::BoardTopology& topology, SectorContentsView setup) : topology_(topology), setup_(setup)
{
    for (const auto& sector : setup.sectors)
    {
        const auto* center = topology.findNode(sector.node);
        if (!center) continue;
        if (sector.type == SectorContentType::AlienOutpost) docks_.insert(sector.node);
        if (sector.type != SectorContentType::StartingSystem && sector.type != SectorContentType::PlanetarySystem) continue;
        blocked_.insert(sector.node);
        for (auto id : center->neighbors)
        {
            const auto& node = topology.nodes()[id];
            const auto shared = std::count_if(node.hexes.begin(), node.hexes.end(), [&](auto hex) {
                return std::find(center->hexes.begin(), center->hexes.end(), hex) != center->hexes.end();
            });
            if (shared == 2) colonySites_.insert(node.coord);
        }
    }
}
const ResolvedSector* FlightRules::colonySystem(board::VertexCoord node) const
{
    if (!colonySite(node)) return nullptr;
    for (const auto& sector : setup_.sectors)
        if (sector.type == SectorContentType::PlanetarySystem || sector.type == SectorContentType::StartingSystem)
        {
            const auto* center = topology_.findNode(sector.node);
            if (center) for (auto id : center->neighbors)
                if (topology_.nodes()[id].coord == node) return &sector;
        }
    return nullptr;
}
std::string FlightRules::foundingRejection(const Ship& ship, const StartingColonyDraft& state) const
{
    if (ship.type != ShipType::Colony) return "Only a Colony Ship can establish a colony.";
    const auto reason = destinationRejection(ship, ship.position, state);
    if (!reason.empty()) return reason;
    const auto* system = colonySystem(ship.position);
    if (!system) return "Not a physical colony site between two planets.";
    if (system->type == SectorContentType::StartingSystem || state.isSite(ship.position))
        return "Starting planetary systems are closed to new colonies.";
    const auto* node = topology_.findNode(ship.position);
    int adjacent = 0;
    for (const auto& planet : system->planets)
        if (std::find(node->hexes.begin(), node->hexes.end(), planet.hex) != node->hexes.end())
        {
            ++adjacent;
            if (state.boardState().liberation(planet.hex)) continue;
            if (std::holds_alternative<PirateBaseDisc>(planet.disc.content))
                return "Cannot found: an adjacent planet has a pirate base.";
            if (std::holds_alternative<IcePlanetDisc>(planet.disc.content))
                return "Cannot found: an adjacent planet is an ice planet.";
        }
    if (adjacent != 2) return "Colony site must touch two planets of the same system.";
    // Custom boards may put a third planet from another system at this vertex.
    for (const auto& sector : setup_.sectors) for (const auto& planet : sector.planets)
        if (std::find(node->hexes.begin(), node->hexes.end(), planet.hex) != node->hexes.end()
            && !state.boardState().liberation(planet.hex))
        {
            if (std::holds_alternative<PirateBaseDisc>(planet.disc.content)) return "Cannot found: an adjacent planet has a pirate base.";
            if (std::holds_alternative<IcePlanetDisc>(planet.disc.content)) return "Cannot found: an adjacent planet is an ice planet.";
        }
    if (state.order().size() == 3)
    {
        int colonies = 0;
        for (const auto& [position, settlement] : state.boardState().settlements())
            if (colonySystem(position) == system) ++colonies;
        if (colonies >= 2) return "Three-player limit: two colonies per planetary system.";
    }
    return {};
}
bool FlightRules::traversable(board::VertexCoord node) const
{ return topology_.findNode(node) && !blocked_.contains(node); }
bool FlightRules::adjacent(board::VertexCoord from, board::VertexCoord to) const
{ return from != to && traversable(from) && traversable(to) && topology_.findEdge({from, to}); }
std::vector<board::VertexCoord> FlightRules::nextSteps(board::VertexCoord from) const
{
    std::vector<board::VertexCoord> result;
    if (const auto* node = topology_.findNode(from); node && traversable(from))
        for (auto id : node->neighbors)
            if (traversable(topology_.nodes()[id].coord)) result.push_back(topology_.nodes()[id].coord);
    return result;
}
std::optional<std::uint64_t> FlightRules::opposingPortSince(const StartingColonyDraft& state, int owner, board::VertexCoord node)
{
    std::optional<std::uint64_t> first;
    for (const auto& [port, settlement] : state.boardState().settlements())
    {
        if (settlement.type != SettlementType::Spaceport || settlement.ownerPlayerId == owner) continue;
        const auto sites = state.launchGeometry().find(port);
        if (sites == state.launchGeometry().end() || std::find(sites->second.begin(), sites->second.end(), node) == sites->second.end()) continue;
        const auto revision = settlement.upgrade ? settlement.upgrade->revision : 0;
        if (!first || revision < *first) first = revision;
    }
    return first;
}
bool FlightRules::blockingSpaceport(const StartingColonyDraft& state, const Ship& ship)
{
    const auto since = opposingPortSince(state, ship.ownerPlayerId, ship.position);
    return since && *since > (ship.lastFlight ? ship.lastFlight->revision : ship.builtRevision);
}
std::string FlightRules::destinationRejection(const Ship& ship, board::VertexCoord node, const StartingColonyDraft& state,
    std::optional<TradeStationDock> dock, std::uint64_t atRevision) const
{
    if (!traversable(node)) return "Not a traversable board intersection.";
    const auto& board = state.boardState();
    const bool otherShip = std::any_of(board.ships().begin(), board.ships().end(), [&](const auto& entry) {
        return entry.first != ship.id && entry.second.position == node;
    });
    if (board.occupied(node) || otherShip) return "Destination is occupied by another piece.";
    if (const auto since = opposingPortSince(state, ship.ownerPlayerId, node); since && *since <= atRevision)
        return "Cannot finish on another player's spaceport site.";
    if (state.closedStartingSite(node)) return "This starting colony site is closed.";
    if (colonySite(node) && ship.type == ShipType::Trade) return "Trade Ships cannot finish at colony sites.";
    if (dock && dock->outpostCenter != node) return "Route must end at the selected outpost docking point.";
    if (docks_.contains(node) || dock)
    {
        if (!dock) return "Select an available dock to establish a Trade Station.";
        return tradeStationRejection(ship, *dock, state, topology_, setup_);
    }
    return {};
}
std::string FlightRules::routeRejection(const Ship& ship, const std::vector<board::VertexCoord>& path, int speed,
    const StartingColonyDraft& state, bool mustVacate, std::optional<TradeStationDock> dock) const
{
    if (path.empty()) return "Choose at least one route step.";
    if (speed < 1 || speed > maximumFlightSpeed || path.size() > static_cast<std::size_t>(speed)) return "Route exceeds this ship's speed.";
    auto previous = ship.position;
    for (auto node : path)
    {
        if (!adjacent(previous, node)) return "Route must follow ordinary traversable board edges.";
        previous = node;
    }
    if (mustVacate && path.back() == ship.position) return "This ship must vacate its previous colony site.";
    return destinationRejection(ship, path.back(), state, dock);
}
bool FlightRules::canVacate(const Ship& ship, int speed, const StartingColonyDraft& state) const
{
    if (speed < 1 || speed > maximumFlightSpeed) return false;
    std::set<board::VertexCoord> visited{ship.position};
    std::vector<board::VertexCoord> frontier{ship.position};
    for (int distance = 0; distance < speed; ++distance)
    {
        std::vector<board::VertexCoord> next;
        for (auto from : frontier) for (auto node : nextSteps(from))
            if (visited.insert(node).second)
            {
                if (destinationRejection(ship, node, state).empty()) return true;
                if (ship.type == ShipType::Trade && docks_.contains(node))
                    for (int index = 0; index < stationDockCount; ++index)
                        if (destinationRejection(ship, node, state, TradeStationDock{node, index}).empty()) return true;
                next.push_back(node);
            }
        frontier = std::move(next);
    }
    return false;
}
