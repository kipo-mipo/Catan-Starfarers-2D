#include "TradeAndBuildRules.hpp"
#include <stdexcept>
#include <algorithm>
#include <set>

int availableShipyards(const BoardState& board, int player)
{
    return std::max(0, shipyardStock - board.spaceportCount(player));
}
std::string spaceportPurchaseRejection(SpaceportBuildRequest request, int player, const BoardState& board,
    const ResourceHand& hand)
{
    const auto found = board.settlements().find(request.colonyNode);
    if (found == board.settlements().end() || found->second.ownerPlayerId != player)
        return "Select one of your colonies.";
    if (found->second.type != SettlementType::Colony) return "Already a Spaceport.";
    if (!availableShipyards(board, player)) return "No shipyards left.";
    for (int i = 0; i < 5; ++i)
        if (hand[i] < spaceportCost[i])
            return "Need " + std::to_string(spaceportCost[i] - hand[i]) + " more " + resourceName(static_cast<ResourceCard>(i)) + ".";
    return {};
}

bool validShipType(ShipType type) { return type == ShipType::Colony || type == ShipType::Trade; }
const char* shipName(ShipType type) { return type == ShipType::Colony ? "Colony Ship" : type == ShipType::Trade ? "Trade Ship" : "Unknown ship"; }
ResourceHand shipConstructionCost(ShipType type)
{
    if (!validShipType(type)) throw std::invalid_argument("Invalid ship type.");
    return type == ShipType::Colony ? ResourceHand{1,1,1,1,0} : ResourceHand{1,1,0,0,2};
}
std::string shipCostText(ShipType type)
{
    const auto cost = shipConstructionCost(type);
    std::string result;
    for (int i = 0; i < 5; ++i) if (cost[i])
    {
        if (!result.empty()) result += " + ";
        result += std::to_string(cost[i]) + " " + resourceName(static_cast<ResourceCard>(i));
    }
    return result;
}
int availableColonyPieces(const BoardState& board, int player)
{
    // Accepted custom setups can exceed stock. Purchases receive no extra pieces.
    return std::max(0, colonyStock - board.settlementCount(player) - board.shipCount(player, ShipType::Colony));
}
int availableTradeStationPieces(const BoardState& board, int player)
{
    // Active cargo and permanent stations share the same seven pieces.
    return std::max(0, tradeStationStock - board.tradeStationCount(player) - board.shipCount(player, ShipType::Trade));
}
std::string shipStockRejection(ShipType type, const BoardState& board, int player)
{
    if (!validShipType(type)) return "Invalid ship type.";
    if (board.shipCount(player) >= transportStock) return "You already have three transport ships in play.";
    if (type == ShipType::Colony && !availableColonyPieces(board, player)) return "No colony piece available.";
    if (type == ShipType::Trade && !availableTradeStationPieces(board, player)) return "No trade-station piece available.";
    return {};
}
std::vector<board::VertexCoord> legalShipConstructionSites(const BoardState& board, int player, const LaunchSiteMap& geometry)
{
    std::set<board::VertexCoord> sites;
    for (const auto& [port, settlement] : board.settlements())
    {
        if (settlement.ownerPlayerId != player || settlement.type != SettlementType::Spaceport) continue;
        const auto found = geometry.find(port);
        if (found == geometry.end()) continue;
        for (auto node : found->second)
            if (!board.occupied(node) && !board.shipOccupied(node)) sites.insert(node);
    }
    // Shared outward vertices cannot be used to create a new blockade.
    for (const auto& [port, settlement] : board.settlements())
        if (settlement.type == SettlementType::Spaceport && settlement.ownerPlayerId != player && geometry.contains(port))
            for (auto node : geometry.at(port)) sites.erase(node);
    return {sites.begin(), sites.end()};
}
std::string shipConstructionRejection(ShipBuildRequest request, int player, const BoardState& board,
    const ResourceHand& hand, const LaunchSiteMap& geometry)
{
    if (const auto error = shipStockRejection(request.type, board, player); !error.empty()) return error;
    if (board.shipOccupied(request.launchNode)) return "Another ship occupies that node.";
    if (board.occupied(request.launchNode)) return "A settlement occupies that node.";
    const auto sites = legalShipConstructionSites(board, player, geometry);
    if (std::find(sites.begin(), sites.end(), request.launchNode) == sites.end()) return "That node is not an open site at your spaceport.";
    const auto cost = shipConstructionCost(request.type);
    for (int i = 0; i < 5; ++i) if (hand[i] < cost[i])
        return "Not enough " + std::string(resourceName(static_cast<ResourceCard>(i))) + " to build a " + shipName(request.type) + ".";
    return {};
}

