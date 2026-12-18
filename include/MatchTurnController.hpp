#pragma once
#include "StartingColonyDraft.hpp"
#include "MatchSetup.hpp"
#include "TradeAndBuildRules.hpp"
#include "PlayerTradeRules.hpp"
#include "FlightRules.hpp"
#include "DiscoveryState.hpp"
#include "EncounterRules.hpp"

enum class TurnPhase { AwaitingProductionRoll, ResolvingProduction, TradeAndBuild, Flight };
enum class ProductionStep { None, Discards, Steal, GalacticRelief, Complete };
enum class TurnAction { Roll, Discard, Steal, FinishTradeAndBuild, FinishFlight, TradeWithSupply, BuyMothershipUpgrade, BuildShip,
    ShakeMothership, ChooseEncounter, MoveShip, FoundColony, StopShip, ClaimFriendshipCard, BuyFame, HelpingHand, ChooseRelief, BuildSpaceport,
    ProposePlayerTrade, AcceptPlayerTrade, RejectPlayerTrade, CounterPlayerTrade,
    RevisePlayerTrade, WithdrawPlayerTrade, CancelPlayerTrade, FinalizePlayerTrade };
struct TurnRequest
{
    TurnAction action = TurnAction::Roll;
    int target = 0;
    ResourceHand discard{};
    std::optional<SupplyTrade> trade{};
    std::optional<ShipUpgrade> upgrade{};
    std::optional<ShipBuildRequest> shipBuild{};
    std::optional<ShipMoveRequest> shipMove{};
    std::optional<FriendshipCardId> friendshipCard{};
    std::vector<int> helpingTargets{};
    std::optional<ResourceCard> reliefResource{}; // Absent means decline.
    std::optional<EncounterDecision> encounterChoice{};
    std::optional<SpaceportBuildRequest> spaceportBuild{};
    std::optional<std::uint32_t> foundingShip{}; // Ship-only decision: FoundColony or StopShip.
    std::optional<PlayerTradeRequest> playerTrade{};
};
// Shared by the wire parser and controller; unused fields must be absent/zero.
std::string turnRequestRejection(const TurnRequest&);
void writeTurnRequest(std::ostream&, const TurnRequest&);
TurnRequest readTurnRequest(std::istream&);
enum class TradingPermission { SupplyAndPlayers, SupplyOnly };
struct ProductionReport
{
    std::map<int, ResourceHand> claims, awarded, friendshipBonuses;
    std::map<int, int> relief; // 0 pending, 1 received, 2 declined / empty supply.
    ResourceHand shortages{};
    std::map<int, int> reserveRequested, reserveCards, discarded; // reserveCards = actual public awards.
    // Frozen public counts allow a replica to check a refill even after purchases.
    std::uint64_t completedRevision = 0;
    ResourceHand supplyBeforeReserve{};
    std::map<int, int> handsAfterProduction;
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

enum class FriendshipUse { Goods, Fame, Helping, Relief };
struct FriendshipUsage {
    std::array<int,4> count{}, turn{};
    std::array<std::uint64_t,4> revision{};
    std::vector<int> helpingTargets; // Public identities, never resource types.
    bool operator==(const FriendshipUsage&) const = default;
};

// Contains turn decisions and public results, never a second inventory or board.
// Only host instances call apply(). Replicas read complete public snapshots.
class MatchTurnController
{
public:
    explicit MatchTurnController(const StartingColonyDraft&, std::uint32_t publicSeed, const ResourceHand& supply,
        std::optional<std::uint32_t> encounterSeed = std::nullopt);
    int turnNumber() const { return number_; }
    int pilot1() const { return order_[(number_ - 1) % order_.size()]; }
    int pilot2() const { return order_.size() >= 5 ? order_[(number_ + 2) % order_.size()] : 0; }
    int decisionPlayer() const;
    // Victory is checked only during the player's own pilot opportunity.
    int winner(const StartingColonyDraft& state) const;
    TurnPhase phase() const { return phase_; }
    ProductionStep step() const { return step_; }
    TradingPermission tradingPermission() const;
    int die1() const { return die1_; }
    int die2() const { return die2_; }
    int total() const { return die1_ + die2_; }
    const ResourceHand& supply() const { return supply_; }
    const std::map<int, int>& pendingDiscards() const { return discards_; }
    const ProductionReport& report() const { return report_; }
    std::optional<FriendshipCardEntitlement> pendingFriendship(const StartingColonyDraft&) const;
    const std::map<int, FriendshipUsage>& friendshipUsage() const { return friendshipUsage_; }
    bool used(int player, FriendshipUse) const;
    int tradeRate(const StartingColonyDraft&, int player, ResourceCard) const;
    std::string fameRejection(const StartingColonyDraft&, int player) const;
    std::vector<int> helpingTargets(const StartingColonyDraft&, int player) const;
    std::uint64_t cardActionCount(const BoardState&) const;
    bool mayAdvance() const { return phase_ == TurnPhase::TradeAndBuild || phase_ == TurnPhase::Flight; }
    bool apply(TurnAction, int sender, int target, const ResourceHand& discard,
        StartingColonyDraft&, HostResourceReserve&, const board::BoardTopology&, SectorContentsView, std::string& error);
    bool apply(const TurnRequest&, int sender, StartingColonyDraft&, HostResourceReserve&,
        const board::BoardTopology&, SectorContentsView, std::string& error);
    const auto& supplyReceipts() const { return supplyReceipts_; }
    std::uint64_t transactionCount() const { return transactions_ + completedTrades_; }
    std::uint64_t playerTradeCount() const { return completedTrades_; }
    std::uint64_t playerTradeActions() const { return tradeActions_; }
    std::optional<TurnAction> tradeClosure() const { return tradeClosure_; }
    const auto& pendingTrade() const { return pendingTrade_; }
    const auto& recentTrades() const { return recentTrades_; }
    bool mayRespond(int sender, TurnAction action) const;
    bool validTradeHand(const MatchTurnController& previous, int id, const ResourceHand& oldHand,
        const ResourceHand& hand, std::uint64_t elapsed) const;
    const FlightState& flight() const { return flight_; }
    const EncounterProgress& encounter() const { return encounter_; }
    std::vector<std::pair<int, std::string>> encounterChoices(const StartingColonyDraft&) const;
    EncounterDecision encounterDecision(int value = 0) const;
    bool encounterRestricted(std::uint32_t ship) const;
    int flightSpeed(int player) const;
    int remainingSpeed(std::uint32_t ship, int player) const;
    bool applyDiscovery(const TurnRequest&, int sender, StartingColonyDraft&, HostResourceReserve&,
        const board::BoardTopology&, const ResolvedMatchSetup&, DiscoveryState&, std::string& error);
    bool validDiscoverySnapshot(const PublicMatchSetup&, const StartingColonyDraft&, const board::BoardTopology&,
        const PublicMatchSetup* previous = nullptr, std::uint64_t previousRevision = 0) const;
    std::optional<TurnRequest> automaticAction(const StartingColonyDraft&) const;
    // Host-only absence policy. Mandatory choices without a safe pass stop play.
    bool requiresPresence(int player, const StartingColonyDraft&, const board::BoardTopology&, SectorContentsView) const;
    std::optional<TurnRequest> absentAction(int player, const StartingColonyDraft&, HostResourceReserve& staged) const;
    bool shakeRequired(const StartingColonyDraft&) const;
    bool mustVacate(std::uint32_t ship) const;
    const std::map<std::uint32_t, int>& pendingFounding() const { return pendingFounding_; }
    std::string movementRejection(std::uint32_t shipId, int sender, const StartingColonyDraft&,
        const board::BoardTopology&, SectorContentsView) const;
    std::string moveRejection(const ShipMoveRequest&, int sender, const StartingColonyDraft&,
        const board::BoardTopology&, SectorContentsView) const;
    std::optional<TurnRequest> automaticAction(const StartingColonyDraft&, const board::BoardTopology&, SectorContentsView) const;
    bool hasFlightAction(const StartingColonyDraft&, const board::BoardTopology&, SectorContentsView) const;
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
    friend struct RecoveryCodec;
    friend struct FlightTestAccess;
    std::map<int, FriendshipUsage> friendshipUsage_;
    void recordUse(int player, FriendshipUse, std::uint64_t revision);
    void applyFriendship(const TurnRequest&, int, StartingColonyDraft&, HostResourceReserve&);
    void writeFriendship(std::ostream&) const;
    void readFriendship(std::istream&, const StartingColonyDraft&);
    std::vector<int> order_;
    std::mt19937 dice_;
    std::mt19937 flightRandom_;
    FlightState flight_;
    EncounterDeck encounterDeck_;
    EncounterProgress encounter_;
    std::uint64_t encounterDraws_ = 0;
    std::vector<int> encounterCycle_; // Drawn identities only, never future order.
    int encounterWinner_ = 0;
    ResourceHand encounterSupply_{}; // Cumulative supply delta, for transaction validation.
    void beginEncounter(StartingColonyDraft&);
    void applyEncounter(const EncounterDecision&, int, StartingColonyDraft&, HostResourceReserve&);
    void resolveEncounterNode(int value, const ResourceHand&, StartingColonyDraft&, HostResourceReserve&, EncounterRecord&);
    void writeEncounter(std::ostream&) const;
    void readEncounter(std::istream&, const StartingColonyDraft&);
    bool extendsEncounter(const MatchTurnController&, const StartingColonyDraft&, const StartingColonyDraft&) const;
    std::map<std::uint32_t, int> pendingFounding_; // Ship -> turn it arrived at its current colony site.
    std::uint64_t flightActions_ = 0; // Shakes, encounter skips and moves; never paid transactions.
    std::uint64_t currentFlightActions() const;
    void applyFlight(const TurnRequest&, int, StartingColonyDraft&, HostResourceReserve&, const board::BoardTopology&, SectorContentsView, DiscoveryState* = nullptr, const ResolvedMatchSetup* = nullptr);
    void liberateAt(board::VertexCoord, const Ship&, StartingColonyDraft&, HostResourceReserve&,
        const board::BoardTopology&, SectorContentsView);
    bool validLiberations(const StartingColonyDraft&, const board::BoardTopology&, SectorContentsView) const;
    void writeFlight(std::ostream&) const;
    void readFlight(std::istream&, const StartingColonyDraft&);
    int number_ = 1, die1_ = 0, die2_ = 0, pilotStage_ = 0;
    TurnPhase phase_ = TurnPhase::AwaitingProductionRoll;
    ProductionStep step_ = ProductionStep::None;
    ResourceHand supply_{};
    std::map<int, int> discards_;
    ProductionReport report_;
    // Paid transactions are checked against supply independently of direct exchanges.
    struct SupplyReceipt
    {
        std::uint64_t revision;
        int player;
        SupplyBundle cards;
        bool operator==(const SupplyReceipt&) const = default;
    };
    std::vector<SupplyReceipt> supplyReceipts_;
    std::uint64_t transactions_ = 0, turnTransactions_ = 0;
    std::optional<PendingPlayerTrade> pendingTrade_;
    std::optional<TurnAction> tradeClosure_; // Last explicit cancellation until the next proposal.
    std::vector<CompletedPlayerTrade> recentTrades_;
    std::uint64_t tradeActions_ = 0, turnTradeActions_ = 0, completedTrades_ = 0;
    // Each partner's totals are the mirror of Pilot 1's transfers this turn.
    struct Transfers {
        int count = 0;
        ResourceHand given{}, received{};
        bool operator==(const Transfers&) const = default;
    };
    std::map<int, Transfers> transfers_;
    ResourceHand tradeDelta(int player) const;
    void applyPlayerTrade(const TurnRequest&, int sender, StartingColonyDraft&);
    void writeTrades(std::ostream&) const;
    void readTrades(std::istream&, const StartingColonyDraft&);
    bool extendsPublic(const MatchTurnController&, std::uint64_t previousRevision) const;
    bool validTransfers(const MatchTurnController* previous) const;
    bool extendsTrades(const MatchTurnController&, std::uint64_t previousRevision) const;
    std::vector<int> reserveRecipients(int firstCount, int secondCount) const;
    ResourceHand supplyAfterProduction() const;
    void validateProductionPayments(const StartingColonyDraft& state, const ResourceHand& supplyAfterRoll) const;
    void afterDiscards(StartingColonyDraft&, HostResourceReserve&);
    void finishProduction(StartingColonyDraft&, HostResourceReserve&);
    void applyChecked(const TurnRequest&, int, StartingColonyDraft&,
        HostResourceReserve&, const board::BoardTopology&, SectorContentsView, DiscoveryState* = nullptr, const ResolvedMatchSetup* = nullptr);
};
