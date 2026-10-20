#include "StartingColonyDraft.hpp"
#include "GameRules.hpp"
#include <algorithm>
#include <istream>
#include <ostream>
#include <random>
#include <stdexcept>
#include <limits>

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
    for (auto node : nodes_)
    {
        auto launch = spaceportLaunchSites(definition, topology, node);
        if (!launch.empty()) launchSites_.emplace(node, std::move(launch));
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
        [](const auto& entry) { return entry.second.type == SettlementType::Spaceport; }));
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
    output << ' ' << plan_.roundsPerPlayer << ' ' << board_.settlements().size();
    for (const auto& [node, settlement] : board_.settlements())
        output << ' ' << node.x << ' ' << node.y << ' ' << settlement.ownerPlayerId
               << ' ' << static_cast<int>(settlement.type);
    output << ' ' << board_.ships().size();
    for (const auto& [id, ship] : board_.ships())
        output << ' ' << id << ' ' << ship.ownerPlayerId << ' ' << static_cast<int>(ship.type)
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
    }
}
StartingColonyDraft StartingColonyDraft::read(std::istream& input, const board::BoardDefinition& board,
    const StartingPlacementResult& plan, const std::vector<int>& roster, const GameSettings& settings)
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
    if (!(input >> ships) || ships < 0 || ships > count * transportStock) throw std::runtime_error("Invalid ship count.");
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
    result.board_.ships_.clear();
    result.board_.nextShipId_ = 1;
    for (const auto& ship : receivedShips)
    {
        if ((!granted || revision == static_cast<int>(result.revision())) && ship.position != ship.launchPosition)
            throw std::runtime_error("Movement before gameplay.");
        if (ship.builtTurn)
        {
            if (!granted || ship.builtRevision <= result.revision()) throw std::runtime_error("Construction before completed setup.");
            const auto stock = shipStockRejection(ship.type, result.board_, ship.ownerPlayerId);
            if (!stock.empty()) throw std::runtime_error(stock);
            bool validLaunch = false;
            for (const auto& [port, settlement] : result.board_.settlements())
                if (settlement.ownerPlayerId == ship.ownerPlayerId && settlement.type == SettlementType::Spaceport)
                {
                    const auto& sites = result.launchSites_.at(port);
                    if (std::find(sites.begin(), sites.end(), ship.launchPosition) != sites.end()) validLaunch = true;
                }
            if (!validLaunch || result.board_.occupied(ship.launchPosition))
                throw std::runtime_error("Invalid construction origin.");
        }
        result.board_.addShip(ship.ownerPlayerId, ship.type, ship.position, ship.builtTurn, ship.builtRevision);
        result.board_.ships_.at(ship.id).launchPosition = ship.launchPosition;
    }
    if (result.board_.nextShipId() != static_cast<std::uint32_t>(nextId)) throw std::runtime_error("Ship identity mismatch.");
    for (int id : order)
    {
        auto& player = result.players_.at(id);
        const bool turns = granted && revision > static_cast<int>(result.revision());
        for (std::size_t i = 0; i < player.equipment.size(); ++i)
        {
            int actual = -1;
            if (!(input >> actual) || actual < player.equipment[i] || actual > equipmentCaps[i]
                || (!turns && actual != player.equipment[i])) throw std::runtime_error("Invalid equipment.");
            player.equipment[i] = actual;
        }
        int cards = -1, fame = -1;
        if (!(input >> cards >> fame) || cards < 0 || cards > (count <= 4 ? 100 : 140)
            || (!turns && cards != player.resourceCount) || fame != player.fameMedalPieces)
            throw std::runtime_error("Invalid public starting grants.");
        player.resourceCount = cards;
    }
    if (granted && revision > static_cast<int>(result.revision())) result.revision_ = revision;
    if (phase != static_cast<int>(result.phase_) || active != result.activePlayer() || result.revision() != static_cast<std::uint64_t>(revision))
        throw std::runtime_error("Invalid setup phase or active player.");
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
            - settings_.startingBoosters - settings_.startingCannons - settings_.startingFreightPods;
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
    for (const auto& [node, settlement] : previous.board_.settlements())
    {
        const auto found = board_.settlements().find(node);
        if (found == board_.settlements().end() || found->second.ownerPlayerId != settlement.ownerPlayerId
            || (settlement.type == SettlementType::Spaceport && found->second.type != settlement.type))
            return false;
    }
    for (const auto& [id, ship] : previous.board_.ships())
    {
        const auto* current = board_.findShip(id);
        if (!current) return false;
        auto identity = *current; identity.position = ship.position;
        if (identity != ship || (phase_ != MatchSetupPhase::ReadyForFirstTurn && current->position != ship.position)) return false;
    }
    for (const auto& [id, ship] : board_.ships())
        if (!previous.board_.findShip(id) && ship.builtTurn && ship.builtRevision <= previous.revision()) return false;
    for (const auto& [id, player] : previous.players_)
    {
        if (player.bonus != StartingBonus::Pending && players_.at(id).bonus != player.bonus) return false;
        for (std::size_t i = 0; i < player.equipment.size(); ++i)
            if (players_.at(id).equipment[i] < player.equipment[i]) return false;
    }
    for (std::size_t i = 0; i < bonusPool_.size(); ++i)
        if (bonusPool_[i] > previous.bonusPool_[i]) return false;
    return true;
}
