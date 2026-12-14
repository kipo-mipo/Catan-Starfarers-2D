#include "StartingColonyDraft.hpp"
#include "GameRules.hpp"
#include <algorithm>
#include <functional>
#include <stdexcept>

ResourceHand StartingColonyDraft::configuredHand() const
{
    return {settings_.startingOre, settings_.startingFuel, settings_.startingCarbon,
        settings_.startingFood, settings_.startingGoods};
}

std::vector<board::VertexCoord> StartingColonyDraft::constructionSites(int playerId) const
{
    return legalShipConstructionSites(board_, playerId, launchSites_);
}
std::string StartingColonyDraft::constructionRejection(int playerId, ShipBuildRequest request, const ResourceHand& hand) const
{
    if (!players_.contains(playerId)) return "Unknown match player.";
    if (phase_ != MatchSetupPhase::ReadyForFirstTurn) return "Finish starting setup first.";
    return shipConstructionRejection(request, playerId, board_, hand, launchSites_);
}
void StartingColonyDraft::constructShip(int playerId, ShipBuildRequest request, int turn, std::uint64_t revision)
{
    // Public replicas verify stock/geometry/history. Exact affordability is
    // checked separately by the authoritative controller against its private hand.
    const auto error = constructionRejection(playerId, request, shipConstructionCost(request.type));
    if (!error.empty()) throw std::runtime_error(error);
    board_.addShip(playerId, request.type, request.launchNode, turn, revision);
}
int StartingColonyDraft::builtShipCount() const
{
    const auto history = board_.shipHistory();
    return static_cast<int>(std::count_if(history.begin(), history.end(),
        [](const Ship& ship) { return ship.builtTurn != 0; }));
}

bool StartingColonyDraft::launchFeasible(std::optional<board::VertexCoord> extraPort,
    std::optional<board::VertexCoord> blocked, int deployingPlayer) const
{
    // At most six ports: find a distinct free site for each, without choosing it for the player.
    // Checking the whole set avoids letting one deployment strand another player's port.
    std::vector<board::VertexCoord> ports;
    for (const auto& [node, settlement] : board_.settlements())
        if (settlement.type == SettlementType::Spaceport && settlement.ownerPlayerId != deployingPlayer
            && board_.shipCount(settlement.ownerPlayerId) == 0) ports.push_back(node);
    if (extraPort) ports.push_back(*extraPort);
    std::set<board::VertexCoord> used;
    std::function<bool(std::size_t)> assign = [&](std::size_t index) {
        if (index == ports.size()) return true;
        const auto found = launchSites_.find(ports[index]);
        if (found == launchSites_.end()) return false;
        for (auto node : found->second)
        {
            if (node == blocked || board_.occupied(node) || board_.shipOccupied(node) || used.contains(node)) continue;
            used.insert(node);
            if (assign(index + 1)) return true;
            used.erase(node);
        }
        return false;
    };
    return assign(0);
}

