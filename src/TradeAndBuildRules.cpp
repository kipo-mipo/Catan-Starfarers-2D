#include "TradeAndBuildRules.hpp"
#include <stdexcept>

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
std::string supplyTradeRejection(SupplyTrade trade, const ResourceHand& hand, const ResourceHand& supply)
{
    if (!validResource(trade.offered) || !validResource(trade.requested)) return "Invalid resource type.";
    if (trade.offered == trade.requested) return "Choose two different resources.";
    if (hand[static_cast<int>(trade.offered)] < supplyTradeRate(trade.offered))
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
