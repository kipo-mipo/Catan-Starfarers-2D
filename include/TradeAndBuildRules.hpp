#pragma once
#include "MatchPlayerState.hpp"
#include <string>

struct SupplyTrade
{
    ResourceCard offered = ResourceCard::Ore;
    ResourceCard requested = ResourceCard::Food;
};
struct UpgradeCost
{
    ResourceCard resource;
    int count;
};
bool validResource(ResourceCard);
bool validUpgrade(ShipUpgrade);
const char* resourceName(ResourceCard);
const char* upgradeName(ShipUpgrade);
int supplyTradeRate(ResourceCard); // Zero for an invalid enum.
UpgradeCost upgradeCost(ShipUpgrade); // Throws for an invalid enum.
std::string supplyTradeRejection(SupplyTrade, const ResourceHand&, const ResourceHand& supply);
std::string upgradePurchaseRejection(ShipUpgrade, const ResourceHand&, const MatchPlayerState&);
