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
bool StartingColonyDraft::closedStartingSite(board::VertexCoord node) const
{
    return complete() && isSite(node) && !board_.occupied(node);
}
std::string StartingColonyDraft::rejection(int playerId, board::VertexCoord node) const
{
    if (std::find(order_.begin(), order_.end(), playerId) == order_.end()) return "Unknown match player.";
    if (complete()) return "Starting colonies are complete.";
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
    board_.colonies_.emplace(node, Settlement{playerId});
    return true;
}
void StartingColonyDraft::write(std::ostream& output) const
{
    output << revision() << ' ' << order_.size();
    for (int id : order_) output << ' ' << id;
    output << ' ' << plan_.roundsPerPlayer << ' ' << board_.colonies().size();
    for (const auto& [node, settlement] : board_.colonies())
        output << ' ' << node.x << ' ' << node.y << ' ' << settlement.ownerPlayerId;
}
StartingColonyDraft StartingColonyDraft::read(std::istream& input, const board::BoardDefinition& board,
    const StartingPlacementResult& plan, const std::vector<int>& roster)
{
    // Signed bounded fields reject negative counts before allocating anything.
    int revision = -1, count = 0, rounds = 0, occupied = -1;
    if (!(input >> revision >> count) || revision < 0 || revision > plan.totalPlacements
        || count < 2 || count > 6 || count != static_cast<int>(roster.size()))
        throw std::runtime_error("Invalid draft header.");
    std::vector<int> order(count);
    for (auto& id : order) if (!(input >> id)) throw std::runtime_error("Missing draft player.");
    auto sorted = order, expected = roster;
    std::sort(sorted.begin(), sorted.end()); std::sort(expected.begin(), expected.end());
    if (sorted != expected || !(input >> rounds >> occupied) || rounds != plan.roundsPerPlayer || occupied != revision)
        throw std::runtime_error("Draft roster, rounds or revision mismatch.");
    StartingColonyDraft result(board, plan, order);
    for (int i = 0; i < occupied; ++i)
    {
        board::VertexCoord node; int owner = 0;
        if (!(input >> node.x >> node.y >> owner) || !result.isSite(node)
            || std::find(order.begin(), order.end(), owner) == order.end()
            || !result.board_.colonies_.emplace(node, Settlement{owner}).second)
            throw std::runtime_error("Invalid colony occupancy.");
    }
    for (int id : order)
    {
        int expectedCount = 0;
        for (int i = 0; i < occupied; ++i) if (snakeDraftPlayer(order, i) == id) ++expectedCount;
        if (result.board_.colonyCount(id) != expectedCount) throw std::runtime_error("Invalid draft progress.");
    }
    std::string extra;
    if (input >> extra) throw std::runtime_error("Unexpected draft data.");
    return result;
}
bool StartingColonyDraft::extends(const StartingColonyDraft& previous) const
{
    if (order_ != previous.order_ || plan_ != previous.plan_ || revision() < previous.revision()) return false;
    for (const auto& [node, settlement] : previous.board_.colonies())
    {
        const auto found = board_.colonies().find(node);
        if (found == board_.colonies().end() || found->second != settlement) return false;
    }
    return true;
}
