#include "EncounterTestSupport.hpp"
#include "MatchTurnController.hpp"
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
    static auto& ships(StartingColonyDraft& s) { return s.board_.ships_; }
    static auto& settlements(StartingColonyDraft& s) { return s.board_.settlements_; }
    static auto& flight(MatchTurnController& t) { return t.flight_; }
    static auto& pending(MatchTurnController& t) { return t.pendingFounding_; }
    static auto& liberations(StartingColonyDraft& s) { return s.board_.liberations_; }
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
    for(int id:order) check(state.chooseStartingBonus(id,ShipUpgrade::Booster,error),error);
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
void distribution(const board::BoardDefinition& board, const SectorCatalog& catalog)
{
    for (std::uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto setup = generateMatchSetup(board, catalog, seed);
        std::multiset<int> ice, pirates; std::set<std::pair<DiscPool,int>> tokens;
        for (const auto& sector : setup.sectors) for (const auto& planet : sector.planets)
        {
            check(tokens.emplace(planet.disc.pool, planet.disc.sourceIndex).second, "Unique physical token");
            if (const auto* d = std::get_if<IcePlanetDisc>(&planet.disc.content)) ice.insert(d->requirement);
            if (const auto* d = std::get_if<PirateBaseDisc>(&planet.disc.content)) pirates.insert(d->cannonStrength);
            if (sector.type == SectorContentType::StartingSystem)
                check(std::holds_alternative<ProductionDisc>(planet.disc.content), "No starting specials");
        }
        check(tokens.size() == 36 && ice == std::multiset<int>{3,4} && pirates == std::multiset<int>{4,5,6}, "Official catalog distribution");
        const auto view = publicMatchSetup(setup, DiscoveryState(board));
        const auto json = PublicMatchSetupSerializer::toJson(view, board);
        check(json.find("icePlanet") == std::string::npos && json.find("pirateBase") == std::string::npos, "Hidden types and requirements absent from public payload");
    }
    HostResourceReserve reserve(2, 123, catalog.discs.at(DiscPool::Reserve)), same(2,123,catalog.discs.at(DiscPool::Reserve));
    std::set<int> ids; std::multiset<int> numbers;
    for (int i=0;i<5;++i) {
        const auto disc=reserve.drawProductionToken(); check(disc==same.drawProductionToken(),"Fixed private seed reproduces draws");
        check(ids.insert(disc.sourceIndex).second,"Reserve without replacement");
        numbers.insert(std::get<ProductionDisc>(disc.content).rolls.front());
    }
    check(numbers==std::multiset<int>{3,9,10,11,11},"Official reserve values");
    rejects([&] { reserve.drawProductionToken(); },"Exhaustion never fabricates a number");
    auto bad=catalog.discs.at(DiscPool::Reserve); bad.push_back(bad.front());
    rejects([&] { HostResourceReserve invalid(2,1,bad); },"Duplicate reserve identity rejected");
    bad.front().content=IcePlanetDisc{3};
    rejects([&] { HostResourceReserve invalid(2,1,bad); },"Non-production reserve rejected");
}

