#include "EncounterTestSupport.hpp"
#include "LocalActionContext.hpp"
#include "MatchStateObserver.hpp"
#include "board/BoardSerializer.hpp"
#include <iostream>
#include <sstream>
#include <set>
#include <stdexcept>
struct FlightTestAccess {
    static auto& encounter(MatchTurnController& t) { return t.encounter_; }
    static auto& ships(StartingColonyDraft& s) { return s.board_.ships_; }
    static auto& players(StartingColonyDraft& s) { return s.players_; }
    static auto& liberations(StartingColonyDraft& s) { return s.board_.liberations_; }
    static void clearHand(StartingColonyDraft& s,HostResourceReserve& reserve,int id) {
        reserve.returnSupply(s.privateHands_.at(id));s.privateHands_.at(id)={};s.players_.at(id).resourceCount=0;
    }
    static void scientist(StartingColonyDraft& s,int owner) {
        TradeStation station;station.ship.id=99;station.ship.ownerPlayerId=owner;station.civilization="Scientists";
        station.friendshipCard=FriendshipCardId::ScientistCannons;station.friendshipCardClaimed=true;station.claimRevision=1;
        s.board_.tradeStations_[{{100,-100},0}]=station;
    }
};
namespace {
void check(bool ok,const std::string& message) { if(!ok) throw std::runtime_error(message); }
template<class T> std::string wire(const T& x) { std::ostringstream out; x.write(out); return out.str(); }
GameSettings config()
{
    GameSettings s; s.startingPlacementMode=StartingPlacementMode::CustomRounds; s.customStartingPlacementRounds=1;
    s.startingOre=s.startingFuel=s.startingFood=s.startingCarbon=s.startingGoods=1;
    s.victoryPointsToWin=25; return s;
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

std::uint32_t cardSeed(int card) {
    for(std::uint32_t seed=0;seed<100000;++seed) {
        std::mt19937 dice(seed^0x44494345u), flight(seed^0x464c5954u);
        int a=std::uniform_int_distribution<int>(1,6)(dice), b=std::uniform_int_distribution<int>(1,6)(dice);
        EncounterDeck deck(seed^0x454e4354u);
        if(a+b!=7 && shakeMothership(flight).encounter && deck.draw()==card) return seed;
    } throw std::runtime_error("Missing deterministic card seed.");
}
void model() {
    int black=0,yellow=0,pairs=0;
    for(int a=0;a<5;++a) for(int b=a+1;b<5;++b) {
        const auto r=interpretPhysicalBalls(static_cast<MothershipBall>(a),static_cast<MothershipBall>(b)); ++pairs;
        black+=r.encounter; yellow+=ballColor(r.first)==MovementBall::Yellow&&ballColor(r.second)==MovementBall::Yellow;
        check(r.baseSpeed==(r.encounter?3:ballValue(r.first)+ballValue(r.second)),"Physical speed calculation");
    }
    check(pairs==10&&black==4&&yellow==1,"Exact 4/10 Black and 1/10 double Yellow distribution");
    std::mt19937 a(42),b(42);
    for(int i=0;i<200;++i) { const auto r=shakeMothership(a); check(r==shakeMothership(b)&&r.first!=r.second,"Deterministic distinct physical balls"); }
    CombatRoll roll{interpretPhysicalBalls(MothershipBall::Black,MothershipBall::Red),2,1};
    check(roll.strength()==6,"Combat uses Black zero plus physical and Scientist cannons");
    CombatResult tie{4,2,roll,roll}; check(tie.won(),"Combat ties favor the pilot");
    check(encounterNeighbor({4,2,6,1,5},4,1)==2 && encounterNeighbor({4,2,6,1,5},4,-1)==5
        && encounterNeighbor({4,2,6,1,5},4,2)==6&&encounterNeighbor({4,2,6,1,5},4,-2)==1,"Frozen circular adversary offsets");
    EncounterDeck first(42),second(42);
    for(int cycle=0;cycle<3;++cycle) {
        std::set<int> unique;
        for(std::size_t i=0;i<prototypeEncounters().size();++i) {
            const int card=first.draw(); check(card==second.draw()&&unique.insert(card).second,"Deck deterministic without replacement");
            bool rejected=false; try { first.draw(); } catch(...) { rejected=true; } check(rejected,"Cannot draw another active card");
            first.discard();second.discard();
        }
        check(first.remaining()==0&&first.discarded()==prototypeEncounters().size(),"Discard recycling is explicit");
    }
}
void scenario(const board::BoardDefinition& board,const ResolvedMatchSetup& setup,int count,int card,int answer) {
    HostResourceReserve reserve(count,734); auto settings=config(); auto state=ready(board,count,reserve,settings);
    board::BoardTopology topology(board); MatchTurnController turn(state,cardSeed(card),reserve.supply()); std::string error;
    const auto apply=[&](const TurnRequest& request,int id) { check(turn.apply(request,id,state,reserve,topology,setup,error),error); };
    apply({TurnAction::Roll},turn.pilot1());
    while(turn.phase()==TurnPhase::TradeAndBuild) apply({TurnAction::FinishTradeAndBuild},turn.decisionPlayer());
    const auto before=state; const auto oldTurn=turn;
    apply({TurnAction::ShakeMothership},turn.pilot1());
    check(turn.encounter().card==card,"Selected deterministic prototype card");
    check(turn.encounter().pilots.size()==(count>=5?2u:1u),"Eligible pilots share one card");
    std::mt19937 expectedFlight(cardSeed(card)^0x464c5954u); const auto flight=shakeMothership(expectedFlight);
    check(turn.flight().result==flight,"Independent original Flight shake");
    for(const auto& definition:prototypeEncounters()) for(const auto& node:definition.nodes) for(const auto& branch:node.branches)
        check(wire(turn).find(branch.outcome)==std::string::npos,"No hidden branch text transmitted before commitment");
    EncounterDeck combatStream(cardSeed(card)^0x454e4354u);combatStream.draw();
    int decisions=0;
    while(turn.encounter().active()) {
        const auto previous=state; const auto previousTurn=turn;
        const int actor=turn.decisionPlayer();
        const auto decision=turn.encounterDecision();
        const auto choices=turn.encounterChoices(state);
        const bool forced=decision.kind==EncounterChoiceKind::Continue || decision.kind==EncounterChoiceKind::Combat ||
            (choices.size()==1 && choices.front().first==-1);
        const auto automatic=turn.automaticAction(state);
        check(turn.requiresPresence(actor,state,topology,setup)==!forced,"Absence cannot bypass a genuine encounter choice");
        check(automatic.has_value()==forced,"Only mechanical encounter transitions run on the host");
        for(int id:state.order()) {
            const auto context=LocalActionContext::query(state,&turn,id,false,&topology,&setup);
            check(context.encounter==(id==actor && !forced)&&!context.movement&&!context.finishFlight,"Off-turn controls and waiting screens");
        }
        auto request=encounterTestRequest(turn,state,turn.encounter().choosingInitial()? (turn.encounter().initialChoices.empty()?answer:0):-1);
        if(automatic) {
            check(automatic->action==TurnAction::ChooseEncounter && automatic->encounterChoice &&
                automatic->encounterChoice->encounter==decision.encounter && automatic->encounterChoice->step==decision.step &&
                automatic->encounterChoice->kind==decision.kind && automatic->encounterChoice->value==request.encounterChoice->value,
                "Automatic transition preserves the current encounter, step and forced choice");
            request=*automatic;
        }
        const auto serialized=wire(turn); const auto match=wire(state);
        auto bad=request; bad.encounterChoice->encounter++;
        check(!turn.apply(bad,actor,state,reserve,topology,setup,error)&&wire(turn)==serialized&&wire(state)==match,"Stale encounter rolls back");
        bad=request; bad.encounterChoice->step++;
        check(!turn.apply(bad,actor,state,reserve,topology,setup,error),"Stale decision token rejected");
        bad=request;bad.encounterChoice->value=100;
        check(!turn.apply(bad,actor,state,reserve,topology,setup,error),"Invalid choice rejected");
        check(!turn.apply(request,encounterNeighbor(state.order(),actor,1),state,reserve,topology,setup,error),"Wrong actor rejected");
        check(!turn.apply({TurnAction::FinishFlight},actor,state,reserve,topology,setup,error),"Mandatory encounter blocks Flight");
        std::ostringstream action;writeTurnRequest(action,request);std::istringstream input(action.str());auto decoded=readTurnRequest(input);
        if(request.encounterChoice->kind==EncounterChoiceKind::Resources) {
            auto unaffordable=request;unaffordable.encounterChoice->cards={28,0,0,0,0};
            check(!turn.apply(unaffordable,actor,state,reserve,topology,setup,error)&&wire(state)==match&&wire(turn)==serialized,"Unaffordable payment is atomic");
        }
        apply(decoded,actor); ++decisions;
        MatchStateObserver observer;
        observer.observe(1,actor,previous,&previousTurn);
        observer.observe(1,actor,state,&turn);
        ResourceHand handDelta{};
        for(int resource=0;resource<5;++resource) handDelta[resource]=state.privateHand(actor)->at(resource)-previous.privateHand(actor)->at(resource);
        if(handDelta!=ResourceHand{}) check(!observer.resources().empty() && observer.resources().front().delta==handDelta,"Owner sees exact encounter hand changes");
        const auto activityCount=observer.activity().size(), resourceCount=observer.resources().size();
        const auto latest=observer.activity().empty()?std::string{}:observer.activity().front().description;
        observer.observe(1,actor,state,&turn);
        check(observer.activity().size()==activityCount && observer.resources().size()==resourceCount
            && (observer.activity().empty() || observer.activity().front().description==latest),"Observer deduplicates repeated authoritative revision");
        if(request.encounterChoice->kind==EncounterChoiceKind::Resource && request.encounterChoice->value>=0) {
            check(turn.encounter().history.back().value==-2,"Exact selected reward stays out of public history");
            auto leaked=turn;FlightTestAccess::encounter(leaked).history.back().value=request.encounterChoice->value;
            bool rejected=false;
            try {std::istringstream stream(wire(leaked));MatchTurnController::read(stream,state);} catch(...) {rejected=true;}
            check(rejected,"Snapshot rejects unredacted private resource selection");
        }
        if(const auto& combat=turn.encounter().history.back().combat;combat) {
            const auto expected=rollCombat(combatStream.random(),combat->pilot,combat->adversary,combat->active.cannons,combat->active.scientist,combat->opposing.cannons,combat->opposing.scientist);
            check(*combat==expected,"Each combat role consumes its own fresh host shake");
        }
        check(!turn.apply(request,actor,state,reserve,topology,setup,error),"Repeated choice cannot replay reward");
        if(turn.encounter().choosingInitial()) {
            check(state.players()==before.players(),"No consequences until both initial choices committed");
            check(turn.encounter().history.back().outcome=="Initial choice committed.","No branch spoiler during shared commitment");
        }
        std::istringstream ds(wire(state));auto remote=StartingColonyDraft::read(ds,board,state.plan(),state.order(),settings);
        std::istringstream ts(wire(turn));auto replica=MatchTurnController::read(ts,remote);
        check(replica.validFlightSnapshot(remote,topology,setup),"Encounter public Flight invariants");
        check(replica.extends(previousTurn,remote,previous),"Encounter extends previous committed snapshot card="+std::to_string(card));
        check(replica.extends(oldTurn,remote,before),"Skipped encounter snapshot recovery");
        check(turn.flight().result==flight,"Combat never changes original Flight shake");
        int cards=handSize(reserve.supply());for(int id:state.order()) cards+=state.players().at(id).resourceCount;
        int beforeCards=handSize(oldTurn.supply());for(int id:state.order()) beforeCards+=before.players().at(id).resourceCount;
        check(cards==beforeCards,"Encounter conserves physical resources");
        if(decisions>40) throw std::runtime_error("Encounter failed to terminate");
    }
    check(turn.flight().encounter==EncounterState::Complete&&turn.flight().result->baseSpeed==3,"Complete resumes original base speed 3");
    for(const auto& record:turn.encounter().history) for(const auto& d:record.effects) if(d.restrictedShip)
        check(turn.encounterRestricted(d.restrictedShip),"Stable ship restriction");
    if(card==8) check(turn.encounter().actors==state.order(),"Global effect applies exactly once to each player");
    for(const auto& record:turn.encounter().history) if(record.combat)
        check(record.combat->adversary==encounterNeighbor(state.order(),record.combat->pilot,count==2?-1:-2)
            && record.combat->adversary!=record.combat->pilot,"Separate pilot/adversary combat roles, including two-seat fallback");
    auto forged=turn; auto& history=FlightTestAccess::encounter(forged).history;history.front().value=99;
    bool rejected=false;try {std::istringstream stream(wire(forged));MatchTurnController::read(stream,state);} catch(...) {rejected=true;}
    check(rejected,"Forged previously resolved branch rejected");
}
void edgeCases(const board::BoardDefinition& board,const ResolvedMatchSetup& setup) {
    board::BoardTopology topology(board);
    for(int card:{3,4,5,6,7,8}) {
        HostResourceReserve reserve(2,734); auto settings=config();
        if(card==4) {settings.startingBoosters=6;settings.startingCannons=6;settings.startingFreightPods=5;}
        auto state=ready(board,2,reserve,settings); MatchTurnController turn(state,cardSeed(card),reserve.supply());std::string error;
        const auto act=[&](TurnRequest r){check(turn.apply(r,turn.decisionPlayer(),state,reserve,topology,setup,error),error);};
        if(card==5) {
            FlightTestAccess::players(state).at(turn.pilot1()).fameMedalPieces=0;
            PlanetLiberation medal;medal.player=turn.pilot1();FlightTestAccess::liberations(state)[{0,0}]=medal;
        }
        if(card==6) FlightTestAccess::scientist(state,turn.pilot1());
        if(card==8) for(auto& [id,p]:FlightTestAccess::players(state)) p.equipment={};
        act({TurnAction::Roll});act({TurnAction::FinishTradeAndBuild});
        if(card==3) {auto available=reserve.supply();reserve.takeSupply(available);}
        act({TurnAction::ShakeMothership});
        if(card==8) check(turn.encounter().complete && turn.encounter().actors.empty(),"Unaffected global players receive no mandatory controls");
        if(card!=8) act(encounterTestRequest(turn,state,1));
        if(card==3||card==4) check(turn.encounterChoices(state)==std::vector<std::pair<int,std::string>>{{-1,"Continue - no eligible choice"}},"Empty supply/capped equipment gives a forced continuation");
        const auto baseFlight=turn.flight().result;
        bool sawScientist=false;
        while(turn.encounter().active()) {
            act(encounterTestRequest(turn,state));
            if(const auto& c=turn.encounter().history.back().combat;c) {check(c->active.scientist==2,"Live combat includes Scientist virtual cannons");sawScientist=true;}
        }
        if(card==5) check(state.players().at(turn.pilot1()).fameMedalPieces==0&&state.boardState().liberationVictoryPoints(turn.pilot1())==1,"Fame floor preserves permanent liberation VP");
        if(card==6) check(sawScientist&&FriendshipCardRules::cannonBonus(state.boardState(),turn.pilot1())==2,"Physical consequences preserve virtual upgrades");
        if(card==7) {
            const auto id=state.boardState().ships().begin()->first;const auto ship=*state.boardState().findShip(id);
            TurnRequest move{TurnAction::MoveShip};move.shipMove=ShipMoveRequest{id,{FlightRules(topology,setup).nextSteps(ship.position).front()}};
            check(!turn.apply(move,ship.ownerPlayerId,state,reserve,topology,setup,error)&&state.boardState().findShip(id)->position==ship.position,"Restriction does not move or delete ship");
            act({TurnAction::FinishFlight});
            // Use normal next-turn production, including mandatory discard/theft responses.
            act({TurnAction::Roll});
            while(!turn.pendingDiscards().empty()) {
                const auto [id,n]=*turn.pendingDiscards().begin();TurnRequest r{TurnAction::Discard};int left=n;
                for(int i=0;i<5;++i) {r.discard[i]=std::min(left,state.privateHand(id)->at(i));left-=r.discard[i];}
                check(turn.apply(r,id,state,reserve,topology,setup,error),error);
            }
            if(turn.step()==ProductionStep::Steal) {TurnRequest r{TurnAction::Steal};for(int other:state.order())if(other!=turn.pilot1()&&state.players().at(other).resourceCount)r.target=other;act(r);}
            act({TurnAction::FinishTradeAndBuild});check(!turn.encounterRestricted(id),"Restriction clears at next Flight");
        }
        else check(turn.flight().result==baseFlight,"Consequences preserve original shake");
    }
    for(int missing:{1,2,3}) {
        HostResourceReserve reserve(5,734);auto state=ready(board,5,reserve);MatchTurnController turn(state,cardSeed(1),reserve.supply());std::string error;
        for(auto it=FlightTestAccess::ships(state).begin();it!=FlightTestAccess::ships(state).end();) {
            if((missing&1&&it->second.ownerPlayerId==turn.pilot1())||(missing&2&&it->second.ownerPlayerId==turn.pilot2())) it=FlightTestAccess::ships(state).erase(it);else ++it;
        }
        const auto act=[&](TurnRequest r){check(turn.apply(r,turn.decisionPlayer(),state,reserve,topology,setup,error),error);};
        act({TurnAction::Roll});while(turn.phase()==TurnPhase::TradeAndBuild)act({TurnAction::FinishTradeAndBuild});
        if(missing==3) {check(!turn.shakeRequired(state),"Neither pilot has ships: no shake required");act({TurnAction::FinishFlight});}
        else {act({TurnAction::ShakeMothership});check(turn.encounter().pilots==std::vector<int>{missing==1?turn.pilot2():turn.pilot1()},"Only eligible pilot participates");resolveTestEncounter(turn,state,reserve,topology,setup);}
    }
    // Victory is checked during Pilot 1's effect, before Pilot 2's result can apply.
    for(int count:{2,5}) {
        HostResourceReserve reserve(count,734);auto settings=config();settings.victoryPointsToWin=5;
        auto state=ready(board,count,reserve,settings);
        FlightTestAccess::players(state).at(state.order().front()).fameMedalPieces=5;
        MatchTurnController turn(state,cardSeed(1),reserve.supply());std::string error;
        const auto act=[&](TurnRequest r){check(turn.apply(r,turn.decisionPlayer(),state,reserve,topology,setup,error),error);};
        act({TurnAction::Roll});while(turn.phase()==TurnPhase::TradeAndBuild)act({TurnAction::FinishTradeAndBuild});act({TurnAction::ShakeMothership});
        const int first=turn.pilot1();act(encounterTestRequest(turn,state,1));
        if(count==5) act(encounterTestRequest(turn,state,1));
        check(turn.winner(state)==first,"Encounter fame wins through configured target");
        check(!turn.automaticAction(state),"Victory stops automatic advancement");
        const auto unchanged=wire(turn);
        check(!turn.apply(TurnRequest{TurnAction::FinishFlight},turn.decisionPlayer(),state,reserve,topology,setup,error)&&wire(turn)==unchanged,"No decisions after victory");
    }
}

}
int main(int argc,char** argv) {
    try {
        check(argc==3,"Expected board and catalog paths"); model();
        const auto board=board::BoardSerializer::load(argv[1]);const auto catalog=SectorCatalogLoader::load(argv[2]);
        const auto setup=generateMatchSetup(board,catalog,42);
        edgeCases(board,setup);
        for(int count:{2,3,4,5,6}) for(int card=1;card<=10;++card) for(int answer:{0,1,2}) {
            std::cout<<"case "<<count<<' '<<card<<' '<<answer<<std::endl;scenario(board,setup,count,card,answer);
        }
        std::cout<<"Encounter tests passed\n"; return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
