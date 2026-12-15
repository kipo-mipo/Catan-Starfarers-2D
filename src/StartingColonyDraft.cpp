#include "FlightRules.hpp"
#include "StartingColonyDraft.hpp"
#include "GameRules.hpp"
#include <algorithm>
#include <istream>
#include <ostream>
#include <random>
#include <stdexcept>
#include <limits>
#include <iomanip>

std::vector<int> shuffledDraftOrder(std::vector<int> players, std::uint32_t seed)
{
    // Separate stream leaves sector/disc generation untouched. Only the host calls this.
    std::mt19937 random(seed ^ 0x434f4c4fu);
    std::shuffle(players.begin(), players.end(), random);
    return players;
}

int snakeDraftPlayer(const std::vector<int>& order, int completedPlacements)
{
    if (order.empty() || completedPlacements < 0) return 0;
    const auto count = static_cast<int>(order.size());
    const int position = completedPlacements % count;
    return order[(completedPlacements / count) % 2 == 0 ? position : count - 1 - position];
}

StartingColonyDraft::StartingColonyDraft(const board::BoardDefinition& definition,
    StartingPlacementResult plan, std::vector<int> order, const GameSettings& settings)
    : plan_(std::move(plan)), order_(std::move(order)), settings_(settings)
{
    if (!validGameSettings(settings_)) throw std::invalid_argument("Invalid match equipment/resources.");
    bonusPool_ = plan_.playerCount <= 4 ? std::array<int, 3>{2, 1, 1} : std::array<int, 3>{2, 2, 2};
    for (int id : order_)
    {
        Player player("", {});
        GameRules::setupPlayer(player, settings_);
        MatchPlayerState state; state.playerId = id;
        for (int type = 0; type < 3; ++type) state.equipment[type] = player.getShipUpgrades(static_cast<ShipUpgrade>(type));
        state.resourceCount = handSize(configuredHand());
        players_.emplace(id, state);
    }
    const std::set<int> ids(order_.begin(), order_.end());
    if (!plan_.valid || order_.size() != static_cast<std::size_t>(plan_.playerCount)
        || ids.size() != order_.size() || ids.empty() || *ids.begin() < 1 || *ids.rbegin() > 6
        || plan_.roundsPerPlayer < 1
        || plan_.totalPlacements != static_cast<std::int64_t>(plan_.playerCount) * plan_.roundsPerPlayer)
        throw std::invalid_argument("Invalid starting draft plan or roster.");
    const board::BoardTopology topology(definition);
    for (const auto& node : topology.nodes()) nodes_.insert(node.coord);
    for (const auto& sector : definition.sectors) centers_.insert(sector.node);
    for (auto site : plan_.sites)
        if (!nodes_.contains(site) || centers_.contains(site) || !sites_.insert(site).second)
            throw std::invalid_argument("Invalid starting site.");
    // A launch site can only belong to a port one edge from a sector center.
    // Avoid scanning every sector for every empty board intersection on replay.
    for (auto center : centers_)
    {
        const auto* sector = topology.findNode(center);
        if (!sector) continue;
        for (auto neighbor : sector->neighbors)
        {
            const auto node = topology.nodes()[neighbor].coord;
            auto launch = spaceportLaunchSites(definition, topology, node);
            if (!launch.empty()) launchSites_.emplace(node, std::move(launch));
        }
    }
    if (sites_.size() < static_cast<std::size_t>(plan_.totalPlacements))
        throw std::invalid_argument("Insufficient starting sites.");
}

