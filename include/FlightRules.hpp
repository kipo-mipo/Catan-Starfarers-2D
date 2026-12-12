#pragma once
#include "StartingColonyDraft.hpp"
#include "MatchSetup.hpp"

enum class MovementBall { Black, Blue, Yellow, Red };
struct MothershipResult
{
    MovementBall first = MovementBall::Black, second = MovementBall::Blue;
    int baseSpeed = 3;
    bool encounter = true;
    bool operator==(const MothershipResult&) const = default;
};
enum class EncounterState { None, EncounterPending, SkippedForTesting };
struct ShipMoveRequest
{
    std::uint32_t shipId = 0;
    // Destinations after leaving the current position; repeated nodes count again.
    std::vector<board::VertexCoord> path;
    std::optional<TradeStationDock> stationDock;
};
struct FlightMove
{
    std::uint32_t shipId = 0;
    board::VertexCoord start;
    std::vector<board::VertexCoord> path;
    int turn = 0, pilot = 0;
    std::uint64_t revision = 0;
    bool interrupted = false;
    int speed = 0; // Effective allowance at this accepted segment revision.
    int cost() const { return static_cast<int>(path.size()); }
    board::VertexCoord destination() const { return path.back(); }
    bool operator==(const FlightMove&) const = default;
};
struct FlightState
{
    int turn = 0; // Most recent Flight, retained until the next Flight begins.
    std::optional<MothershipResult> result;
    std::uint64_t shakeRevision = 0, acknowledgmentRevision = 0;
    EncounterState encounter = EncounterState::None;
    std::map<int, int> speeds;
    std::vector<FlightMove> moves; // At most three ships per participating pilot.
    std::map<std::uint32_t, std::uint64_t> stopped;
    int spent(std::uint32_t id) const;
    bool interrupted(std::uint32_t id) const;
    bool moved(std::uint32_t id) const;
    bool operator==(const FlightState&) const = default;
};
inline constexpr int maximumFlightSpeed = 16; // Base 5 + six physical Boosters + five Scientist speed.
MothershipResult interpretMovementBalls(MovementBall, MovementBall);
MothershipResult shakeMothership(std::mt19937&);
const char* movementBallName(MovementBall);
int effectiveShipSpeed(int baseSpeed, const MatchPlayerState&);

// A movement-specific view of immutable topology. Does not change editor geometry.
class FlightRules
{
public:
    FlightRules(const board::BoardTopology&, SectorContentsView);
    bool traversable(board::VertexCoord) const;
    bool adjacent(board::VertexCoord from, board::VertexCoord to) const;
    std::vector<board::VertexCoord> nextSteps(board::VertexCoord) const;
    bool colonySite(board::VertexCoord node) const { return colonySites_.contains(node); }
    std::string foundingRejection(const Ship&, const StartingColonyDraft&) const;
    const ResolvedSector* colonySystem(board::VertexCoord) const;
    std::string destinationRejection(const Ship&, board::VertexCoord, const StartingColonyDraft&, std::optional<TradeStationDock> dock = std::nullopt) const;
    std::string routeRejection(const Ship&, const std::vector<board::VertexCoord>&, int speed,
        const StartingColonyDraft&, bool mustVacate = false, std::optional<TradeStationDock> dock = std::nullopt) const;
    // Bounded reachability only for the mandatory-vacate rule; never plans a player route.
    bool canVacate(const Ship&, int speed, const StartingColonyDraft&) const;
private:
    const board::BoardTopology& topology_;
    SectorContentsView setup_;
    std::set<board::VertexCoord> blocked_, colonySites_, docks_;
};