std::vector<board::VertexCoord> StartingColonyDraft::legalLaunchSites(int playerId) const
{
    std::vector<board::VertexCoord> result;
    if (board_.shipCount(playerId)) return result;
    for (const auto& [port, settlement] : board_.settlements())
    {
        if (settlement.ownerPlayerId != playerId || settlement.type != SettlementType::Spaceport) continue;
        const auto found = launchSites_.find(port);
        if (found == launchSites_.end()) continue;
        for (auto node : found->second)
            if (!board_.occupied(node) && !board_.shipOccupied(node) && launchFeasible(std::nullopt, node, playerId))
                result.push_back(node);
    }
    return result;
}
std::string StartingColonyDraft::shipRejection(int playerId, ShipType type, board::VertexCoord node) const
{
    if (!players_.contains(playerId)) return "Unknown match player.";
    if (phase_ != MatchSetupPhase::StartingShips) return "Starting ship deployment is not active.";
    if (activePlayer() != playerId) return "It is another player's turn.";
    if (type != ShipType::Colony && type != ShipType::Trade) return "Invalid ship type.";
    if (!nodes_.contains(node)) return "That coordinate is not a board node.";
    if (board_.shipCount(playerId)) return "You already deployed your starting ship.";
    if (board_.occupied(node) || board_.shipOccupied(node)) return "That node is already occupied.";
    const auto sites = legalLaunchSites(playerId);
    if (sites.empty()) return "Setup error: no free launch site for your spaceport.";
    if (std::find(sites.begin(), sites.end(), node) == sites.end()) return "Select a highlighted outward launch site.";
    return {};
}
bool StartingColonyDraft::deployStartingShip(int playerId, ShipType type, board::VertexCoord node, std::string& error)
{
    error = shipRejection(playerId, type, node);
    if (!error.empty()) return false;
    // IDs are allocated by the authoritative action; coordinates never determine identity.
    board_.addShip(playerId, type, node);
    ++revision_;
    if (board_.ships_.size() == order_.size()) phase_ = MatchSetupPhase::StartingMothershipUpgrades;
    return true;
}
int StartingColonyDraft::resolvedBonuses() const
{
    return static_cast<int>(std::count_if(players_.begin(), players_.end(), [](const auto& entry) {
        return entry.second.bonus != StartingBonus::Pending;
    }));
}
std::string StartingColonyDraft::bonusRejection(int playerId, std::optional<ShipUpgrade> upgrade) const
{
    if (!players_.contains(playerId)) return "Unknown match player.";
    if (phase_ != MatchSetupPhase::StartingMothershipUpgrades) return "Starting bonus selection is not active.";
    if (activePlayer() != playerId) return "It is another player's turn.";
    const auto& player = players_.at(playerId);
    if (upgrade)
    {
        const int type = static_cast<int>(*upgrade);
        if (type < 0 || type >= 3) return "Invalid mothership upgrade.";
        if (bonusPool_[type] == 0) return "That bonus upgrade is exhausted.";
        if (player.equipment[type] >= equipmentCaps[type]) return "Your equipment is at its limit.";
    }
    else
        for (int type = 0; type < 3; ++type)
            if (bonusPool_[type] > 0 && player.equipment[type] < equipmentCaps[type])
                return "Choose a bonus while a legal upgrade remains.";
    return {};
}
bool StartingColonyDraft::chooseStartingBonus(int playerId, std::optional<ShipUpgrade> upgrade, std::string& error)
{
    error = bonusRejection(playerId, upgrade);
    if (!error.empty()) return false;
    auto& player = players_.at(playerId);
    if (upgrade)
    {
        const int type = static_cast<int>(*upgrade);
        --bonusPool_[type]; ++player.equipment[type];
        player.bonus = static_cast<StartingBonus>(type + 2);
    }
    else player.bonus = StartingBonus::Skipped;
    ++revision_;
    if (resolvedBonuses() == plan_.playerCount) phase_ = MatchSetupPhase::DealingStartingResources;
    return true;
}
void StartingColonyDraft::finishPublicGrants()
{
    if (phase_ != MatchSetupPhase::DealingStartingResources || resolvedBonuses() != plan_.playerCount
        || board_.ships().size() != order_.size() || !complete())
        throw std::runtime_error("Setup is not ready for starting grants.");
    std::set<board::VertexCoord> occupied;
    for (int id : order_)
    {
        const auto& player = players_.at(id);
        if (board_.colonyCount(id) != plan_.roundsPerPlayer - 1 || board_.spaceportCount(id) != 1
            || board_.shipCount(id) != 1 || player.bonus == StartingBonus::Pending
            || player.resourceCount != handSize(configuredHand()) || player.fameMedalPieces != 0)
            throw std::runtime_error("Incomplete or repeated starting setup.");
        for (int type = 0; type < 3; ++type)
            if (player.equipment[type] < 0 || player.equipment[type] > equipmentCaps[type])
                throw std::runtime_error("Invalid starting equipment.");
    }
    for (const auto& [id, ship] : board_.ships())
    {
        bool validLaunch = false;
        for (const auto& [node, settlement] : board_.settlements())
            if (settlement.type == SettlementType::Spaceport && settlement.ownerPlayerId == ship.ownerPlayerId)
            {
                const auto& sites = launchSites_.at(node);
                validLaunch = std::find(sites.begin(), sites.end(), ship.position) != sites.end();
            }
        if (id == 0 || ship.id != id || !players_.contains(ship.ownerPlayerId) || !validLaunch
            || board_.occupied(ship.position) || !occupied.insert(ship.position).second)
            throw std::runtime_error("Invalid final starting ship.");
    }
    for (auto& [id, player] : players_)
    {
        player.resourceCount += 3;
        player.fameMedalPieces = plan_.playerCount <= 4 ? 1 : 3;
    }
    phase_ = MatchSetupPhase::ReadyForFirstTurn;
    ++revision_;
}
bool StartingColonyDraft::dealStartingResources(HostResourceReserve& reserve, std::string& error)
{
    error.clear();
    if (phase_ != MatchSetupPhase::DealingStartingResources)
    { error = "Starting grants are not pending."; return false; }
    if (reserve.remaining().size() != (plan_.playerCount <= 4 ? 40u : 60u))
    { error = "Starting reserve must be complete before the initial deal."; return false; }
    // Commit grants and the finite deck together; failures leave both untouched.
    auto next = *this;
    auto remaining = reserve;
    try
    {
        next.finishPublicGrants();
        auto configured = configuredHand();
        for (int& count : configured) count *= plan_.playerCount;
        remaining.takeSupply(configured);
        for (int id : order_)
        {
            auto hand = configuredHand();
            const auto draw = remaining.drawStartingHand();
            for (std::size_t type = 0; type < hand.size(); ++type) hand[type] += draw[type];
            if (!next.applyPrivateHand(id, hand)) throw std::runtime_error("Invalid initial private hand.");
        }
    }
    catch (const std::exception& e) { error = e.what(); return false; }
    *this = std::move(next); reserve = std::move(remaining);
    return true;
}
const ResourceHand* StartingColonyDraft::privateHand(int playerId) const
{
    const auto found = privateHands_.find(playerId);
    return found == privateHands_.end() ? nullptr : &found->second;
}
ResourceHand StartingColonyDraft::privateReserveDraw(int playerId) const
{
    return reserveDraws_.contains(playerId) ? reserveDraws_.at(playerId) : ResourceHand{};
}
bool StartingColonyDraft::applyPrivateHand(int playerId, const ResourceHand& hand, const ResourceHand& reserveDraw)
{
    if (phase_ != MatchSetupPhase::ReadyForFirstTurn || !players_.contains(playerId)) return false;
    const auto configured = configuredHand();
    const bool initial = revision_ == static_cast<std::uint64_t>(plan_.totalPlacements + 3 * plan_.playerCount + 1);
    for (std::size_t type = 0; type < hand.size(); ++type)
        if (hand[type] < 0 || hand[type] > (plan_.playerCount <= 4 ? 20 : 28)
            || (initial && (hand[type] < configured[type] || hand[type] > configured[type] + 3))) return false;
    if (handSize(hand) != players_.at(playerId).resourceCount) return false;
    for (int n : reserveDraw) if (n < 0 || n > 3) return false;
    if (handSize(reserveDraw) > 3 || (initial && handSize(reserveDraw))) return false;
    if (const auto* old = privateHand(playerId); old && (*old != hand || privateReserveDraw(playerId) != reserveDraw)) return false;
    if (handSize(reserveDraw)) reserveDraws_[playerId] = reserveDraw;
    privateHands_[playerId] = hand;
    return true;
}
int StartingColonyDraft::setupVictoryPoints(int playerId) const
{
    return GameRules::boardVictoryPoints(board_, playerId) + players_.at(playerId).fameVictoryPoints();
}
