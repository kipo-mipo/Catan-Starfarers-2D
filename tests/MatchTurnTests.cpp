#include "EncounterTestSupport.hpp"
#include "MatchTurnController.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>

struct FlightTestAccess
{
    static void emptyHand(StartingColonyDraft& state,HostResourceReserve& reserve,int id)
    {
        reserve.returnSupply(state.privateHands_.at(id));
        state.privateHands_.at(id)={};
        state.players_.at(id).resourceCount=0;
    }
};

namespace
{
void check(bool b, const char* message) { if (!b) throw std::runtime_error(message); }
template<class T> std::string wire(const T& t) { std::ostringstream out; t.write(out); return out.str(); }
StartingColonyDraft ready(const board::BoardDefinition& board, int count, HostResourceReserve& reserve, GameSettings settings = {}, int rounds = 1)
{
    settings.startingPlacementMode = StartingPlacementMode::CustomRounds;
    settings.customStartingPlacementRounds = rounds;
    std::vector<int> order(count); std::iota(order.begin(), order.end(), 1);
    std::rotate(order.begin(), order.begin() + 1, order.end());
    const auto plan = calculateStartingPlacementPlan(board, settings, count);
    StartingColonyDraft state(board, plan, order, settings); std::string error;
    for (int i = 0; i < plan.totalPlacements; ++i) check(state.place(state.activePlayer(), plan.sites[i], error), "Setup colonies");
    for (int id : order)
    {
        bool done = false;
        for (const auto& [node, s] : state.boardState().settlements())
            if (s.ownerPlayerId == id && state.upgradeStartingSpaceport(id, node, error)) { done = true; break; }
        check(done, "Setup spaceports");
    }
    for (int id : order) check(state.deployStartingShip(id, ShipType::Trade, state.legalLaunchSites(id).front(), error), "Setup ship");
    for (int id : order)
    {
        bool done = false;
        for (int t = 0; t < 3; ++t) if (state.chooseStartingBonus(id, static_cast<ShipUpgrade>(t), error)) { done = true; break; }
        if (!done) check(state.chooseStartingBonus(id, {}, error), "Setup skip");
    }
    check(state.dealStartingResources(reserve, error), "Starting deal"); return state;
}
void conserved(const StartingColonyDraft& state, const HostResourceReserve& reserve)
{
    ResourceHand total = reserve.supply();
    for (auto card : reserve.remaining()) ++total[static_cast<int>(card)];
    for (int id : state.order())
    {
        check(handSize(*state.privateHand(id)) == state.players().at(id).resourceCount, "Public hand count");
        for (int i = 0; i < 5; ++i) total[i] += state.privateHand(id)->at(i);
    }
    for (int n : total) check(n == (state.order().size() <= 4 ? 20 : 28), "Physical inventory conservation");
}
ResourceHand discardFrom(const ResourceHand& hand, int count)
{
    ResourceHand result{};
    for (int i = 0; i < 5; ++i) { result[i] = std::min(count, hand[i]); count -= result[i]; }
    return result;
}
std::uint32_t seedFor(int total)
{
    for (std::uint32_t seed = 0; ; ++seed)
    {
        std::mt19937 rng(seed ^ 0x44494345u); std::uniform_int_distribution<int> die(1,6);
        const int first = die(rng), second = die(rng);
        if (first + second == total) return seed;
    }
}
void partialReserve(const board::BoardDefinition& board, ResolvedMatchSetup setup)
{
    for (int count : {2,4,5,6})
    {
        for (ResourceHand supply : {ResourceHand{3,12,12,12,12}, ResourceHand{3,8,1,0,6}, ResourceHand{0,0,0,0,0}})
        {
            HostResourceReserve bank(count, 743);
            const int tokens = static_cast<int>(bank.productionTokensRemaining());
            ResourceHand taken = bank.supply();
            for (int i=0;i<5;++i) taken[i] -= supply[i];
            bank.takeSupply(taken);
            while (bank.remaining().size()>1) bank.draw(1);
            const auto last = bank.remaining().back();
            for (int n : {2,3})
            {
                auto a = bank, b = bank;
                const auto cards = a.draw(n);
                check(cards == b.draw(n) && a.remaining() == b.remaining(), "Repeatable private shuffle");
                check(handSize(cards)==(handSize(supply) ? n : 1), "Draw across reserve boundary");
                auto refill = cards;
                --refill[static_cast<int>(last)];
                for (auto card : a.remaining()) ++refill[static_cast<int>(card)];
                for (int i=0;i<5;++i) check(refill[i]==std::min(supply[i],count<=4?8:10)
                    && refill[i]+a.supply()[i]==supply[i], "No invented cards in partial refill");
                while (handSize(a.draw(3))) {}
                check(a.draw(2)==ResourceHand{} && a.remaining().empty() && a.supply()==ResourceHand{}, "Empty draw terminates");
                a.returnSupply({0,0,1,0,0});
                check(a.draw(2)==ResourceHand{0,0,1,0,0} && !handSize(a.draw(1)), "Future draw can use returned card once");
                check(a.productionTokensRemaining()==tokens, "Resource exhaustion never spends number discs");
            }
        }
    }
    // Start with only two ordinary Fuel cards and choose a run without sevens.
    for(auto& sector:setup.sectors) for(auto& planet:sector.planets) planet.disc.content=IcePlanetDisc{1};
    GameSettings settings; settings.startingPlacementMode=StartingPlacementMode::CustomRounds; settings.customStartingPlacementRounds=1;
    settings.startingOre=settings.startingCarbon=settings.startingFood=settings.startingGoods=6;
    settings.startingFuel=5;
    HostResourceReserve reserve(2,73); auto state=ready(board,2,reserve,settings);
    const board::BoardTopology topology(board);
    std::uint32_t seed=0;
    for (;;++seed)
    {
        std::mt19937 dice(seed^0x44494345u);
        std::uniform_int_distribution<int> die(1,6);
        int n=0; for (;n<25;++n) { const int a=die(dice), b=die(dice); if(a+b==7) break; }
        if(n==25) break;
    }
    MatchTurnController turn(state,seed,reserve.supply()); std::string error;
    const auto act=[&](TurnRequest r) {
        if(!turn.apply(r,turn.decisionPlayer(),state,reserve,topology,setup,error)) throw std::runtime_error(error);
    };
    bool partial=false, empty=false;
    for(int n=0;n<25 && !empty;++n)
    {
        const auto old=state; const auto prev=turn;
        act({TurnAction::Roll});
        check(turn.phase()==TurnPhase::TradeAndBuild && turn.report().reserveRequested.at(turn.pilot1())==2,
            "Shortage always enters Trade & Build");
        std::istringstream in(wire(turn)); const auto replica=MatchTurnController::read(in,state);
        check(replica.report()==turn.report() && replica.extends(prev,state,old),"Production snapshot including empty awards");
        conserved(state,reserve);
        if (n == 0)
        {
            // Return two Goods and take one Fuel, leaving an odd refill.
            TurnRequest trade{TurnAction::TradeWithSupply};
            trade.trade = SupplyTrade{ResourceCard::Goods, ResourceCard::Fuel};
            act(trade);
        }
        partial |= turn.report().reserveCards.at(turn.pilot1()) == 1;
        empty=turn.report().reserveCards.at(turn.pilot1())==0;
        if(empty)
        {
            check(turn.report().shortages==ResourceHand{},"Empty reserve is separate from planetary shortages");
            auto forged=wire(turn);
            std::istringstream fields(forged); std::ostringstream changed; std::string token;
            const int offset=20+13*((turn.turnNumber()-1)%2);
            for(int i=0;fields>>token;++i) changed << (i==offset?"1":token) << ' ';
            bool rejected=false;
            try { std::istringstream bad(changed.str()); rejected=!MatchTurnController::read(bad,state).extends(prev,state,old); }
            catch(const std::exception&) { rejected=true; }
            check(rejected,"Empty deck cannot pay a forged award");
        }
        act({TurnAction::FinishTradeAndBuild}); act({TurnAction::ShakeMothership});
        resolveTestEncounter(turn,state,reserve,topology,setup);
        act({TurnAction::FinishFlight});
        conserved(state,reserve);
    }
    check(partial,"One of two reserve cards awarded during Production");
    check(empty,"All physical cards can enter hands without stalling Production");
}
void progression(const board::BoardDefinition& board, const ResolvedMatchSetup& setup)
{
    const board::BoardTopology topology(board);
    for (int count = 2; count <= 6; ++count)
    {
        HostResourceReserve reserve(count, 567); GameSettings settings;
        settings.startingPlacementMode = StartingPlacementMode::CustomRounds; settings.customStartingPlacementRounds = 1;
        settings.startingOre = 2; settings.startingFood = 2; settings.startingFuel = 1;
        auto state = ready(board, count, reserve, settings);
        const auto pieces = state.boardState(); const auto initial = state;
        MatchTurnController turn(state, seedFor(7), reserve.supply());
        check(turn.pilot1() == state.startingPlayer() && turn.turnNumber() == 1, "Correct setup handoff");
        auto repeated = turn; auto state2 = state; auto reserve2 = reserve;
        std::string error;
        check(!turn.apply(TurnAction::Roll, turn.pilot1() == 1 ? 2 : 1, 0, {}, state, reserve, topology, setup, error), "Wrong roller");
        check(turn.apply(TurnAction::Roll, turn.pilot1(), 0, {}, state, reserve, topology, setup, error), "Roll seven");
        check(repeated.apply(TurnAction::Roll, repeated.pilot1(), 0, {}, state2, reserve2, topology, setup, error)
            && wire(turn) == wire(repeated), "Seed repeats public dice");
        check(turn.total() == 7 && turn.report().claims.empty(), "No production on seven");
        check(turn.pendingDiscards().size() == static_cast<std::size_t>(count), "Eight cards require discards for every player");
        const auto rolled = wire(turn), stateWire = wire(state);
        check(!turn.apply(TurnAction::Roll, turn.pilot1(), 0, {}, state, reserve, topology, setup, error)
            && wire(turn) == rolled && wire(state) == stateWire, "Repeated roll atomic rejection");
        check(!turn.apply(TurnAction::FinishTradeAndBuild, turn.pilot1(), 0, {}, state, reserve, topology, setup, error), "Cannot bypass discards");
        check(!turn.apply(TurnAction::Steal, turn.pilot1(), state.order()[1], {}, state, reserve, topology, setup, error), "Cannot steal before discards");
        TurnRequest blockedTrade{TurnAction::TradeWithSupply}; blockedTrade.trade=SupplyTrade{ResourceCard::Ore,ResourceCard::Food};
        TurnRequest blockedBuy{TurnAction::BuyMothershipUpgrade}; blockedBuy.upgrade=ShipUpgrade::Freightpod;
        check(!turn.apply(blockedTrade,turn.pilot1(),state,reserve,topology,setup,error)
            && !turn.apply(blockedBuy,turn.pilot1(),state,reserve,topology,setup,error),"No transactions during unresolved discards");
        const auto discardOrder = state.order();
        for (int id : discardOrder)
        {
            check(turn.pendingDiscards().at(id) == 4, "Eight cards discard four");
            check(!turn.apply(TurnAction::Discard, id, 0, {28,0,0,0,0}, state, reserve, topology, setup, error), "Unavailable discard rejected");
            const auto chosen = discardFrom(*state.privateHand(id), 4);
            check(turn.apply(TurnAction::Discard, id, 0, chosen, state, reserve, topology, setup, error), "Own selected discard");
            check(!turn.apply(TurnAction::Discard, id, 0, chosen, state, reserve, topology, setup, error), "Discard once only");
            conserved(state,reserve);
        }
        check(turn.step() == ProductionStep::Steal, "All discards precede theft");
        TurnRequest tradeDuringSeven{TurnAction::TradeWithSupply}; tradeDuringSeven.trade=SupplyTrade{ResourceCard::Goods,ResourceCard::Ore};
        TurnRequest buyDuringSeven{TurnAction::BuyMothershipUpgrade}; buyDuringSeven.upgrade=ShipUpgrade::Booster;
        check(!turn.apply(tradeDuringSeven,turn.pilot1(),state,reserve,topology,setup,error)
            && !turn.apply(buyDuringSeven,turn.pilot1(),state,reserve,topology,setup,error),"No transactions during unresolved theft");
        check(!turn.apply(TurnAction::Steal, turn.pilot1(), turn.pilot1(), {}, state, reserve, topology, setup, error), "Cannot steal from self");
        check(!turn.apply(TurnAction::Steal, turn.pilot1(), 99, {}, state, reserve, topology, setup, error), "Unknown target");
        const int target = state.order()[1];
        const auto beforeTheft = state;
        const auto pending = turn;
        auto deck = reserve.remaining();
        auto prediction = reserve;
        const auto stolen = static_cast<int>(prediction.randomCard(*state.privateHand(target)));
        const auto supply = reserve.supply();
        check(turn.apply(TurnAction::Steal, turn.pilot1(), target, {}, state, reserve, topology, setup, error), "Host random theft");
        check(turn.phase() == TurnPhase::TradeAndBuild && turn.report().stolenFrom == target, "Seven complete");
        for (int id : state.order())
        {
            const int normal = id == turn.pilot1() || id == turn.pilot2() ? 2 : 0;
            check(turn.report().reserveCards.at(id) == normal + (id != turn.pilot1()), "Separate seven bonus and pilot entitlement");
        }
        // Theft uses the private RNG but cannot change the reserve order.
        std::map<int, ResourceHand> expected;
        const auto takeNext = [&](int id) {
            ++expected[id][static_cast<int>(deck.back())];
            deck.pop_back();
        };
        for (int i = 1; i < count; ++i) takeNext(state.order()[i]);
        for (int pilot : {turn.pilot1(), turn.pilot2()})
            if (pilot) { takeNext(pilot); takeNext(pilot); }
        for (int id : state.order())
            check(state.privateReserveDraw(id) == expected.at(id), "Seven awards in circular order before pilots");
        check(deck == reserve.remaining() && supply == reserve.supply(), "Only entitlements consume cards");
        for (int id : state.order())
        {
            auto hand = *beforeTheft.privateHand(id);
            hand[stolen] += (id==turn.pilot1()) - (id==target);
            for (int i=0;i<5;++i) hand[i]+=expected.at(id)[i];
            check(hand==*state.privateHand(id) && handSize(hand)==state.players().at(id).resourceCount,
                "First private theft transfers exactly one selected card before draws");
        }
        std::istringstream seven(wire(turn));
        const auto resolved = MatchTurnController::read(seven, state);
        check(resolved.extends(pending, state, beforeTheft) && resolved.extends(repeated, state, state2),
            "Recover theft and skipped mandatory discards on seven");
        conserved(state,reserve);
        for (int round = 1; round <= 3; ++round)
        {
            const int pilot1 = turn.pilot1(), pilot2 = turn.pilot2();
            check(pilot1 == state.order()[(round-1) % count] && pilot2 == (count >= 5 ? state.order()[(round+2) % count] : 0), "Circular pilot positions");
            const auto handsBefore = state.players();
            check(turn.apply(TurnAction::FinishTradeAndBuild, pilot1, 0, {}, state, reserve, topology, setup, error), "Pilot 1 trade finish");
            if (pilot2)
            {
                check(turn.decisionPlayer() == pilot2 && turn.tradingPermission() == TradingPermission::SupplyOnly, "Pilot 2 supply-only trade");
                check(!turn.apply(TurnAction::FinishTradeAndBuild, pilot1, 0, {}, state, reserve, topology, setup, error), "Pilot 1 cannot finish pilot 2");
                check(turn.apply(TurnAction::FinishTradeAndBuild, pilot2, 0, {}, state, reserve, topology, setup, error), "Pilot 2 trade finish");
            }
            check(turn.phase() == TurnPhase::Flight && turn.decisionPlayer() == pilot1, "Flight starts with pilot 1");
            check(turn.apply(TurnAction::ShakeMothership,pilot1,0,{},state,reserve,topology,setup,error), "Determine flight speed");
            resolveTestEncounter(turn,state,reserve,topology,setup);
            check(turn.apply(TurnAction::FinishFlight, pilot1, 0, {}, state, reserve, topology, setup, error), "Skip pilot 1 flight");
            if (pilot2) check(turn.apply(TurnAction::FinishFlight, pilot2, 0, {}, state, reserve, topology, setup, error), "Skip pilot 2 flight");
            check(turn.turnNumber() == round + 1 && turn.total() == 0 && turn.phase() == TurnPhase::AwaitingProductionRoll, "New turn clears dice");
            check(state.boardState() == pieces, "Flight without movement preserves pieces");
            for (const auto& [id,p] : state.players()) {
                const auto& old=handsBefore.at(id);
                check(p.resourceCount-old.resourceCount==p.encounterResources-old.encounterResources, "Only recorded encounters alter hands in Flight");
                for(int i=0;i<3;++i) check(p.equipment[i]-old.equipment[i]==p.encounterEquipment[i]-old.encounterEquipment[i], "Only recorded encounter equipment effects in Flight");
            }
            if (round == 3) break;
            check(turn.apply(TurnAction::Roll, turn.pilot1(), 0, {}, state, reserve, topology, setup, error), "Next roll");
            while (!turn.pendingDiscards().empty())
            {
                const auto [id,n] = *turn.pendingDiscards().begin();
                check(turn.apply(TurnAction::Discard,id,0,discardFrom(*state.privateHand(id),n),state,reserve,topology,setup,error), "Later discard");
            }
            if (turn.step() == ProductionStep::Steal)
            {
                int victim = 0; for (int id : state.order()) if (id != turn.pilot1() && state.players().at(id).resourceCount) { victim = id; break; }
                check(turn.apply(TurnAction::Steal,turn.pilot1(),victim,{},state,reserve,topology,setup,error), "Later steal");
            }
            check(turn.phase() == TurnPhase::TradeAndBuild, "Production always finishes");
            conserved(state,reserve);
        }
        std::istringstream publicState(wire(state));
        auto client = StartingColonyDraft::read(publicState,board,state.plan(),state.order(),settings);
        std::istringstream publicTurn(wire(turn)); auto received = MatchTurnController::read(publicTurn,client);
        check(wire(received) == wire(turn) && client.extends(initial), "Skip intermediate snapshots safely");
        check(client.applyPrivateHand(1,*state.privateHand(1)) && !client.privateHand(2), "Recipient-only hand replica");
        conserved(state,reserve);
    }
}
TurnRequest tradeRequest(ResourceCard offered, ResourceCard requested)
{
    TurnRequest request{TurnAction::TradeWithSupply}; request.trade = SupplyTrade{offered,requested}; return request;
}
TurnRequest buyRequest(ShipUpgrade upgrade)
{
    TurnRequest request{TurnAction::BuyMothershipUpgrade}; request.upgrade = upgrade; return request;
}
void transactions(const board::BoardDefinition& board, ResolvedMatchSetup setup)
{
    // Isolate trading from planetary production; reserve draws remain real.
    for (auto& sector : setup.sectors) for (auto& planet : sector.planets) planet.disc.content = IcePlanetDisc{1};
    const board::BoardTopology topology(board);
    for (int count : {2, 5, 6})
    {
        GameSettings settings; settings.startingPlacementMode = StartingPlacementMode::CustomRounds;
        settings.customStartingPlacementRounds = 1;
        settings.startingOre = settings.startingFuel = settings.startingCarbon = 2;
        settings.startingFood = settings.startingGoods = 2; settings.startingBoosters = 2;
        HostResourceReserve reserve(count, 734); auto state = ready(board,count,reserve,settings);
        MatchTurnController turn(state,seedFor(6),reserve.supply()); std::string error;
        const auto apply = [&](const TurnRequest& request, int actor) { return turn.apply(request,actor,state,reserve,topology,setup,error); };
        const auto reject = [&](const TurnRequest& request, int actor) {
            const auto oldTurn = wire(turn), oldState = wire(state); const auto inventory = reserve;
            std::map<int,ResourceHand> hands; for (int id : state.order()) hands[id] = *state.privateHand(id);
            check(!apply(request,actor), "Invalid transaction accepted");
            check(wire(turn)==oldTurn && wire(state)==oldState && reserve.supply()==inventory.supply()
                && reserve.remaining()==inventory.remaining(), "Rejected transaction modified public state or inventory");
            for (int id : state.order()) check(*state.privateHand(id)==hands[id], "Rejected transaction modified private hand");
        };
        const auto goods = tradeRequest(ResourceCard::Goods,ResourceCard::Carbon);
        reject(goods,turn.pilot1()); reject(buyRequest(ShipUpgrade::Booster),turn.pilot1());
        check(apply(TurnRequest{TurnAction::Roll},turn.pilot1()), "Transaction fixture roll");
        const auto oldTurn = turn; const auto oldState = state; const auto report = turn.report();
        const auto bonusPool = state.bonusPool(); const auto deck = reserve.remaining(); const auto pieces = state.boardState();
        const int pilots = count >= 5 ? 2 : 1;
        for (int pilot = 0; pilot < pilots; ++pilot)
        {
            const int actor = turn.decisionPlayer(); const int vp = state.setupVictoryPoints(actor);
            const int other = actor == state.order()[0] ? state.order()[1] : state.order()[0];
            reject(goods,other); reject(buyRequest(ShipUpgrade::Booster),other); reject(goods,99);
            reject(tradeRequest(ResourceCard::Ore,ResourceCard::Ore),actor);
            reject(tradeRequest(static_cast<ResourceCard>(-1),ResourceCard::Food),actor);
            reject(tradeRequest(ResourceCard::Food,static_cast<ResourceCard>(999)),actor);
            reject(buyRequest(static_cast<ShipUpgrade>(999)),actor);
            auto malformed = goods; malformed.discard[0] = -1; reject(malformed,actor);
            malformed = goods; malformed.discard[0] = 2147483647; reject(malformed,actor);
            malformed = goods; malformed.upgrade = ShipUpgrade::Booster; reject(malformed,actor);
            // Trade, buy all three kinds, and trade again in the same opportunity.
            auto hand = *state.privateHand(actor); auto supply = reserve.supply(); auto revision = state.revision();
            check(apply(goods,actor), "Goods trade");
            check(state.privateHand(actor)->at(4)==hand[4]-2 && state.privateHand(actor)->at(2)==hand[2]+1
                && reserve.supply()[4]==supply[4]+2 && reserve.supply()[2]==supply[2]-1 && state.revision()==revision+1, "Goods rate exactly two");
            for (auto upgrade : {ShipUpgrade::Booster,ShipUpgrade::Cannon,ShipUpgrade::Freightpod})
            {
                hand = *state.privateHand(actor); supply = reserve.supply(); const auto equipment = state.players().at(actor).equipment;
                const auto cost = upgradeCost(upgrade); const int resource = static_cast<int>(cost.resource), index = static_cast<int>(upgrade);
                check(apply(buyRequest(upgrade),actor), "Paid upgrade");
                check(state.privateHand(actor)->at(resource)==hand[resource]-2 && reserve.supply()[resource]==supply[resource]+2
                    && state.players().at(actor).equipment[index]==equipment[index]+1, "Exact paid cost and additive equipment");
                check(state.bonusPool()==bonusPool && state.setupVictoryPoints(actor)==vp, "Paid purchases preserve bonus pool and VP");
                conserved(state,reserve);
            }
            // Buy has returned fuel to the supply. Trade carbon if affordable.
            if (state.privateHand(actor)->at(2)>=3)
                check(apply(tradeRequest(ResourceCard::Carbon,ResourceCard::Fuel),actor), "Trade after purchase");
            check(turn.phase()==TurnPhase::TradeAndBuild && turn.decisionPlayer()==actor && turn.report()==report
                && reserve.remaining()==deck && state.boardState()==pieces, "Transactions preserve phase, report, reserve order and pieces");
            check(apply(TurnRequest{TurnAction::FinishTradeAndBuild},actor), "Finish opportunity after transactions");
            reject(goods,actor);
        }
        check(turn.phase()==TurnPhase::Flight && turn.extends(oldTurn,state,oldState) && state.extends(oldState), "Changed supply extends production history");
        reject(goods,turn.pilot1()); reject(buyRequest(ShipUpgrade::Cannon),turn.pilot1());
        std::istringstream publicState(wire(state)); auto replica = StartingColonyDraft::read(publicState,board,state.plan(),state.order(),settings);
        std::istringstream publicTurn(wire(turn)); auto replicaTurn = MatchTurnController::read(publicTurn,replica);
        check(replica.players()==state.players() && replicaTurn.extends(oldTurn), "Skipped transactions recover in a full snapshot");
        check(!oldState.extends(state) && !oldTurn.extends(turn), "Cannot revert purchases or transaction count");
        check(apply(TurnRequest{TurnAction::ShakeMothership},turn.pilot1()), "Shake after purchases");
        resolveTestEncounter(turn,state,reserve,topology,setup);
        check(apply(TurnRequest{TurnAction::FinishFlight},turn.pilot1()), "Flight after purchases");
        if (turn.pilot2()) check(apply(TurnRequest{TurnAction::FinishFlight},turn.pilot2()), "Pilot 2 flight after purchases");
        check(apply(TurnRequest{TurnAction::Roll},turn.pilot1()), "Production next turn after purchases"); conserved(state,reserve);
    }
    {
        GameSettings settings;
        settings.startingOre=settings.startingCarbon=settings.startingGoods=5;
        HostResourceReserve reserve(2,19);
        auto state=ready(board,2,reserve,settings);
        MatchTurnController turn(state,seedFor(6),reserve.supply());
        std::string error;
        int id=turn.pilot1();
        check(turn.apply(TurnAction::Roll,id,0,{},state,reserve,topology,setup,error),"Batch production");
        auto before=state;
        auto old=turn;
        TurnRequest request{TurnAction::TradeWithSupply};
        const auto reject=[&](SupplyBundle cards){
            request.trade=SupplyTrade{cards};
            check(!turn.apply(request,id,state,reserve,topology,setup,error) && wire(state)==wire(before)
                && wire(turn)==wire(old) && reserve.supply()==old.supply(),"Atomic batch rejection");
        };
        reject({{1,0,2},{0,1}});
        reject({{3,0,3},{2}});
        reject({{27},{0,9}});
        reject({{3},{0,2}});
        const SupplyBundle batch{{3,0,3},{0,1,0,1}};
        request.trade=SupplyTrade{batch};
        std::stringstream data;
        writeTurnRequest(data,request);
        auto decoded=readTurnRequest(data);
        check(decoded.trade->batch==batch && turn.apply(decoded,id,state,reserve,topology,setup,error),"Batch round trip");
        check(state.revision()==before.revision()+1 && turn.transactionCount()==1 && turn.extends(old,state,before)
            && *state.privateHand(id)==PlayerTradeRules::after(*before.privateHand(id),batch.give,batch.receive),"Mixed exchange commits once");
        std::istringstream snapshot(wire(turn));
        check(MatchTurnController::read(snapshot,state).supplyReceipts()==turn.supplyReceipts(),"Batch recovery");
        conserved(state,reserve);
        const ResourceHand ample{9,9,9,9,9};
        for (SupplyBundle cards : {SupplyBundle{{6},{0,2}},SupplyBundle{{3,0,0,0,2},{0,0,0,2}},SupplyBundle{{3,3},{1,1}}})
            check(quoteSupply(cards,ample,ample,state.boardState(),id,false).error.empty(),"Valid groups and crossed assignments");
        check(!quoteSupply({{6},{0,2}},ample,{0,1},state.boardState(),id,false).error.empty(),"Cannot partially fill order");
    }
    // Each ordinary rate, repeated purchases up to every cap, and no payment at cap.
    for (int resource=0;resource<5;++resource)
    {
        GameSettings settings; settings.startingOre=settings.startingFuel=settings.startingCarbon=settings.startingFood=settings.startingGoods=3;
        HostResourceReserve reserve(2,19); auto state=ready(board,2,reserve,settings);
        MatchTurnController turn(state,seedFor(6),reserve.supply()); std::string error;
        check(turn.apply(TurnAction::Roll,turn.pilot1(),0,{},state,reserve,topology,setup,error), "Rate fixture roll");
        const int actor=turn.pilot1(), destination=(resource+3)%5; const auto hand=*state.privateHand(actor);
        const auto request=tradeRequest(static_cast<ResourceCard>(resource),static_cast<ResourceCard>(destination));
        check(turn.apply(request,actor,state,reserve,topology,setup,error), "Every supply rate");
        check(state.privateHand(actor)->at(resource)==hand[resource]-(resource==4?2:3)
            && state.privateHand(actor)->at(destination)==hand[destination]+1,"Exact ordinary or goods rate");
        conserved(state,reserve);
        while (turn.apply(request,actor,state,reserve,topology,setup,error)) conserved(state,reserve);
        const auto before=wire(state); check(!turn.apply(request,actor,state,reserve,topology,setup,error) && wire(state)==before,"Insufficient offered cards atomic");
        ResourceHand drain{}; drain[destination]=reserve.supply()[destination]; reserve.takeSupply(drain);
        const auto emptyRequest=tradeRequest(static_cast<ResourceCard>((resource+1)%5),static_cast<ResourceCard>(destination));
        const auto deck=reserve.remaining(); const auto emptySupply=reserve.supply(); const auto oldHand=*state.privateHand(actor);
        check(!turn.apply(emptyRequest,actor,state,reserve,topology,setup,error) && error.find("Supply has no")!=std::string::npos
            && wire(state)==before && *state.privateHand(actor)==oldHand && reserve.remaining()==deck && reserve.supply()==emptySupply,"Empty supply rejected without touching reserve");
        reserve.returnSupply(drain); conserved(state,reserve);
    }
    for (int index=0;index<3;++index)
    {
        GameSettings settings; settings.startingBoosters=4; settings.startingCannons=4; settings.startingFreightPods=3;
        settings.startingOre=settings.startingFuel=settings.startingCarbon=6;
        HostResourceReserve reserve(2,17); auto state=ready(board,2,reserve,settings);
        MatchTurnController turn(state,seedFor(6),reserve.supply()); std::string error;
        check(turn.apply(TurnAction::Roll,turn.pilot1(),0,{},state,reserve,topology,setup,error), "Cap fixture roll");
        const auto request=buyRequest(static_cast<ShipUpgrade>(index)); const int actor=turn.pilot1();
        while(state.players().at(actor).equipment[index]<equipmentCaps[index])
            check(turn.apply(request,actor,state,reserve,topology,setup,error),"Repeat purchases to cap");
        const auto before=wire(state); const auto hand=*state.privateHand(actor); const auto supply=reserve.supply();
        check(!turn.apply(request,actor,state,reserve,topology,setup,error) && wire(state)==before
            && *state.privateHand(actor)==hand && reserve.supply()==supply,"Cap rejection never charges"); conserved(state,reserve);
    }
    {
        HostResourceReserve reserve(2,17); auto state=ready(board,2,reserve);
        MatchTurnController turn(state,seedFor(6),reserve.supply()); std::string error;
        check(turn.apply(TurnAction::Roll,turn.pilot1(),0,{},state,reserve,topology,setup,error),"Unaffordable fixture roll");
        const auto before=wire(state); bool checked=false;
        for (int i=0;i<3;++i)
        {
            const auto upgrade=static_cast<ShipUpgrade>(i); const auto cost=upgradeCost(upgrade);
            if (state.privateHand(turn.pilot1())->at(static_cast<int>(cost.resource))>=2) continue;
            check(!turn.apply(buyRequest(upgrade),turn.pilot1(),state,reserve,topology,setup,error) && wire(state)==before,"Unaffordable purchase atomic"); checked=true;
        }
        check(checked,"Fixture includes an unaffordable upgrade");
        for(const auto suffix : {" 1 0", " 0 1", " -1 0", " 2147483648 0", " 20000000 20000000"})
        {
            auto data=wire(turn); const auto start=data.find(" TX ")+3;
            const auto first=data.find(' ',start+1), end=data.find(' ',first+1);
            data=data.substr(0,start)+suffix+data.substr(end);
            bool rejected=false; try { std::istringstream in(data); MatchTurnController::read(in,state); } catch(const std::exception&) { rejected=true; }
            check(rejected,"Invalid transaction counters rejected");
        }
    }
    for (const std::string packet : {"5 0 0 0 0 0 0 -1 0 -1", "6 0 0 0 0 0 0 -1 -1 3", "5 0 0 0 0 0 0 0 1 -1 extra", "6 0 -1 0 0 0 0 -1 -1 0", "99999999999999999999"})
    {
        bool rejected=false; try { std::istringstream in(packet); readTurnRequest(in); } catch (const std::exception&) { rejected=true; }
        check(rejected,"Malformed typed transaction payload rejected");
    }
}
void production(const board::BoardDefinition& board, ResolvedMatchSetup setup)
{
    const board::BoardTopology topology(board); HostResourceReserve reserve(2,12);
    auto state = ready(board,2,reserve,{},3);
    check(state.boardState().colonyCount(1) == 2 && state.boardState().spaceportCount(1) == 1, "Production covers colonies and spaceports");
    // Isolate every physical planet in turn, checking each adjacent settlement independently.
    for (auto& sector : setup.sectors) for (auto& p : sector.planets) p.disc.content = IcePlanetDisc{1};
    bool adjacentFound = false;
    for (auto& sector : setup.sectors) for (auto& planet : sector.planets)
    {
        planet.disc.content = ProductionDisc{{3,12}};
        const auto three = calculateProduction(topology,setup,state.boardState(),3);
        check(three.claims == calculateProduction(topology,setup,state.boardState(),12).claims, "Dual-number disc either value");
        check(calculateProduction(topology,setup,state.boardState(),6).claims.empty(), "Nonmatching disc");
        std::map<int, ResourceHand> expected;
        for (const auto& [node,s] : state.boardState().settlements())
        {
            const auto* geometry = topology.findNode(node);
            if (std::find(geometry->hexes.begin(),geometry->hexes.end(),planet.hex) != geometry->hexes.end())
            { ++expected[s.ownerPlayerId][static_cast<int>(planet.resource)]; adjacentFound = true; }
        }
        check(three.claims == expected, "Only physically adjacent settlements produce");
        planet.disc.content = PirateBaseDisc{1};
        check(calculateProduction(topology,setup,state.boardState(),3).claims.empty(), "Pirate disc excluded");
        planet.disc.content = IcePlanetDisc{1};
    }
    check(adjacentFound,"Production fixture has adjacent starting planets");
    // Exhaust the ordinary ore supply; other resources must still be produced.
    for (auto& sector : setup.sectors) for (auto& p : sector.planets) p.disc.content = ProductionDisc{{6}};
    ResourceHand drain{}; drain[0] = reserve.supply()[0]; reserve.takeSupply(drain);
    MatchTurnController turn(state,seedFor(6),reserve.supply()); std::string error;
    check(turn.apply(TurnAction::Roll,turn.pilot1(),0,{},state,reserve,topology,setup,error),"Production roll");
    for (const auto& [id, hand] : turn.report().awarded) check(hand[0] == 0,"Shortage never favors first player");
    check(handSize(turn.report().shortages) > 0,"Shortage recorded");
    bool other = false; for (const auto& [id,hand] : turn.report().awarded) other |= handSize(hand) > 0;
    check(other,"Other resource types still awarded");
}
}
int main(int argc, char** argv)
{
    try
    {
        check(argc == 3,"Board and catalog required");
        const auto board = board::BoardSerializer::load(argv[1]);
        const auto catalog = SectorCatalogLoader::load(argv[2]);
        const auto setup = generateMatchSetup(board,catalog,42);
        check(reserveEntitlement(0)==2 && reserveEntitlement(7)==2 && reserveEntitlement(8)==1
            && reserveEntitlement(9)==1 && reserveEntitlement(10)==0,"VP brackets including Custom Rounds");
        partialReserve(board,setup);
        progression(board,setup); production(board,setup); transactions(board,setup);
        {
            HostResourceReserve reserve(2,123);
            auto state=ready(board,2,reserve);
            FlightTestAccess::emptyHand(state,reserve,state.order().back());
            MatchTurnController turn(state,seedFor(7),reserve.supply());
            std::string error;
            check(turn.apply(TurnAction::Roll,turn.pilot1(),0,{},state,reserve,board::BoardTopology(board),setup,error)
                && turn.report().stealSkipped && turn.phase()==TurnPhase::TradeAndBuild,"Seven skips theft when all opponents are empty");
            conserved(state,reserve);
        }
        for (int cards : {7,9,10})
        {
            HostResourceReserve reserve(2,123); GameSettings settings;
            settings.startingOre = 2; settings.startingFood = cards-5;
            auto state = ready(board,2,reserve,settings); MatchTurnController turn(state,seedFor(7),reserve.supply());
            std::string error;
            check(turn.apply(TurnAction::Roll,turn.pilot1(),0,{},state,reserve,board::BoardTopology(board),setup,error), "Seven threshold roll");
            for (int id : state.order())
                check(cards==7 ? !turn.pendingDiscards().contains(id) : turn.pendingDiscards().at(id)==cards/2,"Seven/odd/even discard thresholds");
        }
        for (int count : {2,6})
        {
            HostResourceReserve reserve(count,7);
            while (!reserve.remaining().empty()) reserve.draw(1);
            const auto supply = reserve.supply(); reserve.draw(1);
            check(reserve.remaining().size() == (count==2 ? 39u : 49u),"Correct base/extension refill size");
            for (int i=0;i<5;++i) check(reserve.supply()[i] == supply[i]-(count==2 ? 8 : 10),"Refill consumes supply");
            while (!reserve.remaining().empty()) reserve.draw(1);
            const auto before = reserve.supply();
            const auto partial = reserve.draw(2);
            check(handSize(partial)==2 && reserve.remaining().size()==handSize(before)-2 && reserve.supply()==ResourceHand{},
                "Short refill uses only remaining cards");
            const auto deck = reserve.remaining();
            bool rejected = false;
            try { reserve.draw(4); } catch (const std::invalid_argument&) { rejected = true; }
            check(rejected && reserve.remaining()==deck && reserve.supply()==ResourceHand{},"Invalid draw fails atomically");
        }
        for (int total = 2; total <= 12; ++total)
        {
            HostResourceReserve reserve(2,1); auto state = ready(board,2,reserve);
            MatchTurnController turn(state,seedFor(total),reserve.supply()); std::string error;
            check(turn.apply(TurnAction::Roll,turn.pilot1(),0,{},state,reserve,board::BoardTopology(board),setup,error),"All dice totals");
            check(turn.total()==total && turn.die1()>=1 && turn.die1()<=6 && turn.die2()>=1 && turn.die2()<=6,"Valid independent dice");
            conserved(state,reserve);
        }
        check(generateMatchSetup(board,catalog,42)==setup,"Dice never affect setup generation");
        std::cout << "Turn flow, production, seven, pilots, finite supply and snapshot checks passed.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
