#include "FlightRules.hpp"
#include <algorithm>
#include <stdexcept>

bool FlightState::moved(std::uint32_t id) const
{
    return std::any_of(moves.begin(), moves.end(), [id](const auto& move) { return move.shipId == id; });
}
const char* movementBallName(MovementBall ball)
{
    switch (ball)
    {
    case MovementBall::Black: return "Black";
    case MovementBall::Blue: return "Blue";
    case MovementBall::Yellow: return "Yellow";
    case MovementBall::Red: return "Red";
    }
    return "Invalid";
}
MothershipResult interpretMovementBalls(MovementBall a, MovementBall b)
{
    const int x = static_cast<int>(a), y = static_cast<int>(b);
    if (x < 0 || x > 3 || y < 0 || y > 3 || a == b) throw std::invalid_argument("Invalid movement balls.");
    const bool black = a == MovementBall::Black || b == MovementBall::Black;
    return {a, b, black ? 3 : x + y, black};
}
MothershipResult shakeMothership(std::mt19937& random)
{
    const int first = std::uniform_int_distribution<int>(0, 3)(random);
    int second = std::uniform_int_distribution<int>(0, 2)(random);
    if (second >= first) ++second;
    return interpretMovementBalls(static_cast<MovementBall>(first), static_cast<MovementBall>(second));
}
int effectiveShipSpeed(int base, const MatchPlayerState& player)
{
    // TODO: add Scientist friendship speed here when friendship cards exist.
    return base + player.equipment[static_cast<int>(ShipUpgrade::Booster)];
}
FlightRules::FlightRules(const board::BoardTopology& topology, const ResolvedMatchSetup& setup) : topology_(topology), setup_(setup)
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
            if (std::holds_alternative<PirateBaseDisc>(planet.disc.content))
                return "Cannot found: an adjacent planet has a pirate base.";
            if (std::holds_alternative<IcePlanetDisc>(planet.disc.content))
                return "Cannot found: an adjacent planet is an ice planet.";
        }
    if (adjacent != 2) return "Colony site must touch two planets of the same system.";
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
std::string FlightRules::destinationRejection(const Ship& ship, board::VertexCoord node, const StartingColonyDraft& state) const
{
    if (!traversable(node)) return "Not a traversable board intersection.";
    const auto& board = state.boardState();
    const auto* occupant = board.shipAt(node);
    if (board.occupied(node) || (occupant && occupant->id != ship.id)) return "Destination is occupied by another piece.";
    for (const auto& [port, settlement] : board.settlements())
        if (settlement.type == SettlementType::Spaceport && settlement.ownerPlayerId != ship.ownerPlayerId)
        {
            const auto sites = state.launchGeometry().find(port);
            if (sites != state.launchGeometry().end() && std::find(sites->second.begin(), sites->second.end(), node) != sites->second.end())
                return "Cannot finish on another player's spaceport site.";
        }
    if (state.closedStartingSite(node)) return "This starting colony site is closed.";
    if (colonySite(node) && ship.type == ShipType::Trade) return "Trade Ships cannot finish at colony sites.";
    if (docks_.contains(node)) return "Docking requires trade-station founding (not implemented).";
    return {};
}
std::string FlightRules::routeRejection(const Ship& ship, const std::vector<board::VertexCoord>& path, int speed,
    const StartingColonyDraft& state, bool mustVacate) const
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
    return destinationRejection(ship, path.back(), state);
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
                next.push_back(node);
            }
        frontier = std::move(next);
    }
    return false;
}