int StartingColonyDraft::round() const
{
    return std::min(plan_.roundsPerPlayer, completedPlacements() / plan_.playerCount + 1);
}
int StartingColonyDraft::completedSpaceports() const
{
    return static_cast<int>(std::count_if(board_.settlements().begin(), board_.settlements().end(),
        [](const auto& entry) { return entry.second.type == SettlementType::Spaceport && !entry.second.upgrade; }));
}
int StartingColonyDraft::activePlayer() const
{
    switch (phase_)
    {
    case MatchSetupPhase::StartingColonies: return snakeDraftPlayer(order_, completedPlacements());
    case MatchSetupPhase::StartingSpaceports: return order_[completedSpaceports()];
    case MatchSetupPhase::StartingShips: return order_[board_.ships().size()];
    case MatchSetupPhase::StartingMothershipUpgrades: return order_[resolvedBonuses()];
    case MatchSetupPhase::DealingStartingResources:
    case MatchSetupPhase::ReadyForFirstTurn: return 0;
    }
    return 0;
}
bool StartingColonyDraft::closedStartingSite(board::VertexCoord node) const
{
    return complete() && isSite(node) && !board_.occupied(node);
}
std::string StartingColonyDraft::rejection(int playerId, board::VertexCoord node) const
{
    if (std::find(order_.begin(), order_.end(), playerId) == order_.end()) return "Unknown match player.";
    if (phase_ != MatchSetupPhase::StartingColonies) return "Starting colonies are complete.";
    if (activePlayer() != playerId) return "It is another player's turn.";
    if (!nodes_.contains(node)) return "That coordinate is not a board node.";
    if (isCenter(node)) return "Planetary sector centers cannot hold colonies.";
    if (!isSite(node)) return "Not a starting colony site.";
    if (board_.occupied(node)) return "That node is already occupied.";
    if (board_.colonyCount(playerId) >= plan_.roundsPerPlayer) return "All your colonies are placed.";
    return {};
}
bool StartingColonyDraft::place(int playerId, board::VertexCoord node, std::string& error)
{
    error = rejection(playerId, node);
    if (!error.empty()) return false;
    board_.settlements_.emplace(node, Settlement{playerId});
    ++revision_;
    if (complete()) phase_ = MatchSetupPhase::StartingSpaceports;
    return true;
}
std::string StartingColonyDraft::spaceportRejection(int playerId, board::VertexCoord node) const
{
    if (phase_ != MatchSetupPhase::StartingSpaceports) return "Starting spaceport selection is not active.";
    if (std::find(order_.begin(), order_.end(), playerId) == order_.end()) return "Unknown match player.";
    if (activePlayer() != playerId) return "It is another player's turn.";
    if (!nodes_.contains(node)) return "That coordinate is not a board node.";
    const auto found = board_.settlements().find(node);
    if (found == board_.settlements().end()) return "Select an occupied colony node.";
    if (found->second.type != SettlementType::Colony) return "That settlement is already a spaceport.";
    if (found->second.ownerPlayerId != playerId) return "Select one of your own colonies.";
    if (board_.spaceportCount(playerId) != 0) return "You already chose your starting spaceport.";
    if (!launchFeasible(node)) return "Setup error: this spaceport leaves no free launch site. Choose another colony.";
    return {};
}
bool StartingColonyDraft::upgradeStartingSpaceport(int playerId, board::VertexCoord node, std::string& error)
{
    error = spaceportRejection(playerId, node);
    if (!error.empty()) return false;
    board_.settlements_.at(node).type = SettlementType::Spaceport;
    ++revision_;
    if (completedSpaceports() == plan_.playerCount) phase_ = MatchSetupPhase::StartingShips;
    return true;
}
void StartingColonyDraft::write(std::ostream& output) const
{
    output << revision() << ' ' << static_cast<int>(phase_) << ' ' << activePlayer()
           << ' ' << completedSpaceports() << ' ' << order_.size();
    for (int id : order_) output << ' ' << id;
    output << ' ' << plan_.roundsPerPlayer << ' ' << completedPlacements();
    for (const auto& [node, settlement] : board_.settlements())
        if (!settlement.founding) output << ' ' << node.x << ' ' << node.y << ' ' << settlement.ownerPlayerId
               << ' ' << static_cast<int>(settlement.upgrade ? SettlementType::Colony : settlement.type);
    const auto history = board_.shipHistory();
    output << ' ' << history.size();
    for (const auto& ship : history)
        output << ' ' << ship.id << ' ' << ship.ownerPlayerId << ' ' << static_cast<int>(ship.type)
               << ' ' << ship.position.x << ' ' << ship.position.y << ' ' << ship.builtTurn << ' ' << ship.builtRevision
               << ' ' << ship.launchPosition.x << ' ' << ship.launchPosition.y;
    output << ' ' << board_.nextShipId();
    output << ' ' << resolvedBonuses();
    for (int id : order_) output << ' ' << static_cast<int>(players_.at(id).bonus);
    output << ' ' << (phase_ == MatchSetupPhase::ReadyForFirstTurn ? 1 : 0) << ' ' << startingPlayer();
    for (int value : bonusPool_) output << ' ' << value;
    for (int id : order_)
    {
        const auto& player = players_.at(id);
        for (int value : player.equipment) output << ' ' << value;
        output << ' ' << player.resourceCount << ' ' << player.fameMedalPieces;
        for (int n : player.encounterEquipment) output << ' ' << n;
        for (int n : player.encounterEquipmentLost) output << ' ' << n;
        output << ' ' << player.encounterFame << ' ' << player.encounterResources;
    }
    output << ' ' << board_.foundedCount();
    for (const auto& [node, settlement] : board_.settlements())
        if (settlement.founding)
        {
            const auto& f = *settlement.founding;
            output << ' ' << f.ship.id << ' ' << f.turn << ' ' << f.arrivalTurn << ' ' << f.revision;
        }
    output << ' ' << board_.tradeStations().size();
    for (const auto& [dock, station] : board_.tradeStations())
        output << ' ' << station.ship.id << ' ' << dock.outpostCenter.x << ' ' << dock.outpostCenter.y
            << ' ' << dock.dockIndex << ' ' << std::quoted(station.civilization) << ' ' << station.foundedTurn
            << ' ' << station.foundingRevision << ' ' << station.freightPodsAtFounding << ' ' << station.friendshipCardClaimed
            << ' ' << (station.friendshipCard ? static_cast<int>(*station.friendshipCard) : -1) << ' ' << station.claimRevision << ' ' << station.freightLossesAtFounding;
    output << ' ' << std::count_if(history.begin(), history.end(), [](const Ship& ship) { return ship.lastFlight.has_value(); });
    for (const auto& ship : history) if (ship.lastFlight)
    {
        const auto& f = *ship.lastFlight;
        output << ' ' << ship.id << ' ' << f.start.x << ' ' << f.start.y << ' ' << f.turn << ' ' << f.speed
            << ' ' << f.revision << ' ' << f.path.size();
        for (auto node : f.path) output << ' ' << node.x << ' ' << node.y;
    }
    output << ' ' << board_.paidSpaceportCount();
    for (const auto& [node, settlement] : board_.settlements())
        if (settlement.upgrade)
            output << ' ' << node.x << ' ' << node.y << ' ' << settlement.upgrade->turn << ' ' << settlement.upgrade->revision;
    output << ' ' << board_.liberations().size();
    for (const auto& [hex, record] : board_.liberations())
        output << ' ' << hex.q << ' ' << hex.r << ' ' << record.player << ' ' << record.ship
            << ' ' << record.turn << ' ' << record.revision << ' ' << record.reached.x << ' ' << record.reached.y
            << ' ' << record.strength << ' ' << record.production.sourceIndex
            << ' ' << std::get<ProductionDisc>(record.production.content).rolls.front() << ' ' << record.equipmentLossesAtLiberation;

}
StartingColonyDraft StartingColonyDraft::read(std::istream& input, const board::BoardDefinition& board,
    const StartingPlacementResult& plan, const std::vector<int>& roster, const GameSettings& settings, bool deferFlightOccupancy)
{
    // Signed bounded fields reject negative counts before allocating anything.
    int revision = -1, phase = -1, active = -1, upgrades = -1, count = 0, rounds = 0, occupied = -1;
    if (!(input >> revision >> phase >> active >> upgrades >> count)
        || revision < 0 || revision > 20000000
        || phase < 0 || phase > 5 || upgrades < 0 || upgrades > plan.playerCount
        || count < 2 || count > 6 || count != static_cast<int>(roster.size()))
        throw std::runtime_error("Invalid draft header.");
    std::vector<int> order(count);
    for (auto& id : order) if (!(input >> id)) throw std::runtime_error("Missing draft player.");
    auto sorted = order, expected = roster;
    std::sort(sorted.begin(), sorted.end()); std::sort(expected.begin(), expected.end());
    // Validate bounded structure, then replay the later actions through the same rules.
    if (sorted != expected || !(input >> rounds >> occupied) || rounds != plan.roundsPerPlayer
        || occupied < 0 || occupied > plan.totalPlacements
        || (upgrades > 0 && occupied != plan.totalPlacements))
        throw std::runtime_error("Draft roster, rounds or revision mismatch.");
    StartingColonyDraft result(board, plan, order, settings);
    for (int i = 0; i < occupied; ++i)
    {
        board::VertexCoord node; int owner = 0, type = -1;
        if (!(input >> node.x >> node.y >> owner >> type) || !result.isSite(node) || type < 0 || type > 1
            || std::find(order.begin(), order.end(), owner) == order.end()
            || !result.board_.settlements_.emplace(node, Settlement{owner, static_cast<SettlementType>(type)}).second)
            throw std::runtime_error("Invalid colony occupancy.");
    }
    for (int index = 0; index < count; ++index)
    {
        const int id = order[index];
        int expectedCount = 0;
        for (int i = 0; i < occupied; ++i) if (snakeDraftPlayer(order, i) == id) ++expectedCount;
        if (result.board_.settlementCount(id) != expectedCount
            || result.board_.spaceportCount(id) != (index < upgrades ? 1 : 0))
            throw std::runtime_error("Invalid settlement or spaceport progress.");
    }
    const auto expectedPhase = occupied < plan.totalPlacements ? MatchSetupPhase::StartingColonies
        : upgrades < count ? MatchSetupPhase::StartingSpaceports : MatchSetupPhase::StartingShips;
    result.phase_ = expectedPhase;
    result.revision_ = static_cast<std::uint64_t>(occupied + upgrades);
    if (!result.launchFeasible()) throw std::runtime_error("Spaceports have no legal launch assignment.");
    int ships = -1;
    if (!(input >> ships) || ships < 0 || ships > count * (transportStock + colonyStock + tradeStationStock)) throw std::runtime_error("Invalid ship count.");
    std::string error;
    std::vector<Ship> receivedShips;
    std::uint64_t lastBuildRevision = 0;
    int lastBuildTurn = 0;
    for (int i = 0; i < ships; ++i)
    {
        std::int64_t id = 0, builtRevision = -1; int owner = 0, type = -1, builtTurn = -1; board::VertexCoord node, launch;
        if (!(input >> id >> owner >> type >> node.x >> node.y >> builtTurn >> builtRevision >> launch.x >> launch.y)
            || id != i + 1 || type < 0 || type > 1 || !result.players_.contains(owner)
            || !result.nodes_.contains(node) || !result.nodes_.contains(launch)
            || builtTurn < 0 || builtTurn > 1000000 || builtRevision < 0 || builtRevision > revision)
            throw std::runtime_error("Invalid ship snapshot.");
        receivedShips.push_back({static_cast<std::uint32_t>(id), owner, static_cast<ShipType>(type), node,
            builtTurn, static_cast<std::uint64_t>(builtRevision), launch});
        if (i < count)
        {
            if (builtTurn || builtRevision || !result.deployStartingShip(owner, static_cast<ShipType>(type), launch, error))
                throw std::runtime_error("Invalid starting ship snapshot.");
        }
        else
        {
            if (!builtTurn || builtTurn < lastBuildTurn || static_cast<std::uint64_t>(builtRevision) <= lastBuildRevision)
                throw std::runtime_error("Invalid ship construction history.");
            lastBuildTurn = builtTurn; lastBuildRevision = builtRevision;
        }
    }
    std::int64_t nextId = 0;
    if (!(input >> nextId) || nextId < 1 || nextId > std::numeric_limits<std::uint32_t>::max()
        || nextId != ships + 1) throw std::runtime_error("Invalid next ship identity.");
    int bonuses = -1;
    if (!(input >> bonuses) || bonuses < 0 || bonuses > count) throw std::runtime_error("Invalid bonus count.");
    for (int i = 0; i < count; ++i)
    {
        int choice = -1;
        if (!(input >> choice) || choice < 0 || choice > 4 || (i >= bonuses && choice != 0)
            || (i < bonuses && choice == 0)) throw std::runtime_error("Invalid bonus progress.");
        if (i < bonuses && !result.chooseStartingBonus(order[i], choice == 1 ? std::nullopt
            : std::optional{static_cast<ShipUpgrade>(choice - 2)}, error))
            throw std::runtime_error("Invalid starting bonus snapshot.");
    }
    int granted = -1, first = -1;
    if (!(input >> granted >> first) || granted < 0 || granted > 1) throw std::runtime_error("Invalid grants.");
    if (granted) result.finishPublicGrants();
    if (first != result.startingPlayer()) throw std::runtime_error("Invalid first player.");
    for (int value : result.bonusPool_)
    {
        int actual = -1;
        if (!(input >> actual) || actual != value) throw std::runtime_error("Invalid shared bonus pool.");
    }
    // Starting deployment is replayed at immutable launch positions. Current
    // positions are installed together afterwards: a launch site can be reused
    // after an earlier ship flies away. TURN validates the movement history.
    const auto setupRevision = result.revision();
    for (int id : order)
    {
        auto& player = result.players_.at(id);
        const bool turns = granted && revision > static_cast<int>(result.revision());
        for (std::size_t i = 0; i < player.equipment.size(); ++i)
        {
            int actual = -1;
            if (!(input >> actual) || actual < 0 || actual > equipmentCaps[i]
                || (!turns && actual != player.equipment[i])) throw std::runtime_error("Invalid equipment.");
            player.equipment[i] = actual;
        }
        int cards = -1, fame = -1;
        if (!(input >> cards >> fame) || cards < 0 || cards > (count <= 4 ? 100 : 140)
            || (!turns && cards != player.resourceCount) || fame < 0 || fame > player.fameMedalPieces + 2 * revision
            || (!turns && fame != player.fameMedalPieces))
            throw std::runtime_error("Invalid public starting grants.");
        player.resourceCount = cards; player.fameMedalPieces = fame;
        for (int* value : {&player.encounterEquipment[0], &player.encounterEquipment[1], &player.encounterEquipment[2], &player.encounterEquipmentLost[0], &player.encounterEquipmentLost[1], &player.encounterEquipmentLost[2], &player.encounterFame, &player.encounterResources})
            if (!(input >> *value) || *value < -revision * 2 || *value > revision * 2 || (!turns && *value))
                throw std::runtime_error("Invalid encounter accounting.");
        for (int n : player.encounterEquipmentLost) if (n < 0) throw std::runtime_error("Invalid equipment loss count.");
    }
    int foundings = -1;
    if (!(input >> foundings) || foundings < 0 || foundings > count * colonyStock || (!granted && foundings))
        throw std::runtime_error("Invalid founding count.");
    std::set<std::uint32_t> retired;
    std::set<std::uint64_t> foundingRevisions;
    for (int i = 0; i < foundings; ++i)
    {
        int id = 0, turn = 0, arrived = 0; std::int64_t rev = 0;
        if (!(input >> id >> turn >> arrived >> rev) || id < 1 || id > ships
            || turn < 1 || turn > 1000000 || arrived < 1 || arrived > turn
            || rev <= static_cast<std::int64_t>(setupRevision) || rev > revision
            || !retired.insert(id).second || !foundingRevisions.insert(rev).second)
            throw std::runtime_error("Invalid founding history.");
        const auto& ship = receivedShips[id - 1];
        if (ship.type != ShipType::Colony || ship.builtTurn > arrived || ship.builtRevision >= static_cast<std::uint64_t>(rev)
            || result.isSite(ship.position) || result.isCenter(ship.position)
            || !result.board_.settlements_.emplace(ship.position, Settlement{ship.ownerPlayerId, SettlementType::Colony,
                ColonyFounding{ship, turn, arrived, static_cast<std::uint64_t>(rev)}}).second)
            throw std::runtime_error("Invalid ship-to-colony transition.");
    }
    int stations = -1;
    if (!(input >> stations) || stations < 0 || stations > count * tradeStationStock || (!granted && stations))
        throw std::runtime_error("Invalid station count.");
    std::map<std::string, board::VertexCoord> civilizations;
    std::set<FriendshipCardId> claimedCards;
    for (int i = 0; i < stations; ++i)
    {
        int id = 0, claimed = -1, card = -1; TradeStationDock dock; TradeStation station;
        std::int64_t claimRevision = 0;
        std::int64_t rev = 0;
        if (!(input >> id >> dock.outpostCenter.x >> dock.outpostCenter.y >> dock.dockIndex
            >> std::quoted(station.civilization) >> station.foundedTurn >> rev >> station.freightPodsAtFounding >> claimed >> card >> claimRevision >> station.freightLossesAtFounding)
            || id < 1 || id > ships || dock.dockIndex < 0 || dock.dockIndex >= stationDockCount
            || !result.isCenter(dock.outpostCenter) || !result.nodes_.contains(dock.outpostCenter)
            || station.civilization.empty() || station.civilization.size() > 64 || claimed < 0 || claimed > 1
            || station.foundedTurn < 1 || station.foundedTurn > 1000000
            || rev <= static_cast<std::int64_t>(setupRevision) || rev > revision
            || station.freightPodsAtFounding < 1 || station.freightPodsAtFounding > 5
            || !retired.insert(id).second || !foundingRevisions.insert(rev).second)
            throw std::runtime_error("Invalid Trade Station founding.");
        station.ship = receivedShips[id - 1]; station.foundingRevision = static_cast<std::uint64_t>(rev);
        station.friendshipCardClaimed = claimed != 0;
        if (claimed) {
            const auto* definition = FriendshipCardRules::definition(static_cast<FriendshipCardId>(card));
            if (!definition || definition->civilization != station.civilization || claimRevision != rev + 1
                || claimRevision > revision || !claimedCards.insert(definition->id).second
                || !foundingRevisions.insert(claimRevision).second) throw std::runtime_error("Invalid Friendship Card claim.");
            station.friendshipCard = definition->id; station.claimRevision = claimRevision;
        } else if (card != -1 || claimRevision != 0) throw std::runtime_error("Unexpected card claim.");

        if (station.ship.type != ShipType::Trade || station.ship.position != dock.outpostCenter
            || station.ship.builtTurn > station.foundedTurn || station.ship.builtRevision >= station.foundingRevision
            || !result.board_.tradeStations_.emplace(dock, station).second)
            throw std::runtime_error("Invalid ship-to-station transition.");
        const auto [civilization, inserted] = civilizations.emplace(station.civilization, dock.outpostCenter);
        if (!inserted && civilization->second != dock.outpostCenter) throw std::runtime_error("Duplicate civilization outposts.");
    }
    int arrivals = -1;
    if (!(input >> arrivals) || arrivals < 0 || arrivals > ships || (!granted && arrivals))
        throw std::runtime_error("Invalid arrival history count.");
    for (int i = 0; i < arrivals; ++i)
    {
        int id = 0, steps = 0; ShipFlight flight;
        std::int64_t rev = 0;
        if (!(input >> id >> flight.start.x >> flight.start.y >> flight.turn >> flight.speed >> rev >> steps)
            || id < 1 || id > ships || receivedShips[id - 1].lastFlight || !result.nodes_.contains(flight.start)
            || flight.turn < 1 || flight.turn > 1000000 || flight.speed < 3 || flight.speed > maximumFlightSpeed
            || steps < 1 || steps > flight.speed || rev <= static_cast<std::int64_t>(setupRevision) || rev > revision)
            throw std::runtime_error("Invalid arrival proof.");
        flight.revision = static_cast<std::uint64_t>(rev);
        for (int step = 0; step < steps; ++step)
        {
            board::VertexCoord node;
            if (!(input >> node.x >> node.y) || !result.nodes_.contains(node)) throw std::runtime_error("Invalid arrival path.");
            flight.path.push_back(node);
        }
        auto& ship = receivedShips[id - 1];
        if (flight.path.back() != ship.position || flight.turn < ship.builtTurn || flight.revision <= ship.builtRevision)
            throw std::runtime_error("Arrival disagrees with ship.");
        ship.lastFlight = std::move(flight);
    }
    for (auto& [node, settlement] : result.board_.settlements_)
        if (settlement.founding)
        {
            auto& f = *settlement.founding;
            f.ship = receivedShips[f.ship.id - 1];
            if (!f.ship.lastFlight || f.ship.lastFlight->turn != f.arrivalTurn || f.ship.lastFlight->revision >= f.revision)
                throw std::runtime_error("Founding precedes arrival.");
        }
    for (auto& [dock, station] : result.board_.tradeStations_)
    {
        station.ship = receivedShips[station.ship.id - 1];
        const auto& flight = station.ship.lastFlight;
        if (!flight || flight->turn != station.foundedTurn || flight->revision != station.foundingRevision)
            throw std::runtime_error("Station requires an atomic docking arrival.");
        int prior = 0;
        for (const auto& [otherDock, other] : result.board_.tradeStations_)
            if (otherDock.outpostCenter == dock.outpostCenter && other.foundingRevision < station.foundingRevision) ++prior;
        if (dock.dockIndex!=prior) throw std::runtime_error("Station skipped a free dock.");
        if (station.freightPodsAtFounding <= prior
            || station.freightLossesAtFounding < 0
            || station.freightLossesAtFounding > result.players_.at(station.ship.ownerPlayerId).encounterEquipmentLost[1]
            || station.freightPodsAtFounding > result.players_.at(station.ship.ownerPlayerId).equipment[1]
                + result.players_.at(station.ship.ownerPlayerId).encounterEquipmentLost[1] - station.freightLossesAtFounding)
            throw std::runtime_error("Invalid founding Freight Pod capacity.");
    }
    // A revision belongs to one accepted action, never a build and an arrival
    // (or two different retirements) at once.
    auto actionRevisions = foundingRevisions;
    for (const auto& ship : receivedShips)
    {
        if (ship.builtRevision && !actionRevisions.insert(ship.builtRevision).second)
            throw std::runtime_error("Construction reuses an action revision.");
        if (ship.lastFlight && !result.board_.tradeStationFounding(ship.id) && !actionRevisions.insert(ship.lastFlight->revision).second)
            throw std::runtime_error("Arrival reuses an action revision.");
    }
    // Replay paid shipyards only after the original setup and founded colonies
    // have been verified, but before validating later ships' launch origins.
    int paid = -1;
    if (!(input >> paid) || paid < 0 || paid > count * (shipyardStock - 1) || (paid && !granted))
        throw std::runtime_error("Invalid paid Spaceport count.");
    for (int i = 0; i < paid; ++i)
    {
        board::VertexCoord node;
        SpaceportUpgrade upgrade;
        if (!(input >> node.x >> node.y >> upgrade.turn >> upgrade.revision)
            || upgrade.turn < 1 || upgrade.turn > 1000000 || upgrade.revision <= setupRevision
            || upgrade.revision > revision || !actionRevisions.insert(upgrade.revision).second
            || !result.board_.occupied(node) || !result.launchSites_.contains(node))
            throw std::runtime_error("Invalid Spaceport history.");
        auto& settlement = result.board_.settlements_.at(node);
        if (!spaceportPurchaseRejection({node}, settlement.ownerPlayerId, result.board_, spaceportCost).empty()
            || (settlement.founding && (upgrade.turn <= settlement.founding->turn || upgrade.revision <= settlement.founding->revision)))
            throw std::runtime_error("Invalid colony upgrade.");
        settlement.type = SettlementType::Spaceport;
        settlement.upgrade = upgrade;
    }
    result.board_.ships_.clear();
    result.board_.nextShipId_ = static_cast<std::uint32_t>(nextId);
    for (const auto& ship : receivedShips)
    {
        if ((!granted || revision == static_cast<int>(setupRevision)) && ship.position != ship.launchPosition)
            throw std::runtime_error("Movement before gameplay.");
        if (ship.builtTurn)
        {
            if (!granted || ship.builtRevision <= setupRevision) throw std::runtime_error("Construction before completed setup.");
            bool validLaunch = false;
            for (const auto& [port, settlement] : result.board_.settlements())
                if (settlement.ownerPlayerId == ship.ownerPlayerId && settlement.type == SettlementType::Spaceport
                    && (!settlement.upgrade || (settlement.upgrade->revision < ship.builtRevision && settlement.upgrade->turn <= ship.builtTurn)))
                {
                    const auto& sites = result.launchSites_.at(port);
                    if (std::find(sites.begin(), sites.end(), ship.launchPosition) != sites.end()) validLaunch = true;
                }
            if (!validLaunch) throw std::runtime_error("Invalid construction origin.");
        }
        // Historical transport use at each build, including transports returned by
        // earlier foundings. Construction identities remain contiguous forever.
        int transports = 0;
        for (const auto& prior : receivedShips)
            if (prior.id <= ship.id && prior.ownerPlayerId == ship.ownerPlayerId)
            {
                const auto* f = result.board_.founding(prior.id);
                const auto* station = result.board_.tradeStationFounding(prior.id);
                const auto retiredRevision = f ? f->revision : station ? station->foundingRevision : 0;
                if (!retiredRevision || retiredRevision >= ship.builtRevision) ++transports;
            }
        if (transports > transportStock) throw std::runtime_error("Historical transport stock exceeded.");
        if (retired.contains(ship.id)) continue;
        if (result.board_.occupied(ship.position) || result.board_.shipOccupied(ship.position))
        {
            // Network staging may contain a discovery pause during No Blockade
            // traversal. TURN must prove that temporary overlap before HAND commits.
            const auto* other = result.board_.shipAt(ship.position);
            if (!deferFlightOccupancy || !granted || (!ship.lastFlight && (!other || !other->lastFlight)))
                throw std::runtime_error("Duplicate piece occupancy.");
        }
        result.board_.ships_.emplace(ship.id, ship);
    }
    for (int id : order)
        if (result.board_.shipCount(id) > transportStock
            // Existing custom setup may already exceed stock. It grants no
            // additional colony carriers; do not invalidate frozen setup.
            || result.board_.settlementCount(id) + result.board_.shipCount(id, ShipType::Colony) > std::max(colonyStock, plan.roundsPerPlayer)
            || result.board_.shipCount(id, ShipType::Trade) + result.board_.tradeStationCount(id) > tradeStationStock)
            throw std::runtime_error("Physical piece stock exceeded.");
    if (granted && revision > static_cast<int>(result.revision())) result.revision_ = revision;
    if (phase != static_cast<int>(result.phase_) || active != result.activePlayer() || result.revision() != static_cast<std::uint64_t>(revision))
        throw std::runtime_error("Invalid setup phase or active player.");

    int liberated = -1;
    if (!(input >> liberated) || liberated < 0 || liberated > 64 || (liberated && !granted))
        throw std::runtime_error("Invalid liberation count.");
    std::set<int> usedTokens;
    for (int i = 0; i < liberated; ++i)
    {
        board::HexCoord hex; PlanetLiberation record; int token = -1, roll = 0;
        if (!(input >> hex.q >> hex.r >> record.player >> record.ship >> record.turn >> record.revision
            >> record.reached.x >> record.reached.y >> record.strength >> token >> roll >> record.equipmentLossesAtLiberation)
            || !result.players_.contains(record.player) || !result.board_.historicalShip(record.ship)
            || record.turn < 1 || record.turn > 1000000 || record.revision <= setupRevision || record.revision > result.revision()
            || !result.nodes_.contains(record.reached) || record.strength < 1 || record.strength > 12
            || record.equipmentLossesAtLiberation < 0 || record.equipmentLossesAtLiberation > revision
            || token < 0 || token >= 64 || !usedTokens.insert(token).second || roll < 2 || roll > 12 || roll == 7)
            throw std::runtime_error("Invalid liberation record.");
        record.production = {DiscPool::Reserve, token, ProductionDisc{{roll}}};
        if (!result.board_.liberations_.emplace(hex, record).second)
            throw std::runtime_error("Duplicate liberated planet.");
    }
    std::string extra;
    if (input >> extra) throw std::runtime_error("Unexpected draft data.");
    return result;
}
int StartingColonyDraft::paidUpgradeCount() const
{
    int count = 0;
    for (const auto& [id, player] : players_)
    {
        count += std::accumulate(player.equipment.begin(), player.equipment.end(), 0)
            - settings_.startingBoosters - settings_.startingCannons - settings_.startingFreightPods
            - std::accumulate(player.encounterEquipment.begin(), player.encounterEquipment.end(), 0);
        if (player.bonus >= StartingBonus::Booster) --count;
    }
    return count;
}
bool StartingColonyDraft::extends(const StartingColonyDraft& previous) const
{
    // Both objects already satisfy the full progression rules (construction/read
    // and validated actions). Preserve accepted history while allowing a snapshot
    // to include several unseen placements/upgrades; no packet-by-packet log is needed.
    if (order_ != previous.order_ || settings_ != previous.settings_ || plan_ != previous.plan_ || nodes_ != previous.nodes_
        || centers_ != previous.centers_ || launchSites_ != previous.launchSites_
        || revision() < previous.revision() || phase_ < previous.phase_ || board_.nextShipId() < previous.board_.nextShipId())
        return false;

    for (const auto& [hex, record] : previous.board_.liberations())
        if (!board_.liberation(hex) || *board_.liberation(hex) != record) return false;
    for (const auto& [hex, record] : board_.liberations())
        if (!previous.board_.liberation(hex) && record.revision <= previous.revision()) return false;
    for (const auto& [node, settlement] : previous.board_.settlements())
    {
        const auto found = board_.settlements().find(node);
        if (found == board_.settlements().end() || found->second.ownerPlayerId != settlement.ownerPlayerId
            || found->second.founding != settlement.founding
            || (settlement.type == SettlementType::Spaceport && found->second != settlement)
            || (found->second.upgrade && !settlement.upgrade && found->second.upgrade->revision <= previous.revision()))
            return false;
    }
    for (const auto& [node, settlement] : board_.settlements())
        if (!previous.board_.occupied(node))
        {
            if (previous.complete() && !settlement.founding) return false;
            if (settlement.founding && settlement.founding->revision <= previous.revision()) return false;
        }
    for (const auto& [dock, station] : previous.board_.tradeStations())
    {
        const auto current = board_.tradeStations().find(dock);
        if (current == board_.tradeStations().end()) return false;
        auto identity = current->second;
        if (station.friendshipCard && (identity.friendshipCard != station.friendshipCard || identity.claimRevision != station.claimRevision)) return false;
        if (!station.friendshipCard && identity.friendshipCard && identity.claimRevision <= previous.revision()) return false;
        identity.friendshipCard = station.friendshipCard; identity.claimRevision = station.claimRevision;
        identity.friendshipCardClaimed = station.friendshipCardClaimed;
        if (identity != station) return false;
    }
    for (const auto& [dock, station] : board_.tradeStations()) {
        if(station.friendshipCardClaimed != station.friendshipCard.has_value()) return false;
        if (!previous.board_.tradeStations().contains(dock) && station.foundingRevision <= previous.revision()) return false;
    }
    for (const auto& [id, ship] : previous.board_.ships())
    {
        const auto* current = board_.historicalShip(id);
        if (!current) return false;
        auto identity = *current; identity.position = ship.position; identity.lastFlight = ship.lastFlight;
        if (identity != ship || (phase_ != MatchSetupPhase::ReadyForFirstTurn && current->position != ship.position)) return false;
        if (current->lastFlight != ship.lastFlight
            && (!current->lastFlight || current->lastFlight->revision <= previous.revision())) return false;
    }
    for (const auto& ship : board_.shipHistory())
        if (!previous.board_.historicalShip(ship.id) && ship.builtTurn && ship.builtRevision <= previous.revision()) return false;
    for (const auto& [id, player] : previous.players_)
    {
        if (player.bonus != StartingBonus::Pending && players_.at(id).bonus != player.bonus) return false;
        for (std::size_t i = 0; i < player.equipment.size(); ++i)
            if (players_.at(id).equipment[i] - players_.at(id).encounterEquipment[i] < player.equipment[i] - player.encounterEquipment[i]
                || players_.at(id).encounterEquipmentLost[i] < player.encounterEquipmentLost[i]) return false;
    }
    for (std::size_t i = 0; i < bonusPool_.size(); ++i)
        if (bonusPool_[i] > previous.bonusPool_[i]) return false;
    return true;
}
