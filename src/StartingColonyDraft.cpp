#include "StartingColonyDraft.hpp"
#include <algorithm>
#include <istream>
#include <ostream>
#include <random>
#include <stdexcept>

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
    StartingPlacementResult plan, std::vector<int> order)
    : plan_(std::move(plan)), order_(std::move(order))
{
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
    case MatchSetupPhase::AwaitingStartingShips: return 0;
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
    return {};
}
bool StartingColonyDraft::upgradeStartingSpaceport(int playerId, board::VertexCoord node, std::string& error)
{
    error = spaceportRejection(playerId, node);
    if (!error.empty()) return false;
    board_.settlements_.at(node).type = SettlementType::Spaceport;
    ++revision_;
    if (completedSpaceports() == plan_.playerCount) phase_ = MatchSetupPhase::AwaitingStartingShips;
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
}
StartingColonyDraft StartingColonyDraft::read(std::istream& input, const board::BoardDefinition& board,
    const StartingPlacementResult& plan, const std::vector<int>& roster)
{
    // Signed bounded fields reject negative counts before allocating anything.
    int revision = -1, phase = -1, active = -1, upgrades = -1, count = 0, rounds = 0, occupied = -1;
    if (!(input >> revision >> phase >> active >> upgrades >> count)
        || revision < 0 || revision > static_cast<std::int64_t>(plan.totalPlacements) + plan.playerCount
        || phase < 0 || phase > 2 || upgrades < 0 || upgrades > plan.playerCount
        || count < 2 || count > 6 || count != static_cast<int>(roster.size()))
        throw std::runtime_error("Invalid draft header.");
    std::vector<int> order(count);
    for (auto& id : order) if (!(input >> id)) throw std::runtime_error("Missing draft player.");
    auto sorted = order, expected = roster;
    std::sort(sorted.begin(), sorted.end()); std::sort(expected.begin(), expected.end());
    // This milestone has exactly two kinds of action: add one colony or upgrade
    // one colony. Check the transmitted action revision against that history;
    // the live controller increments revision_ explicitly, never from occupancy.
    if (sorted != expected || !(input >> rounds >> occupied) || rounds != plan.roundsPerPlayer
        || occupied < 0 || occupied > plan.totalPlacements || revision != occupied + upgrades
        || (upgrades > 0 && occupied != plan.totalPlacements))
        throw std::runtime_error("Draft roster, rounds or revision mismatch.");
    StartingColonyDraft result(board, plan, order);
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
        : upgrades < count ? MatchSetupPhase::StartingSpaceports : MatchSetupPhase::AwaitingStartingShips;
    result.phase_ = expectedPhase;
    result.revision_ = static_cast<std::uint64_t>(revision);
    if (phase != static_cast<int>(expectedPhase) || active != result.activePlayer())
        throw std::runtime_error("Invalid setup phase or active player.");
    std::string extra;
    if (input >> extra) throw std::runtime_error("Unexpected draft data.");
    return result;
}
bool StartingColonyDraft::extends(const StartingColonyDraft& previous) const
{
    // Both objects already satisfy the full progression rules (construction/read
    // and validated actions). Preserve accepted history while allowing a snapshot
    // to include several unseen placements/upgrades; no packet-by-packet log is needed.
    if (order_ != previous.order_ || plan_ != previous.plan_ || nodes_ != previous.nodes_
        || centers_ != previous.centers_ || revision() < previous.revision() || phase_ < previous.phase_)
        return false;
    for (const auto& [node, settlement] : previous.board_.settlements())
    {
        const auto found = board_.settlements().find(node);
        if (found == board_.settlements().end() || found->second.ownerPlayerId != settlement.ownerPlayerId
            || (settlement.type == SettlementType::Spaceport && found->second.type != settlement.type))
            return false;
    }
    return true;
}