bool validResource(ResourceCard resource) { return static_cast<int>(resource) >= 0 && static_cast<int>(resource) < 5; }
bool validUpgrade(ShipUpgrade upgrade) { return static_cast<int>(upgrade) >= 0 && static_cast<int>(upgrade) < 3; }
const char* resourceName(ResourceCard resource)
{
    constexpr const char* names[]{"Ore", "Fuel", "Carbon", "Food", "Goods"};
    return validResource(resource) ? names[static_cast<int>(resource)] : "Unknown resource";
}
const char* upgradeName(ShipUpgrade upgrade)
{
    constexpr const char* names[]{"Booster", "Freight Pod", "Cannon"};
    return validUpgrade(upgrade) ? names[static_cast<int>(upgrade)] : "Unknown upgrade";
}
int supplyTradeRate(ResourceCard resource)
{ return !validResource(resource) ? 0 : resource == ResourceCard::Goods ? 2 : 3; }
UpgradeCost upgradeCost(ShipUpgrade upgrade)
{
    switch (upgrade)
    {
    case ShipUpgrade::Booster: return {ResourceCard::Fuel, 2};
    case ShipUpgrade::Freightpod: return {ResourceCard::Ore, 2};
    case ShipUpgrade::Cannon: return {ResourceCard::Carbon, 2};
    default: throw std::invalid_argument("Invalid upgrade type.");
    }
}
std::string supplyTradeRejection(SupplyTrade trade, const ResourceHand& hand, const ResourceHand& supply, int rate)
{
    if (!validResource(trade.offered) || !validResource(trade.requested)) return "Invalid resource type.";
    if (trade.offered == trade.requested) return "Choose two different resources.";
    if (hand[static_cast<int>(trade.offered)] < (rate ? rate : supplyTradeRate(trade.offered)))
        return std::string("Not enough ") + resourceName(trade.offered) + ".";
    if (supply[static_cast<int>(trade.requested)] < 1)
        return std::string("Supply has no ") + resourceName(trade.requested) + ".";
    return {};
}
std::string upgradePurchaseRejection(ShipUpgrade upgrade, const ResourceHand& hand, const MatchPlayerState& player)
{
    if (!validUpgrade(upgrade)) return "Invalid upgrade type.";
    const int index = static_cast<int>(upgrade);
    if (player.equipment[index] >= equipmentCaps[index])
        return std::string("Maximum ") + upgradeName(upgrade) + " capacity reached.";
    const auto cost = upgradeCost(upgrade);
    if (hand[static_cast<int>(cost.resource)] < cost.count)
        return std::string("Not enough ") + resourceName(cost.resource) + ".";
    return {};
}

int supplyTradeRate(ResourceCard resource, const BoardState& board, int player, bool goodsUsed)
{
    if (!validResource(resource)) return 0;
    const auto ability = static_cast<FriendshipAbility>(static_cast<int>(FriendshipAbility::OreExchange) + static_cast<int>(resource));
    if (!FriendshipCardRules::count(board, player, ability)) return supplyTradeRate(resource);
    return resource == ResourceCard::Goods ? (goodsUsed ? 2 : 1) : 2;
}
