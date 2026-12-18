#include "EncounterTestSupport.hpp"
#include "MatchTurnController.hpp"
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
    for(int id:order) check(state.deployStartingShip(id,ShipType::Colony,state.legalLaunchSites(id).front(),error),error);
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
        const auto shake=shakeMothership(flight);
        if(a+b!=7 && shake.encounter==black && (black || shake.baseSpeed==5)) return seed;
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
void balls()
{
    using B=MovementBall;
    check(interpretMovementBalls(B::Blue,B::Yellow).baseSpeed==3,"Blue + yellow");
    check(interpretMovementBalls(B::Blue,B::Red).baseSpeed==4,"Blue + red");
    check(interpretMovementBalls(B::Yellow,B::Red).baseSpeed==5,"Yellow + red");
    for(auto b:{B::Blue,B::Yellow,B::Red})
    { const auto r=interpretMovementBalls(B::Black,b); check(r.baseSpeed==3&&r.encounter,"Black fixed speed"); }
    rejects([] { interpretMovementBalls(B::Red,B::Red); },"No replacement");
    rejects([] { interpretMovementBalls(static_cast<B>(99),B::Blue); },"Unknown ball");
    std::mt19937 first(432), second(432); std::set<std::pair<int,int>> pairs;
    for(int i=0;i<200;++i)
    {
        const auto r=shakeMothership(first); check(r==shakeMothership(second)&&r.first!=r.second,"Persistent deterministic shakes");
        pairs.insert({static_cast<int>(r.first),static_cast<int>(r.second)});
    }
    check(pairs.size()==20,"All five physical identities occur in deterministic shakes");
    MatchPlayerState p; p.equipment={2,5,6};
    check(effectiveShipSpeed(4,p)==6,"Only Boosters contribute");
}
void geometry(const board::BoardDefinition& board,const ResolvedMatchSetup& setup)
{
    HostResourceReserve reserve(2,734); auto state=ready(board,2,reserve);
    const board::BoardTopology topology(board); const FlightRules rules(topology,setup);
    auto ship=*state.boardState().findShip(1);
    auto next=rules.nextSteps(ship.position).front();
    check(rules.routeRejection(ship,{next,ship.position},2,state).empty(),"Backtracking to own occupancy");
    check(!rules.routeRejection(ship,{next,ship.position},1,state).empty(),"Cost counts every edge");
    check(!rules.routeRejection(ship,{},5,state).empty(),"Empty route");
    check(!rules.routeRejection(ship,{{999999,999999}},5,state).empty(),"Missing coordinate");
    check(!rules.routeRejection(ship,{ship.position},5,state).empty(),"No stationary fake edge");
    std::vector<board::VertexCoord> longPath;
    for(int i=0;i<12;++i) longPath.push_back(i%2?ship.position:next);
    check(!rules.routeRejection(ship,longPath,11,state).empty(),"Hard speed bound");
    FlightTestAccess::add(state,2,ShipType::Trade,next);
    check(rules.routeRejection(ship,{next,ship.position},2,state).empty(),"Pass through occupied ship");
    const auto paths=rules.routes(ship,6,state);
    check(!paths.contains(next) && !paths.empty() && rules.routes(ship,0,state).empty(),"No occupied or over-budget endpoints");
    const auto repeat=rules.routes(ship,6,state);
    for (const auto& [end,move]:paths)
        check(move.path==repeat.at(end).path && move.path.size()==pathTo(rules,ship.position,end,6).size()
            && rules.routeRejection(ship,move.path,6,state,false,move.stationDock).empty(),"Deterministic shortest legal preview");
    check(!rules.routeRejection(ship,{next},2,state).empty(),"Cannot stop at ship");
    FlightTestAccess::ships(state).erase(state.boardState().ships().rbegin()->first);
    for(auto type:{SettlementType::Colony,SettlementType::Spaceport})
    {
        FlightTestAccess::settlements(state)[next]={ship.ownerPlayerId,type};
        check(rules.routeRejection(ship,{next,ship.position},2,state).empty(),"Pass through colony/spaceport");
        check(!rules.routeRejection(ship,{next},2,state).empty(),"Cannot stop at settlement");
        FlightTestAccess::settlements(state).erase(next);
    }
    for(const auto& [port,s]:state.boardState().settlements()) if(s.ownerPlayerId!=ship.ownerPlayerId)
        for(auto site:state.launchGeometry().at(port))
            check(!rules.destinationRejection(ship,site,state).empty(),"Opponent outward site blocked");
    for(auto site:state.plan().sites) if(state.closedStartingSite(site))
        check(!rules.destinationRejection(ship,site,state).empty(),"Unused starting sites stay closed");
    int colonies=0,docks=0,centers=0;
    for(const auto& sector:setup.sectors)
    {
        if(sector.type==SectorContentType::PlanetarySystem||sector.type==SectorContentType::StartingSystem)
        {
            ++centers; check(!rules.traversable(sector.node),"Planetary center excluded");
            for(auto id:topology.findNode(sector.node)->neighbors)
                check(!rules.adjacent(topology.nodes()[id].coord,sector.node),"No center shortcut");
        }
        if(sector.type==SectorContentType::AlienOutpost && topology.findNode(sector.node))
        {
            ++docks; check(rules.traversable(sector.node),"Dock may be traversed");
            for(auto type:{ShipType::Colony,ShipType::Trade})
            { ship.type=type; check(!rules.destinationRejection(ship,sector.node,state).empty(),"No docking until founding"); }
        }
        if(sector.type==SectorContentType::PlanetarySystem)
            for(auto id:topology.findNode(sector.node)->neighbors)
            {
                const auto site=topology.nodes()[id].coord; if(!rules.colonySite(site)) continue;
                ++colonies; ship.type=ShipType::Trade;
                check(!rules.destinationRejection(ship,site,state).empty(),"Trade cannot end at colony site");
                ship.type=ShipType::Colony;
                check(rules.destinationRejection(ship,site,state).empty(),"Colony may await future founding");
            }
    }
    check(colonies&&docks&&centers,"All sector types covered");
    auto altered=board; const auto far=topology.nodes().back().coord;
    altered.connections.push_back({board::ConnectionType::Wormhole,ship.position,far});
    const board::BoardTopology special(altered); const FlightRules specialRules(special,setup);
    check(!specialRules.adjacent(ship.position,far),"Special connections are not flight edges");
}
void sequence(const board::BoardDefinition& board,const ResolvedMatchSetup& setup,int count,bool black)
{
    HostResourceReserve reserve(count,734); auto state=ready(board,count,reserve);
    const board::BoardTopology topology(board); const FlightRules rules(topology,setup);
    MatchTurnController turn(state,seedFor(black),reserve.supply()); std::string error;
    const auto apply=[&](TurnRequest r,int actor) { return turn.apply(r,actor,state,reserve,topology,setup,error); };
    const auto reject=[&](TurnRequest r,int actor) {
        const auto oldState=wire(state),oldTurn=wire(turn); const auto deck=reserve.remaining(); const auto supply=reserve.supply();
        check(!apply(r,actor),"Illegal Flight rejected"); check(wire(state)==oldState&&wire(turn)==oldTurn
            &&reserve.remaining()==deck&&reserve.supply()==supply,"Atomic rejection including RNG");
    };
    check(apply({TurnAction::Roll},turn.pilot1()),error);
    const auto beforeBuild=state; const auto beforeBuildTurn=turn;
    // Newly constructed ship has no waiting period.
    TurnRequest build{TurnAction::BuildShip}; build.shipBuild=ShipBuildRequest{ShipType::Colony,state.constructionSites(turn.pilot1()).front()};
    check(apply(build,turn.pilot1()),error); const auto built=state.boardState().nextShipId()-1;
    while(turn.phase()==TurnPhase::TradeAndBuild)
    {
        const int pilot = turn.decisionPlayer();
        for (int id : state.order())
            check(LocalActionContext::query(state, &turn, id, false, &topology, &setup).tradeAndBuild == (id == pilot),
                "Pilot 1/Pilot 2 receive Trade & Build controls in authoritative order");
        check(apply({TurnAction::FinishTradeAndBuild}, pilot),error);
        check(!LocalActionContext::query(state, &turn, pilot, false, &topology, &setup).tradeAndBuild,
            "Finishing pilot immediately loses Trade & Build controls");
    }
    const auto preFlight=state; const auto preTurn=turn;
    const auto ship=*state.boardState().findShip(1); const auto next=rules.nextSteps(ship.position).front();
    const auto loop=move(ship.id,{next,ship.position});
    reject(loop,turn.pilot1()); reject({TurnAction::FinishFlight},turn.pilot1());
    reject({TurnAction::ShakeMothership},state.order()[1]);
    check(apply({TurnAction::ShakeMothership},turn.pilot1()),error);
    check(turn.flight().result->encounter==black,"Independent fixed seed");
    const auto result=turn.flight().result;
    reject({TurnAction::ShakeMothership},turn.pilot1());
    if(black)
    {
        reject(loop,turn.pilot1()); reject({TurnAction::FinishFlight},turn.pilot1());
        check(!turn.automaticAction(state,topology,setup),"Pending choice blocks automatic finish");
        auto stale=encounterTestRequest(turn,state);
        resolveTestEncounter(turn,state,reserve,topology,setup);
        reject(stale,turn.pilot1());
    }
    const auto players=state.players(); const auto deck=reserve.remaining(); const auto supply=reserve.supply();
    const auto transactions=turn.transactionCount(); const auto revision=state.revision();
    reject(move(999,{next}),turn.pilot1()); reject(move(2,{next}),turn.pilot1());
    check(!turn.automaticAction(state,topology,setup),"Reachable destination keeps Flight open");
    check(apply(loop,turn.pilot1()),error);
    check(state.revision()==revision+1&&turn.transactionCount()==transactions,"Movement one revision, no paid transaction");
    check(turn.flight().moves.back().cost()==2&&turn.flight().moves.back().start==ship.position,"Public ordered history and cost");
    reject(loop,turn.pilot1());
    const auto newShip=*state.boardState().findShip(built);
    check(apply(move(built,{rules.nextSteps(newShip.position).front(),newShip.position}),turn.pilot1()),error);
    check(turn.automaticAction(state,topology,setup).value().action==TurnAction::FinishFlight,"Both moves exhausted");
    check(turn.flight().moves.size()==2,"Each ship gets independent allowance including new ship");
    check(state.players()==players&&reserve.remaining()==deck&&reserve.supply()==supply,"Movement never alters cards/equipment/fame");
    check(turn.validFlightSnapshot(state,topology,setup)&&turn.extends(preTurn,state,preFlight),"Validate skipped moves and original positions");
    check(turn.extends(beforeBuildTurn,state,beforeBuild),"Validate skipped construction plus movement");
    std::istringstream stateWire(wire(state)); auto replica=StartingColonyDraft::read(stateWire,board,state.plan(),state.order(),config());
    std::istringstream turnWire(wire(turn)); auto remote=MatchTurnController::read(turnWire,replica);
    check(remote.validFlightSnapshot(replica,topology,setup)&&remote.extends(preTurn,replica,preFlight),"Full snapshot round trip");
    for(auto forged:{0,1,2,3,4})
    {
        auto bad=turn; auto& f=FlightTestAccess::flight(bad);
        if(forged==0) f.moves[0].path[0]={99999,99999};
        if(forged==1) f.moves.push_back(f.moves.front());
        if(forged==2) f.moves[0].pilot=state.order()[1];
        if(forged==3) f.encounter=EncounterState::EncounterPending;
        if(forged==4) f.moves[0].path.resize(maximumFlightSpeed+1,ship.position);
        bool rejected=false;
        try { std::istringstream input(wire(bad)); const auto decoded=MatchTurnController::read(input,state);
            rejected=!decoded.validFlightSnapshot(state,topology,setup); }
        catch(const std::exception&) { rejected=true; }
        check(rejected,"Forged Flight snapshot rejected");
    }
    auto teleport=state; FlightTestAccess::ships(teleport).at(2).position=topology.nodes().back().coord;
    check(!turn.extends(preTurn,teleport,preFlight),"Unrecorded teleport rejected");
    check(apply({TurnAction::FinishFlight},turn.pilot1()),error);
    if(turn.pilot2())
    {
        check(turn.decisionPlayer()==turn.pilot2()&&turn.flight().result==result,"Pilot 2 shares shake");
        check(turn.flightSpeed(turn.pilot2())==result->baseSpeed+state.players().at(turn.pilot2()).equipment[0],"Pilot 2 own boosters");
        reject({TurnAction::ShakeMothership},turn.pilot2());
        const auto found=std::find_if(state.boardState().ships().begin(),state.boardState().ships().end(),
            [&](const auto& pair) { return pair.second.ownerPlayerId==turn.pilot2(); });
        const auto second=found->second;
        check(apply(move(second.id,{rules.nextSteps(second.position).front(),second.position}),turn.pilot2()),error);
        check(apply({TurnAction::FinishFlight},turn.pilot2()),error);
    }
    check(turn.turnNumber()==2&&turn.phase()==TurnPhase::AwaitingProductionRoll,"Normal next turn");
    check(turn.extends(preTurn,state,preFlight)&&turn.validFlightSnapshot(state,topology,setup),"Completed Flight history survives finish snapshot");
    for (const auto& [id, current] : state.boardState().ships())
    {
        auto identity = current; identity.lastFlight = preFlight.boardState().findShip(id)->lastFlight;
        check(identity == *preFlight.boardState().findShip(id), "Looping movement preserves immutable identity");
    }
}
void obligations(const board::BoardDefinition& board,const ResolvedMatchSetup& setup)
{
    HostResourceReserve reserve(2,734); auto state=ready(board,2,reserve);
    const board::BoardTopology topology(board); const FlightRules rules(topology,setup);
    MatchTurnController turn(state,seedFor(false),reserve.supply()); std::string error;
    const auto act=[&](TurnAction action) { check(turn.apply({action},turn.decisionPlayer(),state,reserve,topology,setup,error),error); };
    act(TurnAction::Roll); act(TurnAction::FinishTradeAndBuild); act(TurnAction::ShakeMothership);
    // Position the fixture beside an ordinary unoccupied planetary colony site.
    auto& ship=FlightTestAccess::ships(state).at(1);
    board::VertexCoord site{}; bool found=false;
    for(const auto& node:topology.nodes()) if(rules.colonySite(node.coord)&&!state.isSite(node.coord))
        for(auto adjacent:rules.nextSteps(node.coord))
            if(rules.destinationRejection(ship,adjacent,state).empty()&&!rules.colonySite(adjacent))
            { site=node.coord; ship.position=adjacent; found=true; break; }
    check(found,"Find colony-site fixture");
    check(turn.apply(move(ship.id,{site}),turn.pilot1(),state,reserve,topology,setup,error),error);
    check(turn.pendingFounding().contains(1)&&!turn.mustVacate(1),"Arrival records pending founding");
    check(state.boardState().settlements().size()==2,"Movement creates no colony");
    // Skip ahead to this owner's next opportunity using normal production decisions.
    act(TurnAction::FinishFlight);
    while(turn.turnNumber()<3 || turn.phase()!=TurnPhase::Flight)
    {
        if(turn.phase()==TurnPhase::AwaitingProductionRoll) act(TurnAction::Roll);
        while(!turn.pendingDiscards().empty())
        {
            const auto [id,n]=*turn.pendingDiscards().begin(); ResourceHand discard{}; int remaining=n;
            for(int i=0;i<5;++i) { discard[i]=std::min(remaining,state.privateHand(id)->at(i)); remaining-=discard[i]; }
            check(turn.apply(TurnAction::Discard,id,0,discard,state,reserve,topology,setup,error),error);
        }
        if(turn.step()==ProductionStep::Steal)
            for(int id:state.order()) if(id!=turn.pilot1()&&state.players().at(id).resourceCount)
            { check(turn.apply(TurnAction::Steal,turn.pilot1(),id,{},state,reserve,topology,setup,error),error); break; }
        check(turn.step() == ProductionStep::Complete,"Fixture Production complete");
        if(turn.phase()==TurnPhase::TradeAndBuild) act(TurnAction::FinishTradeAndBuild);
        if(turn.phase()==TurnPhase::Flight&&turn.turnNumber()<3)
        {
            act(TurnAction::ShakeMothership);
            resolveTestEncounter(turn,state,reserve,topology,setup);
            act(TurnAction::FinishFlight);
        }
    }
    act(TurnAction::ShakeMothership);
    resolveTestEncounter(turn,state,reserve,topology,setup);
    check(turn.requiresPresence(turn.pilot1(),state,topology,setup),"Cannot skip a required departure");
    check(turn.mustVacate(1)&&!turn.finishFlightRejection(state,topology,setup).empty(),"Next own opportunity requires vacating");
    const auto position=state.boardState().findShip(1)->position;
    const auto adjacent=rules.nextSteps(position).front();
    check(!turn.apply(move(1,{adjacent,position}),turn.pilot1(),state,reserve,topology,setup,error),"Cannot loop to evade obligation");
    // Safe blocked fallback: test-only occupancy everywhere else.
    auto blocked=state;
    for(const auto& node:topology.nodes()) if(node.coord!=position)
        FlightTestAccess::settlements(blocked)[node.coord]={2,SettlementType::Colony};
    check(!rules.canVacate(*blocked.boardState().findShip(1),turn.flightSpeed(turn.pilot1()),blocked),"No legal endpoint");
    auto stranded=blocked;
    FlightTestAccess::ships(stranded).at(1).type=ShipType::Trade;
    check(turn.automaticAction(stranded,topology,setup).value().action==TurnAction::FinishFlight,"Blocked and no founding");
    check(!turn.automaticAction(state,topology,setup),"Required departure prevents automatic finish");
    check(turn.finishFlightRejection(blocked,topology,setup).empty(),"Blocked ship may defer obligation");
    bool vacated=false;
    for(const auto& node:topology.nodes())
    {
        if(rules.colonySite(node.coord)||!rules.destinationRejection(*state.boardState().findShip(1),node.coord,state).empty()) continue;
        const auto path=pathTo(rules,position,node.coord,turn.flightSpeed(turn.pilot1()));
        if(!path.empty()&&turn.apply(move(1,path),turn.pilot1(),state,reserve,topology,setup,error)) { vacated=true; break; }
    }
    check(vacated&&!turn.pendingFounding().contains(1),"Accepted departure clears obligation");
}
void noShips(const board::BoardDefinition& board,const ResolvedMatchSetup& setup)
{
    for(int count:{2,6})
    {
        HostResourceReserve reserve(count,734); auto state=ready(board,count,reserve);
        const board::BoardTopology topology(board); MatchTurnController turn(state,seedFor(false),reserve.supply()); std::string error;
        check(turn.apply({TurnAction::Roll},turn.pilot1(),state,reserve,topology,setup,error),error);
        while(turn.phase()==TurnPhase::TradeAndBuild)
            check(turn.apply({TurnAction::FinishTradeAndBuild},turn.decisionPlayer(),state,reserve,topology,setup,error),error);
        std::erase_if(FlightTestAccess::ships(state),[&](const auto& p) { return p.second.ownerPlayerId==turn.pilot1(); });
        if(count==6)
        {
            check(turn.shakeRequired(state),"Pilot 1 without ships still shakes for Pilot 2");
            check(!turn.apply({TurnAction::FinishFlight},turn.pilot1(),state,reserve,topology,setup,error),"No premature Pilot 2");
        }
        FlightTestAccess::ships(state).clear();
        int completed=0;
        while(turn.phase()==TurnPhase::Flight)
        {
            const auto request=turn.automaticAction(state,topology,setup);
            check(request && request->action==TurnAction::FinishFlight,"Empty pilot finishes automatically");
            check(turn.apply(*request,turn.decisionPlayer(),state,reserve,topology,setup,error),error);
            ++completed;
        }
        check(completed==(count==6?2:1) && turn.automaticAction(state,topology,setup)->action==TurnAction::Roll,"Separate pilot transitions before roll");
        check(turn.turnNumber()==2&&!turn.flight().result,"No ships cannot stall");
    }
}
void shape()
{
    auto r=move(5,{{1,2},{2,3},{1,2}}); std::ostringstream out; writeTurnRequest(out,r); std::istringstream in(out.str());
    const auto decoded=readTurnRequest(in); check(decoded.shipMove->shipId==5&&decoded.shipMove->path==r.shipMove->path,"Ordered wire route");
    for(auto suffix:{"-1 1 0 0","1 12","1 -1","0 1 0 0","1 1 2147483648 0","1 1 0 0 junk","1 1 0"})
        rejects([&] { std::istringstream packet(std::string("10 0 0 0 0 0 0 -1 -1 -1 -1 0 0 ")+suffix); readTurnRequest(packet); },"Malformed movement bounded");
}
void rngIsolation(const board::BoardDefinition& board,const ResolvedMatchSetup& setup)
{
    HostResourceReserve reserve(2,734); const auto initial=ready(board,2,reserve);
    auto a=initial,b=initial; auto ra=reserve,rb=reserve;
    FlightTestAccess::ships(a).clear(); // Only B has ships and consumes real Flight/encounter randomness.
    const auto seed=seedFor(false); MatchTurnController ta(a,seed,ra.supply()),tb(b,seed,rb.supply());
    const board::BoardTopology topology(board); std::string error;
    std::mt19937 expected(seed^0x464c5954u);
    const auto produce=[&](MatchTurnController& t,StartingColonyDraft& s,HostResourceReserve& r) {
        check(t.apply({TurnAction::Roll},t.pilot1(),s,r,topology,setup,error),error);
        while(!t.pendingDiscards().empty())
        {
            const auto [id,n]=*t.pendingDiscards().begin(); ResourceHand discard{}; int left=n;
            for(int i=0;i<5;++i) { discard[i]=std::min(left,s.privateHand(id)->at(i)); left-=discard[i]; }
            check(t.apply(TurnAction::Discard,id,0,discard,s,r,topology,setup,error),error);
        }
        if(t.step()==ProductionStep::Steal)
            for(int id:s.order()) if(id!=t.pilot1()&&s.players().at(id).resourceCount)
            { check(t.apply(TurnAction::Steal,t.pilot1(),id,{},s,r,topology,setup,error),error); break; }
        check(t.apply({TurnAction::FinishTradeAndBuild},t.pilot1(),s,r,topology,setup,error),error);
    };
    for(int n=0;n<4;++n)
    {
        produce(ta,a,ra); produce(tb,b,rb);
        auto report = ta.report();
        report.completedRevision = tb.report().completedRevision; // Flight actions change the revision, not the awards.
        check(ta.die1()==tb.die1()&&ta.die2()==tb.die2()&&report==tb.report(),"Flight RNG leaves production sequence unchanged");
        check(tb.apply({TurnAction::ShakeMothership},tb.pilot1(),b,rb,topology,setup,error),error);
        check(*tb.flight().result==shakeMothership(expected),"Controller uses persistent independent Flight stream");
        resolveTestEncounter(tb,b,rb,topology,setup);
        check(ta.apply({TurnAction::FinishFlight},ta.pilot1(),a,ra,topology,setup,error),error);
        check(tb.apply({TurnAction::FinishFlight},tb.pilot1(),b,rb,topology,setup,error),error);
        check(ra.remaining()==rb.remaining()&&ra.supply()==rb.supply()&&a.order()==b.order(),"Flight RNG leaves reserve and player order unchanged");
        for(int id:a.order()) check(*a.privateHand(id)==*b.privateHand(id),"Flight RNG leaves private draws and theft unchanged");
    }
    auto restarted=initial; auto inventory=reserve;
    MatchTurnController restart(restarted,seed,inventory.supply()); produce(restart,restarted,inventory);
    check(restart.apply({TurnAction::ShakeMothership},restart.pilot1(),restarted,inventory,topology,setup,error),error);
    std::mt19937 fresh(seed^0x464c5954u);
    check(*restart.flight().result==shakeMothership(fresh)&&restart.flight().moves.empty()&&restart.pendingFounding().empty(),"Restart resets Flight RNG and progress");
}
void founding(const board::BoardDefinition& board, ResolvedMatchSetup setup, int count)
{
    // Real topology and real host actions, including travel over multiple turns.
    for (auto& sector : setup.sectors) for (auto& planet : sector.planets) planet.disc.content = ProductionDisc{{2}};
    auto settings = config(); settings.startingBoosters = 6;
    if (count == 2) settings.startingCarbon = settings.startingFood = settings.startingOre = settings.startingFuel = 6;
    HostResourceReserve reserve(count, 734); auto state = ready(board, count, reserve, settings);
    const board::BoardTopology topology(board); const FlightRules rules(topology, setup);
    MatchTurnController turn(state, seedFor(false), reserve.supply());
    const auto initial = state; const auto initialTurn = turn;
    std::string error;
    const auto apply = [&](TurnRequest r, int id) { check(turn.apply(r, id, state, reserve, topology, setup, error), error); };
    const auto advance = [&](bool stopAtTrade = false) {
        if (turn.phase() == TurnPhase::AwaitingProductionRoll) apply({TurnAction::Roll}, turn.pilot1());
        while (!turn.pendingDiscards().empty())
        {
            const auto [id, n] = *turn.pendingDiscards().begin();
            TurnRequest r{TurnAction::Discard}; int left = n;
            for (int i = 0; i < 5; ++i) { r.discard[i] = std::min(left, state.privateHand(id)->at(i)); left -= r.discard[i]; }
            apply(r, id);
        }
        if (turn.step() == ProductionStep::Steal)
            for (int id : state.order()) if (id != turn.pilot1() && state.players().at(id).resourceCount)
            { TurnRequest r{TurnAction::Steal}; r.target = id; apply(r, turn.pilot1()); break; }
        check(turn.step() == ProductionStep::Complete, "Founding fixture Production completes");
        if (stopAtTrade && turn.phase() == TurnPhase::TradeAndBuild) return;
        while (turn.phase() == TurnPhase::TradeAndBuild) apply({TurnAction::FinishTradeAndBuild}, turn.decisionPlayer());
        if (turn.phase() == TurnPhase::Flight && !turn.flight().result) apply({TurnAction::ShakeMothership}, turn.pilot1());
        while (turn.encounter().active()) apply(encounterTestRequest(turn,state), turn.decisionPlayer());
    };
    const auto snapshot = [&] {
        std::istringstream ds(wire(state)); auto remote = StartingColonyDraft::read(ds, board, state.plan(), state.order(), settings);
        std::istringstream ts(wire(turn)); auto remoteTurn = MatchTurnController::read(ts, remote);
        check(remote.boardState() == state.boardState() && remoteTurn.validFlightSnapshot(remote, topology, setup),
            "Founding full snapshot preserves board and valid Flight");
        check(remoteTurn.extends(initialTurn, remote, initial), "Recover across skipped Flights and founding");
    };
    advance();
    const int owner = state.boardState().findShip(1)->ownerPlayerId;
    board::VertexCoord target{}; std::vector<board::VertexCoord> route;
    for (const auto& node : topology.nodes())
    {
        auto ship = *state.boardState().findShip(1); ship.position = node.coord;
        if (!rules.foundingRejection(ship, state).empty()) continue;
        auto candidate = pathTo(rules, state.boardState().findShip(1)->position, node.coord, 100);
        if (!candidate.empty() && (route.empty() || candidate.size() < route.size())) { target = node.coord; route = candidate; }
    }
    check(!route.empty(), "Reachable ordinary colony site");
    while (state.boardState().findShip(1)->position != target)
    {
        advance();
        if (turn.decisionPlayer() == owner)
        {
            auto path = pathTo(rules, state.boardState().findShip(1)->position, target, 100);
            path.resize(std::min(path.size(), static_cast<std::size_t>(turn.flightSpeed(owner))));
            while (!path.empty() && !rules.routeRejection(*state.boardState().findShip(1), path, turn.flightSpeed(owner), state).empty()) path.pop_back();
            check(!path.empty(), "Legal incremental travel");
            apply(move(1, path), owner); snapshot();
            if (path.back() == target) break;
        }
        apply({TurnAction::FinishFlight}, turn.decisionPlayer());
        check(turn.turnNumber() < 30, "Bounded founding fixture travel");
    }
    const auto before = state; const auto beforeTurn = turn;
    TurnRequest found{TurnAction::FoundColony}; found.foundingShip = 1;
    const auto reject = [&](TurnRequest request, int actor) {
        const auto old = wire(state), oldTurn = wire(turn); const auto hand = *state.privateHand(owner);
        check(!turn.apply(request, actor, state, reserve, topology, setup, error)
            && wire(state) == old && wire(turn) == oldTurn && *state.privateHand(owner) == hand, "Invalid founding is atomic");
    };
    reject(found, state.order()[1]); auto invalid = found; invalid.foundingShip = 999; reject(invalid, owner);
    const auto pieces = availableColonyPieces(state.boardState(), owner);
    check(!turn.automaticAction(state,topology,setup),"Completed movement still permits optional founding");
    apply(found, owner);
    check(state.revision() == before.revision() + 1 && !state.boardState().findShip(1)
        && state.boardState().settlements().at(target).ownerPlayerId == owner, "Founding consumes ship once at the same owned node");
    check(state.completedPlacements() == initial.completedPlacements() && state.complete()
        && state.phase() == MatchSetupPhase::ReadyForFirstTurn, "Setup completion stays frozen");
    check(state.setupVictoryPoints(owner) == before.setupVictoryPoints(owner) + 1
        && state.boardState().shipCount(owner) == before.boardState().shipCount(owner) - 1
        && availableColonyPieces(state.boardState(), owner) == pieces, "Founding preserves colony stock and releases transport");
    check(*state.privateHand(owner) == *before.privateHand(owner) && !turn.pendingFounding().contains(1)
        && turn.transactionCount() == beforeTurn.transactionCount(), "Founding is free and clears the obligation");
    check(turn.extends(beforeTurn, state, before), "Same-flight removal is a legitimate monotonic transition");
    snapshot(); reject(found, owner);
    const auto now = calculateProduction(topology, setup, state.boardState(), 2, turn.turnNumber());
    const auto next = calculateProduction(topology, setup, state.boardState(), 2, turn.turnNumber() + 1);
    const auto cards = [&](const ProductionReport& report) { auto it = report.claims.find(owner); return it == report.claims.end() ? 0 : handSize(it->second); };
    check(cards(next) == cards(now) + 2, "New colony produces from both adjacent planets on the next roll only");
    for (int mutation = 0; mutation < 5; ++mutation)
    {
        auto bad = state; auto& settlement = FlightTestAccess::settlements(bad).at(target);
        if (mutation == 0) settlement.founding->ship.type = ShipType::Trade;
        if (mutation == 1) settlement.founding->ship.ownerPlayerId = state.order()[1];
        if (mutation == 2) settlement.founding->revision = before.revision();
        if (mutation == 3) settlement.founding->ship.lastFlight.reset();
        if (mutation == 4) settlement.founding->ship.lastFlight->path[0] = topology.nodes().back().coord;
        bool rejected = !bad.extends(before);
        try {
            std::istringstream ds(wire(bad)); auto decoded = StartingColonyDraft::read(ds, board, state.plan(), state.order(), settings);
            std::istringstream ts(wire(turn)); auto decodedTurn = MatchTurnController::read(ts, decoded);
            rejected = rejected || !decodedTurn.validFlightSnapshot(decoded, topology, setup) || !decodedTurn.extends(beforeTurn, decoded, before);
        } catch (const std::exception&) { rejected = true; }
        check(rejected, "Forged founding provenance rejected");
    }
    apply({TurnAction::FinishFlight}, turn.decisionPlayer()); snapshot();
    if (count == 2)
    {
        for (int tries = 0; tries < 8; ++tries)
        {
            advance(true);
            if (turn.phase() == TurnPhase::TradeAndBuild && turn.decisionPlayer() == owner) break;
            advance();
            apply({TurnAction::FinishFlight}, turn.decisionPlayer());
        }
        check(turn.phase() == TurnPhase::TradeAndBuild && turn.decisionPlayer() == owner, "Future owning Trade & Build");
        const auto original = state.boardState().settlements().at(target);
        const auto production = calculateProduction(topology, setup, state.boardState(), 2);
        TurnRequest upgrade{TurnAction::BuildSpaceport}; upgrade.spaceportBuild = SpaceportBuildRequest{target};
        apply(upgrade,owner);
        check(state.boardState().settlements().at(target).founding == original.founding
            && state.boardState().settlements().at(target).upgrade->turn > original.founding->turn
            && calculateProduction(topology,setup,state.boardState(),2)==production, "Distant upgrade preserves founding and production");
        snapshot();
        const auto cost = shipConstructionCost(ShipType::Colony);
        for (int resource = 0; resource < 5; ++resource)
            while (state.privateHand(owner)->at(resource) < cost[resource])
            {
                bool traded = false;
                for (int offered = 0; offered < 5; ++offered)
                {
                    if (offered == resource || state.privateHand(owner)->at(offered) - cost[offered]
                        < supplyTradeRate(static_cast<ResourceCard>(offered))) continue;
                    TurnRequest trade{TurnAction::TradeWithSupply};
                    trade.trade = SupplyTrade{static_cast<ResourceCard>(offered), static_cast<ResourceCard>(resource)};
                    apply(trade, owner); traded = true; break;
                }
                check(traded, "Fixture can fund the replacement purchase");
            }
        const auto nextId = state.boardState().nextShipId();
        TurnRequest build{TurnAction::BuildShip}; build.shipBuild = ShipBuildRequest{ShipType::Colony, state.launchGeometry().at(target).front()};
        apply(build, owner);
        check(state.boardState().findShip(nextId) && !state.boardState().findShip(1)
            && state.boardState().nextShipId() == nextId + 1, "Released transport can be purchased again without reusing the retired ID");
        snapshot();
    }
}

