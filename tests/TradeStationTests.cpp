#include "EncounterTestSupport.hpp"
#include "MatchTurnController.hpp"
#include "TradeStationRules.hpp"
#include "GameRules.hpp"
#include "LocalActionContext.hpp"
#include "MatchStateObserver.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <iostream>
#include <queue>
#include <sstream>
#include <stdexcept>

// Fixtures for impossible snapshots and future no-ship/blocked positions.
// No testing mutation API is exposed to gameplay or transport.
struct FlightTestAccess
{
    static auto& stations(StartingColonyDraft& s) { return s.board_.tradeStations_; }
    static auto& players(StartingColonyDraft& s) { return s.players_; }
    static auto& ships(StartingColonyDraft& s) { return s.board_.ships_; }
    static auto& settlements(StartingColonyDraft& s) { return s.board_.settlements_; }
    static auto& flight(MatchTurnController& t) { return t.flight_; }
    static auto& pending(MatchTurnController& t) { return t.pendingFounding_; }
    static void add(StartingColonyDraft& s, int owner, ShipType type, board::VertexCoord node)
    { s.board_.addShip(owner,type,node); }
};
namespace
{
void check(bool ok, const std::string& message) { if (!ok) throw std::runtime_error(message); }
template<class F> void rejects(F f, const char* message)
{ bool rejected=false; try { f(); } catch(const std::exception&) { rejected=true; } check(rejected,message); }
template<class T> std::string wire(const T& value) { std::ostringstream out; value.write(out); return out.str(); }
GameSettings config()
{
    GameSettings s; s.startingPlacementMode=StartingPlacementMode::CustomRounds; s.customStartingPlacementRounds=1;
    s.startingOre=s.startingFuel=s.startingFood=s.startingCarbon=s.startingGoods=1;
    return s;
}
StartingColonyDraft ready(const board::BoardDefinition& board, int count, HostResourceReserve& reserve, GameSettings settings = config())
{
    std::vector<int> order{4,2,6,1,5,3}; order.resize(count);
    const auto plan=calculateStartingPlacementPlan(board,settings,count);
    StartingColonyDraft state(board,plan,order,settings); std::string error;
    for(auto node:plan.sites) { if(state.complete()) break; check(state.place(state.activePlayer(),node,error),error); }
    for(int id:order)
    {
        bool done=false;
        for(const auto& [node,s]:state.boardState().settlements())
            if(s.ownerPlayerId==id && state.upgradeStartingSpaceport(id,node,error)) { done=true; break; }
        check(done,"Spaceport fixture");
        check(state.phase()!=MatchSetupPhase::StartingColonies,"Spaceport progress");
    }
    for(int id:order) check(state.deployStartingShip(id,ShipType::Trade,state.legalLaunchSites(id).front(),error),error);
    for(int id:order)
    {
        bool done=false;
        for(int i=0;i<3;++i) if(state.chooseStartingBonus(id,static_cast<ShipUpgrade>(i),error)) { done=true; break; }
        if(!done) check(state.chooseStartingBonus(id,{},error),error);
    }
    check(state.dealStartingResources(reserve,error),error); return state;
}
std::uint32_t seedFor(bool black)
{
    for(std::uint32_t seed=0;;++seed)
    {
        std::mt19937 dice(seed^0x44494345u), flight(seed^0x464c5954u);
        const int a=std::uniform_int_distribution<int>(1,6)(dice), b=std::uniform_int_distribution<int>(1,6)(dice);
        if(a+b!=7 && shakeMothership(flight).encounter==black) return seed;
    }
}
TurnRequest move(std::uint32_t id,std::vector<board::VertexCoord> path)
{ TurnRequest r{TurnAction::MoveShip}; r.shipMove=ShipMoveRequest{id,std::move(path)}; return r; }
std::vector<board::VertexCoord> pathTo(const FlightRules& rules,board::VertexCoord start,board::VertexCoord end,int limit=11)
{
    std::queue<std::vector<board::VertexCoord>> queue; queue.push({start}); std::set<board::VertexCoord> seen{start};
    while(!queue.empty())
    {
        auto path=queue.front(); queue.pop();
        if(path.back()==end) { path.erase(path.begin()); return path; }
        if(path.size()>static_cast<std::size_t>(limit)) continue;
        for(auto next:rules.nextSteps(path.back())) if(seen.insert(next).second)
        { auto copy=path; copy.push_back(next); queue.push(std::move(copy)); }
    }
    return {};
}
void capacityAndStock(const board::BoardDefinition& board, const ResolvedMatchSetup& full)
{
    auto settings = config(); settings.startingFreightPods = 1; settings.startingBoosters = 6; settings.startingOre = 3;
    HostResourceReserve reserve(2,734); auto state = ready(board,2,reserve,settings);
    const int owner = state.order().front();
    check(state.players().at(owner).equipment[1] == 2, "Configured and free-bonus pods combine");
    const board::BoardTopology topology(board); const FlightRules rules(topology,full);
    MatchTurnController turn(state,seedFor(false),reserve.supply()); std::string error;
    check(turn.apply({TurnAction::Roll},owner,state,reserve,topology,full,error),error);
    TurnRequest buy{TurnAction::BuyMothershipUpgrade}; buy.upgrade = ShipUpgrade::Freightpod;
    check(turn.apply(buy,owner,state,reserve,topology,full,error),error);
    check(state.players().at(owner).equipment[1] == 3, "Purchased pods add to configured and free pods");
    std::vector<ResolvedSector> outposts;
    for (const auto& s : full.sectors) if (s.type == SectorContentType::AlienOutpost) outposts.push_back(s);
    check(outposts.size() >= 2, "Two independent outposts");
    const auto center = outposts[0].node;
    const auto ship = *state.boardState().findShip(1);
    check(requiredFreightPods(state.boardState(),center) == 1, "Empty outpost requires one pod");
    check(tradeStationRejection(ship,{center,0},state,topology,full).empty(), "Trade Ship already carries its station piece");
    check(!tradeStationRejection(ship,{{999999,999999},0},state,topology,full).empty(), "Nonexistent outpost rejected");
    for (const auto& sector : full.sectors) if (sector.type != SectorContentType::AlienOutpost)
        check(!tradeStationRejection(ship,{sector.node,0},state,topology,full).empty(), "Non-outpost sector rejected");
    for (int i = 0; i < 6; ++i)
    {
        const auto& outpost = outposts[i / 5]; auto retired = ship; retired.id = 10 + i; retired.position = outpost.node;
        FlightTestAccess::stations(state).emplace(TradeStationDock{outpost.node,i % 5}, TradeStation{retired,outpost.civilization,1,100u + i,5});
    }
    check(availableTradeStationPieces(state.boardState(),owner) == 0, "Six stations and one carrier use all seven pieces");
    check(!shipStockRejection(ShipType::Trade,state.boardState(),owner).empty(), "Cannot build an eighth station piece");
    check(tradeStationRejection(ship,{outposts[1].node,1},state,topology,full).empty(), "Seventh carried piece can still convert");
    auto retired = ship; retired.id = 30;
    FlightTestAccess::stations(state).emplace(TradeStationDock{outposts[1].node,1}, TradeStation{retired,outposts[1].civilization,1,110,5});
    check(!tradeStationRejection(ship,{outposts[1].node,2},state,topology,full).empty(), "Overstock state rejects founding");
    auto passing = ship; const auto neighbors = rules.nextSteps(center); bool traversed = false;
    for (auto start : neighbors) for (auto end : neighbors) if (start != end)
    {
        passing.position = start;
        if (rules.routeRejection(passing,{center,end},2,state).empty()) traversed = true;
    }
    check(traversed, "Ships may traverse a full outpost without founding");
    auto request = move(1,{center}); request.shipMove->stationDock = TradeStationDock{center,3};
    std::ostringstream packet; writeTurnRequest(packet,request); std::istringstream input(packet.str());
    check(readTurnRequest(input).shipMove->stationDock == request.shipMove->stationDock, "Typed dock choice roundtrips on wire");
    rejects([&] { std::istringstream input(packet.str() + " junk"); readTurnRequest(input); }, "Trailing docking data rejected");
}
void stations(const board::BoardDefinition& board, ResolvedMatchSetup full, int count, int rounds = 1, std::string civilization = {})
{
    for (auto& sector : full.sectors) for (auto& planet : sector.planets) planet.disc.content = IcePlanetDisc{100}; // Suppress production and incidental liberation in station-only fixtures.
    auto settings = config(); settings.startingBoosters = 6; settings.startingFreightPods = 5;
    settings.customStartingPlacementRounds = rounds;
    settings.startingOre = settings.startingFuel = settings.startingGoods = count == 2 ? 2 : 0;
    if (count > 2) settings.startingCarbon = settings.startingFood = 0;
    HostResourceReserve reserve(count, 734); auto state = ready(board, count, reserve, settings);
    const board::BoardTopology topology(board);
    const FlightRules geometry(topology, full);
    DiscoveryState knowledge(board);
    MatchTurnController turn(state, seedFor(false), reserve.supply());
    const auto initial = state; const auto initialTurn = turn;
    std::string error;
    board::VertexCoord target{}; std::vector<board::VertexCoord> shortest;
    for (const auto& sector : full.sectors) if (sector.type == SectorContentType::AlienOutpost)
    {
        auto path = pathTo(geometry, state.boardState().findShip(1)->position, sector.node, 100);
        if (!path.empty() && (shortest.empty() || path.size() < shortest.size())) { target = sector.node; shortest = path; }
    }
    check(!shortest.empty(), "Reachable outpost fixture");
    if(!civilization.empty()) {
        auto chosen=std::find_if(full.sectors.begin(),full.sectors.end(),[&](const auto& s){return s.node==target;});
        auto original=std::find_if(full.sectors.begin(),full.sectors.end(),[&](const auto& s){return s.civilization==civilization;});
        check(original!=full.sectors.end(),"Civilization fixture exists"); std::swap(chosen->civilization,original->civilization);
    }

    const auto snapshot = [&](const StartingColonyDraft& before, const MatchTurnController& oldTurn) {
        std::istringstream ds(wire(state)); auto remote = StartingColonyDraft::read(ds, board, state.plan(), state.order(), settings, true);
        std::istringstream ts(wire(turn)); auto remoteTurn = MatchTurnController::read(ts, remote);
        const auto view = publicMatchSetup(full, knowledge);
        check(remote.boardState() == state.boardState(), "Station/ship/entitlement snapshot equality");
        check(remoteTurn.validFlightSnapshot(remote, topology, view), "Station Flight snapshot valid");
        check(remoteTurn.validDiscoverySnapshot(view, remote, topology), "Station discovery snapshot valid");
        check(remoteTurn.extends(oldTurn, remote, before), "Atomic station progression valid");
        check(remoteTurn.extends(initialTurn, remote, initial), "Skipped whole turns recover permanent station history");
    };
    const auto apply = [&](TurnRequest request, int owner) {
        const auto before = state; const auto oldTurn = turn;
        if (!turn.applyDiscovery(request, owner, state, reserve, topology, full, knowledge, error))
            throw std::runtime_error("Station fixture action " + std::to_string(static_cast<int>(request.action)) + ": " + error);
        snapshot(before, oldTurn);
    };
    const auto reject = [&](TurnRequest request, int owner) {
        const auto before = wire(state), oldTurn = wire(turn); const auto oldKnowledge = knowledge;
        const auto supply = reserve.supply();
        check(!turn.applyDiscovery(request, owner, state, reserve, topology, full, knowledge, error), "Invalid docking rejected");
        check(wire(state) == before && wire(turn) == oldTurn && knowledge == oldKnowledge && supply == reserve.supply(), "Rejected docking changes nothing");
    };
    const int first = state.order()[0], second = state.order()[1];
    const std::vector<int> owners = count == 2 ? std::vector<int>{first, second, second, first, first}
        : std::vector<int>{first, state.order()[3], second, state.order()[2], state.order()[4]};
    int completed = 0, interruptions = 0;
    std::vector<FriendshipCardEntitlement> savedEntitlements;
    MatchStateObserver observer; observer.observe(91, first, state, &turn);
    for (int opportunity = 0; opportunity < 120 && completed < (count == 2 ? 5 : 2); ++opportunity)
    {
        if (turn.phase() == TurnPhase::AwaitingProductionRoll) apply({TurnAction::Roll}, turn.pilot1());
        while (!turn.pendingDiscards().empty())
        {
            const auto [id, n] = *turn.pendingDiscards().begin(); TurnRequest r{TurnAction::Discard}; int left = n;
            for (int i : {2,3,0,1,4}) { r.discard[i] = std::min(left, state.privateHand(id)->at(i)); left -= r.discard[i]; }
            apply(r, id);
        }
        if (turn.step() == ProductionStep::Steal)
            for (int id : state.order()) if (id != turn.pilot1() && state.players().at(id).resourceCount)
            { TurnRequest r{TurnAction::Steal}; r.target = id; apply(r, turn.pilot1()); break; }
        while(turn.step()==ProductionStep::GalacticRelief) {
            const auto pending=std::find_if(turn.report().relief.begin(),turn.report().relief.end(),[](const auto& e){return e.second==0;});
            apply({TurnAction::ChooseRelief},pending->first);
        }
        check(turn.step() == ProductionStep::Complete, "Station fixture Production completes");
        while (turn.phase() == TurnPhase::TradeAndBuild)
        {
            const int owner = turn.decisionPlayer();
            if(turn.fameRejection(state,owner).empty()) {
                const int oldFame=state.players().at(owner).fameMedalPieces;
                apply({TurnAction::BuyFame},owner); reject({TurnAction::BuyFame},owner);
                check(state.players().at(owner).fameMedalPieces==oldFame+1,"Fame purchase recovers in complete snapshots");
            }
            if (owner == owners[completed] && !state.boardState().shipCount(owner, ShipType::Trade))
            {
                const auto cost = shipConstructionCost(ShipType::Trade);
                for (int resource = 0; resource < 5; ++resource)
                    while (state.privateHand(owner)->at(resource) < cost[resource])
                    {
                        bool traded = false;
                        for (int offered = 0; offered < 5; ++offered)
                        {
                            SupplyTrade trade{static_cast<ResourceCard>(offered), static_cast<ResourceCard>(resource)};
                            if (state.privateHand(owner)->at(offered) - cost[offered] < supplyTradeRate(trade.offered)
                                || !supplyTradeRejection(trade, *state.privateHand(owner), reserve.supply()).empty()) continue;
                            TurnRequest request{TurnAction::TradeWithSupply}; request.trade = trade; apply(request, owner); traded = true; break;
                        }
                        if (!traded) break;
                    }
                const auto sites = state.constructionSites(owner);
                if (!sites.empty() && state.constructionRejection(owner, {ShipType::Trade, sites.front()}, *state.privateHand(owner)).empty())
                {
                    const auto id = state.boardState().nextShipId();
                    TurnRequest build{TurnAction::BuildShip}; build.shipBuild = ShipBuildRequest{ShipType::Trade, sites.front()}; apply(build, owner);
                    check(state.boardState().findShip(id) && state.boardState().nextShipId() == id + 1, "Returned transport gets fresh identity");
                }
            }
            apply({TurnAction::FinishTradeAndBuild}, owner);
        }
        if (turn.shakeRequired(state)) apply({TurnAction::ShakeMothership}, turn.pilot1());
        while (turn.encounter().active()) apply(encounterTestRequest(turn,state), turn.decisionPlayer());
        const int owner = turn.decisionPlayer();
        if (owner == owners[completed])
        {
            std::uint32_t id = 0;
            for (const auto& [shipId, ship] : state.boardState().ships()) if (ship.ownerPlayerId == owner && ship.type == ShipType::Trade) { id = shipId; break; }
            for (int segment = 0; id && segment < maximumFlightSpeed && !turn.flight().moved(id); ++segment)
            {
                const auto* ship = state.boardState().findShip(id); if (!ship) break;
                auto route = pathTo(geometry, ship->position, target, 100);
                route.resize(std::min(route.size(), static_cast<std::size_t>(turn.remainingSpeed(id, owner))));
                const auto view = publicMatchSetup(full, knowledge); const FlightRules rules(topology, view);
                TurnRequest request;
                while (!route.empty())
                {
                    request = move(id, route);
                    if (route.back() == target && knowledge.discovered(target)) request.shipMove->stationDock = TradeStationDock{target, completed};
                    if (turn.moveRejection(*request.shipMove, owner, state, topology, view).empty()) break;
                    route.pop_back();
                }
                check(!route.empty(), "Station fixture has a legal route segment");
                const auto before = state; const auto oldTurn = turn;
                const auto hand = *state.privateHand(owner); const auto supply = reserve.supply();
                const int pieces = availableTradeStationPieces(state.boardState(), owner);
                reject(request, owner == first ? second : first);
                if (request.shipMove->stationDock)
                {
                    const int speed = turn.remainingSpeed(id, owner);
                    const auto previews = rules.routes(*ship, speed, state);
                    check(previews.contains(target) && previews.at(target).stationDock == request.shipMove->stationDock,
                        "Preview chooses the lowest free dock after each previous arrival");
                    auto wrong = request;
                    if (completed + 1 < stationDockCount)
                    {
                        wrong.shipMove->stationDock->dockIndex = completed + 1;
                        reject(wrong, owner);
                    }
                    wrong.shipMove->stationDock->dockIndex = 5; reject(wrong, owner);
                    wrong = request; wrong.shipMove->stationDock.reset(); reject(wrong, owner);
                    if (completed) { wrong = request; wrong.shipMove->stationDock->dockIndex = 0; reject(wrong, owner); }
                    for (int pods = 0; pods <= 5; ++pods)
                    {
                        auto capacity = state; FlightTestAccess::players(capacity).at(owner).equipment[1] = pods;
                        check(tradeStationRejection(*capacity.boardState().findShip(id), {target, completed}, capacity, topology, view).empty()
                            == (pods >= completed + 1), "Capacity threshold counts all owners and does not consume pods");
                    }
                    auto lowPods = state; FlightTestAccess::players(lowPods).at(owner).equipment[1] = completed;
                    check(!rules.routes(*ship, speed, lowPods).contains(target), "Preview excludes an unaffordable dock");
                    check(!turn.applyDiscovery(request, owner, lowPods, reserve, topology, full, knowledge, error), "Insufficient Freight Pods reject docking");
                    auto colony = state; FlightTestAccess::ships(colony).at(id).type = ShipType::Colony;
                    check(!rules.routes(*colony.boardState().findShip(id), speed, colony).contains(target), "Colony preview excludes docks");
                    check(!turn.applyDiscovery(request, owner, colony, reserve, topology, full, knowledge, error), "Colony Ship cannot found station");
                }
                apply(request, owner);
                if (turn.flight().moves.back().interrupted)
                {
                    ++interruptions;
                    check(state.boardState().tradeStationCount() == before.boardState().tradeStationCount(), "Discovery interruption never founds");
                    check(turn.remainingSpeed(id, owner) == turn.flightSpeed(owner) - turn.flight().spent(id), "Discovery preserves finite remaining speed");
                }
                if (!state.boardState().findShip(id))
                {
                    ++completed;
                    check(state.revision() == before.revision() + 1 && state.boardState().tradeStationCount() == completed, "Atomic docking creates one station");
                    check(state.players() == before.players() && hand == *state.privateHand(owner) && supply == reserve.supply(), "Founding consumes no pods or cards");
                    check(availableTradeStationPieces(state.boardState(), owner) == pieces && state.boardState().shipCount(owner) == before.boardState().shipCount(owner) - 1, "Station cargo conserved and transport released");
                    check(state.boardState().historicalShip(id)->launchPosition == before.boardState().findShip(id)->launchPosition, "Retired launch provenance preserved");
                    reject(request, owner);
                    const auto cards = state.boardState().friendshipCardEntitlements();
                    check(cards.size() == static_cast<std::size_t>(completed), "Exactly one inactive entitlement per station");
                    for (const auto& card : savedEntitlements) check(std::find(cards.begin(), cards.end(), card) != cards.end(), "Marker transfer never transfers earned cards");

                    const auto* station = state.boardState().tradeStationFounding(id);
                    const auto markers = state.boardState().friendshipMarkers();
                    const int expected = count == 2 && (completed == 3 || completed == 4) ? second : first;
                    check(markers.at(station->civilization) == expected, "First/strict-majority/tie-incumbent marker rule");
                    check(state.boardState().friendshipVictoryPoints(expected) == 2, "One marker contributes exactly two VP");
                    for (int player : state.order())
                    {
                        const auto points = GameRules::breakdown(state,player);
                        check(points.friendship == (player == expected ? 2 : 0)
                            && points.total() == state.setupVictoryPoints(player),
                            "Standings must follow marker transfers without scoring the station or card");
                    }
                    check(state.setupVictoryPoints(expected) == initial.setupVictoryPoints(expected) + 2 + state.players().at(expected).fameVictoryPoints() - initial.players().at(expected).fameVictoryPoints(), "All existing score components preserved");
                    check(requiredFreightPods(state.boardState(), target) == completed + 1, "Freight requirement includes every owner's stations");
                    observer.observe(91, first, state, &turn, &view); const auto events = observer.activity().size();
                    observer.observe(91, first, state, &turn, &view); check(observer.activity().size() == events, "Public notifications deduplicate");
                    // Full recovery must reject forged provenance, dock occupancy and hidden identity.
                    for (int mutation = 0; mutation < 10; ++mutation)
                    {
                        auto bad = state; auto& stations = FlightTestAccess::stations(bad); const auto key = stations.rbegin()->first;
                        if (mutation == 0) stations.begin()->second.ship.type = ShipType::Colony;
                        if (mutation == 1) stations.begin()->second.ship.lastFlight.reset();
                        if (mutation == 2) stations.begin()->second.foundingRevision = before.revision();
                        if (mutation == 3) stations.begin()->second.civilization = "invented";
                        if (mutation == 4) stations.begin()->second.freightPodsAtFounding = 0;
                        if (mutation == 5) stations.begin()->second.friendshipCardClaimed = !stations.begin()->second.friendshipCardClaimed;
                        if (mutation == 6) { auto value = stations.begin()->second; stations.clear(); stations.emplace(TradeStationDock{target,5}, value); }
                        if (mutation == 7) stations.erase(key);
                        if (mutation == 8) stations.begin()->second.ship.ownerPlayerId = 99;
                        if (mutation == 9) stations.begin()->second.foundedTurn = turn.turnNumber() + 1;
                        bool invalid = false;
                        check(!bad.extends(state), "Permanent station record cannot change or disappear");
                        try {
                            std::istringstream ds(wire(bad)); auto decoded = StartingColonyDraft::read(ds, board, state.plan(), state.order(), settings);
                            std::istringstream ts(wire(turn)); auto decodedTurn = MatchTurnController::read(ts, decoded);
                            invalid = !decodedTurn.validFlightSnapshot(decoded, topology, publicMatchSetup(full, knowledge));
                        } catch (const std::exception&) { invalid = true; }
                        check(invalid, "Forged station snapshot rejected");
                    }
                    check(!turn.automaticAction(state,topology,publicMatchSetup(full,knowledge)),"Station decision blocks automatic finish");
                    check(turn.requiresPresence(owner,state,topology,publicMatchSetup(full,knowledge)),"No automatic friendship selection");
                    check(turn.pendingFriendship(state).has_value(), "Station creates a mandatory card choice");
                    reject({TurnAction::FinishFlight},owner);
                    const auto pending=*turn.pendingFriendship(state);
                    const auto available=FriendshipCardRules::available(state.boardState(),pending.civilization);
                    check(available.size()==static_cast<std::size_t>(6-completed),"Physical cards disappear after claiming");
                    TurnRequest claim{TurnAction::ClaimFriendshipCard}; claim.friendshipCard=available.front();
                    reject(claim,owner==first?second:first);
                    auto wrong=claim; wrong.friendshipCard=static_cast<FriendshipCardId>((static_cast<int>(*claim.friendshipCard)+5)%20); reject(wrong,owner);
                    const auto historical=turn.flight().moves;
                    const auto equipment=state.players().at(owner).equipment;
                    apply(claim,owner); reject(claim,owner);
                    check(turn.flight().moves==historical && state.players().at(owner).equipment==equipment,"Claim preserves accepted routes and physical equipment");
                    check(!turn.pendingFriendship(state),"Claim resolves mandatory decision");
                    savedEntitlements=state.boardState().friendshipCardEntitlements();
                    break;
                }
            }
        }
        apply({TurnAction::FinishFlight}, turn.decisionPlayer());
    }
    check(completed == (count == 2 ? 5 : 2) && interruptions > 0, "Docks filled through real exploration and both Flight pilots");
    Ship candidate{114, first, ShipType::Trade, target};
    const auto view = publicMatchSetup(full, knowledge);
    check(!tradeStationRejection(candidate, {target,0}, state, topology, view).empty(), "Occupied/full outpost impossible");
    for (const auto& sector : full.sectors) if (sector.type == SectorContentType::AlienOutpost && sector.node != target)
        check(requiredFreightPods(state.boardState(), sector.node) == 1, "Different outpost has independent count");
    const auto hidden = publicMatchSetup(full, DiscoveryState(board));
    check(!tradeStationRejection(candidate, {target,0}, state, topology, hidden).empty(), "Unrevealed outpost rejects without identity");
    check(initial.boardState().tradeStations().empty() && initial.boardState().friendshipMarkers().empty()
        && initial.boardState().friendshipCardEntitlements().empty(), "New match has no stations, markers or entitlements");
    auto lowerEquipment = state; FlightTestAccess::players(lowerEquipment).at(first).equipment[1] = 0;
    check(lowerEquipment.boardState() == state.boardState(), "Equipment changes never remove established stations");
    check(reserveEntitlement(7 + state.boardState().friendshipVictoryPoints(first)) == 1, "Marker score crosses reserve bracket");
}
}
int main(int argc, char** argv)
{
    try
    {
        check(argc == 3, "Board/catalog arguments");
        const auto board = board::BoardSerializer::load(argv[1]);
        const auto setup = generateMatchSetup(board, SectorCatalogLoader::load(argv[2]), 42);
        capacityAndStock(board, setup);
        for (int count : {2,5,6}) stations(board, setup, count);
        for (const auto* civilization : {"Diplomats","Merchants","Green Folk","Scientists"}) stations(board,setup,2,1,civilization);
        stations(board, setup, 2, 6); // Seven starting VP crosses the reserve brackets on marker award/transfer.
        std::cout << "Trade Stations, pods, stock, markers, entitlements, discovery and snapshot recovery passed\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
