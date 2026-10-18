#include "MatchTurnController.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>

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
        check(!turn.apply(TurnAction::Steal, turn.pilot1(), turn.pilot1(), {}, state, reserve, topology, setup, error), "Cannot steal from self");
        check(!turn.apply(TurnAction::Steal, turn.pilot1(), 99, {}, state, reserve, topology, setup, error), "Unknown target");
        const int target = state.order()[1];
        check(turn.apply(TurnAction::Steal, turn.pilot1(), target, {}, state, reserve, topology, setup, error), "Host random theft");
        check(turn.phase() == TurnPhase::TradeAndBuild && turn.report().stolenFrom == target, "Seven complete");
        for (int id : state.order())
        {
            const int normal = id == turn.pilot1() || id == turn.pilot2() ? 2 : 0;
            check(turn.report().reserveCards.at(id) == normal + (id != turn.pilot1()), "Separate seven bonus and pilot entitlement");
        }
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
            check(turn.apply(TurnAction::SkipFlight, pilot1, 0, {}, state, reserve, topology, setup, error), "Skip pilot 1 flight");
            if (pilot2) check(turn.apply(TurnAction::SkipFlight, pilot2, 0, {}, state, reserve, topology, setup, error), "Skip pilot 2 flight");
            check(turn.turnNumber() == round + 1 && turn.total() == 0 && turn.phase() == TurnPhase::AwaitingProductionRoll, "New turn clears dice");
            check(state.players() == handsBefore && state.boardState() == pieces, "Placeholders never mutate gameplay objects");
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
            if (turn.step() == ProductionStep::ReserveBlocked) break;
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
        progression(board,setup); production(board,setup);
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
            const auto before = reserve.supply(); bool rejected = false;
            try { reserve.draw(2); } catch (const std::runtime_error&) { rejected = true; }
            check(rejected && reserve.remaining().empty() && reserve.supply()==before,"Unavailable refill fails atomically");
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