void paidPortBlockade(const board::BoardDefinition& board, const ResolvedMatchSetup& setup)
{
    auto settings = config();
    settings.customStartingPlacementRounds=3;
    settings.startingCarbon=3; settings.startingFood=2; settings.startingBoosters=6;
    HostResourceReserve reserve(2,734);
    auto state=ready(board,2,reserve,settings);
    const board::BoardTopology topology(board);
    const FlightRules rules(topology,setup);
    // The third Flight draws Tethered Cargo. Use actual dice and encounter choices.
    std::uint32_t seed=0;
    for (;;++seed)
    {
        std::mt19937 dice(seed^0x44494345u), flight(seed^0x464c5954u);
        std::uniform_int_distribution<int> die(1,6);
        bool seven=false;
        for (int n=0;n<3;++n) { const int a=die(dice), b=die(dice); seven |= a+b==7; }
        if (!seven && !shakeMothership(flight).encounter && !shakeMothership(flight).encounter
            && shakeMothership(flight).encounter) break;
    }
    std::uint32_t encounterSeed=0;
    while (EncounterDeck(encounterSeed).draw()!=7) ++encounterSeed;
    MatchTurnController turn(state,seed,reserve.supply(),encounterSeed);
    std::string error;
    const auto act=[&](TurnRequest request) {
        if(!turn.apply(request,turn.decisionPlayer(),state,reserve,topology,setup,error)) throw std::runtime_error(error);
    };
    const auto snapshot=[&] {
        std::istringstream in(wire(state)), progress(wire(turn));
        const auto replica=StartingColonyDraft::read(in,board,state.plan(),state.order(),settings);
        const auto remote=MatchTurnController::read(progress,replica);
        check(remote.validFlightSnapshot(replica,topology,setup),"Grandfathered arrival and forced departure replay");
    };
    act({TurnAction::Roll}); act({TurnAction::FinishTradeAndBuild}); act({TurnAction::ShakeMothership});
    const auto ship=*state.boardState().findShip(1);
    const int builder=state.order()[1];
    board::VertexCoord colony{};
    std::vector<board::VertexCoord> route;
    for(const auto& [node,s]:state.boardState().settlements())
        if(s.ownerPlayerId==builder && s.type==SettlementType::Colony)
            for(auto site:state.launchGeometry().at(node))
            {
                const auto path=pathTo(rules,ship.position,site,turn.flightSpeed(ship.ownerPlayerId));
                if (!path.empty() && turn.moveRejection({1,path},ship.ownerPlayerId,state,topology,setup).empty())
                { route=path; colony=node; }
            }
    check(!route.empty(),"Reach an opponent's future Spaceport site");
    act(move(1,route)); act({TurnAction::FinishFlight}); act({TurnAction::Roll});
    const auto old=state; const auto previous=turn;
    TurnRequest upgrade{TurnAction::BuildSpaceport}; upgrade.spaceportBuild=SpaceportBuildRequest{colony};
    act(upgrade);
    const auto blocked=*state.boardState().findShip(1);
    const auto open=state.constructionSites(builder);
    check(FlightRules::blockingSpaceport(state,blocked) && std::find(open.begin(),open.end(),blocked.position)==open.end()
        && turn.extends(previous,state,old), "Occupied site permits upgrade but prevents overlapping launch");
    snapshot();
    MatchStateObserver observer;
    observer.observe(1,4,old,&previous); observer.observe(1,4,state,&turn);
    const auto events=observer.activity().size(); observer.observe(1,4,state,&turn);
    check(observer.activity().size()==events && std::any_of(observer.activity().begin(),observer.activity().end(),
        [](const auto& e){return e.description.find("vacate")!=std::string::npos;}),"Single public blockade warning");
    act({TurnAction::FinishTradeAndBuild}); act({TurnAction::ShakeMothership}); act({TurnAction::FinishFlight});
    act({TurnAction::Roll}); act({TurnAction::FinishTradeAndBuild}); act({TurnAction::ShakeMothership});
    while(turn.encounter().active()) act(encounterTestRequest(turn,state,1));
    check(turn.encounterRestricted(1) && !turn.apply({TurnAction::FinishFlight},ship.ownerPlayerId,state,reserve,topology,setup,error),
        "Encounter restriction does not excuse departure");
    check(!rules.destinationRejection(blocked,blocked.position,state).empty(),"Returning to opposing launch site remains illegal");
    for(auto node:rules.nextSteps(blocked.position))
        if(rules.destinationRejection(blocked,node,state).empty())
        {
            act(move(1,{node})); snapshot();
            check(!FlightRules::blockingSpaceport(state,*state.boardState().findShip(1)), "Departure clears obligation");
            act({TurnAction::FinishFlight}); snapshot();
            return;
        }
    throw std::runtime_error("Expected a legal departure");
}

