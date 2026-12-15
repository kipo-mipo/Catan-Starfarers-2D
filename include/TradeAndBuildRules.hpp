#pragma once
#include "MatchPlayerState.hpp"
#include "BoardState.hpp"
#include <vector>
#include <string>

struct SupplyBundle
{
    ResourceHand give{}, receive{};
    bool operator==(const SupplyBundle&) const = default;
};
struct SupplyQuote
{
    ResourceHand groups{};
    bool specialGoods = false;
    std::string error;
};
SupplyQuote quoteSupply(const SupplyBundle&, const ResourceHand& hand, const ResourceHand& supply,
    const BoardState&, int player, bool goodsUsed, std::uint64_t revision = UINT64_MAX);

struct SupplyTrade
{
    // Single-group callers can ask the host to determine the exact cost.
    std::optional<SupplyBundle> batch;
    SupplyTrade(ResourceCard from, ResourceCard to) : offered(from), requested(to) {}
    explicit SupplyTrade(SupplyBundle cards) : batch(cards) {}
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
int supplyTradeRate(ResourceCard);
int supplyTradeRate(ResourceCard, const BoardState&, int player, bool goodsUsed, std::uint64_t revision = UINT64_MAX); // Zero for an invalid enum.
UpgradeCost upgradeCost(ShipUpgrade); // Throws for an invalid enum.
std::string supplyTradeRejection(SupplyTrade, const ResourceHand&, const ResourceHand& supply, int rate = 0);
std::string upgradePurchaseRejection(ShipUpgrade, const ResourceHand&, const MatchPlayerState&);

struct SpaceportBuildRequest
{
    board::VertexCoord colonyNode;
};
inline constexpr int shipyardStock = 3;
inline constexpr ResourceHand spaceportCost{0, 0, 3, 2, 0};
int availableShipyards(const BoardState&, int player);
std::string spaceportPurchaseRejection(SpaceportBuildRequest, int player, const BoardState&, const ResourceHand&);

struct ShipBuildRequest
{
    ShipType type = ShipType::Colony;
    board::VertexCoord launchNode;
};
inline constexpr int transportStock = 3, colonyStock = 9, tradeStationStock = 7;
// Geometry is immutable; occupancy and ownership are always read from BoardState.
using LaunchSiteMap = std::map<board::VertexCoord, std::vector<board::VertexCoord>>;
bool validShipType(ShipType);
const char* shipName(ShipType);
ResourceHand shipConstructionCost(ShipType);
std::string shipCostText(ShipType);
int availableColonyPieces(const BoardState&, int playerId);
int availableTradeStationPieces(const BoardState&, int playerId);
std::string shipStockRejection(ShipType, const BoardState&, int playerId);
std::vector<board::VertexCoord> legalShipConstructionSites(const BoardState&, int playerId, const LaunchSiteMap&);
std::string shipConstructionRejection(ShipBuildRequest, int playerId, const BoardState&,
    const ResourceHand&, const LaunchSiteMap&);
