#include "MatchTurnController.hpp"
#include "TradeStationRules.hpp"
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
int MatchTurnController::remainingSpeed(std::uint32_t ship, int player) const
{ return std::max(0, flightSpeed(player) - flight_.spent(ship)); }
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
    const board::BoardTopology& topology, SectorContentsView setup) const
{
    if (winner(state)) return "The match has ended.";
    if (pendingFriendship(state)) return "Choose your Friendship Card first.";
    if (phase_ != TurnPhase::Flight || sender != decisionPlayer()) return "Wait for your Flight opportunity.";
    if (!flight_.result || flight_.encounter == EncounterState::EncounterPending) return "Resolve the mothership first.";
    const auto* ship = state.boardState().findShip(id);
    if (!ship) return "Unknown or already retired ship.";
    if (ship->ownerPlayerId != sender) return "Only the ship owner may establish this colony.";
    if (!pendingFounding_.contains(id)) return "The ship has not arrived at a colony site.";
    return FlightRules(topology, setup).foundingRejection(*ship, state);
}
std::string MatchTurnController::movementRejection(std::uint32_t shipId, int sender, const StartingColonyDraft& state,
    const board::BoardTopology& topology, SectorContentsView setup) const
{
    if (winner(state)) return "The match has ended.";
    if (pendingFriendship(state)) return "Choose your Friendship Card first.";
    if (phase_ != TurnPhase::Flight || sender != decisionPlayer()) return "Wait for your Flight opportunity.";
    if (!flight_.result) return "Pilot 1 must shake the mothership first.";
    if (flight_.encounter == EncounterState::EncounterPending) return "Resolve the encounter first.";
    const auto* ship = state.boardState().findShip(shipId);
    if (!ship) return "Unknown ship ID.";
    if (ship->ownerPlayerId != sender) return "You may only move your own ship.";
    // A forced departure may span several segments separated by discoveries.
    if (encounterRestricted(ship->id) && !FlightRules::blockingSpaceport(state, *ship) && !flight_.interrupted(ship->id)) return "This ship cannot move during this Flight.";
    if (flight_.moved(ship->id)) return "This ship already moved during this Flight.";
    for (const auto& [id, other] : state.boardState().ships())
        if (id != ship->id && other.ownerPlayerId == sender && flight_.interrupted(id)
            && !FlightRules(topology, setup).destinationRejection(other, other.position, state).empty())
            return "Continue the interrupted ship to a legal stopping point first.";
    return {};
}
std::string MatchTurnController::moveRejection(const ShipMoveRequest& request, int sender, const StartingColonyDraft& state,
    const board::BoardTopology& topology, SectorContentsView setup) const
{
    const auto reason = movementRejection(request.shipId,sender,state,topology,setup);
    if (!reason.empty()) return reason;
    const auto* ship = state.boardState().findShip(request.shipId);
    if (request.stationDock)
    {
        const auto dock=*request.stationDock;
        for (int i=0; i<dock.dockIndex && i<stationDockCount; ++i)
            if (!state.boardState().tradeStations().contains({dock.outpostCenter,i}))
                return "Dock availability changed. Choose the destination again.";
    }
    return FlightRules(topology, setup).routeRejection(*ship, request.path, remainingSpeed(ship->id, sender), state, mustVacate(ship->id), request.stationDock);
}
bool MatchTurnController::hasFlightAction(const StartingColonyDraft& state,
    const board::BoardTopology& topology, SectorContentsView visible) const
{
    const int pilot=decisionPlayer();
    const FlightRules rules(topology,visible);
    for (const auto& [id,ship] : state.boardState().ships())
    {
        if (ship.ownerPlayerId!=pilot) continue;
        // Founding is a separate decision even after the entire movement budget was spent.
        if (foundingRejection(id,pilot,state,topology,visible).empty()) return true;
        if (movementRejection(id,pilot,state,topology,visible).empty()
            && !rules.routes(ship,remainingSpeed(id,pilot),state,true).empty()) return true;
    }
    return false;
}

std::optional<TurnRequest> MatchTurnController::automaticAction(const StartingColonyDraft& state,
    const board::BoardTopology& topology, SectorContentsView visible) const
{
    if (auto mechanical=automaticAction(state)) return mechanical;
    if (phase_!=TurnPhase::Flight || winner(state) || encounter_.active()
        || !finishFlightRejection(state,topology,visible).empty() || hasFlightAction(state,topology,visible)) return {};
    return TurnRequest{TurnAction::FinishFlight};
}

