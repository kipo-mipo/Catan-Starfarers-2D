#include "MatchTurnController.hpp"
#include "LocalActionContext.hpp"
#include "MatchStateObserver.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

struct FlightTestAccess {
    static void claim(StartingColonyDraft& state,int owner,FriendshipCardId id,int turn=0) {
        const auto* definition=FriendshipCardRules::definition(id);
        TradeStation station; station.ship.ownerPlayerId=owner; station.ship.id=static_cast<int>(id)+20;
        station.civilization=definition->civilization; station.friendshipCard=id; station.friendshipCardClaimed=true;
        station.foundedTurn=turn; station.claimRevision=1;
        state.board_.tradeStations_[{{static_cast<int>(id),-100},0}]=station;
    }
    static void hands(StartingColonyDraft& state,HostResourceReserve& reserve,int owner,ResourceHand hand) {
        reserve.returnSupply(state.privateHands_.at(owner)); reserve.takeSupply(hand);
        state.privateHands_.at(owner)=hand; state.players_.at(owner).resourceCount=handSize(hand);
    }
    static void trade(MatchTurnController& turn,int number=1) {
        turn.phase_=TurnPhase::TradeAndBuild; turn.step_=ProductionStep::Complete; turn.number_=number;
    }
    static void points(StartingColonyDraft& state,int id,int medals) { state.players_.at(id).fameMedalPieces=medals; }
    static auto& usage(MatchTurnController& turn) { return turn.friendshipUsage_; }
    static auto& flight(MatchTurnController& turn) { return turn.flight_; }
    static void flightPhase(MatchTurnController& turn,const StartingColonyDraft& state) {
        turn.phase_=TurnPhase::Flight; turn.step_=ProductionStep::Complete; turn.flight_={}; turn.flight_.turn=turn.number_;
        turn.flight_.result=interpretMovementBalls(MovementBall::Yellow,MovementBall::Red);
        for(int id:{turn.pilot1(),turn.pilot2()}) if(id) turn.flight_.speeds[id]=effectiveShipSpeed(5,state.players().at(id))+FriendshipCardRules::speedBonus(state.boardState(),id);
    }
    static void pendingScientist(StartingColonyDraft& state,int owner) {
        TradeStation station; station.ship.ownerPlayerId=owner; station.ship.id=99;
        station.civilization="Scientists"; station.foundedTurn=1; station.foundingRevision=state.revision();
        state.board_.tradeStations_[{{100,-100},0}]=station;
    }
    static void pilot(MatchTurnController& turn,int stage) { turn.pilotStage_=stage; }
    static void turn(MatchTurnController& turn,int number) { turn.number_=number; }
};
namespace {
void check(bool ok,const std::string& message) { if(!ok) throw std::runtime_error(message); }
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

std::uint32_t seedForTotal(int total) {
    for(std::uint32_t seed=0;;++seed) { std::mt19937 rng(seed^0x44494345u); const int a=std::uniform_int_distribution<int>(1,6)(rng), b=std::uniform_int_distribution<int>(1,6)(rng); if(a+b==total) return seed; }
}
template<class T> std::string wire(const T& value) { std::ostringstream out; value.write(out); return out.str(); }
void inventory() {
    std::map<std::string_view,int> civilizations; std::map<FriendshipAbility,int> abilities; std::set<FriendshipCardId> ids;
    for(const auto& card:FriendshipCardRules::inventory()) { ++civilizations[card.civilization]; ++abilities[card.ability]; check(ids.insert(card.id).second,"Unique physical identity"); }
    check(ids.size()==20 && civilizations.size()==4,"Exactly 20 base cards in 4 civilizations");
    for(const auto& [c,n]:civilizations) check(n==5,"Five cards per civilization");
    check(abilities[FriendshipAbility::ScientistCombined]==3 && abilities[FriendshipAbility::FameForSale]==2,"Correct duplicate copies");
    check(!FriendshipCardRules::definition(static_cast<FriendshipCardId>(20)),"Invented card rejected");
    TurnRequest r{TurnAction::HelpingHand}; r.helpingTargets={2,3}; std::ostringstream out; writeTurnRequest(out,r); std::istringstream in(out.str());
    check(readTurnRequest(in).helpingTargets==r.helpingTargets,"Typed multi-target action roundtrips");
    r.helpingTargets={2,2}; check(!turnRequestRejection(r).empty(),"Duplicate target shape rejected");
    r={TurnAction::ClaimFriendshipCard}; r.friendshipCard=FriendshipCardId::ScientistCombined3; out.str(""); writeTurnRequest(out,r); in.clear(); in.str(out.str());
    check(readTurnRequest(in).friendshipCard==r.friendshipCard,"Physical card identity roundtrips");
    r={TurnAction::MoveShip}; r.shipMove=ShipMoveRequest{1,std::vector<board::VertexCoord>(16,{0,0})};
    check(turnRequestRejection(r).empty(),"16-step route fits parser bound"); out.str(""); writeTurnRequest(out,r); in.clear(); in.str(out.str());
    check(readTurnRequest(in).shipMove->path.size()==16,"16-step route roundtrips"); r.shipMove->path.push_back({}); check(!turnRequestRejection(r).empty(),"17-step route rejected");
}
void passive(const board::BoardDefinition& board) {
    HostResourceReserve reserve(2,734); auto state=ready(board,2,reserve); const int owner=state.order()[0]; const auto equipment=state.players().at(owner).equipment;
    for(int i=15;i<20;++i) FlightTestAccess::claim(state,owner,static_cast<FriendshipCardId>(i));
    check(FriendshipCardRules::speedBonus(state.boardState(),owner)==5 && FriendshipCardRules::cannonBonus(state.boardState(),owner)==5,"All Scientist cards stack");
    check(state.players().at(owner).equipment==equipment,"Scientist cards are virtual equipment");
    check(FriendshipCardRules::speedBonus(state.boardState(),owner,0)==0,"Historical speed excludes future claims");
    check(FriendshipCardRules::effectiveCannons(state.boardState(),state.players().at(owner))==equipment[2]+5,"Reusable combat strength");
    check(FriendshipCardRules::available(state.boardState(),"Scientists").empty(),"All physical Scientist cards consumed");
    FlightTestAccess::claim(state,owner,FriendshipCardId::ReducedTribute);
    check(FriendshipCardRules::discardThreshold(state.boardState(),owner)==12,"Reduced Tribute threshold");
    for(int size:{7,8,12,13,14}) {
        HostResourceReserve bank(2,734); auto s=ready(board,2,bank); const int id=s.order()[1];
        FlightTestAccess::claim(s,id,FriendshipCardId::ReducedTribute); ResourceHand hand{size/2,size-size/2,0,0,0}; FlightTestAccess::hands(s,bank,id,hand);
        MatchTurnController t(s,seedForTotal(7),bank.supply()); std::string error;
        check(t.apply({TurnAction::Roll},s.order()[0],s,bank,board::BoardTopology(board),SectorContentsView{std::span<const ResolvedSector>{}},error),error);
        check(t.pendingDiscards().contains(id)==(size>12),"Seven uses cardholder threshold off-turn too");
        if(size>12) check(t.pendingDiscards().at(id)==size/2,"Threshold changes, fraction unchanged");
    }
}
void transactions(const board::BoardDefinition& board) {
    const board::BoardTopology topology(board); std::string error;
    for(int resource=0;resource<5;++resource) {
        HostResourceReserve reserve(2,734); auto state=ready(board,2,reserve); const int owner=state.order()[0];
        FlightTestAccess::claim(state,owner,static_cast<FriendshipCardId>(5+resource));
        ResourceHand hand{}; hand[resource]=6; FlightTestAccess::hands(state,reserve,owner,hand);
        MatchTurnController turn(state,1,reserve.supply()); FlightTestAccess::trade(turn);
        TurnRequest trade{TurnAction::TradeWithSupply}; trade.trade=SupplyTrade{static_cast<ResourceCard>(resource),static_cast<ResourceCard>((resource+1)%5)};
        check(turn.tradeRate(state,owner,trade.trade->offered)==(resource==4?1:2),"Merchant rate matches resource");
        {
            auto copy=state;
            auto stock=reserve;
            auto controller=turn;
            SupplyBundle cards;
            cards.give[resource]=resource==4 ? 3 : 4;
            cards.receive[(resource+1)%5]=2;
            TurnRequest batch{TurnAction::TradeWithSupply};
            batch.trade=SupplyTrade{cards};
            check(controller.apply(batch,owner,copy,stock,topology,SectorContentsView{std::span<const ResolvedSector>{}},error),error);
            check(controller.transactionCount()==1 && controller.extends(turn,copy,state)
                && copy.privateHand(owner)->at(resource)==6-cards.give[resource]
                && controller.used(owner,FriendshipUse::Goods)==(resource==4),"Merchant batch uses one limited Goods discount");
        }
        MatchStateObserver observer; observer.observe(1,owner,state,&turn);
        for(int i=0;i<2;++i) { const auto before=*state.privateHand(owner); const int cost=turn.tradeRate(state,owner,trade.trade->offered); const auto oldState=state; const auto oldTurn=turn;
            check(turn.apply(trade,owner,state,reserve,topology,SectorContentsView{std::span<const ResolvedSector>{}},error),error);
            check(state.privateHand(owner)->at(resource)==before[resource]-cost,"Authoritative payment uses best rate");
            check(turn.phase()==TurnPhase::TradeAndBuild,"Trade keeps opportunity open");
            check(turn.extends(oldTurn,state,oldState),"Merchant transaction extends snapshot");
            observer.observe(1,owner,state,&turn);
            if(i==0) check(std::any_of(observer.activity().begin(),observer.activity().end(),[](const auto& event){return event.description.find("Merchant improved-rate")!=std::string::npos;}),"Improved-rate exchange has a public Merchant notification");
        }
        check(turn.tradeRate(state,owner,trade.trade->offered)==2,"Unlimited 2:1 / Goods ordinary fallback");
        const auto before=wire(state), old=wire(turn); trade.trade->requested=trade.trade->offered;
        check(!turn.apply(trade,owner,state,reserve,topology,SectorContentsView{std::span<const ResolvedSector>{}},error) && wire(state)==before && wire(turn)==old,"Rejected exchange atomic");
        FlightTestAccess::trade(turn,3); check(turn.tradeRate(state,owner,static_cast<ResourceCard>(resource))==(resource==4?1:2),"Once-per-turn usage resets on new opportunity");
    }
    HostResourceReserve reserve(2,734); auto state=ready(board,2,reserve); const int owner=state.order()[0];
    FlightTestAccess::claim(state,owner,FriendshipCardId::FameForSale1); FlightTestAccess::claim(state,owner,FriendshipCardId::FameForSale2);
    FlightTestAccess::hands(state,reserve,owner,{0,0,0,0,3}); MatchTurnController turn(state,1,reserve.supply()); FlightTestAccess::trade(turn);
    const int fame=state.players().at(owner).fameMedalPieces, goods=reserve.supply()[4]; const auto oldState=state; const auto oldTurn=turn;
    check(turn.apply({TurnAction::BuyFame},owner,state,reserve,topology,SectorContentsView{std::span<const ResolvedSector>{}},error),error);
    check(state.players().at(owner).fameMedalPieces==fame+1 && state.privateHand(owner)->at(4)==2 && reserve.supply()[4]==goods+1,"Fame purchase pays one Goods for one piece");
    check(turn.extends(oldTurn,state,oldState),"Fame purchase extends snapshot");
    check(!turn.apply({TurnAction::BuyFame},owner,state,reserve,topology,SectorContentsView{std::span<const ResolvedSector>{}},error),"Two copies do not double limit");
    check(turn.transactionCount()==0 && turn.cardActionCount(state.boardState())==3,"Card actions have separate accounting");
}
void helping(const board::BoardDefinition& board,int count) {
    HostResourceReserve reserve(count,734); auto state=ready(board,count,reserve); const int owner=count>=5?state.order()[3]:state.order()[0];
    const int a=state.order()[1],b=state.order()[2]; FlightTestAccess::claim(state,owner,FriendshipCardId::HelpingHand);
    FlightTestAccess::points(state,a,20); FlightTestAccess::points(state,b,20);
    MatchTurnController turn(state,1,reserve.supply()); FlightTestAccess::trade(turn); if(count>=5) FlightTestAccess::pilot(turn,1);
    auto tied=state; FlightTestAccess::points(tied,a,4); FlightTestAccess::points(tied,b,4);
    check(turn.helpingTargets(tied,owner).empty(),"Tied opponents do not qualify");
    check(turn.helpingTargets(state,owner).size()>=2,"Two strictly higher opponents qualify including Pilot 2");
    const auto before=wire(state), oldTurn=wire(turn); const auto deck=reserve.remaining(); const auto hand=*state.privateHand(owner);
    TurnRequest action{TurnAction::HelpingHand}; action.helpingTargets={a,owner}; std::string error;
    check(!turn.apply(action,owner,state,reserve,board::BoardTopology(board),SectorContentsView{std::span<const ResolvedSector>{}},error),"Invalid second target rejects whole action");
    check(wire(state)==before && wire(turn)==oldTurn && deck==reserve.remaining(),"Invalid theft changes no hand or reserve");
    const auto oldState=state; const auto previousTurn=turn;
    action.helpingTargets={a,b}; const int aBefore=state.players().at(a).resourceCount,bBefore=state.players().at(b).resourceCount;
    check(turn.apply(action,owner,state,reserve,board::BoardTopology(board),SectorContentsView{std::span<const ResolvedSector>{}},error),error);
    check(handSize(*state.privateHand(owner))==handSize(hand)+2 && state.players().at(a).resourceCount==aBefore-1 && state.players().at(b).resourceCount==bBefore-1,"Host transfers exactly one random card from each target");
    check(turn.extends(previousTurn,state,oldState),"Helping Hand extends snapshot without exposing resource types");
    auto forged=turn; std::reverse(FlightTestAccess::usage(forged).at(owner).helpingTargets.begin(),FlightTestAccess::usage(forged).at(owner).helpingTargets.end());
    check(!forged.extends(turn,state,state),"Accepted Helping Hand targets cannot be rewritten");
    check(!turn.apply(action,owner,state,reserve,board::BoardTopology(board),SectorContentsView{std::span<const ResolvedSector>{}},error),"Repeated theft denied");
}
void production(const board::BoardDefinition& board,ResolvedMatchSetup full) {
    const board::BoardTopology topology(board);
    HostResourceReserve reserve(2,734); auto state=ready(board,2,reserve); const int owner=state.order()[0];
    // Produce every planet on 6, testing all resource cards against the same ordinary claims.
    for(auto& sector:full.sectors) for(auto& planet:sector.planets) planet.disc.content=ProductionDisc{{6}};
    const auto ordinary=calculateProduction(topology,full,state.boardState(),6,1);
    for(int i=0;i<5;++i) FlightTestAccess::claim(state,owner,static_cast<FriendshipCardId>(10+i));
    const auto bonus=calculateProduction(topology,full,state.boardState(),6,1);
    for(int i=0;i<5;++i) {
        const int n=ordinary.claims.contains(owner)?ordinary.claims.at(owner)[i]:0;
        check((bonus.claims.contains(owner)?bonus.claims.at(owner)[i]:0)==n+(n>0?1:0),"One bonus per producing resource regardless of planets");
    }
    for(int resource=0;resource<5;++resource) {
        auto oneType=full;
        for(auto& sector:oneType.sectors) for(auto& planet:sector.planets) planet.resource=static_cast<PlanetResource>(resource);
        const auto claims=calculateProduction(topology,oneType,state.boardState(),6,1);
        check(claims.friendshipBonuses.at(owner)[resource]==1 && claims.claims.at(owner)[resource]>=2,"All five Green Folk cards add exactly one");
    }
    check(calculateProduction(topology,full,state.boardState(),7,1).claims.empty(),"No Green Folk production on seven");
    check(calculateProduction(topology,full,state.boardState(),5,1).claims.empty(),"No bonus without planetary production");
    const auto historical=calculateProduction(topology,full,state.boardState(),6,0); check(historical.claims==ordinary.claims,"Cards acquired at/after roll do not alter old claims");
    const int other=state.order()[1]; FlightTestAccess::claim(state,other,FriendshipCardId::GalacticRelief);
    MatchTurnController turn(state,seedForTotal(5),reserve.supply()); std::string error;
    check(turn.apply({TurnAction::Roll},owner,state,reserve,topology,full,error),error);
    check(turn.step()==ProductionStep::GalacticRelief && turn.report().relief.at(other)==0,"Off-turn zero-production relief pending");
    check(LocalActionContext::query(state,&turn,other,false).relief && !LocalActionContext::query(state,&turn,owner,false).relief,"Only relief holder gets response controls");
    auto skipped = turn;
    auto copy = state;
    auto inventory = reserve;
    const auto pass = skipped.absentAction(other,copy,inventory);
    check(pass && skipped.apply(*pass,other,copy,inventory,topology,full,error)
        && skipped.report().relief.at(other)==2 && skipped.phase()==TurnPhase::TradeAndBuild,"Absent player declines optional relief");
    check(!turn.apply({TurnAction::FinishTradeAndBuild},owner,state,reserve,topology,full,error),"Cannot bypass relief");
    TurnRequest relief{TurnAction::ChooseRelief}; relief.reliefResource=ResourceCard::Ore;
    const int ore=state.privateHand(other)->at(0); check(turn.apply(relief,other,state,reserve,topology,full,error),error);
    check(state.privateHand(other)->at(0)==ore+1 && turn.report().relief.at(other)==1 && turn.phase()==TurnPhase::TradeAndBuild,"Relief grants exactly one before reserve phase");
    check(!turn.apply(relief,other,state,reserve,topology,full,error),"Relief replay rejected");
}
void scientistFlight(const board::BoardDefinition& board,const ResolvedMatchSetup& full) {
    auto settings=config(); settings.startingBoosters=6;
    HostResourceReserve reserve(2,734); auto state=ready(board,2,reserve,settings); const int owner=state.order()[0];
    for(int i=15;i<20;++i) FlightTestAccess::claim(state,owner,static_cast<FriendshipCardId>(i));
    MatchTurnController turn(state,1,reserve.supply()); FlightTestAccess::flightPhase(turn,state);
    check(turn.flightSpeed(owner)==16 && turn.flightSpeed(state.order()[1])==0,"Effective speed reaches 16 without granting other players cards");
    const auto ship=*state.boardState().findShip(1); const board::BoardTopology topology(board); const FlightRules rules(topology,full);
    const auto neighbor=rules.nextSteps(ship.position).front();
    TurnRequest move{TurnAction::MoveShip}; move.shipMove=ShipMoveRequest{ship.id,{}};
    for(int i=0;i<16;++i) move.shipMove->path.push_back(i%2==0?neighbor:ship.position);
    std::string error;
    check(turn.apply(move,owner,state,reserve,topology,full,error),error);
    check(turn.flight().moves.back().cost()==16 && turn.flight().moves.back().speed==16,"Host accepts real 16-step route with Scientist cards");
    HostResourceReserve sixBank(6,734); auto six=ready(board,6,sixBank,settings);
    for(int i=15;i<20;++i) FlightTestAccess::claim(six,six.order()[3],static_cast<FriendshipCardId>(i));
    MatchTurnController paired(six,1,sixBank.supply()); FlightTestAccess::flightPhase(paired,six);
    check(paired.flightSpeed(paired.pilot1())==11 && paired.flightSpeed(paired.pilot2())==16,"Shared result uses each pilot's own Scientist cards");
    // Immediate acquisition affects a still-interrupted movement, never finished movement.
    HostResourceReserve bank(2,734); auto s=ready(board,2,bank,settings); MatchTurnController t(s,1,bank.supply()); FlightTestAccess::flightPhase(t,s);
    auto& f=FlightTestAccess::flight(t);
    f.moves.push_back({1,ship.position,{neighbor,ship.position},1,owner,2,true,11});
    f.moves.push_back({99,ship.position,std::vector<board::VertexCoord>(11,neighbor),1,owner,3,true,11});
    const auto oldMoves=f.moves; const auto equipment=s.players().at(owner).equipment;
    FlightTestAccess::pendingScientist(s,owner);
    check(!t.apply({TurnAction::FinishFlight},owner,s,bank,topology,full,error),"Pending card blocks Flight");
    TurnRequest claim{TurnAction::ClaimFriendshipCard}; claim.friendshipCard=FriendshipCardId::ScientistBoosters;
    check(t.apply(claim,owner,s,bank,topology,full,error),error);
    check(t.flightSpeed(owner)==13 && t.remainingSpeed(1,owner)==11 && t.flight().interrupted(1),"New speed applies to legitimate interruption with total spent retained");
    check(t.flight().moved(99) && t.flight().moves==oldMoves && s.players().at(owner).equipment==equipment,"Exhausted movement stays complete and historical routes remain unchanged");
}
void shortages(const board::BoardDefinition& board,ResolvedMatchSetup full) {
    HostResourceReserve reserve(2,734); auto state=ready(board,2,reserve); const int owner=state.order()[0],other=state.order()[1];
    for(auto& sector:full.sectors) for(auto& planet:sector.planets) { planet.disc.content=ProductionDisc{{6}}; planet.resource=PlanetResource::Ore; }
    FlightTestAccess::claim(state,owner,FriendshipCardId::OreProduction);
    FlightTestAccess::claim(state,other,FriendshipCardId::GalacticRelief);
    auto hoard=*state.privateHand(other); hoard[0]+=reserve.supply()[0]; FlightTestAccess::hands(state,reserve,other,hoard);
    const auto initialSupply=reserve.supply(); const auto initialOwner=*state.privateHand(owner);
    MatchTurnController turn(state,seedForTotal(6),reserve.supply()); std::string error; const board::BoardTopology topology(board);
    check(turn.apply({TurnAction::Roll},owner,state,reserve,topology,full,error),error);
    check(turn.report().shortages[0]>0 && turn.report().friendshipBonuses.at(owner)[0]==1,"Green Folk bonus participates in shortage demand");
    check(state.privateHand(owner)->at(0)==initialOwner[0] && turn.supply()[0]==initialSupply[0],"Shortage withholds ordinary and bonus Ore");
    check(turn.step()==ProductionStep::GalacticRelief && turn.report().relief.at(other)==0,"Actual shortage awards trigger Relief");
    TurnRequest relief{TurnAction::ChooseRelief}; relief.reliefResource=ResourceCard::Ore;
    const auto oldState=wire(state),oldTurn=wire(turn);
    check(!turn.apply(relief,other,state,reserve,topology,full,error) && wire(state)==oldState && wire(turn)==oldTurn,"Unavailable relief resource rejected atomically");
    check(turn.apply({TurnAction::ChooseRelief},other,state,reserve,topology,full,error),error);
    ResourceHand totals=reserve.supply(); for(auto card:reserve.remaining()) ++totals[static_cast<int>(card)];
    for(int id:state.order()) for(int i=0;i<5;++i) totals[i]+=state.privateHand(id)->at(i);
    check(totals==ResourceHand{20,20,20,20,20},"Physical supply/reserve/hands conserved with bonuses and relief");
    // A card acquired later in the production turn cannot receive an old bonus.
    auto later=state; FlightTestAccess::claim(later,owner,FriendshipCardId::FuelProduction,1);
    for(auto& sector:full.sectors) for(auto& planet:sector.planets) planet.resource=PlanetResource::Fuel;
    const auto report=calculateProduction(topology,full,later.boardState(),6,1);
    check(report.friendshipBonuses.empty(),"Newly acquired cards do not alter resolved production");
}
}
int main(int argc,char** argv) {
    try {
        check(argc==3,"Board and catalog paths required"); const auto board=board::BoardSerializer::load(argv[1]);
        const auto catalog=SectorCatalogLoader::load(argv[2]);
        inventory(); passive(board); transactions(board); helping(board,3); helping(board,6);
        const auto full=generateMatchSetup(board,catalog,42); production(board,full); shortages(board,full); scientistFlight(board,full);
        std::cout<<"Friendship Card inventory and effects passed.\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
