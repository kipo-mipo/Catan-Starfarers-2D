#pragma once

#include "BoardState.hpp"
#include "StartingPlacement.hpp"
#include "MatchPlayerState.hpp"
#include "HostResourceReserve.hpp"
#include "TradeAndBuildRules.hpp"
#include "board/BoardTopology.hpp"
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <set>

std::vector<int> shuffledDraftOrder(std::vector<int> players, std::uint32_t seed);
int snakeDraftPlayer(const std::vector<int>& order, int completedPlacements);

enum class MatchSetupPhase { StartingColonies, StartingSpaceports, StartingShips,
    StartingMothershipUpgrades, DealingStartingResources, ReadyForFirstTurn };

// Phase-aware setup controller. Kept under its existing name for callers.
// Host owns all hands; client replicas hold only their own hand, applied separately.
// There is one committed BoardState; transactional copies replace it only after validation.
class StartingColonyDraft
{
public:
    StartingColonyDraft(const board::BoardDefinition& board, StartingPlacementResult plan,
                        std::vector<int> order, const GameSettings& settings = {});
    const BoardState& boardState() const { return board_; }
    const LaunchSiteMap& launchGeometry() const { return launchSites_; }
    const StartingPlacementResult& plan() const { return plan_; }
    const std::vector<int>& order() const { return order_; }
    int completedPlacements() const { return static_cast<int>(board_.settlements().size()) - board_.foundedCount(); }
    std::uint64_t revision() const { return revision_; }
    MatchSetupPhase phase() const { return phase_; }
    int completedSpaceports() const;
    // Completion of the colony draft only, retained across in-place upgrades.
    bool complete() const { return completedPlacements() == plan_.totalPlacements; }
    int activePlayer() const;
    int round() const;
    bool isSite(board::VertexCoord node) const { return sites_.contains(node); }
    bool isCenter(board::VertexCoord node) const { return centers_.contains(node); }
    bool closedStartingSite(board::VertexCoord node) const;
    std::string rejection(int playerId, board::VertexCoord node) const;
    bool place(int playerId, board::VertexCoord node, std::string& error);
    std::string spaceportRejection(int playerId, board::VertexCoord node) const;
    bool upgradeStartingSpaceport(int playerId, board::VertexCoord node, std::string& error);
    std::vector<board::VertexCoord> legalLaunchSites(int playerId) const;
    std::vector<board::VertexCoord> constructionSites(int playerId) const;
    std::string constructionRejection(int playerId, ShipBuildRequest, const ResourceHand&) const;
    int builtShipCount() const;
    std::string shipRejection(int playerId, ShipType type, board::VertexCoord node) const;
    bool deployStartingShip(int playerId, ShipType type, board::VertexCoord node, std::string& error);
    std::string bonusRejection(int playerId, std::optional<ShipUpgrade> upgrade) const;
    bool chooseStartingBonus(int playerId, std::optional<ShipUpgrade> upgrade, std::string& error);
    bool dealStartingResources(HostResourceReserve& reserve, std::string& error);
    const std::map<int, MatchPlayerState>& players() const { return players_; }
    const std::array<int, 3>& bonusPool() const { return bonusPool_; }
    int resolvedBonuses() const;
    int startingPlayer() const { return phase_ == MatchSetupPhase::ReadyForFirstTurn ? order_.front() : 0; }
    int setupVictoryPoints(int playerId) const;
    int paidUpgradeCount() const; // Derived from equipment minus frozen setup grants.
    const ResourceHand* privateHand(int playerId) const;
    // The transport checks match/revision/recipient before this validates counts.
    bool applyPrivateHand(int playerId, const ResourceHand& hand, const ResourceHand& reserveDraw = {});
    ResourceHand privateReserveDraw(int playerId) const;

    // Bounded complete snapshot, excluding geometry/catalog. Throws on invalid data.
    void write(std::ostream& output) const;
    static StartingColonyDraft read(std::istream& input, const board::BoardDefinition& board,
        const StartingPlacementResult& plan, const std::vector<int>& roster, const GameSettings& settings = {}, bool deferFlightOccupancy = false);
    bool extends(const StartingColonyDraft& previous) const;
private:
    friend class MatchTurnController; // Rules transact against this single authoritative owner.
    friend struct ShipConstructionTestAccess;
    friend struct FlightTestAccess;
    BoardState board_;
    MatchSetupPhase phase_ = MatchSetupPhase::StartingColonies;
    std::uint64_t revision_ = 0; // Accepted actions, not the number of occupied nodes.
    StartingPlacementResult plan_;
    std::vector<int> order_;
    std::set<board::VertexCoord> nodes_, sites_, centers_;
    std::map<board::VertexCoord, std::vector<board::VertexCoord>> launchSites_;
    GameSettings settings_;
    std::map<int, MatchPlayerState> players_;
    std::map<int, ResourceHand> privateHands_;
    std::map<int, ResourceHand> reserveDraws_; // Last Production receipt, never part of DRAFT.
    std::array<int, 3> bonusPool_{};
    ResourceHand configuredHand() const;
    bool launchFeasible(std::optional<board::VertexCoord> extraPort = std::nullopt,
        std::optional<board::VertexCoord> blocked = std::nullopt, int deployingPlayer = 0) const;
    void finishPublicGrants();
    void constructShip(int playerId, ShipBuildRequest, int turn, std::uint64_t revision);
};
