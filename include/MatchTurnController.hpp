#pragma once
#include "StartingColonyDraft.hpp"
#include "MatchSetup.hpp"
#include "TradeAndBuildRules.hpp"
#include "FlightRules.hpp"
#include "DiscoveryState.hpp"

enum class TurnPhase { AwaitingProductionRoll, ResolvingProduction, TradeAndBuild, Flight };
enum class ProductionStep { None, Discards, Steal, Reserve, ReserveBlocked, Complete };
enum class TurnAction { Roll, Discard, Steal, FinishTradeAndBuild, FinishFlight, TradeWithSupply, BuyMothershipUpgrade, BuildShip,
    ShakeMothership, SkipEncounterForTesting, MoveShip, FoundColony, StopShip };
struct TurnRequest
{
    TurnAction action = TurnAction::Roll;
    int target = 0;
    ResourceHand discard{};
    std::optional<SupplyTrade> trade;
    std::optional<ShipUpgrade> upgrade;
    std::optional<ShipBuildRequest> shipBuild;
    std::optional<ShipMoveRequest> shipMove;
    std::optional<std::uint32_t> foundingShip; // Ship-only decision: FoundColony or StopShip.
};
// Shared by the wire parser and controller; unused fields must be absent/zero.
std::string turnRequestRejection(const TurnRequest&);
void writeTurnRequest(std::ostream&, const TurnRequest&);
TurnRequest readTurnRequest(std::istream&);
enum class TradingPermission { SupplyAndPlayers, SupplyOnly };
struct ProductionReport
{
    std::map<int, ResourceHand> claims, awarded;
    ResourceHand shortages{};
    std::map<int, int> reserveCards, discarded;
    int stolenFrom = 0;
    bool stealSkipped = false;
    bool operator==(const ProductionReport&) const = default;
};
ProductionReport calculateProduction(const board::BoardTopology&, SectorContentsView, const BoardState&, int total,
    int productionTurn = 1000001);
// Snapshot checks must use knowledge that existed at this turn's production roll.
ProductionReport calculateProduction(const board::BoardTopology&, const PublicMatchSetup&, const BoardState&, int total,
    int productionTurn = 1000001);
int reserveEntitlement(int victoryPoints);

// Contains turn decisions and public results, never a second inventory or board.
// Only host instances call apply(). Replicas read complete public snapshots.
class MatchTurnController
{
public:
    explicit MatchTurnController(const StartingColonyDraft&, std::uint32_t publicSeed, const ResourceHand& supply);
    int turnNumber() const { return number_; }
    int pilot1() const { return order_[(number_ - 1) % order_.size()]; }
    int pilot2() const { return order_.size() >= 5 ? order_[(number_ + 2) % order_.size()] : 0; }
    int decisionPlayer() const;
    TurnPhase phase() const { return phase_; }
    ProductionStep step() const { return step_; }
    TradingPermission tradingPermission() const;
    int die1() const { return die1_; }
    int die2() const { return die2_; }
    int total() const { return die1_ + die2_; }
    const ResourceHand& supply() const { return supply_; }
    const std::map<int, int>& pendingDiscards() const { return discards_; }
    const ProductionReport& report() const { return report_; }
    const std::string& explanation() const { return explanation_; }
    bool mayAdvance() const { return phase_ == TurnPhase::TradeAndBuild || phase_ == TurnPhase::Flight; }
    bool apply(TurnAction, int sender, int target, const ResourceHand& discard,
        StartingColonyDraft&, HostResourceReserve&, const board::BoardTopology&, SectorContentsView, std::string& error);
    bool apply(const TurnRequest&, int sender, StartingColonyDraft&, HostResourceReserve&,
        const board::BoardTopology&, SectorContentsView, std::string& error);
    std::uint64_t transactionCount() const { return transactions_; }
    const FlightState& flight() const { return flight_; }
    int flightSpeed(int player) const;
    int remainingSpeed(std::uint32_t ship, int player) const;
    bool applyDiscovery(const TurnRequest&, int sender, StartingColonyDraft&, HostResourceReserve&,
        const board::BoardTopology&, const ResolvedMatchSetup&, DiscoveryState&, std::string& error);
    bool validDiscoverySnapshot(const PublicMatchSetup&, const StartingColonyDraft&, const board::BoardTopology&,
        const PublicMatchSetup* previous = nullptr, std::uint64_t previousRevision = 0) const;
    bool shakeRequired(const StartingColonyDraft&) const;
    bool mustVacate(std::uint32_t ship) const;
    const std::map<std::uint32_t, int>& pendingFounding() const { return pendingFounding_; }
    std::string moveRejection(const ShipMoveRequest&, int sender, const StartingColonyDraft&,
        const board::BoardTopology&, SectorContentsView) const;
    std::string finishFlightRejection(const StartingColonyDraft&, const board::BoardTopology&, SectorContentsView) const;
    std::string foundingRejection(std::uint32_t ship, int sender, const StartingColonyDraft&,
        const board::BoardTopology&, SectorContentsView) const;
    // Validate geometry and replay the bounded latest Flight against final occupancy.
    bool validFlightSnapshot(const StartingColonyDraft&, const board::BoardTopology&, SectorContentsView) const;
    void write(std::ostream&) const;
    static MatchTurnController read(std::istream&, const StartingColonyDraft&);
    bool extends(const MatchTurnController&) const;
    bool extends(const MatchTurnController&, const StartingColonyDraft& state, const StartingColonyDraft& previousState) const;
private:
    friend struct FlightTestAccess;
    std::vector<int> order_;
    std::mt19937 dice_;
    std::mt19937 flightRandom_;
    FlightState flight_;
    std::map<std::uint32_t, int> pendingFounding_; // Ship -> turn it arrived at its current colony site.
    std::uint64_t flightActions_ = 0; // Shakes, encounter skips and moves; never paid transactions.
    std::uint64_t currentFlightActions() const;
    void applyFlight(const TurnRequest&, int, StartingColonyDraft&, const board::BoardTopology&, SectorContentsView, DiscoveryState* = nullptr, const ResolvedMatchSetup* = nullptr);
    void writeFlight(std::ostream&) const;
    void readFlight(std::istream&, const StartingColonyDraft&);
    int number_ = 1, die1_ = 0, die2_ = 0, pilotStage_ = 0;
    TurnPhase phase_ = TurnPhase::AwaitingProductionRoll;
    ProductionStep step_ = ProductionStep::None;
    ResourceHand supply_{};
    std::map<int, int> discards_;
    ProductionReport report_;
    std::string explanation_;
    std::uint64_t transactions_ = 0, turnTransactions_ = 0;
    void afterDiscards(StartingColonyDraft&, HostResourceReserve&);
    void finishProduction(StartingColonyDraft&, HostResourceReserve&);
    void applyChecked(const TurnRequest&, int, StartingColonyDraft&,
        HostResourceReserve&, const board::BoardTopology&, SectorContentsView, DiscoveryState* = nullptr, const ResolvedMatchSetup* = nullptr);
};