std::string MatchTurnController::finishFlightRejection(const StartingColonyDraft& state,
    const board::BoardTopology& topology, SectorContentsView setup) const
{
    if (pendingFriendship(state)) return "Choose your Friendship Card first.";
    if (phase_ != TurnPhase::Flight) return "Flight is not active.";
    if (shakeRequired(state)) return "Pilot 1 must determine the shared speed first.";
    if (flight_.encounter == EncounterState::EncounterPending) return "Resolve all encounter decisions first.";
    const FlightRules rules(topology, setup);
    for (const auto& [id, ship] : state.boardState().ships())
        if (ship.ownerPlayerId == decisionPlayer() && flight_.interrupted(id)
            && !rules.destinationRejection(ship, ship.position, state).empty())
            return "Ship #" + std::to_string(id) + " must continue to a legal stopping point.";
    for (const auto& [id, ship] : state.boardState().ships())
        if (ship.ownerPlayerId == decisionPlayer() && FlightRules::blockingSpaceport(state, ship)
            && rules.canVacate(ship, flightSpeed(ship.ownerPlayerId), state))
            return "Ship #" + std::to_string(id) + " must leave the opposing Spaceport site.";
    for (const auto& [id, ship] : state.boardState().ships())
        if (ship.ownerPlayerId == decisionPlayer() && mustVacate(id) && !flight_.moved(id)
            && !encounterRestricted(id) && rules.canVacate(ship, flightSpeed(ship.ownerPlayerId), state))
            return "Ship #" + std::to_string(id) + " must leave its previous colony site.";
    // Safe fallback: no legal endpoint within speed -> retain the obligation for
    // the next opportunity. Never invent a colony, discard a ship or teleport it.
    return {};
}
void MatchTurnController::applyFlight(const TurnRequest& request, int sender, StartingColonyDraft& state, HostResourceReserve& reserve,
    const board::BoardTopology& topology, SectorContentsView setup, DiscoveryState* discovery, const ResolvedMatchSetup* full)
{
    require(phase_ == TurnPhase::Flight && sender == decisionPlayer(), "Wrong Flight pilot or phase.");
    if (request.action == TurnAction::ShakeMothership)
    {
        require(sender == pilot1() && !flight_.result, "Only Pilot 1 shakes once per Flight.");
        require(shakeRequired(state), "No ships require a shake.");
        flight_.result = shakeMothership(flightRandom_);
        flight_.shakeRevision = state.revision() + 1;
        flight_.encounter = flight_.result->encounter ? EncounterState::EncounterPending : EncounterState::None;
        if (flight_.result->encounter) beginEncounter(state);
        for (int id : {pilot1(), pilot2()}) if (id) flight_.speeds[id] = effectiveShipSpeed(flight_.result->baseSpeed, state.players().at(id)) + FriendshipCardRules::speedBonus(state.boardState(),id);
    }
    else if (request.action == TurnAction::StopShip)
    {
        const auto id = *request.foundingShip;
        const auto* ship = state.boardState().findShip(id);
        require(ship && ship->ownerPlayerId == sender && flight_.interrupted(id), "Only an interrupted ship may stop.");
        const auto reason = FlightRules(topology, setup).destinationRejection(*ship, ship->position, state);
        require(reason.empty(), "Ship must continue to a legal destination.");
        flight_.stopped.emplace(id, state.revision() + 1);
    }
    else
    {
        const auto reason = moveRejection(*request.shipMove, sender, state, topology, setup);
        if (!reason.empty()) throw std::runtime_error(reason);
        auto& ship = state.board_.ships_.at(request.shipMove->shipId);
        auto path = request.shipMove->path;
        bool interrupted = false;
        if (discovery && full)
        {
            // Validate the whole request before revealing anything. A bad suffix is
            // an atomic rejection, never a way to probe a partially committed route.
            const FlightRules authoritative(topology, *full);
            auto from = ship.position;
            for (auto to : path)
            {
                require(authoritative.adjacent(from, to), "Route must follow ordinary traversable board edges.");
                from = to;
            }
            for (std::size_t i = 0; i < path.size(); ++i)
            {
                const auto reached = discovery->adjacentHidden(topology, path[i]);
                if (reached.empty()) continue;
                for (auto center : reached)
                    discovery->reveal({center, sender, ship.id, number_, state.revision() + 1, path[i]});
                path.resize(i + 1);
                interrupted = true;
                break;
            }
            const auto visible = publicMatchSetup(*full, *discovery);
            const auto endpoint = FlightRules(topology, visible).destinationRejection(ship, path.back(), state, interrupted ? std::nullopt : request.shipMove->stationDock);
            // Pausing during traversal is not ending movement. No Blockade still
            // allows passing an occupied intersection; stopping there is forbidden.
            require(endpoint.empty() || (interrupted && static_cast<int>(path.size()) < remainingSpeed(ship.id, sender)),
                "Movement must end at a legal intersection.");
        }
        flight_.moves.push_back({ship.id, ship.position, path, number_, sender, state.revision() + 1, interrupted, flightSpeed(sender)});
        if (ship.lastFlight && ship.lastFlight->turn == number_)
        {
            ship.lastFlight->path.insert(ship.lastFlight->path.end(), path.begin(), path.end());
            ship.lastFlight->revision = state.revision() + 1;
            ship.lastFlight->speed = flightSpeed(sender);
        }
        else ship.lastFlight = ShipFlight{ship.position, path, number_, flightSpeed(sender), state.revision() + 1};
        ship.position = path.back();
        const auto revealed = full && discovery ? publicMatchSetup(*full, *discovery) : PublicMatchSetup{};
        if (full && discovery) setup = revealed;
        // Discovery is resolved above. Only nodes actually reached in the accepted
        // segment qualify, including transit nodes before its endpoint.
        for (auto reached : path) liberateAt(reached, ship, state, reserve, topology, setup);
        if (ship.type == ShipType::Colony && FlightRules(topology, setup).colonySite(ship.position)) pendingFounding_[ship.id] = number_;
        else pendingFounding_.erase(ship.id);
        if (!interrupted && request.shipMove->stationDock)
        {
            const auto dock = *request.shipMove->stationDock;
            const auto* outpost = visibleOutpost(setup, dock.outpostCenter);
            require(outpost != nullptr, "Outpost must be publicly discovered.");
            TradeStation station{ship, outpost->civilization, number_, state.revision() + 1,
                state.players().at(sender).equipment[static_cast<int>(ShipUpgrade::Freightpod)]};
            station.freightLossesAtFounding = state.players().at(sender).encounterEquipmentLost[1];
            require(state.board_.tradeStations_.emplace(dock, station).second, "Station dock occupied.");
            state.board_.ships_.erase(station.ship.id);
        }

    }
    ++flightActions_;
}
std::uint64_t MatchTurnController::currentFlightActions() const
{
    return (flight_.result ? 1u : 0u) + encounter_.history.size() + flight_.moves.size() + flight_.stopped.size();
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
        out << ' ' << move.interrupted << ' ' << move.speed;
    }
    out << ' ' << flight_.stopped.size();
    for (const auto& [id, revision] : flight_.stopped) out << ' ' << id << ' ' << revision;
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
        const auto first = static_cast<MothershipBall>(read(0, 4));
        const auto second = static_cast<MothershipBall>(read(0, 4));
        flight_.result = interpretPhysicalBalls(first, second);
        require(read(3, 5) == flight_.result->baseSpeed, "Incorrect mothership base speed.");
    }
    flight_.encounter = static_cast<EncounterState>(read(0, 2));
    flight_.shakeRevision = read(0, static_cast<int>(state.revision()));
    flight_.acknowledgmentRevision = read(0, static_cast<int>(state.revision()));
    require(flight_.result.has_value() == (flight_.shakeRevision != 0)
        && (flight_.encounter == EncounterState::Complete) == (flight_.acknowledgmentRevision != 0),
        "Invalid Flight decision revisions.");
    if (flight_.acknowledgmentRevision)
        require((flight_.acknowledgmentRevision > flight_.shakeRevision || (encounter_.complete && encounter_.actors.empty() && flight_.acknowledgmentRevision == flight_.shakeRevision)), "Encounter acknowledgment precedes shake.");
    require((flight_.result && flight_.result->encounter) == (flight_.encounter != EncounterState::None), "Encounter disagrees with balls.");
    require(bool(encounter_.id) == (flight_.encounter != EncounterState::None), "Missing or unsolicited encounter.");
    if (encounter_.id) {
        require(encounter_.id == flight_.shakeRevision && encounter_.complete == (flight_.encounter == EncounterState::Complete), "Encounter/Flight mismatch.");
        require(!encounter_.complete || (encounter_.history.empty() ? encounter_.actors.empty() && flight_.acknowledgmentRevision == flight_.shakeRevision : flight_.acknowledgmentRevision == encounter_.history.back().revision), "Invalid encounter completion revision.");
        std::vector<int> eligible;
        const int a = order_[(flight_.turn-1)%order_.size()];
        const int b = pilot2() ? order_[(flight_.turn+2)%order_.size()] : 0;
        for (int id : {a,b}) if (id) {
            for (const auto& ship : state.boardState().shipHistory()) {
                if (ship.ownerPlayerId != id || ship.builtRevision >= encounter_.id) continue;
                const auto* founded = state.boardState().founding(ship.id);
                const auto* station = state.boardState().tradeStationFounding(ship.id);
                if ((!founded || founded->revision > encounter_.id) && (!station || station->foundingRevision > encounter_.id)) { eligible.push_back(id); break; }
            }
        }
        require(encounter_.pilots == eligible, "Invalid encounter pilot eligibility.");
    }
    const int first = flight_.turn ? order_[(flight_.turn - 1) % order_.size()] : 0;
    const int second = flight_.turn && pilot2() ? order_[(flight_.turn + 2) % order_.size()] : 0;
    std::uint64_t flightCardRevision = 0;
    for (const auto& [dock, station] : state.boardState().tradeStations())
        if (station.foundedTurn <= flight_.turn) flightCardRevision = std::max(flightCardRevision,station.claimRevision);
    const int speeds = read(0, 2);
    require(speeds == (flight_.result ? (second ? 2 : 1) : 0), "Missing pilot speeds.");
    for (int i = 0; i < speeds; ++i)
    {
        const int id = read(1, 6), speed = read(3, maximumFlightSpeed);
        require((id == first || id == second) && flight_.speeds.emplace(id, speed).second, "Invalid speed owner.");
        const int expected = effectiveShipSpeed(flight_.result->baseSpeed, state.players().at(id)) + FriendshipCardRules::speedBonus(state.boardState(),id,flightCardRevision);
        require(speed >= flight_.result->baseSpeed && speed <= expected
            && (flight_.turn != number_ || speed == expected), "Speed disagrees with Boosters.");
    }
    const int moves = read(0, (second ? 6 : 3) * maximumFlightSpeed);
    require(!moves || (flight_.result && flight_.encounter != EncounterState::EncounterPending), "Movement before speed/encounter resolution.");
    std::map<std::uint32_t, int> costs;
    std::map<std::uint32_t, FlightMove> latest;
    std::uint64_t lastRevision = 0; bool secondMoved = false;
    for (int i = 0; i < moves; ++i)
    {
        FlightMove move;
        move.shipId = static_cast<std::uint32_t>(read(1, 114));
        move.start = {read(-limit, limit), read(-limit, limit)};
        move.turn = read(1, number_); move.pilot = read(1, 6); move.revision = read(1, static_cast<int>(state.revision()));
        const int steps = read(1, maximumFlightSpeed);
        for (int j = 0; j < steps; ++j) move.path.push_back({read(-limit, limit), read(-limit, limit)});
        move.interrupted = read(0, 1) != 0;
        move.speed = read(3,maximumFlightSpeed);
        require(move.speed == flightSpeed(move.pilot) - FriendshipCardRules::speedBonus(state.boardState(),move.pilot,flightCardRevision)
            + FriendshipCardRules::speedBonus(state.boardState(),move.pilot,move.revision-1),"Movement speed disagrees with historical cards.");
        const auto prior = latest.find(move.shipId);
        require(prior == latest.end() || (prior->second.interrupted && costs[move.shipId] < prior->second.speed && prior->second.destination() == move.start), "Invalid movement continuation.");
        costs[move.shipId] += steps;
        latest[move.shipId] = move;
        const auto* ship = state.boardState().historicalShip(move.shipId);
        if (encounterRestricted(move.shipId) && prior == latest.end())
        {
            const auto since = FlightRules::opposingPortSince(state, move.pilot, move.start);
            require(ship && since && *since > ship->builtRevision && *since < flight_.shakeRevision,
                "Restricted ship moved without a mandatory departure.");
        }
        require(ship && ship->ownerPlayerId == move.pilot && (move.pilot == first || move.pilot == second)
            && move.turn == flight_.turn && costs[move.shipId] <= move.speed
            && move.revision > lastRevision && move.revision > ship->builtRevision
            && move.revision > flight_.shakeRevision && move.revision > flight_.acknowledgmentRevision
            && ship->builtTurn <= move.turn, "Invalid Flight move history.");
        require(!secondMoved || move.pilot == second, "Flight reverses pilot order.");
        if (move.pilot == second) secondMoved = true;
        if (flight_.turn == number_) require(pilotStage_ == 1 || move.pilot == first, "Pilot 2 moved too early.");
        lastRevision = move.revision; flight_.moves.push_back(std::move(move));
    }
    for (const auto& [id, move] : latest)
        require(state.boardState().historicalShip(id)->position == move.destination(), "Ship does not match last segment.");
    const int stops = read(0, second ? 6 : 3);
    for (int i = 0; i < stops; ++i)
    {
        const auto id = static_cast<std::uint32_t>(read(1, 114));
        const auto revision = static_cast<std::uint64_t>(read(1, static_cast<int>(state.revision())));
        require(latest.contains(id) && latest.at(id).interrupted && revision > latest.at(id).revision
            && costs.at(id) < latest.at(id).speed && flight_.stopped.emplace(id, revision).second,
            "Invalid voluntary stop.");
        for (const auto& move : flight_.moves)
        {
            require(move.revision != revision, "Stop duplicates movement revision.");
            if (latest.at(id).pilot == first && move.pilot == second)
                require(revision < move.revision, "Pilot 1 stopped after Pilot 2 moved.");
        }
        if (const auto* founded = state.boardState().founding(id))
            require(revision < founded->revision, "Retired ship cannot stop.");
    }
    for (const auto& [dock, station] : state.boardState().tradeStations())
    {
        const auto& ship = station.ship;
        const int turn = station.foundedTurn;
        const int firstPilot = order_[(turn - 1) % order_.size()];
        const int secondPilot = pilot2() ? order_[(turn + 2) % order_.size()] : 0;
        if (turn == flight_.turn)
            require(station.freightLossesAtFounding == state.players().at(ship.ownerPlayerId).encounterEquipmentLost[1], "Station equipment loss provenance changed.");
        require(turn <= flight_.turn && (ship.ownerPlayerId == firstPilot || ship.ownerPlayerId == secondPilot),
            "Station founded outside its owner's Flight.");
        const auto earliest = state.plan().totalPlacements + 3 * state.plan().playerCount + 1
            + static_cast<std::uint64_t>(turn - 1) * (pilot2() ? 5 : 3) + (pilot2() ? 5 : 4);
        require(station.foundingRevision >= earliest, "Station revision precedes Flight.");
        if (turn == number_) require(phase_ == TurnPhase::Flight && (pilotStage_ == 1 || ship.ownerPlayerId == pilot1()),
            "Station before pilot opportunity.");
        if (turn == flight_.turn)
        {
            const auto move = std::find_if(flight_.moves.begin(), flight_.moves.end(), [&](const auto& m) {
                return m.shipId == ship.id && m.revision == station.foundingRevision && !m.interrupted;
            });
            require(move != flight_.moves.end() && move->destination() == dock.outpostCenter
                && !flight_.stopped.contains(ship.id), "Station missing completed docking movement.");
        }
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
        && flightActions_ - currentFlightActions() <= static_cast<std::uint64_t>(std::max(0, flight_.turn - 1)) * (1u + (pilot2() ? 6u : 3u) * (maximumFlightSpeed + 1u) + maximumEncounterActions(static_cast<int>(order_.size()))),
        "Invalid Flight action count.");
    const int pending = read(0, 18);
    for (int i = 0; i < pending; ++i)
    {
        const auto id = static_cast<std::uint32_t>(read(1, 114)); const int arrived = read(1, flight_.turn);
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
    SectorContentsView setup) const
{
    if (!validLiberations(state, topology, setup)) return false;
    const FlightRules rules(topology, setup);
    for (const auto& ship : state.boardState().shipHistory())
    {
        if (!ship.lastFlight)
        {
            if (ship.position != ship.launchPosition || state.boardState().founding(ship.id) || state.boardState().tradeStationFounding(ship.id) || flight_.moved(ship.id)) return false;
            continue;
        }
        const auto& arrival = *ship.lastFlight;
        const auto& owner = state.players().at(ship.ownerPlayerId);
        // An earlier arrival (including a retired ship's) keeps its original
        // allowance. At most one Booster can be lost per later encounter.
        // The retained Flight below must still match its exact recorded moves.
        const int losses = std::min(owner.encounterEquipmentLost[0], flight_.turn - arrival.turn);
        const int boosters = std::min(equipmentCaps[0], owner.equipment[0] + losses);
        if (arrival.path.empty() || arrival.path.back() != ship.position || arrival.turn < 1 || arrival.turn > flight_.turn
            || arrival.turn < ship.builtTurn || arrival.revision <= ship.builtRevision
            || arrival.revision > state.revision() || arrival.speed < 3 || arrival.speed > maximumFlightSpeed
            || arrival.speed > 5 + boosters
                + FriendshipCardRules::speedBonus(state.boardState(),ship.ownerPlayerId,arrival.revision-1)
            || arrival.path.size() > static_cast<std::size_t>(arrival.speed)) return false;
        const int first = order_[(arrival.turn - 1) % order_.size()];
        const int second = pilot2() ? order_[(arrival.turn + 2) % order_.size()] : 0;
        if (ship.ownerPlayerId != first && ship.ownerPlayerId != second) return false;
        if ((arrival.turn == 1 || arrival.turn == ship.builtTurn) && arrival.start != ship.launchPosition) return false;
        auto from = arrival.start;
        for (auto to : arrival.path) { if (!rules.adjacent(from, to)) return false; from = to; }
        if (arrival.turn == flight_.turn)
        {
            std::vector<board::VertexCoord> combined;
            const FlightMove* firstMove = nullptr; const FlightMove* lastMove = nullptr;
            for (const auto& move : flight_.moves) if (move.shipId == ship.id)
            {
                if (!firstMove) firstMove = &move;
                lastMove = &move;
                combined.insert(combined.end(), move.path.begin(), move.path.end());
            }
            if (!firstMove || firstMove->start != arrival.start || combined != arrival.path
                || lastMove->revision != arrival.revision || lastMove->speed != arrival.speed) return false;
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
            std::erase_if(before.board_.liberations_, [&](const auto& entry) { return entry.second.revision >= settlement.founding->revision; });
            if (!rules.foundingRejection(settlement.founding->ship, before).empty()) return false;
        }
    // Public geometry and bounded founding proofs are checked even after the
    // Flight that founded a station has been replaced by a later turn.
    for (const auto& [dock, station] : state.boardState().tradeStations())
    {
        const auto* outpost = visibleOutpost(setup, dock.outpostCenter);
        if (!outpost || outpost->civilization != station.civilization || !topology.findNode(dock.outpostCenter)
            || dock.dockIndex < 0 || dock.dockIndex >= stationDockCount || station.ship.type != ShipType::Trade
            || station.ship.position != dock.outpostCenter || !station.ship.lastFlight
            || station.ship.lastFlight->revision != station.foundingRevision
            || station.ship.lastFlight->turn != station.foundedTurn) return false;
    }
    auto resting = state;
    const auto inTransit = [&](std::uint32_t id) {
        const auto* ship = state.boardState().findShip(id);
        return ship && phase_ == TurnPhase::Flight && flight_.turn == number_
            && ship->ownerPlayerId == decisionPlayer() && flight_.interrupted(id);
    };
    std::erase_if(resting.board_.ships_, [&](const auto& entry) { return inTransit(entry.first); });
    for (const auto& [id, ship] : state.boardState().ships())
    {
        const auto arrived = ship.lastFlight ? ship.lastFlight->revision : ship.builtRevision;
        if (!inTransit(id) && !rules.destinationRejection(ship, ship.position, resting, {}, arrived).empty()) return false;
        if (!rules.traversable(ship.position)) return false;
        if ((ship.type == ShipType::Colony && rules.colonySite(ship.position)) != pendingFounding_.contains(id)) return false;
        if ((ship.builtTurn == number_ && phase_ != TurnPhase::Flight) || (number_ == 1 && phase_ != TurnPhase::Flight))
            if (ship.position != ship.launchPosition) return false;
    }
    auto replay = state;
    // The preceding Flight can still be retained during the next Trade & Build.
    for (auto& [node, settlement] : replay.board_.settlements_)
        if (settlement.upgrade && settlement.upgrade->turn > flight_.turn) settlement.type = SettlementType::Colony;
    std::map<std::uint64_t, ColonyFounding> foundings;
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.founding && settlement.founding->turn == flight_.turn)
        {
            const auto& f = *settlement.founding;
            replay.board_.settlements_.erase(node);
            if (!replay.board_.ships_.emplace(f.ship.id, f.ship).second || !foundings.emplace(f.revision, f).second) return false;
        }
    for (const auto& [dock, station] : state.boardState().tradeStations())
        if (station.foundedTurn == flight_.turn)
        {
            replay.board_.tradeStations_.erase(dock);
            if (!replay.board_.ships_.emplace(station.ship.id, station.ship).second) return false;
        }
    // Builds after this retained Flight may reuse its vacated launch nodes.
    // They were not present when those routes were flown.
    std::erase_if(replay.board_.ships_, [&](const auto& entry) { return entry.second.builtTurn > flight_.turn; });
    for (auto it = flight_.moves.rbegin(); it != flight_.moves.rend(); ++it)
    {
        auto& ship = replay.board_.ships_.at(it->shipId);
        const bool continuing = std::any_of(flight_.moves.begin(), flight_.moves.end(), [&](const auto& prior) {
            return prior.shipId == it->shipId && prior.revision < it->revision && prior.interrupted && prior.destination() == it->start;
        });
        if (ship.position != it->destination() || (!continuing && replay.board_.occupied(it->start))) return false;
        if (!continuing && std::any_of(replay.board_.ships_.begin(), replay.board_.ships_.end(), [&](const auto& entry) {
            return entry.first != ship.id && entry.second.position == it->start;
        })) return false;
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
    // Pilot 2 can open or occupy destinations after Pilot 1 has finished.
    // Evaluate the fallback against occupancy at each pilot's own boundary.
    const int firstPilot = flight_.turn ? order_[(flight_.turn - 1) % order_.size()] : 0;
    const auto hasUnresolvedBlockade = [&](int owner) {
        for (const auto& [id, ship] : replay.boardState().ships())
            if (ship.ownerPlayerId == owner && FlightRules::blockingSpaceport(replay, ship)
                && rules.canVacate(ship, flightSpeed(owner), replay)) return true;
        return false;
    };
    bool secondStarted = false;
    std::map<std::uint32_t, int> replaySpent;
    for (const auto& move : flight_.moves)
    {
        if (foundings.contains(move.revision) || !applyFoundings(move.revision)) return false;
        auto& ship = replay.board_.ships_.at(move.shipId);
        if (ship.ownerPlayerId != firstPilot && !secondStarted)
        {
            if (hasUnresolvedBlockade(firstPilot)) return false;
            secondStarted = true;
        }
        replaySpent[move.shipId] += move.cost();
        const auto* station = state.boardState().tradeStationFounding(move.shipId);
        const bool docking = station && station->foundingRevision == move.revision;
        std::optional<TradeStationDock> dock;
        if (docking)
            for (const auto& [key, value] : state.boardState().tradeStations())
                if (value.ship.id == move.shipId) dock = key;
        if (docking && (move.interrupted || !dock)) return false;
        if (!rules.routeRejection(ship, move.path, move.speed, replay, false, dock).empty())
        {
            if (!move.interrupted || replaySpent[move.shipId] >= move.speed) return false;
            auto from = move.start;
            for (auto node : move.path) { if (!rules.adjacent(from, node)) return false; from = node; }
        }
        ship.position = move.destination();
        if (ship.type == ShipType::Colony && rules.colonySite(ship.position) && ship.position == state.boardState().historicalShip(ship.id)->position && !state.boardState().founding(ship.id)
            && (!pendingFounding_.contains(ship.id) || pendingFounding_.at(ship.id) != move.turn)) return false;
        if (docking)
        {
            replay.board_.tradeStations_.emplace(*dock, *station);
            replay.board_.ships_.erase(move.shipId);
        }
    }
    if (!applyFoundings(state.revision() + 1)) return false;
    for (const auto& [id, ship] : replay.boardState().ships())
        if (!state.boardState().findShip(id) || ship != *state.boardState().findShip(id)) return false;
    if (!secondStarted && (flight_.turn < number_ || pilotStage_ == 1) && hasUnresolvedBlockade(firstPilot)) return false;
    if (flight_.turn && flight_.turn < number_ && pilot2() && hasUnresolvedBlockade(order_[(flight_.turn + 2) % order_.size()])) return false;
    for (const auto& [id, arrived] : pendingFounding_)
    {
        const auto& ship = *state.boardState().findShip(id);
        const int first = flight_.turn ? order_[(flight_.turn - 1) % order_.size()] : 0;
        const bool finished = flight_.turn < number_ || (pilotStage_ == 1 && ship.ownerPlayerId == first);
        if (finished && arrived < flight_.turn && flightSpeed(ship.ownerPlayerId) && !flight_.moved(id)
            && !encounterRestricted(id) && rules.canVacate(ship, flightSpeed(ship.ownerPlayerId), state)) return false;
    }
    return true;
}

bool MatchTurnController::validDiscoverySnapshot(const PublicMatchSetup& view, const StartingColonyDraft& state,
    const board::BoardTopology& topology, const PublicMatchSetup* previous, std::uint64_t previousRevision) const
{
    if (previous && !view.extends(*previous)) return false;
    for (const auto& sector : view.sectors) for (const auto& planet : sector.planets)
        if (const auto* liberation = state.boardState().liberation(planet.hex)) {
            const auto discovered = view.discovery.records().find(sector.node);
            if (discovered == view.discovery.records().end() || discovered->second.revision > liberation->revision) return false;
        }
    for (const auto& [center, record] : view.discovery.records())
    {
        const auto* ship = state.boardState().historicalShip(record.ship);
        if (!ship || ship->ownerPlayerId != record.player || ship->builtTurn > record.turn
            || record.revision <= ship->builtRevision || record.revision > state.revision() || record.turn > flight_.turn
            || !sectorAdjacent(topology, center, record.reached)) return false;
        const auto earliest = state.plan().totalPlacements + 3 * state.plan().playerCount + 1
            + static_cast<std::uint64_t>(record.turn - 1) * (pilot2() ? 5 : 3) + (pilot2() ? 5 : 4);
        if (record.revision < earliest) return false;
        const int first = order_[(record.turn - 1) % order_.size()];
        const int second = pilot2() ? order_[(record.turn + 2) % order_.size()] : 0;
        if (record.player != first && record.player != second) return false;
        if (previous && !previous->discovery.discovered(center) && record.revision <= previousRevision) return false;
        if (record.turn == flight_.turn)
        {
            const auto move = std::find_if(flight_.moves.begin(), flight_.moves.end(), [&](const auto& m) { return m.revision == record.revision; });
            if (move == flight_.moves.end() || !move->interrupted || move->shipId != record.ship
                || move->pilot != record.player || move->destination() != record.reached) return false;
        }
    }
    for (const auto& [dock, station] : state.boardState().tradeStations())
    {
        const auto record = view.discovery.records().find(dock.outpostCenter);
        if (record == view.discovery.records().end() || record->second.revision >= station.foundingRevision) return false;
    }
    for (const auto& ship : state.boardState().shipHistory()) if (ship.lastFlight)
        for (auto reached : ship.lastFlight->path)
            for (const auto& [center, type] : view.discovery.slots())
                if (type != board::SectorType::StartingPlanet && sectorAdjacent(topology, center, reached))
                {
                    const auto record = view.discovery.records().find(center);
                    if (record == view.discovery.records().end() || record->second.revision > ship.lastFlight->revision) return false;
                }
    for (const auto& move : flight_.moves)
    {
        bool reveals = false;
        for (const auto& [center, record] : view.discovery.records())
        {
            if (record.revision == move.revision) reveals = true;
            // First newly encountered sector must interrupt; earlier path nodes cannot be skipped.
            for (std::size_t i = 0; i < move.path.size(); ++i)
                if (sectorAdjacent(topology, center, move.path[i]) && record.revision >= move.revision
                    && (record.revision != move.revision || i + 1 != move.path.size())) return false;
        }
        if (reveals != move.interrupted) return false;
        for (const auto& [center, type] : view.discovery.slots())
            if (!view.discovery.discovered(center))
                for (auto node : move.path) if (sectorAdjacent(topology, center, node)) return false;
    }
    return true;
}
