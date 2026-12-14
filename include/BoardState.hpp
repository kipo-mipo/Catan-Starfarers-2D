#pragma once

#include "board/HexCoord.hpp"
#include "GameTypes.hpp"
#include "FriendshipCardRules.hpp"
#include "SectorCatalog.hpp"
#include <map>
#include <optional>
#include <vector>
#include <string>

inline constexpr int stationDockCount = 5;
// A visual slot, not an extra vertex in the movement graph.
struct TradeStationDock
{
    board::VertexCoord outpostCenter;
    int dockIndex = 0;
    auto operator<=>(const TradeStationDock&) const = default;
};
struct TradeStation
{
    Ship ship; // Retired transport, including immutable construction and arrival proof.
    std::string civilization;
    int foundedTurn = 0;
    std::uint64_t foundingRevision = 0;
    int freightPodsAtFounding = 0;
    // Claim identity and revision belong to the founding station forever.
    bool friendshipCardClaimed = false;
    std::optional<FriendshipCardId> friendshipCard;
    std::uint64_t claimRevision = 0;
    int freightLossesAtFounding = 0;
    bool operator==(const TradeStation&) const = default;
};
struct FriendshipCardEntitlement
{
    TradeStationDock dock;
    std::string civilization;
    int ownerPlayerId = 0;
    std::uint32_t foundingShipId = 0;
    bool claimed = false;
    bool operator==(const FriendshipCardEntitlement&) const = default;
};

// Permanent, bounded provenance: each record belongs to a physical colony piece.
struct ColonyFounding
{
    Ship ship;
    int turn = 0;
    int arrivalTurn = 0;
    std::uint64_t revision = 0;
    bool operator==(const ColonyFounding&) const = default;
};

enum class SettlementType { Colony, Spaceport };
// The axial hex is a stable planet ID within a match. Setup retains its original
// resource and special disc; this permanent record is the runtime replacement.
struct PlanetLiberation
{
    int player = 0;
    std::uint32_t ship = 0;
    int turn = 0;
    std::uint64_t revision = 0;
    board::VertexCoord reached;
    int strength = 0;
    NumberDisc production;
    int equipmentLossesAtLiberation = 0;
    bool operator==(const PlanetLiberation&) const = default;
};
struct SpaceportUpgrade
{
    int turn = 0;
    std::uint64_t revision = 0;
    bool operator==(const SpaceportUpgrade&) const = default;
};
struct Settlement
{
    int ownerPlayerId = 0; // Stable LAN roster ID, never a vector index.
    SettlementType type = SettlementType::Colony;
    std::optional<ColonyFounding> founding;
    // Owner and node are already immutable on the settlement and its map key.
    std::optional<SpaceportUpgrade> upgrade;
    bool operator==(const Settlement&) const = default;
};

class BoardState
{
public:
    const std::map<board::HexCoord, PlanetLiberation>& liberations() const { return liberations_; }
    const PlanetLiberation* liberation(board::HexCoord hex) const
    {
        const auto found = liberations_.find(hex);
        return found == liberations_.end() ? nullptr : &found->second;
    }
    int liberationVictoryPoints(int player, int beforeTurn = 1000001) const
    {
        int points = 0;
        for (const auto& [hex, record] : liberations_)
            if (record.player == player && record.turn < beforeTurn) ++points;
        return points;
    }
    const std::map<board::VertexCoord, Settlement>& settlements() const { return settlements_; }
    bool occupied(board::VertexCoord node) const { return settlements_.contains(node); }
    int colonyCount(int playerId) const;
    int spaceportCount(int playerId) const;
    int paidSpaceportCount() const;
    int settlementCount(int playerId) const;
    const std::map<std::uint32_t, Ship>& ships() const { return ships_; }
    const Ship* findShip(std::uint32_t id) const;
    const Ship* shipAt(board::VertexCoord node) const;
    bool shipOccupied(board::VertexCoord node) const { return shipAt(node) != nullptr; }
    int shipCount(int playerId) const;
    int shipCount(int playerId, ShipType type) const;
    std::uint32_t nextShipId() const { return nextShipId_; }
    const ColonyFounding* founding(std::uint32_t shipId) const;
    const Ship* historicalShip(std::uint32_t id) const;
    std::vector<Ship> shipHistory() const;
    int foundedCount(int playerId = 0) const;
    const std::map<TradeStationDock, TradeStation>& tradeStations() const { return tradeStations_; }
    const TradeStation* tradeStationFounding(std::uint32_t shipId) const;
    int tradeStationCount(int playerId = 0) const;
    int outpostStationCount(board::VertexCoord center) const;
    // Replay permanent founding order, retaining the incumbent on ties.
    std::map<std::string, int> friendshipMarkers(int beforeTurn = 1000001) const;
    int friendshipVictoryPoints(int playerId, int beforeTurn = 1000001) const;
    std::vector<FriendshipCardEntitlement> friendshipCardEntitlements() const;
    bool operator==(const BoardState&) const = default;
private:
    friend class StartingColonyDraft;
    friend class MatchTurnController;
    friend struct ShipConstructionTestAccess; // Tests for future stock release without adding gameplay actions.
    friend struct FlightTestAccess;
    std::map<board::HexCoord, PlanetLiberation> liberations_;
    std::map<board::VertexCoord, Settlement> settlements_;
    std::map<std::uint32_t, Ship> ships_;
    std::map<TradeStationDock, TradeStation> tradeStations_;
    std::uint32_t nextShipId_ = 1; // Never derived from active occupancy, even after future removal.
    void addShip(int owner, ShipType type, board::VertexCoord node, int turn = 0, std::uint64_t revision = 0);
};
