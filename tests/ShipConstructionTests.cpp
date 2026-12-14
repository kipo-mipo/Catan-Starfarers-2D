#include "EncounterTestSupport.hpp"
#include "MatchTurnController.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

// Deliberately isolated fixture access: no removal, movement or new ports are
// exposed as gameplay APIs just to exercise future capacity/identity behavior.
struct ShipConstructionTestAccess
{
    static BoardState& board(StartingColonyDraft& state) { return state.board_; }
    static void port(BoardState& board, board::VertexCoord node, int owner) { board.settlements_[node] = {owner,SettlementType::Spaceport}; }
    static void colony(BoardState& board, board::VertexCoord node, int owner) { board.settlements_[node] = {owner,SettlementType::Colony}; }
    static void add(BoardState& board, int owner, ShipType type, board::VertexCoord node) { board.addShip(owner,type,node); }
    static void remove(BoardState& board, std::uint32_t id) { board.ships_.erase(id); }
    static void station(BoardState& board, int owner, int dock)
    {
        Ship retired{static_cast<std::uint32_t>(10 + dock), owner, ShipType::Trade, {100,100}};
        board.tradeStations_.emplace(TradeStationDock{{100,100},dock}, TradeStation{retired,"Merchants",1,100u + dock,5});
    }
    static void next(BoardState& board, std::uint32_t id) { board.nextShipId_ = id; }
};
namespace
{
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class T> std::string wire(const T& value) { std::ostringstream out; value.write(out); return out.str(); }
std::string changeField(const std::string& wire, std::size_t index, const std::string& value)
{
    std::istringstream in(wire); std::ostringstream out; std::string field; std::size_t i=0;
    while(in>>field) { if(i) out << ' '; out << (i==index?value:field); ++i; }
    check(index<i,"Snapshot test field exists"); return out.str();
}
template<class F> void rejects(F action, const char* message)
{
    bool rejected = false; try { action(); } catch (const std::exception&) { rejected = true; }
    check(rejected,message);
}
GameSettings settings()
{
    GameSettings result; result.startingPlacementMode = StartingPlacementMode::CustomRounds;
    result.customStartingPlacementRounds = 1;
    result.startingOre = result.startingFuel = result.startingCarbon = result.startingFood = result.startingGoods = 2;
    return result;
}
StartingColonyDraft ready(const board::BoardDefinition& board, std::vector<int> order, HostResourceReserve& reserve, GameSettings config)
{
    auto plan = calculateStartingPlacementPlan(board,config,static_cast<int>(order.size()));
    StartingColonyDraft state(board,plan,order,config); std::string error;
    for (auto node : plan.sites)
    {
        if (state.complete()) break;
        check(state.place(state.activePlayer(),node,error),"Place colony");
    }
    for (int id : order)
    {
        bool placed = false;
        for (const auto& [node,s] : state.boardState().settlements())
            if (s.ownerPlayerId == id && state.upgradeStartingSpaceport(id,node,error)) { placed = true; break; }
        check(placed,"Choose spaceport");
    }
    for (int id : order) check(state.deployStartingShip(id,ShipType::Trade,state.legalLaunchSites(id).front(),error),"Starting trade ship");
    for (int id : order)
    {
        bool chosen = false;
        for (int i=0;i<3;++i) if (state.chooseStartingBonus(id,static_cast<ShipUpgrade>(i),error)) { chosen = true; break; }
        if (!chosen) check(state.chooseStartingBonus(id,{},error),"Skip bonus");
    }
    check(state.dealStartingResources(reserve,error),"Deal starting hand"); return state;
}
std::uint32_t rollSeed()
{
    for (std::uint32_t seed=0;;++seed)
    {
        std::mt19937 rng(seed ^ 0x44494345u); std::uniform_int_distribution<int> die(1,6);
        const int a=die(rng), b=die(rng); if (a+b==6) return seed;
    }
}
TurnRequest build(ShipType type, board::VertexCoord node)
{ TurnRequest result{TurnAction::BuildShip}; result.shipBuild = ShipBuildRequest{type,node}; return result; }
void conservation(const StartingColonyDraft& state, const HostResourceReserve& reserve)
{
    auto total = reserve.supply();
    for (auto card : reserve.remaining()) ++total[static_cast<int>(card)];
    for (int id : state.order()) for (int i=0;i<5;++i) total[i] += state.privateHand(id)->at(i);
    for (int n : total) check(n == (state.order().size()<=4 ? 20 : 28),"Physical cards conserved");
}
void geometryAndStock(const board::BoardDefinition& definition)
{
    check(shipConstructionCost(ShipType::Colony)==ResourceHand{1,1,1,1,0},"Colony cost");
    check(shipConstructionCost(ShipType::Trade)==ResourceHand{1,1,0,0,2},"Trade cost");
    rejects([] { shipConstructionCost(static_cast<ShipType>(99)); },"Invalid cost type");
    const board::BoardTopology topology(definition); LaunchSiteMap geometry;
    for (const auto& node : topology.nodes()) geometry[node.coord]=spaceportLaunchSites(definition,topology,node.coord);
    const auto sites=calculateStartingPlacementPlan(definition,{},2).sites;
    BoardState board;
    for (auto port : {sites.front(),sites.back()}) ShipConstructionTestAccess::port(board,port,4);
    const auto open=legalShipConstructionSites(board,4,geometry);
    check(open.size()==4 && std::adjacent_find(open.begin(),open.end())==open.end(),"Multiple ports deduplicate sites");
    check(legalShipConstructionSites(board,2,geometry).empty(),"Cannot use another player's ports");
    for (auto port : sites)
    {
        auto changed=definition;
        for (auto& sector : changed.sectors) sector.type=board::SectorType::OneStar;
        check(spaceportLaunchSites(changed,board::BoardTopology(changed),port)==geometry.at(port),"Geometry supports nonstarting systems");
        changed.connections.push_back({board::ConnectionType::Wormhole,port,topology.nodes().back().coord});
        check(spaceportLaunchSites(changed,board::BoardTopology(changed),port)==geometry.at(port),"Wormhole ignored");
        check(geometry.at(port).size()==2,"Two outward neighbors");
        for (auto launch : geometry.at(port))
        {
            check(topology.findEdge({port,launch})!=nullptr,"Ordinary adjacency");
            for (const auto& sector : definition.sectors) check(launch!=sector.node,"Center excluded");
        }
    }
    ShipConstructionTestAccess::add(board,4,ShipType::Colony,open[0]);
    check(board.shipCount(4)==1 && availableColonyPieces(board,4)==6,"Starting transport and cargo counted");
    ShipConstructionTestAccess::add(board,4,ShipType::Trade,open[1]);
    check(shipStockRejection(ShipType::Colony,board,4).empty(),"Two mixed ships leave capacity");
    ShipConstructionTestAccess::add(board,4,ShipType::Trade,open[2]);
    check(!shipStockRejection(ShipType::Colony,board,4).empty() && !shipStockRejection(ShipType::Trade,board,4).empty(),"Shared transport cap");
    const auto next=board.nextShipId(); ShipConstructionTestAccess::remove(board,next-1);
    ShipConstructionTestAccess::add(board,4,ShipType::Trade,open[2]);
    check(board.findShip(next) && !board.findShip(next-1),"Removal cannot reuse issued ID");
    ShipConstructionTestAccess::colony(board,open[3],4);
    check(legalShipConstructionSites(board,4,geometry).empty(),"All occupied sites excluded");
    ShipConstructionTestAccess::remove(board,1);
    for (int dock = 0; dock < 5; ++dock) ShipConstructionTestAccess::station(board,4,dock);
    check(!shipStockRejection(ShipType::Trade,board,4).empty(),"Completed stations share cargo stock");
    for(int i=0;i<9;++i) ShipConstructionTestAccess::colony(board,{100+i,100},4);
    check(availableColonyPieces(board,4)==0 && shipStockRejection(ShipType::Colony,board,4)=="No colony piece available.","Custom setup above stock saturates availability");
    ShipConstructionTestAccess::next(board,std::numeric_limits<std::uint32_t>::max());
    rejects([&] { ShipConstructionTestAccess::add(board,4,ShipType::Trade,open[0]); },"Identity overflow rejected");
}
void transactions(const board::BoardDefinition& definition, const ResolvedMatchSetup& setup)
{
    const board::BoardTopology topology(definition);
    for (auto order : {std::vector<int>{4,2},std::vector<int>{4,2,6,1,5},std::vector<int>{4,2,6,1,5,3}})
    {
        const auto config=settings(); HostResourceReserve reserve(static_cast<int>(order.size()),734);
        auto state=ready(definition,order,reserve,config); MatchTurnController turn(state,rollSeed(),reserve.supply()); std::string error;
        const auto apply=[&](TurnRequest request,int actor) { return turn.apply(request,actor,state,reserve,topology,setup,error); };
        const auto reject=[&](TurnRequest request,int actor) {
            const auto before=wire(state), beforeTurn=wire(turn); const auto supply=reserve.supply(), hand=*state.privateHand(order.front());
            const auto deck=reserve.remaining();
            check(!apply(request,actor),"Reject illegal construction");
            check(wire(state)==before && wire(turn)==beforeTurn && reserve.supply()==supply && reserve.remaining()==deck
                && *state.privateHand(order.front())==hand,"Rejection atomic including allocator");
        };
        const auto firstSite=state.constructionSites(order.front()).front();
        reject(build(ShipType::Colony,firstSite),order.front());
        check(apply({TurnAction::Roll},turn.pilot1()),"Roll fixture");
        const auto previous=state; const auto previousTurn=turn;
        const auto starting=state.boardState().ships(); const auto settlements=state.boardState().settlements(); const auto bonuses=state.bonusPool();
        const int pilots=order.size()>=5?2:1;
        for(int p=0;p<pilots;++p)
        {
            const int actor=turn.decisionPlayer(); const auto sites=state.constructionSites(actor);
            check(!sites.empty() && state.legalLaunchSites(actor).empty(),"Gameplay bypasses starting one-ship restriction");
            const auto type=p ? ShipType::Trade : ShipType::Colony;
            reject(build(type,sites.front()),99); reject(build(type,sites.front()),actor==4?2:4);
            reject(build(static_cast<ShipType>(99),sites.front()),actor);
            reject(build(type,{2147483647,0}),actor);
            reject(build(type,settlements.begin()->first),actor);
            reject(build(type,starting.begin()->second.position),actor);
            for(int other : order) if(other!=actor && !state.constructionSites(other).empty())
                reject(build(type,state.constructionSites(other).front()),actor);
            const auto hand=*state.privateHand(actor), supply=reserve.supply(); const auto deck=reserve.remaining();
            const auto equipment=state.players().at(actor).equipment; const int points=state.setupVictoryPoints(actor);
            const auto id=state.boardState().nextShipId(), revision=static_cast<std::uint32_t>(state.revision());
            check(apply(build(type,sites.front()),actor),"Construct ship");
            const auto cost=shipConstructionCost(type);
            for(int i=0;i<5;++i) check(state.privateHand(actor)->at(i)==hand[i]-cost[i] && reserve.supply()[i]==supply[i]+cost[i],"Exact ordinary payment");
            check(reserve.remaining()==deck && state.bonusPool()==bonuses && state.players().at(actor).equipment==equipment
                && state.setupVictoryPoints(actor)==points && state.boardState().settlements()==settlements,"Build preserves unrelated state");
            const auto* ship=state.boardState().findShip(id);
            check(ship && ship->position==sites.front() && ship->ownerPlayerId==actor && ship->type==type
                && ship->builtTurn==1 && ship->builtRevision==revision+1 && state.revision()==revision+1,"Stable host identity and construction metadata");
            check(turn.phase()==TurnPhase::TradeAndBuild && turn.decisionPlayer()==actor,"Build does not advance phase");
            reject(build(type,sites.front()),actor); conservation(state,reserve);
            TurnRequest trade{TurnAction::TradeWithSupply}; trade.trade=SupplyTrade{ResourceCard::Goods,ResourceCard::Fuel};
            if (state.privateHand(actor)->at(4)>=2) check(apply(trade,actor),"Trade after ship");
            TurnRequest upgrade{TurnAction::BuyMothershipUpgrade}; upgrade.upgrade=ShipUpgrade::Booster;
            if(state.privateHand(actor)->at(1)>=2) check(apply(upgrade,actor),"Upgrade after ship");
            check(apply({TurnAction::FinishTradeAndBuild},actor),"Finish pilot opportunity");
        }
        for(const auto& [id,ship]:starting) check(*state.boardState().findShip(id)==ship,"Starting identity unchanged");
        std::istringstream draftWire(wire(state)); auto replica=StartingColonyDraft::read(draftWire,definition,state.plan(),order,config);
        std::istringstream turnWire(wire(turn)); auto remoteTurn=MatchTurnController::read(turnWire,replica);
        check(replica.boardState()==state.boardState() && remoteTurn.extends(previousTurn,replica,previous),"Skipped construction snapshots recover together");
        check(!previous.extends(replica),"Old snapshots cannot overwrite ships");
        const auto decode=[&](const std::string& data) {
            std::istringstream input(data); return StartingColonyDraft::read(input,definition,state.plan(),order,config);
        };
        const std::size_t firstShip=8+order.size()+4*state.boardState().settlements().size();
        const std::size_t built=firstShip+9*order.size();
        const auto data=wire(state);
        // Forge a transfer between active pilots while keeping the global hand
        // total unchanged. Construction must charge its owner's public count.
        if(order.size()>=5)
        {
            const std::size_t playersField=firstShip+9*state.boardState().ships().size()+1+1+order.size()+2+3;
            auto unpaid=changeField(data,playersField+3,std::to_string(previous.players().at(order[0]).resourceCount));
            const int added=previous.players().at(order[0]).resourceCount-state.players().at(order[0]).resourceCount;
            const int secondCount=state.players().at(order[3]).resourceCount-added;
            if(secondCount>=0)
            {
                unpaid=changeField(unpaid,playersField+5*3+3,std::to_string(secondCount));
                auto wrongPayer=decode(unpaid);
                check(!remoteTurn.extends(previousTurn,wrongPayer,previous),"Cannot charge another pilot for construction");
            }
        }
        for(const auto& [offset,value]:std::vector<std::pair<int,std::string>>{
            {0,"0"},{0,"1"},{1,"99"},{2,"99"},{3,"999999"},{5,"0"},{6,"1"},
            {6,std::to_string(state.revision()+1)}})
            rejects([&] { decode(changeField(data,built+offset,value)); },"Forged ship snapshot rejected");
        auto collision=changeField(data,built+3,std::to_string(starting.begin()->second.position.x));
        collision=changeField(collision,built+4,std::to_string(starting.begin()->second.position.y));
        rejects([&] { decode(collision); },"Duplicate occupancy snapshot rejected");
        // Either cargo type is individually valid here, but an accepted identity
        // cannot change cargo in a later or duplicate snapshot.
        auto changed=decode(changeField(data,built+2,"1"));
        check(!changed.extends(replica),"Previously accepted ship type cannot change");
        auto futureData=data;
        for(std::size_t i=order.size();i<state.boardState().ships().size();++i)
            futureData=changeField(futureData,firstShip+9*i+5,"1000000");
        auto future=decode(futureData);
        rejects([&] { std::istringstream in(wire(turn)); MatchTurnController::read(in,future); },"Turn validates construction time");
        auto freeShips=wire(turn);
        const auto counters=freeShips.find(" TX ")+4;
        const auto afterCounters=freeShips.find(' ',freeShips.find(' ',counters)+1);
        freeShips.replace(counters,afterCounters-counters,"0 0");
        rejects([&] { std::istringstream in(freeShips); MatchTurnController::read(in,replica); },"No ships without construction transactions");
        check(replica.applyPrivateHand(order.front(),*state.privateHand(order.front())) && !replica.privateHand(order.back()),"Only recipient has exact hand");
        const auto frozen=state.boardState();
        check(apply({TurnAction::ShakeMothership},turn.pilot1()),"Shake flight");
        resolveTestEncounter(turn,state,reserve,topology,setup);
        for(int p=0;p<pilots;++p) check(apply({TurnAction::FinishFlight},turn.decisionPlayer()),"Skip flight");
        check(state.boardState()==frozen,"No movement across turns");
        conservation(state,reserve);
    }
    // Future fixture: a second owned port permits repeated builds in one
    // opportunity. This does not add a spaceport-construction gameplay action.
    auto config=settings(); HostResourceReserve reserve(2,734); auto state=ready(definition,{4,2},reserve,config);
    MatchTurnController turn(state,rollSeed(),reserve.supply()); std::string error;
    check(turn.apply({TurnAction::Roll},4,state,reserve,topology,setup,error),"Repeated fixture roll");
    const auto port=state.plan().sites.back(); ShipConstructionTestAccess::port(ShipConstructionTestAccess::board(state),port,4);
    const auto old=state.boardState().nextShipId();
    for(auto type:{ShipType::Colony,ShipType::Trade})
        check(turn.apply(build(type,state.constructionSites(4).back()),4,state,reserve,topology,setup,error),"Multiple builds one opportunity");
    check(state.boardState().shipCount(4)==3 && state.boardState().nextShipId()==old+2,"Starting ship uses transport capacity");
    const auto before=wire(state); const auto hand=*state.privateHand(4); const auto supply=reserve.supply();
    check(!turn.apply(build(ShipType::Trade,{}),4,state,reserve,topology,setup,error) && wire(state)==before
        && *state.privateHand(4)==hand && reserve.supply()==supply,"Fourth ship rejected without payment");
}
void unavailableResources(const board::BoardDefinition& definition,const ResolvedMatchSetup& setup)
{
    // Exact resource shortages, with all other prerequisites satisfied.
    const board::BoardTopology topology(definition);
    for(auto type:{ShipType::Colony,ShipType::Trade})
    {
        const auto cost=shipConstructionCost(type);
        for(int i=0;i<5;++i) if(cost[i])
        {
            auto hand=cost; --hand[i];
            HostResourceReserve reserve(2,734); auto state=ready(definition,{4,2},reserve,settings());
            const auto node=state.constructionSites(4).front();
            check(state.constructionRejection(4,{type,node},hand).find(resourceName(static_cast<ResourceCard>(i)))!=std::string::npos,"Shortage names exact resource");
        }
    }
    // A real poor hand follows the same atomic controller path.
    auto config=settings(); config.startingOre=config.startingFuel=config.startingCarbon=config.startingFood=config.startingGoods=0;
    HostResourceReserve reserve(2,734); auto state=ready(definition,{4,2},reserve,config);
    MatchTurnController turn(state,rollSeed(),reserve.supply()); std::string error;
    check(turn.apply({TurnAction::Roll},4,state,reserve,topology,setup,error),"Poor fixture roll");
    int rejected=0;
    for(auto type:{ShipType::Colony,ShipType::Trade})
    {
        const auto request=build(type,state.constructionSites(4).front());
        if(state.constructionRejection(4,*request.shipBuild,*state.privateHand(4)).empty()) continue;
        const auto before=wire(state), beforeTurn=wire(turn); const auto supply=reserve.supply(), hand=*state.privateHand(4);
        const auto deck=reserve.remaining();
        check(!turn.apply(request,4,state,reserve,topology,setup,error) && wire(state)==before && wire(turn)==beforeTurn
            && reserve.supply()==supply && reserve.remaining()==deck && *state.privateHand(4)==hand,"Unaffordable build atomic"); ++rejected;
    }
    check(rejected>0,"Poor fixture tests resource rejection");
    // Six starting systems provide eighteen sites, allowing nine settlements
    // each without changing the checked-in board/catalog or setup rules.
    auto custom=definition; int starting=0;
    for(auto& sector:custom.sectors)
    {
        if(starting==6) { sector.type=board::SectorType::OneStar; sector.tag.reset(); continue; }
        sector.type=board::SectorType::StartingPlanet; sector.tag=board::StartingTags[starting++];
    }
    config=settings(); config.customStartingPlacementRounds=9;
    HostResourceReserve customReserve(2,734); auto customState=ready(custom,{4,2},customReserve,config);
    std::istringstream input(wire(customState)); auto received=StartingColonyDraft::read(input,custom,customState.plan(),customState.order(),config);
    check(received.phase()==MatchSetupPhase::ReadyForFirstTurn && availableColonyPieces(received.boardState(),4)==0,"High custom setup remains valid");
    MatchTurnController customTurn(customState,rollSeed(),customReserve.supply());
    const ResolvedMatchSetup emptyProduction{};
    check(customTurn.apply({TurnAction::Roll},4,customState,customReserve,board::BoardTopology(custom),emptyProduction,error),"Custom roll");
    const auto before=wire(customState); const auto supply=customReserve.supply(), hand=*customState.privateHand(4);
    check(!customTurn.apply(build(ShipType::Colony,customState.constructionSites(4).front()),4,customState,customReserve,
        board::BoardTopology(custom),emptyProduction,error) && error=="No colony piece available."
        && wire(customState)==before && customReserve.supply()==supply && *customState.privateHand(4)==hand,"Custom stock rejection atomic");
}
TurnRequest port(board::VertexCoord node)
{
    TurnRequest request{TurnAction::BuildSpaceport};
    request.spaceportBuild = SpaceportBuildRequest{node};
    return request;
}
void paidPorts(const board::BoardDefinition& definition, ResolvedMatchSetup setup)
{
    const board::BoardTopology topology(definition);
    for (auto& sector : setup.sectors) for (auto& planet : sector.planets) planet.disc.content = ProductionDisc{{2}};
    for (int count : {2, 5, 6})
    {
        std::vector<int> order{4,2,1,6,5,3}; order.resize(count);
        auto config = settings();
        config.customStartingPlacementRounds = count == 2 ? 6 : 2;
        config.startingCarbon = count == 2 ? 6 : count == 5 ? 3 : 2;
        config.startingFood = count == 2 ? 5 : 2;
        HostResourceReserve reserve(count, 734);
        auto state = ready(definition, order, reserve, config);
        MatchTurnController turn(state, rollSeed(), reserve.supply());
        const auto initial = state;
        const auto unrolled = turn;
        std::string error;
        const auto apply = [&](TurnRequest r, int actor) { return turn.apply(r, actor, state, reserve, topology, setup, error); };
        const auto reject = [&](TurnRequest request, int actor) {
            const auto draft = wire(state), progress = wire(turn);
            const auto inventory = reserve;
            check(!apply(request, actor) && draft == wire(state) && progress == wire(turn)
                && reserve.supply() == inventory.supply() && reserve.remaining() == inventory.remaining(), "Atomic Spaceport rejection");
        };
        std::map<int, std::vector<board::VertexCoord>> colonies;
        for (const auto& [node,s] : state.boardState().settlements())
            if (s.type == SettlementType::Colony) colonies[s.ownerPlayerId].push_back(node);
        const int first = turn.pilot1();
        const auto node = colonies.at(first).front();
        reject(port(node),first);
        check(apply({TurnAction::Roll},first),"Roll before port");
        const auto rolled = turn;
        const auto before = state;
        reject(port(node),0); reject(port(node),order[1]); reject(port(colonies.at(order[1]).front()),first);
        reject(port({99999,99999}),first);
        for (const auto& [p,s] : initial.boardState().settlements())
            if (s.type == SettlementType::Spaceport && s.ownerPlayerId == first) reject(port(p),first);
        check(spaceportCost == ResourceHand{0,0,3,2,0}
            && !spaceportPurchaseRejection({node},first,state.boardState(),{1,1,2,2,1}).empty()
            && !spaceportPurchaseRejection({node},first,state.boardState(),{1,1,3,1,1}).empty(),"Carbon and Food both required");
        for (int actor : {first, turn.pilot2()})
        {
            if (!actor) continue;
            if (actor != first) {
                check(apply({TurnAction::FinishTradeAndBuild}, first) && turn.tradingPermission()==TradingPermission::SupplyOnly,
                    "Pilot 2 retains supply-only trading");
                reject(port(colonies.at(actor).front()),first);
            }
            if (count == 6 && state.privateHand(actor)->at(2) < 3)
            {
                TurnRequest trade{TurnAction::TradeWithSupply};
                trade.trade = SupplyTrade{ResourceCard::Goods,ResourceCard::Carbon};
                check(apply(trade,actor),"Trade to afford sixth-player port");
            }
            const auto site = colonies.at(actor).front();
            const auto supply = reserve.supply(), hand = *state.privateHand(actor);
            const auto deck = reserve.remaining();
            const auto revision = state.revision(), transactions = turn.transactionCount();
            const auto stock = availableColonyPieces(state.boardState(),actor);
            const int points = state.setupVictoryPoints(actor);
            const auto production = calculateProduction(topology,setup,state.boardState(),2);
            check(apply(port(site),actor),"Buy Spaceport");
            check(state.revision()==revision+1 && turn.transactionCount()==transactions+1 && state.paidUpgradeCount()==0
                && state.completedSpaceports()==count && availableShipyards(state.boardState(),actor)==1
                && state.setupVictoryPoints(actor)==points+1 && stock==availableColonyPieces(state.boardState(),actor)
                && reserve.remaining()==deck && turn.report()==rolled.report()
                && calculateProduction(topology,setup,state.boardState(),2)==production, "In-place upgrade, frozen Production and VP");
            for(int i=0;i<5;++i) check(reserve.supply()[i]==supply[i]+spaceportCost[i]
                && state.privateHand(actor)->at(i)==hand[i]-spaceportCost[i],"Five cards returned to supply");
            reject(port(site),actor);
            if (count==2)
            {
                check(apply(port(colonies.at(actor)[1]),actor) && !availableShipyards(state.boardState(),actor),"Second paid port in same opportunity");
                reject(port(colonies.at(actor)[2]),actor);
                check(!spaceportPurchaseRejection({colonies.at(actor)[2]},actor,state.boardState(),spaceportCost).empty(),"No fourth shipyard");
                const auto sites = state.constructionSites(actor);
                const auto launch = state.launchGeometry().at(site).front();
                check(std::find(sites.begin(),sites.end(),launch)!=sites.end() && apply(build(ShipType::Trade,launch),actor),
                    "Immediate new port launch");
            }
            conservation(state,reserve);
        }
        const auto decode = [&](std::string wire) {
            std::istringstream in(wire); return StartingColonyDraft::read(in,definition,state.plan(),order,config);
        };
        const auto replica = decode(wire(state));
        std::istringstream input(wire(turn)); const auto remote = MatchTurnController::read(input,replica);
        check(replica.boardState()==state.boardState() && remote.extends(rolled,replica,before)
            && remote.extends(unrolled,replica,initial) && remote.validFlightSnapshot(replica,topology,setup)
            && !before.extends(replica), "Skip roll, transactions, paid upgrades and new launch together");
        const auto data = wire(state);
        const auto index = static_cast<std::size_t>(std::count(data.begin(),data.end(),' ')) - 9;
        const auto& a = state.boardState().settlements().at(node);
        rejects([&] { decode(changeField(data,index,"1")); },"Missing upgrade record");
        rejects([&] { decode(changeField(data,index+3,"0")); },"Zero upgrade turn");
        rejects([&] { decode(changeField(data,index+4,"1")); },"Upgrade before setup");
        auto duplicate = changeField(data,index+1,std::to_string(node.x));
        duplicate = changeField(duplicate,index+2,std::to_string(node.y));
        duplicate = changeField(duplicate,index+5,std::to_string(node.x));
        duplicate = changeField(duplicate,index+6,std::to_string(node.y));
        rejects([&] { decode(duplicate); },"Duplicate Spaceport");
        check(a.upgrade.has_value(),"Upgrade attached to original node");
        auto wrongSupply = changeField(wire(turn),8,std::to_string(turn.supply()[0]+1));
        wrongSupply = changeField(wrongSupply,10,std::to_string(turn.supply()[2]-1));
        std::istringstream wrong(wrongSupply);
        rejects([&] { MatchTurnController::read(wrong,replica); }, "Cannot pay Ore instead of Carbon");
        for (const auto* count : {"-1", "3"})
            rejects([&] {
                std::istringstream forged(changeField(wire(turn),20,count));
                MatchTurnController::read(forged, replica);
            }, "Negative and excess reserve awards rejected");
    }
    auto config = settings(); config.customStartingPlacementRounds=3; config.startingCarbon=3; config.victoryPointsToWin=5;
    HostResourceReserve bank(2,734); auto state=ready(definition,{4,2},bank,config);
    MatchTurnController turn(state,rollSeed(),bank.supply()); std::string error;
    check(turn.apply({TurnAction::Roll},4,state,bank,topology,setup,error),"Victory roll");
    for(const auto& [node,s] : state.boardState().settlements()) if(s.ownerPlayerId==4 && s.type==SettlementType::Colony)
    {
        check(turn.apply(port(node),4,state,bank,topology,setup,error) && turn.winner(state)==4
            && !turn.apply({TurnAction::FinishTradeAndBuild},4,state,bank,topology,setup,error),"Spaceport wins at target and ends play");
        break;
    }
}
void wireShape()
{
    std::ostringstream packet; writeTurnRequest(packet,port({12,-8})); std::istringstream input(packet.str());
    check(readTurnRequest(input).spaceportBuild->colonyNode==board::VertexCoord{12,-8},"Spaceport intent round trip");
    for(auto type:{ShipType::Colony,ShipType::Trade})
    {
        std::ostringstream out; writeTurnRequest(out,build(type,{12,-8})); std::istringstream in(out.str());
        const auto result=readTurnRequest(in); check(result.shipBuild && result.shipBuild->type==type && result.shipBuild->launchNode==board::VertexCoord{12,-8},"Typed request roundtrip");
    }
    for(const char* data:{"7 0 0 0 0 0 0 -1 -1 -1 -1 0 0", "7 0 0 0 0 0 0 -1 -1 -1 2 0 0",
        "7 0 0 0 0 0 0 -1 -1 -1 0 0", "7 0 0 0 0 0 0 -1 -1 -1 0 0 0 extra",
        "7 0 0 0 0 0 0 -1 -1 -1 0 2147483648 0", "0 0 0 0 0 0 0 -1 -1 -1 0 0 0",
        "0 0 0 0 0 0 0 -1 -1 -1 -1 1 0", "7 0 1 0 0 0 0 -1 -1 -1 0 0 0"})
        rejects([&] { std::istringstream in(data); readTurnRequest(in); },"Malformed ship payload rejected");
}
}
int main(int argc,char** argv)
{
    try
    {
        check(argc==3,"Board/catalog arguments"); const auto board=board::BoardSerializer::load(argv[1]);
        auto setup=generateMatchSetup(board,SectorCatalogLoader::load(argv[2]),42);
        for(auto& sector:setup.sectors) for(auto& planet:sector.planets) planet.disc.content=IcePlanetDisc{1};
        paidPorts(board,setup);
        geometryAndStock(board); transactions(board,setup); unavailableResources(board,setup); wireShape();
        std::cout << "Ship construction tests passed\n"; return 0;
    }
    catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
