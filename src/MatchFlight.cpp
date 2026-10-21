#include "MatchTurnController.hpp"
#include <algorithm>
#include <istream>
#include <ostream>
#include <stdexcept>

namespace
{
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
}
int MatchTurnController::flightSpeed(int player) const
{
    const auto found = flight_.speeds.find(player);
    return found == flight_.speeds.end() ? 0 : found->second;
}
bool MatchTurnController::shakeRequired(const StartingColonyDraft& state) const
{
    return phase_ == TurnPhase::Flight && !flight_.result
        && (state.boardState().shipCount(pilot1()) || (pilot2() && state.boardState().shipCount(pilot2())));
}
bool MatchTurnController::mustVacate(std::uint32_t ship) const
{
    const auto found = pendingFounding_.find(ship);
    return found != pendingFounding_.end() && found->second < number_;
}
std::string MatchTurnController::foundingRejection(std::uint32_t id, int sender, const StartingColonyDraft& state,
    const board::BoardTopology& topology, const ResolvedMatchSetup& setup) const
{
    if (phase_ != TurnPhase::Flight || sender != decisionPlayer()) return "Wait for your Flight opportunity.";
    if (!flight_.result || flight_.encounter == EncounterState::EncounterPending) return "Resolve the mothership first.";
    const auto* ship = state.boardState().findShip(id);
    if (!ship) return "Unknown or already retired ship.";
    if (ship->ownerPlayerId != sender) return "Only the ship owner may establish this colony.";
    if (!pendingFounding_.contains(id)) return "The ship has not arrived at a colony site.";
    return FlightRules(topology, setup).foundingRejection(*ship, state);
}
std::string MatchTurnController::moveRejection(const ShipMoveRequest& request, int sender, const StartingColonyDraft& state,
    const board::BoardTopology& topology, const ResolvedMatchSetup& setup) const
{
    if (phase_ != TurnPhase::Flight || sender != decisionPlayer()) return "Wait for your Flight opportunity.";
    if (!flight_.result) return "Pilot 1 must shake the mothership first.";
    if (flight_.encounter == EncounterState::EncounterPending) return "Resolve the encounter placeholder first.";
    const auto* ship = state.boardState().findShip(request.shipId);
    if (!ship) return "Unknown ship ID.";
    if (ship->ownerPlayerId != sender) return "You may only move your own ship.";
    if (flight_.moved(ship->id)) return "This ship already moved during this Flight.";
    return FlightRules(topology, setup).routeRejection(*ship, request.path, flightSpeed(sender), state, mustVacate(ship->id));
}
std::string MatchTurnController::finishFlightRejection(const StartingColonyDraft& state,
    const board::BoardTopology& topology, const ResolvedMatchSetup& setup) const
{
    if (phase_ != TurnPhase::Flight) return "Flight is not active.";
    if (shakeRequired(state)) return "Pilot 1 must determine the shared speed first.";
    if (flight_.encounter == EncounterState::EncounterPending) return "Pilot 1 must acknowledge the encounter first.";
    const FlightRules rules(topology, setup);
    for (const auto& [id, ship] : state.boardState().ships())
        if (ship.ownerPlayerId == decisionPlayer() && mustVacate(id) && !flight_.moved(id)
            && rules.canVacate(ship, flightSpeed(ship.ownerPlayerId), state))
            return "Ship #" + std::to_string(id) + " must leave its previous colony site.";
    // Safe fallback: no legal endpoint within speed -> retain the obligation for
    // the next opportunity. Never invent a colony, discard a ship or teleport it.
    return {};
}
void MatchTurnController::applyFlight(const TurnRequest& request, int sender, StartingColonyDraft& state,
    const board::BoardTopology& topology, const ResolvedMatchSetup& setup)
{
    require(phase_ == TurnPhase::Flight && sender == decisionPlayer(), "Wrong Flight pilot or phase.");
    if (request.action == TurnAction::ShakeMothership)
    {
        require(sender == pilot1() && !flight_.result, "Only Pilot 1 shakes once per Flight.");
        flight_.result = shakeMothership(flightRandom_);
        flight_.shakeRevision = state.revision() + 1;
        flight_.encounter = flight_.result->encounter ? EncounterState::EncounterPending : EncounterState::None;
        for (int id : {pilot1(), pilot2()}) if (id) flight_.speeds[id] = effectiveShipSpeed(flight_.result->baseSpeed, state.players().at(id));
    }
    else if (request.action == TurnAction::SkipEncounterForTesting)
    {
        require(sender == pilot1() && flight_.encounter == EncounterState::EncounterPending, "Only Pilot 1 can skip the pending encounter.");
        flight_.encounter = EncounterState::SkippedForTesting;
        flight_.acknowledgmentRevision = state.revision() + 1;
    }
    else
    {
        const auto reason = moveRejection(*request.shipMove, sender, state, topology, setup);
        if (!reason.empty()) throw std::runtime_error(reason);
        auto& ship = state.board_.ships_.at(request.shipMove->shipId);
        flight_.moves.push_back({ship.id, ship.position, request.shipMove->path, number_, sender, state.revision() + 1});
        ship.lastFlight = ShipFlight{ship.position, request.shipMove->path, number_, flightSpeed(sender), state.revision() + 1};
        ship.position = request.shipMove->path.back();
        if (FlightRules(topology, setup).colonySite(ship.position)) pendingFounding_[ship.id] = number_;
        else pendingFounding_.erase(ship.id);
    }
    ++flightActions_;
}
std::uint64_t MatchTurnController::currentFlightActions() const
{
    return (flight_.result ? 1u : 0u) + (flight_.encounter == EncounterState::SkippedForTesting ? 1u : 0u) + flight_.moves.size();
}
void MatchTurnController::writeFlight(std::ostream& out) const
{
    out << ' ' << flightActions_ << ' ' << flight_.turn << ' ' << (flight_.result ? 1 : 0);
    if (flight_.result)
        out << ' ' << static_cast<int>(flight_.result->first) << ' ' << static_cast<int>(flight_.result->second)
            << ' ' << flight_.result->baseSpeed;
    out << ' ' << static_cast<int>(flight_.encounter) << ' ' << flight_.shakeRevision << ' ' << flight_.acknowledgmentRevision
        << ' ' << flight_.speeds.size();
    for (const auto& [id, speed] : flight_.speeds) out << ' ' << id << ' ' << speed;
    out << ' ' << flight_.moves.size();
    for (const auto& move : flight_.moves)
    {
        out << ' ' << move.shipId << ' ' << move.start.x << ' ' << move.start.y << ' ' << move.turn << ' ' << move.pilot
            << ' ' << move.revision << ' ' << move.path.size();
        for (auto node : move.path) out << ' ' << node.x << ' ' << node.y;
    }
    out << ' ' << pendingFounding_.size();
    for (const auto& [id, turn] : pendingFounding_) out << ' ' << id << ' ' << turn;
}
void MatchTurnController::readFlight(std::istream& in, const StartingColonyDraft& state)
{
    const auto read = [&](int low, int high) {
        int n = -1; require(static_cast<bool>(in >> n) && n >= low && n <= high, "Invalid Flight snapshot field."); return n;
    };
    constexpr int limit = 3 * board::MaxHexCoordinate + 2;
    flightActions_ = read(0, 20000000); flight_.turn = read(0, number_);
    require(flight_.turn == (phase_ == TurnPhase::Flight ? number_ : number_ - 1), "Invalid Flight turn.");
    if (read(0, 1))
    {
        const auto first = static_cast<MovementBall>(read(0, 3));
        const auto second = static_cast<MovementBall>(read(0, 3));
        flight_.result = interpretMovementBalls(first, second);
        require(read(3, 5) == flight_.result->baseSpeed, "Incorrect mothership base speed.");
    }
    flight_.encounter = static_cast<EncounterState>(read(0, 2));
    flight_.shakeRevision = read(0, static_cast<int>(state.revision()));
    flight_.acknowledgmentRevision = read(0, static_cast<int>(state.revision()));
    require(flight_.result.has_value() == (flight_.shakeRevision != 0)
        && (flight_.encounter == EncounterState::SkippedForTesting) == (flight_.acknowledgmentRevision != 0),
        "Invalid Flight decision revisions.");
    if (flight_.acknowledgmentRevision)
        require(flight_.acknowledgmentRevision > flight_.shakeRevision, "Encounter acknowledgment precedes shake.");
    require((flight_.result && flight_.result->encounter) == (flight_.encounter != EncounterState::None), "Encounter disagrees with balls.");
    const int first = flight_.turn ? order_[(flight_.turn - 1) % order_.size()] : 0;
    const int second = flight_.turn && pilot2() ? order_[(flight_.turn + 2) % order_.size()] : 0;
    const int speeds = read(0, 2);
    require(speeds == (flight_.result ? (second ? 2 : 1) : 0), "Missing pilot speeds.");
    for (int i = 0; i < speeds; ++i)
    {
        const int id = read(1, 6), speed = read(3, maximumFlightSpeed);
        require((id == first || id == second) && flight_.speeds.emplace(id, speed).second, "Invalid speed owner.");
        const int expected = effectiveShipSpeed(flight_.result->baseSpeed, state.players().at(id));
        require(speed >= flight_.result->baseSpeed && speed <= expected
            && (flight_.turn != number_ || speed == expected), "Speed disagrees with Boosters.");
    }
    const int moves = read(0, second ? 6 : 3);
    require(!moves || (flight_.result && flight_.encounter != EncounterState::EncounterPending), "Movement before speed/encounter resolution.");
    std::set<std::uint32_t> moved;
    std::uint64_t lastRevision = 0; bool secondMoved = false;
    for (int i = 0; i < moves; ++i)
    {
        FlightMove move;
        move.shipId = static_cast<std::uint32_t>(read(1, 72));
        move.start = {read(-limit, limit), read(-limit, limit)};
        move.turn = read(1, number_); move.pilot = read(1, 6); move.revision = read(1, static_cast<int>(state.revision()));
        const int steps = read(1, maximumFlightSpeed);
        for (int j = 0; j < steps; ++j) move.path.push_back({read(-limit, limit), read(-limit, limit)});
        const auto* ship = state.boardState().historicalShip(move.shipId);
        require(ship && ship->ownerPlayerId == move.pilot && (move.pilot == first || move.pilot == second)
            && moved.insert(move.shipId).second && move.turn == flight_.turn && steps <= flightSpeed(move.pilot)
            && move.revision > lastRevision && move.revision > ship->builtRevision
            && move.revision > flight_.shakeRevision && move.revision > flight_.acknowledgmentRevision
            && ship->builtTurn <= move.turn && ship->position == move.destination(), "Invalid Flight move history.");
        require(!secondMoved || move.pilot == second, "Flight reverses pilot order.");
        if (move.pilot == second) secondMoved = true;
        if (flight_.turn == number_) require(pilotStage_ == 1 || move.pilot == first, "Pilot 2 moved too early.");
        lastRevision = move.revision; flight_.moves.push_back(std::move(move));
    }
    if (flight_.turn == 0) require(!flight_.result && flightActions_ == 0, "Flight before first turn.");
    if (phase_ != TurnPhase::Flight || pilotStage_ == 1)
    {
        require(flight_.encounter != EncounterState::EncounterPending, "Flight advanced with a pending encounter.");
        if (flight_.turn && !flight_.result)
            for (const auto& [id, ship] : state.boardState().ships())
                require(ship.builtTurn > flight_.turn || (ship.ownerPlayerId != first && ship.ownerPlayerId != second),
                    "Flight skipped required shake.");
    }
    require(flightActions_ >= currentFlightActions()
        && flightActions_ - currentFlightActions() <= static_cast<std::uint64_t>(std::max(0, flight_.turn - 1)) * (pilot2() ? 8u : 5u),
        "Invalid Flight action count.");
    const int pending = read(0, 18);
    for (int i = 0; i < pending; ++i)
    {
        const auto id = static_cast<std::uint32_t>(read(1, 72)); const int arrived = read(1, flight_.turn);
        const auto* ship = state.boardState().findShip(id);
        require(ship && ship->type == ShipType::Colony && pendingFounding_.emplace(id, arrived).second, "Invalid pending founding location.");
    }
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.founding)
        {
            const auto& f = *settlement.founding;
            const int owner = f.ship.ownerPlayerId;
            const auto pilotAt = [&](int turn, bool secondPilot) {
                return secondPilot ? (pilot2() ? order_[(turn + 2) % order_.size()] : 0) : order_[(turn - 1) % order_.size()];
            };
            require(f.turn <= flight_.turn && (owner == pilotAt(f.turn, false) || owner == pilotAt(f.turn, true))
                && (owner == pilotAt(f.arrivalTurn, false) || owner == pilotAt(f.arrivalTurn, true)),
                "Founding outside a pilot's Flight.");
            const auto earliest = state.plan().totalPlacements + 3 * state.plan().playerCount + 1
                + static_cast<std::uint64_t>(f.turn - 1) * (pilot2() ? 5 : 3) + (pilot2() ? 5 : 4);
            require(f.revision >= earliest, "Founding revision precedes Flight.");
            if (f.turn == number_) require(phase_ == TurnPhase::Flight && (pilotStage_ == 1 || owner == pilot1()),
                "Founding before Flight opportunity.");
            if (f.turn == flight_.turn)
            {
                require(flight_.result && flight_.encounter != EncounterState::EncounterPending
                    && f.revision > flight_.shakeRevision && f.revision > flight_.acknowledgmentRevision,
                    "Founding before mothership resolution.");
                const auto move = std::find_if(flight_.moves.begin(), flight_.moves.end(), [&](const auto& m) { return m.shipId == f.ship.id; });
                if (f.arrivalTurn == flight_.turn)
                    require(move != flight_.moves.end() && move->revision < f.revision, "Founding without accepted arrival.");
                else require(move == flight_.moves.end(), "Founding arrival disagrees with movement.");
            }
        }
}
bool MatchTurnController::validFlightSnapshot(const StartingColonyDraft& state, const board::BoardTopology& topology,
    const ResolvedMatchSetup& setup) const
{
    const FlightRules rules(topology, setup);
    for (const auto& ship : state.boardState().shipHistory())
    {
        if (!ship.lastFlight)
        {
            if (ship.position != ship.launchPosition || state.boardState().founding(ship.id) || flight_.moved(ship.id)) return false;
            continue;
        }
        const auto& arrival = *ship.lastFlight;
        if (arrival.path.empty() || arrival.path.back() != ship.position || arrival.turn < 1 || arrival.turn > flight_.turn
            || arrival.turn < ship.builtTurn || arrival.revision <= ship.builtRevision
            || arrival.revision > state.revision() || arrival.speed < 3 || arrival.speed > maximumFlightSpeed
            || arrival.speed > 5 + state.players().at(ship.ownerPlayerId).equipment[static_cast<int>(ShipUpgrade::Booster)]
            || arrival.path.size() > static_cast<std::size_t>(arrival.speed)) return false;
        const int first = order_[(arrival.turn - 1) % order_.size()];
        const int second = pilot2() ? order_[(arrival.turn + 2) % order_.size()] : 0;
        if (ship.ownerPlayerId != first && ship.ownerPlayerId != second) return false;
        if ((arrival.turn == 1 || arrival.turn == ship.builtTurn) && arrival.start != ship.launchPosition) return false;
        auto from = arrival.start;
        for (auto to : arrival.path) { if (!rules.adjacent(from, to)) return false; from = to; }
        if (arrival.turn == flight_.turn)
        {
            const auto move = std::find_if(flight_.moves.begin(), flight_.moves.end(), [&](const auto& m) { return m.shipId == ship.id; });
            if (move == flight_.moves.end() || move->start != arrival.start || move->path != arrival.path
                || move->revision != arrival.revision || flightSpeed(ship.ownerPlayerId) != arrival.speed) return false;
        }
        if (const auto* f = state.boardState().founding(ship.id))
            if (arrival.turn != f->arrivalTurn || arrival.revision >= f->revision) return false;
    }
    // Validate permanent colonies independently of the retained latest Flight.
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.founding)
        {
            auto before = state;
            before.board_.settlements_.erase(node);
            if (!rules.foundingRejection(settlement.founding->ship, before).empty()) return false;
        }
    for (const auto& [id, ship] : state.boardState().ships())
    {
        if (!rules.destinationRejection(ship, ship.position, state).empty()) return false;
        if (rules.colonySite(ship.position) != pendingFounding_.contains(id)) return false;
        // A newly built ship cannot change position before its first Flight.
        if ((ship.builtTurn == number_ && phase_ != TurnPhase::Flight) || (number_ == 1 && phase_ != TurnPhase::Flight))
            if (ship.position != ship.launchPosition) return false;
    }
    auto replay = state;
    std::map<std::uint64_t, ColonyFounding> foundings;
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.founding && settlement.founding->turn == flight_.turn)
        {
            const auto& f = *settlement.founding;
            replay.board_.settlements_.erase(node);
            if (!replay.board_.ships_.emplace(f.ship.id, f.ship).second || !foundings.emplace(f.revision, f).second) return false;
        }
    // Builds after this retained Flight may reuse its vacated launch nodes.
    // They were not present when those routes were flown.
    std::erase_if(replay.board_.ships_, [&](const auto& entry) { return entry.second.builtTurn > flight_.turn; });
    for (auto it = flight_.moves.rbegin(); it != flight_.moves.rend(); ++it)
    {
        auto& ship = replay.board_.ships_.at(it->shipId);
        if (ship.position != it->destination() || replay.board_.occupied(it->start)) return false;
        const auto* occupant = replay.board_.shipAt(it->start);
        if (occupant && occupant->id != ship.id) return false;
        ship.position = it->start;
    }
    for (const auto& [id, ship] : replay.boardState().ships())
        if ((flight_.turn == 1 || ship.builtTurn == flight_.turn) && ship.position != ship.launchPosition) return false;
    auto founding = foundings.begin();
    const auto applyFoundings = [&](std::uint64_t beforeRevision) {
        while (founding != foundings.end() && founding->first < beforeRevision)
        {
            const auto& f = founding->second;
            const auto* ship = replay.board_.findShip(f.ship.id);
            if (!ship || *ship != f.ship || !rules.foundingRejection(*ship, replay).empty()) return false;
            replay.board_.ships_.erase(f.ship.id);
            replay.board_.settlements_.emplace(f.ship.position, Settlement{f.ship.ownerPlayerId, SettlementType::Colony, f});
            ++founding;
        }
        return true;
    };
    for (const auto& move : flight_.moves)
    {
        if (foundings.contains(move.revision) || !applyFoundings(move.revision)) return false;
        auto& ship = replay.board_.ships_.at(move.shipId);
        if (!rules.routeRejection(ship, move.path, flightSpeed(move.pilot), replay).empty()) return false;
        ship.position = move.destination();
        if (rules.colonySite(ship.position) && !state.boardState().founding(ship.id)
            && (!pendingFounding_.contains(ship.id) || pendingFounding_.at(ship.id) != move.turn)) return false;
    }
    if (!applyFoundings(state.revision() + 1)) return false;
    for (const auto& [id, ship] : replay.boardState().ships())
        if (ship != *state.boardState().findShip(id)) return false;
    for (const auto& [id, arrived] : pendingFounding_)
    {
        const auto& ship = *state.boardState().findShip(id);
        const int first = flight_.turn ? order_[(flight_.turn - 1) % order_.size()] : 0;
        const bool finished = flight_.turn < number_ || (pilotStage_ == 1 && ship.ownerPlayerId == first);
        if (finished && arrived < flight_.turn && flightSpeed(ship.ownerPlayerId) && !flight_.moved(id)
            && rules.canVacate(ship, flightSpeed(ship.ownerPlayerId), state)) return false;
    }
    return true;
}