void movement(const board::BoardDefinition& board, const SectorCatalog& catalog, ShipType type, int pods, int cannons,
    bool exhausted = false, bool winning = false)
{
    GameSettings settings=config(); settings.startingBoosters=5; settings.startingFreightPods=pods; settings.startingCannons=cannons;
    settings.victoryPointsToWin=winning?5:25;
    if (winning) settings.customStartingPlacementRounds=2;
    HostResourceReserve reserve(2,734, exhausted ? std::vector<NumberDisc>{catalog.discs.at(DiscPool::Reserve).front()} : catalog.discs.at(DiscPool::Reserve));
    auto state=ready(board,2,reserve,settings);
    FlightTestAccess::ships(state).at(1).type=type;
    auto setup=generateMatchSetup(board,catalog,42);
    for(auto& sector:setup.sectors) for(auto& planet:sector.planets) planet.disc.content=ProductionDisc{{2}};
    const board::BoardTopology topology(board); FlightRules rules(topology,setup);
    MatchTurnController turn(state,seedFor(false),reserve.supply()); std::string error;
    const int owner=turn.pilot1(); const auto ship=*state.boardState().findShip(1);
    auto apply=[&](const TurnRequest& r) { return turn.apply(r,owner,state,reserve,topology,setup,error); };
    check(apply({TurnAction::Roll}) && apply({TurnAction::FinishTradeAndBuild}) && apply({TurnAction::ShakeMothership}),error);
    std::vector<board::VertexCoord> path; board::VertexCoord site{}; std::vector<board::HexCoord> planets;
    for (auto& sector:setup.sectors) if(sector.type==SectorContentType::PlanetarySystem)
        for(auto neighbor:topology.findNode(sector.node)->neighbors) {
            const auto node=topology.nodes()[neighbor].coord;
            auto route=pathTo(rules,ship.position,node,1000);
            if(route.empty() || !rules.colonySite(node)) continue;
            if(type==ShipType::Trade) {
                bool end=false;
                for(auto next:rules.nextSteps(node)) if(rules.destinationRejection(ship,next,state).empty()) { route.push_back(next); end=true; break; }
                if(!end) continue;
            }
            if (!rules.destinationRejection(ship,route.back(),state).empty() || (!path.empty() && path.size()<=route.size())) continue;
            path=route; site=node; planets.clear();
            for(auto& planet:sector.planets) if(std::find(topology.findNode(node)->hexes.begin(),topology.findNode(node)->hexes.end(),planet.hex)!=topology.findNode(node)->hexes.end()) {
                planets.push_back(planet.hex);
            }
            break;
        }
    check(planets.size()==2,"Reachable two-special colony site fixture");

    // Reach the test system through normal turns, preserving real movement proof.
    const auto destination=path.back();
    for (int journey=0; path.size()>static_cast<std::size_t>(turn.flightSpeed(owner)); ++journey) {
        check(journey<20,"Bounded approach to special fixture");
        auto segment=path; segment.resize(turn.flightSpeed(owner));
        while(!segment.empty() && !rules.routeRejection(*state.boardState().findShip(1),segment,turn.flightSpeed(owner),state).empty()) segment.pop_back();
        check(!segment.empty() && apply(move(1,segment)),error);
        check(apply({TurnAction::FinishFlight}),error);
        do {
            const int active=turn.pilot1();
            auto step=[&](TurnRequest r,int sender) { check(turn.apply(r,sender,state,reserve,topology,setup,error),error); };
            step({TurnAction::Roll},active);
            while(!turn.pendingDiscards().empty()) {
                const auto [id,n]=*turn.pendingDiscards().begin(); int left=n; TurnRequest discard{TurnAction::Discard};
                for(int i=0;i<5;++i) { discard.discard[i]=std::min(left,state.privateHand(id)->at(i)); left-=discard.discard[i]; }
                step(discard,id);
            }
            if(turn.step()==ProductionStep::Steal) { TurnRequest steal{TurnAction::Steal}; for(int id:state.order()) if(id!=active && state.players().at(id).resourceCount) steal.target=id; step(steal,active); }
            step({TurnAction::FinishTradeAndBuild},active); step({TurnAction::ShakeMothership},active);
            while(turn.encounter().active()) step(encounterTestRequest(turn,state),turn.decisionPlayer());
            if(active==owner) break;
            step({TurnAction::FinishFlight},active);
        } while(true);
        // Keep the selected transit colony site in the route for Trade Ships.
        path=pathTo(rules,state.boardState().findShip(1)->position,site,1000);
        if(type==ShipType::Trade) path.push_back(destination);
    }
    for(auto& sector:setup.sectors) for(auto& planet:sector.planets) {
        if(planet.hex==planets[0]) planet.disc.content=IcePlanetDisc{3};
        if(planet.hex==planets[1]) planet.disc.content=PirateBaseDisc{4};
    }
    auto probe=ship; probe.type=ShipType::Colony; probe.position=site;
    check(!rules.foundingRejection(probe,state).empty(),"Both unresolved planets block founding");
    const auto before=state; const auto prior=turn; const auto oldReserve=reserve;
    const int points=state.setupVictoryPoints(owner);
    // Invalid suffix cannot discover, consume a reserve token, or award a point.
    auto invalid=path; invalid.push_back({99999,99999});
    check(!apply(move(ship.id,invalid)) && wire(state)==wire(before) && wire(turn)==wire(prior),"Invalid movement atomic rejection");
    const bool accepted=apply(move(ship.id,path));
    if(exhausted) {
        check(!accepted && wire(state)==wire(before) && wire(turn)==wire(prior),"Exhausted pool rolls back entire movement");
        check(error.find("exhausted")!=std::string::npos,"Exhaustion explained"); return;
    }
    check(accepted,error);
    const int expected=(pods>=3?1:0)+(cannons>=4?1:0);
    check(state.boardState().liberations().size()==static_cast<std::size_t>(expected),"Exact / excess / insufficient strength");
    check(state.setupVictoryPoints(owner)==points+expected,"Exactly one permanent VP each");
    const auto result = GameRules::breakdown(state,owner);
    check(result.liberation == expected && result.total() == state.setupVictoryPoints(owner),
        "Breakdown must count each ice planet and pirate base once");
    check(state.players()==before.players() && reserve.supply()==oldReserve.supply(),"No equipment or resources consumed or granted");
    check(reserve.productionTokensRemaining()==5-expected,"One reserve token per liberation");
    check(state.boardState().findShip(ship.id) && state.boardState().settlements()==before.boardState().settlements(),"No automatic ship conversion");
    check(turn.flight().spent(ship.id)==static_cast<int>(path.size()),"Liberation costs no extra movement");
    check(turn.validFlightSnapshot(state,topology,setup),"Liberation movement provenance validates");
    check(turn.extends(prior,state,before),"Movement snapshot extends earlier state");
    std::istringstream ds(wire(state)); auto replica=StartingColonyDraft::read(ds,board,state.plan(),state.order(),settings);
    std::istringstream ts(wire(turn)); const auto replicaTurn=MatchTurnController::read(ts,replica);
    check(replica.boardState()==state.boardState() && replicaTurn.validFlightSnapshot(replica,topology,setup),"Full snapshot restores rewards and production");
    const auto stable=wire(state);
    check(!apply(move(ship.id,path)) && wire(state)==stable,"Duplicate move cannot repeat rewards");
    if(expected) {
        auto forged=state; FlightTestAccess::liberations(forged).begin()->second.reached={99999,99999};
        check(!turn.validFlightSnapshot(forged,topology,setup),"Remote liberation snapshot rejected");
    }
    if(winning) {
        check(turn.winner(state)==owner,"Liberation reaches configured victory threshold on own opportunity");
        check(!apply({TurnAction::FinishFlight}),"Winning match stops further actions"); return;
    }
    check(rules.foundingRejection(probe,state).empty()==(expected==2),"All adjacent specials must be resolved");
    if(expected==2 && type==ShipType::Colony) {
        TurnRequest found{TurnAction::FoundColony}; found.foundingShip=ship.id;
        check(apply(found),error); check(state.setupVictoryPoints(owner)==points+3,"Liberate and found same turn");
        for(const auto& [hex,record]:state.boardState().liberations()) {
            const int roll=std::get<ProductionDisc>(record.production.content).rolls.front();
            const auto production=calculateProduction(topology,setup,state.boardState(),roll,turn.turnNumber()+1);
            check(production.claims.contains(owner) && handSize(production.claims.at(owner))>0,"Freed original resource enters ordinary production");
            check(calculateProduction(topology,setup,state.boardState(),roll,turn.turnNumber()).claims.empty(),"No retroactive production");
        }
        check(turn.validFlightSnapshot(state,topology,setup),"Founding after liberation validates");
    }
    HostResourceReserve fresh(2,734,catalog.discs.at(DiscPool::Reserve));
    auto newGame=ready(board,2,fresh,settings);
    check(newGame.boardState().liberations().empty() && fresh.productionTokensRemaining()==5,"New match resets rewards and reserve");
}
}
int main(int argc,char** argv)
{
    try {
        check(argc==3,"Board/catalog arguments"); const auto board=board::BoardSerializer::load(argv[1]);
        const auto catalog=SectorCatalogLoader::load(argv[2]); distribution(board,catalog);
        for(auto type:{ShipType::Colony,ShipType::Trade}) for(auto equipment:{std::pair{3,4},std::pair{5,6},std::pair{0,0},std::pair{3,0},std::pair{0,4}})
            movement(board,catalog,type,equipment.first,equipment.second);
        movement(board,catalog,ShipType::Colony,3,4,true);
        movement(board,catalog,ShipType::Colony,3,4,false,true);
        std::cout<<"Special planet generation, movement, rewards, reserve, production, snapshots and victory passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