void presentation(const board::BoardDefinition& board, ResolvedMatchSetup setup)
{
    auto settings = config(); settings.startingGoods = 4; settings.startingFuel = 4;
    HostResourceReserve reserve(2, 734); auto state = ready(board, 2, reserve, settings);
    const board::BoardTopology topology(board);
    MatchTurnController turn(state, seedFor(false), reserve.supply());
    const int active = turn.pilot1(), waiting = state.order()[1];
    StartingColonyDraft setupState(board, state.plan(), state.order(), settings);
    check(LocalActionContext::query(setupState, nullptr, active, false).setupPlacement
        && !LocalActionContext::query(setupState, nullptr, waiting, false).setupPlacement,
        "Only the setup decision player receives placement controls");
    check(LocalActionContext::query(setupState, nullptr, waiting, false).message("Alex", waiting)
        == "Waiting for Alex to select a starting colony...", "Specific synchronized setup waiting message");
    auto query = [&](int id, bool pending = false) { return LocalActionContext::query(state, &turn, id, pending, &topology, &setup); };
    check(!query(active).roll && !query(waiting).roll && !query(active, true).roll, "Neither player can trigger production");
    check(query(waiting).message("Morgan", waiting) == "Morgan is rolling production dice.", "Synchronized name in waiting message");
    check(query(active, true).message("Morgan", active) == "Waiting for host confirmation...", "Pending status");
    std::mt19937 dice(seedFor(false) ^ 0x44494345u);
    const int total = std::uniform_int_distribution<int>(1, 6)(dice) + std::uniform_int_distribution<int>(1, 6)(dice);
    for (auto& sector : setup.sectors) for (auto& planet : sector.planets) planet.disc.content = ProductionDisc{{total}};
    MatchStateObserver observer, client, activeObserver;
    const auto replica = [&] {
        std::istringstream ds(wire(state)); auto copy = StartingColonyDraft::read(ds, board, state.plan(), state.order(), settings);
        check(copy.applyPrivateHand(waiting, *state.privateHand(waiting)), "Commit owner-only private hand");
        check(!copy.privateHand(active), "Replica keeps opponent hand private"); return copy;
    };
    observer.observe(1, waiting, state, &turn); activeObserver.observe(1, active, state, &turn);
    client.observe(1, waiting, replica(), &turn);
    check(observer.resources().empty(), "Initial hand is a baseline");
    std::string error;
    check(turn.apply({TurnAction::Roll}, active, state, reserve, topology, setup, error), error);
    observer.observe(1, waiting, state, &turn); client.observe(1, waiting, replica(), &turn);
    check(!observer.resources().empty() && observer.resources().front().delta == client.resources().front().delta,
        "Off-turn production notifies both host and private client");
    check(observer.resources().front().after - observer.resources().front().before == handSize(observer.resources().front().delta),
        "Exact signed per-resource delta");
    observer.observe(1, waiting, state, &turn);
    check(observer.resources().size() == 1, "Identical snapshot deduplicated");
    check(query(active).tradeAndBuild && !query(waiting).tradeAndBuild && !query(active).roll, "Phase transition removes old actions");
    activeObserver.observe(1, active, state, &turn);
    MatchStateObserver skipped; skipped.observe(1, active, state, &turn);
    const auto beforePurchases = *state.privateHand(active);
    TurnRequest buy{TurnAction::BuyMothershipUpgrade}; buy.upgrade = ShipUpgrade::Booster;
    if (upgradePurchaseRejection(*buy.upgrade, *state.privateHand(active), state.players().at(active)).empty())
    {
        check(turn.apply(buy, active, state, reserve, topology, setup, error), error);
        activeObserver.observe(1, active, state, &turn);
        check(activeObserver.resources().front().delta[1] == -2, "Purchase notification shows spent Fuel");
    }
    TurnRequest trade{TurnAction::TradeWithSupply}; trade.trade = SupplyTrade{ResourceCard::Goods, ResourceCard::Food};
    check(turn.apply(trade, active, state, reserve, topology, setup, error), error);
    activeObserver.observe(1, active, state, &turn);
    check(activeObserver.resources().front().delta[4] == -2 && activeObserver.resources().front().delta[3] == 1,
        "Supply trade notification has positive and negative components");
    skipped.observe(1, active, state, &turn);
    for (int i = 0; i < 5; ++i)
        check(skipped.resources().front().delta[i] == (*state.privateHand(active))[i] - beforePurchases[i],
            "Skipped snapshots report observed net changes");
    check(skipped.resources().front().cause == "Combined observed hand changes.", "No fabricated causes across omitted snapshots");
    TurnRequest build{TurnAction::BuildShip}; build.shipBuild = ShipBuildRequest{ShipType::Colony, state.constructionSites(active).front()};
    check(turn.apply(build, active, state, reserve, topology, setup, error), error);
    activeObserver.observe(1, active, state, &turn);
    for (int i = 0; i < 4; ++i) check(activeObserver.resources().front().delta[i] == -1, "Ship purchase shows actual spent cards");
    check(turn.apply({TurnAction::FinishTradeAndBuild}, active, state, reserve, topology, setup, error), error);
    check(!query(active).tradeAndBuild && !query(active).shake && !query(waiting).shake, "Shake is automatic for both pilots");
    observer.observe(2, waiting, state, &turn);
    check(observer.resources().empty() && observer.activity().empty(), "Restart clears history and baseline");
    // Off-turn mandatory response uses the same query on host and client.
    HostResourceReserve sevenReserve(2, 734); auto sevenState = ready(board, 2, sevenReserve);
    std::uint32_t seed = 0;
    for (;; ++seed) { std::mt19937 rng(seed ^ 0x44494345u); if (std::uniform_int_distribution<int>(1,6)(rng) + std::uniform_int_distribution<int>(1,6)(rng) == 7) break; }
    MatchTurnController seven(sevenState, seed, sevenReserve.supply());
    check(seven.apply({TurnAction::Roll}, active, sevenState, sevenReserve, topology, setup, error), error);
    check(LocalActionContext::query(sevenState, &seven, waiting, false).discard
        && !LocalActionContext::query(sevenState, &seven, active, false).steal, "Off-turn discard appears before theft is allowed");
    MatchStateObserver discarded; discarded.observe(7, waiting, sevenState, &seven);
    TurnRequest discard{TurnAction::Discard}; int left = seven.pendingDiscards().at(waiting);
    for (int i = 0; i < 5; ++i) { discard.discard[i] = std::min(left, sevenState.privateHand(waiting)->at(i)); left -= discard.discard[i]; }
    check(seven.apply(discard, waiting, sevenState, sevenReserve, topology, setup, error), error);
    discarded.observe(7, waiting, sevenState, &seven);
    check(handSize(discarded.resources().front().delta) == -handSize(discard.discard), "Discard notification is negative and private");
    const auto completed = LocalActionContext::query(sevenState, &seven, waiting, false);
    check(!completed.discard && completed.message("Morgan", waiting).starts_with("Discard complete."),
        "Completed off-turn response becomes a specific waiting message");
}
void foundingGeometry(const board::BoardDefinition& board, ResolvedMatchSetup setup)
{
    for (auto& sector : setup.sectors) for (auto& planet : sector.planets) planet.disc.content = ProductionDisc{{6}};
    const board::BoardTopology topology(board);
    for (int count : {2, 3, 4, 5, 6})
    {
        HostResourceReserve reserve(count, 734); auto state = ready(board, count, reserve);
        const FlightRules rules(topology, setup);
        auto ship = *state.boardState().findShip(1);
        for (const auto& node : topology.nodes()) if (rules.traversable(node.coord) && !rules.colonySite(node.coord))
        { ship.position = node.coord; check(!rules.foundingRejection(ship, state).empty(), "Arbitrary node cannot found"); break; }
        for (auto node : state.plan().sites)
        { ship.position = node; check(!rules.foundingRejection(ship, state).empty(), "Starting sites stay closed"); }
        const auto system = std::find_if(setup.sectors.begin(), setup.sectors.end(), [](const auto& s) { return s.type == SectorContentType::PlanetarySystem; });
        check(system != setup.sectors.end(), "Planetary system fixture");
        std::vector<board::VertexCoord> sites;
        for (auto id : topology.findNode(system->node)->neighbors)
            if (rules.colonySite(topology.nodes()[id].coord)) sites.push_back(topology.nodes()[id].coord);
        check(sites.size() == 3, "Three physical sites");
        ship.position = sites[0]; ship.type = ShipType::Trade;
        check(!rules.foundingRejection(ship, state).empty(), "Trade Ship cannot found");
        ship.type = ShipType::Colony;
        check(rules.foundingRejection(ship, state).empty(), "Ordinary unoccupied site is eligible");
        for (bool pirate : {false, true})
        {
            auto blocked = setup;
            auto& sector = blocked.sectors[system - setup.sectors.begin()];
            const auto* node = topology.findNode(ship.position);
            for (auto& planet : sector.planets)
                if (std::find(node->hexes.begin(), node->hexes.end(), planet.hex) != node->hexes.end())
                { planet.disc.content = pirate ? DiscContent{PirateBaseDisc{1}} : DiscContent{IcePlanetDisc{1}}; break; }
            const auto reason = FlightRules(topology, blocked).foundingRejection(ship, state);
            check(reason.find(pirate ? "pirate" : "ice") != std::string::npos, "Adjacent special planet explains founding block");
        }
        FlightTestAccess::settlements(state)[sites[1]] = {state.order()[0], SettlementType::Colony};
        FlightTestAccess::settlements(state)[sites[2]] = {state.order()[1], SettlementType::Colony};
        check(rules.foundingRejection(ship, state).empty() == (count != 3), "Two-colony limit applies only to three-player ordinary systems");
    }
}
void discovery(const board::BoardDefinition& board, const ResolvedMatchSetup& full)
{
    const board::BoardTopology topology(board);
    DiscoveryState knowledge(board);
    const auto baseline = publicMatchSetup(full, knowledge);
    check(PublicMatchSetupSerializer::fromJson(PublicMatchSetupSerializer::toJson(baseline, board), board) == baseline, "Public baseline roundtrip");
    for (const auto& sector : full.sectors)
        check(knowledge.discovered(sector.node) == (sector.type == SectorContentType::StartingSystem), "Starting sectors only");
    // A compact custom arrangement exercises a shared discovery intersection.
    bool multiple = false;
    for (const auto& reached : topology.nodes())
    {
        for (const auto& a : topology.nodes()) if (a.hexes.size() == 3 && sectorAdjacent(topology, a.coord, reached.coord))
            for (const auto& b : topology.nodes()) if (b.hexes.size() == 3 && sectorAdjacent(topology, b.coord, reached.coord)
                && std::none_of(a.hexes.begin(), a.hexes.end(), [&](auto h) { return std::find(b.hexes.begin(), b.hexes.end(), h) != b.hexes.end(); }))
            {
                auto custom = board;
                custom.sectors = {{a.coord, board::SectorType::OneStar, {}}, {b.coord, board::SectorType::TwoStar, {}}};
                DiscoveryState pair(custom);
                const auto both = pair.adjacentHidden(topology, reached.coord);
                check(both.size() == 2 && std::is_sorted(both.begin(), both.end()), "All adjacent sectors in stable coordinate order");
                for (auto center : both) check(pair.reveal({center, 1, 1, 1, 1, reached.coord}), "Multiple reveals at one node");
                check(pair.adjacentHidden(topology, reached.coord).empty(), "Second ship cannot duplicate reveals");
                multiple = true; break;
            }
        if (multiple) break;
    }
    check(multiple, "Shared intersection fixture");
    auto connected = board;
    connected.connections.push_back({board::ConnectionType::Wormhole, topology.nodes().front().coord, topology.nodes().back().coord});
    const board::BoardTopology wormholes(connected);
    for (const auto& node : topology.nodes())
        check(knowledge.adjacentHidden(topology, node.coord) == knowledge.adjacentHidden(wormholes, node.coord), "Wormholes never change discovery adjacency");
    const auto wireBaseline = PublicMatchSetupSerializer::toJson(baseline, board);
    check(wireBaseline.find("seed") == std::string::npos, "No public hidden seed");
    for (const auto& sector : full.sectors) if (!sector.startingTag)
    {
        check(wireBaseline.find(sector.catalogId) == std::string::npos, "No hidden catalog identities");
        const auto slots = physicalPlanetSlots(topology, sector.node);
        auto reached = board::corners(slots[0])[0];
        if (reached == sector.node) reached = board::corners(slots[0])[1];
        check(sectorAdjacent(topology, sector.node, reached), "Physical footprint adjacency");
        check(!sectorAdjacent(topology, sector.node, sector.node), "Center is not surrounding intersection");
        check(knowledge.reveal({sector.node, 1, 1, 1, 1, reached}), "Reveal once");
        check(!knowledge.reveal({sector.node, 2, 2, 2, 2, reached}), "Duplicate has no effect");
    }
    const auto all = publicMatchSetup(full, knowledge);
    check(all.sectors == full.sectors && all.extends(baseline) && !baseline.extends(all), "Reveals preserve precomputed contents monotonically");
    check(PublicMatchSetupSerializer::fromJson(PublicMatchSetupSerializer::toJson(all, board), board) == all, "All content kinds/discs roundtrip");
    auto changed = all; changed.sectors.front().catalogId += "changed";
    check(!changed.extends(all), "Cannot replace previously revealed contents");
    auto missing = baseline; missing.sectors.pop_back();
    rejects([&] { PublicMatchSetupSerializer::toJson(missing, board); }, "Missing starting sector rejected");
    auto premature = baseline;
    for (const auto& sector : full.sectors) if (!sector.startingTag) { premature.sectors.push_back(sector); break; }
    rejects([&] { PublicMatchSetupSerializer::toJson(premature, board); }, "Premature contents rejected");
    // Exercise authoritative transactions with real setup geometry and both pilot counts.
    for (int count : {2, 6})
    {
        HostResourceReserve reserve(count, 44);
        auto settings = config(); settings.startingBoosters = 6;
        auto state = ready(board, count, reserve, settings);
        {
            auto production = state;
            auto& settlements = FlightTestAccess::settlements(production); settlements.clear();
            for (const auto& sector : full.sectors) if (sector.type == SectorContentType::PlanetarySystem)
            {
                const auto planet = std::find_if(sector.planets.begin(), sector.planets.end(), [](const auto& p) { return std::holds_alternative<ProductionDisc>(p.disc.content); });
                if (planet == sector.planets.end()) continue;
                settlements[board::corners(planet->hex)[0]] = {state.order().front(), SettlementType::Colony};
                const int roll = std::get<ProductionDisc>(planet->disc.content).rolls.front();
                check(calculateProduction(topology, all, production.boardState(), roll, 1).claims.empty(), "Later discovery cannot rewrite this turn's production");
                check(!calculateProduction(topology, all, production.boardState(), roll, 2).claims.empty(), "Revealed systems can produce on the next roll");
                break;
            }
        }
        MatchTurnController turn(state, seedFor(false), reserve.supply());
        DiscoveryState visible(board); std::string error;
        const auto apply = [&](TurnRequest r) { return turn.applyDiscovery(r, turn.decisionPlayer(), state, reserve, topology, full, visible, error); };
        check(apply({TurnAction::Roll}), error);
        check(apply({TurnAction::FinishTradeAndBuild}), error);
        if (turn.phase() == TurnPhase::TradeAndBuild) check(apply({TurnAction::FinishTradeAndBuild}), error);
        check(apply({TurnAction::ShakeMothership}), error);
        const FlightRules rules(topology, full);
        const Ship* selected = nullptr; std::vector<board::VertexCoord> path;
        for (const auto& [id, ship] : state.boardState().ships()) if (ship.ownerPlayerId == turn.decisionPlayer())
            for (const auto& node : topology.nodes())
            {
                if (visible.adjacentHidden(topology, node.coord).empty()) continue;
                auto candidate = pathTo(rules, ship.position, node.coord, turn.flightSpeed(ship.ownerPlayerId) - 1);
                if (candidate.empty() || !rules.routeRejection(ship, candidate, turn.flightSpeed(ship.ownerPlayerId), state).empty()) continue;
                selected = &ship; path = std::move(candidate); break;
            }
        check(selected && !path.empty(), "Reachable discovery fixture");
        const auto id = selected->id; const auto start = selected->position;
        const auto previous = turn; const auto oldState = state;
        const auto before = wire(state); const auto oldTurn = wire(turn);
        auto invalid = path; invalid.push_back({30000, 30000});
        check(!apply(move(id, invalid)) && before == wire(state) && oldTurn == wire(turn) && visible == DiscoveryState(board), "Bad suffix rejected atomically without reveal");
        // Continue the originally planned route after discovery; only its prefix is committed.
        const auto back = path.size() > 1 ? path[path.size()-2] : start;
        path.push_back(back);
        {
            auto blockedState = state; auto blockedTurn = turn; auto blockedReserve = reserve; auto blockedDiscovery = visible;
            auto arrival = path.front();
            for (auto node : path) if (!visible.adjacentHidden(topology, node).empty()) { arrival = node; break; }
            // Place a fixture opponent at the discovery boundary, retaining its identity.
            auto& ships = FlightTestAccess::ships(blockedState);
            for (auto& [otherId, other] : ships) if (otherId != id)
            { other.position = arrival; other.launchPosition = arrival; break; }
            check(blockedTurn.applyDiscovery(move(id, path), blockedTurn.decisionPlayer(), blockedState, blockedReserve,
                topology, full, blockedDiscovery, error), "No Blockade permits discovery during occupied traversal");
            check(!blockedTurn.automaticAction(blockedState,topology,publicMatchSetup(full,blockedDiscovery)),"Occupied discovery cannot finish automatically");
            check(!blockedTurn.finishFlightRejection(blockedState, topology, publicMatchSetup(full, blockedDiscovery)).empty(), "Cannot finish while paused on occupied node");
            TurnRequest stop{TurnAction::StopShip}; stop.foundingShip = id;
            check(!blockedTurn.applyDiscovery(stop, blockedTurn.decisionPlayer(), blockedState, blockedReserve,
                topology, full, blockedDiscovery, error), "Cannot voluntarily stop on occupied discovery node");
            check(blockedTurn.validFlightSnapshot(blockedState, topology, publicMatchSetup(full, blockedDiscovery)), "Transient occupancy requires valid Flight proof");
            const auto* paused = blockedState.boardState().findShip(id);
            bool left = false;
            for (auto next : rules.nextSteps(paused->position))
                if (rules.destinationRejection(*paused, next, blockedState).empty()
                    && blockedTurn.applyDiscovery(move(id, {next}), blockedTurn.decisionPlayer(), blockedState, blockedReserve,
                        topology, full, blockedDiscovery, error)) { left = true; break; }
            check(left && blockedTurn.validFlightSnapshot(blockedState, topology, publicMatchSetup(full, blockedDiscovery)), "Continuation leaves occupied discovery node without moving its occupant");
        }
        check(apply(move(id, path)), error);
        check(!visible.records().empty() && turn.flight().interrupted(id), "Discovery interrupts movement");
        const auto segment = turn.flight().moves.back();
        check(segment.path.size() < path.size() && state.boardState().findShip(id)->position == segment.destination(), "Only traveled prefix committed");
        check(turn.remainingSpeed(id, turn.decisionPlayer()) == turn.flightSpeed(turn.decisionPlayer()) - segment.cost(), "Exact remaining allowance");
        const auto view = publicMatchSetup(full, visible);
        check(turn.validFlightSnapshot(state, topology, view) && turn.validDiscoverySnapshot(view, state, topology, &baseline, oldState.revision()), "Discovery snapshot validates");
        check(turn.extends(previous, state, oldState), "Interrupted snapshot extends previous");
        std::istringstream data(wire(turn)); const auto replica = MatchTurnController::read(data, state);
        check(wire(replica) == wire(turn), "Interrupted snapshot roundtrip");
        const auto interruptedTurn = turn; const auto interruptedState = state; const auto interruptedReserve = reserve; const auto interruptedKnowledge = visible;
        {
            auto chainTurn = previous; auto chainState = oldState; auto chainReserve = reserve; DiscoveryState chainKnowledge(board);
            const int owner = turn.decisionPlayer();
            // Put the fixture ship one step from a hidden footprint so two reveals
            // fit in one allowance regardless of the starting-system launch distance.
            std::optional<board::VertexCoord> firstArrival;
            for (const auto& node : topology.nodes())
            {
                if (chainKnowledge.adjacentHidden(topology, node.coord).empty()) continue;
                auto& carrier = FlightTestAccess::ships(chainState).at(id);
                if (!rules.destinationRejection(carrier, node.coord, chainState).empty()) continue;
                for (auto source : rules.nextSteps(node.coord))
                    if (rules.destinationRejection(carrier, source, chainState).empty())
                    { carrier.position = carrier.launchPosition = source; carrier.lastFlight.reset(); firstArrival = node.coord; break; }
                if (firstArrival) break;
            }
            check(firstArrival.has_value(), "Near-sector continuation fixture");
            const auto chainBaseline = chainState;
            check(chainTurn.applyDiscovery(move(id, {*firstArrival}), owner, chainState, chainReserve, topology, full, chainKnowledge, error), error);
            for (int attempt = 0; attempt < maximumFlightSpeed && chainTurn.flight().interrupted(id); ++attempt)
            {
                const auto* current = chainState.boardState().findShip(id);
                std::vector<board::VertexCoord> route;
                for (const auto& node : topology.nodes())
                {
                    if (chainKnowledge.adjacentHidden(topology, node.coord).empty()) continue;
                    auto candidate = pathTo(rules, current->position, node.coord, chainTurn.remainingSpeed(id, owner));
                    if (!candidate.empty() && rules.routeRejection(*current, candidate, chainTurn.remainingSpeed(id, owner), chainState).empty()
                        && (route.empty() || candidate.size() < route.size())) route = std::move(candidate);
                }
                if (route.empty()) break;
                const int spent = chainTurn.flight().spent(id);
                check(chainTurn.applyDiscovery(move(id, route), owner, chainState, chainReserve, topology, full, chainKnowledge, error), error);
                check(chainTurn.flight().spent(id) > spent && chainTurn.flight().spent(id) <= chainTurn.flightSpeed(owner), "Repeated discoveries share one finite speed budget");
                const auto chainView = publicMatchSetup(full, chainKnowledge);
                check(chainTurn.validFlightSnapshot(chainState, topology, chainView)
                    && chainTurn.validDiscoverySnapshot(chainView, chainState, topology, &baseline, oldState.revision())
                    && chainTurn.extends(previous, chainState, chainBaseline), "Skipped repeated interruptions recover from baseline");
                check(chainState.players() == oldState.players() && chainReserve.supply() == interruptedReserve.supply(), "Discovery awards no resources, equipment or VP");
            }
            check(chainTurn.flight().moves.size() >= 2, "Fixture exercises multiple interruptions");
            std::istringstream snapshot(wire(chainTurn));
            const auto recovered = MatchTurnController::read(snapshot, chainState);
            check(wire(recovered) == wire(chainTurn), "Multiple interruptions roundtrip");
            auto missing = publicMatchSetup(full, chainKnowledge);
            missing.discovery = DiscoveryState(board);
            check(!chainTurn.validDiscoverySnapshot(missing, chainState, topology), "Movement cannot omit its discoveries");
        }

        TurnRequest stop{TurnAction::StopShip}; stop.foundingShip = id;
        check(apply(stop) && turn.flight().moved(id), "Voluntary stop");
        check(!apply(stop), "Cannot stop twice");
        turn = interruptedTurn; state = interruptedState; reserve = interruptedReserve; visible = interruptedKnowledge;
        const auto* ship = state.boardState().findShip(id);
        bool continued = false;
        for (auto next : rules.nextSteps(ship->position))
            if (rules.destinationRejection(*ship, next, state).empty() && apply(move(id, {next}))) { continued = true; break; }
        check(continued && turn.flight().spent(id) == segment.cost() + 1, "Continuation spends additional movement");
        check(turn.extends(previous, state, oldState), "Skipped segments recover from earlier snapshot");
        check(turn.validFlightSnapshot(state, topology, publicMatchSetup(full, visible)), "Combined arrival history validates");
        auto excess = std::vector<board::VertexCoord>(maximumFlightSpeed, start);
        check(!apply(move(id, excess)), "Continuation cannot reset speed");
        check(apply({TurnAction::FinishFlight}), error);
        if (count == 6) check(turn.phase() == TurnPhase::Flight && turn.decisionPlayer() == turn.pilot2(), "Pilot 2 follows interrupted Pilot 1");
    }
}

}
int main(int argc,char** argv)
{
    try
    {
        check(argc==3,"Board/catalog arguments"); const auto board=board::BoardSerializer::load(argv[1]);
        auto setup=generateMatchSetup(board,SectorCatalogLoader::load(argv[2]),42);
        discovery(board, setup);
        // Avoid incidental production in turn-control fixtures; geometry remains real.
        for(auto& sector:setup.sectors) for(auto& planet:sector.planets) planet.disc.content=IcePlanetDisc{1};
        balls(); geometry(board,setup); shape();
        for(int count:{2,5,6}) for(bool black:{false,true}) sequence(board,setup,count,black);
        paidPortBlockade(board,setup);
        obligations(board,setup); noShips(board,setup); rngIsolation(board,setup);
        for (int count : {2, 3, 5, 6}) founding(board, setup, count);
        presentation(board, setup);
        foundingGeometry(board, setup);
        std::cout<<"Flight speed, geometry, authority, snapshots, pilots and obligations passed\n";
    }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
