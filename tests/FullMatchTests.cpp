#include "FullMatchTestSupport.hpp"
#include "LocalActionContext.hpp"

using namespace fullmatch;

// Compare host streams in memory only. They must never be serialized.
struct FlightTestAccess
{
    static bool sameRandom(MatchTurnController& a, MatchTurnController& b)
    {
        return a.dice_ == b.dice_ && a.flightRandom_ == b.flightRandom_
            && a.encounterDeck_.random() == b.encounterDeck_.random();
    }
    static bool forgeEarlierSpeed(StartingColonyDraft& s)
    {
        for (auto& [id,ship] : s.board_.ships_)
            if (ship.lastFlight && ship.lastFlight->turn == 1)
            {
                ship.lastFlight->speed = 12; // Beyond base 5 + six Boosters, no Scientist card here.
                return true;
            }
        return false;
    }
};

namespace
{
void invariants(const StartingColonyDraft& s, const HostResourceReserve& reserve)
{
    const auto& b = s.boardState();
    auto cards = reserve.supply();
    for (auto c : reserve.remaining()) ++cards[int(c)];
    std::set<std::uint32_t> ids;
    for (const auto& ship : b.shipHistory())
        check(ids.insert(ship.id).second && ship.id && ship.id < b.nextShipId(), "Reused or invalid ship ID");
    check(ids.size()+1 == b.nextShipId(), "Missing retired or active transport");
    for (int id : s.order())
    {
        if (s.phase() == MatchSetupPhase::ReadyForFirstTurn)
        {
            const auto* hand = s.privateHand(id);
            check(hand && handSize(*hand) == s.players().at(id).resourceCount, "Hand size mismatch");
            for (int i=0; i<5; ++i)
            {
                check((*hand)[i] >= 0 && reserve.supply()[i] >= 0,"Negative inventory");
                cards[i] += (*hand)[i];
            }
        }
        check(b.shipCount(id) <= transportStock && b.spaceportCount(id) <= shipyardStock
            && b.tradeStationCount(id)+b.shipCount(id,ShipType::Trade) <= tradeStationStock
            && b.settlementCount(id)+b.shipCount(id,ShipType::Colony) <= std::max(colonyStock,s.plan().roundsPerPlayer+1),
            "Physical piece stock exceeded");
        const auto score = GameRules::breakdown(s,id);
        int markers = 0, medals = 0;
        for (const auto& [name,owner] : b.friendshipMarkers()) markers += owner == id;
        for (const auto& [hex,record] : b.liberations()) medals += record.player == id;
        check(score.total() == s.setupVictoryPoints(id) && score.friendship == 2*markers && score.liberation == medals
            && score.fame == s.players().at(id).fameMedalPieces/2, "Displayed score disagrees with authoritative VP");
    }
    for (int n : cards) check(n == (s.order().size() <= 4 ? 20 : 28),"Physical card total was " + std::to_string(n));
}

struct Coverage
{
    std::set<Action> actions, rejected;
    bool shared = false, global = false, yellow = false, scientist = false, green = false;
    bool pods = false, occupied = false, secondPilotAccepted = false;
    int maxShips = 0, maxPorts = 0;
    void record(const MatchTurnController& t, const StartingColonyDraft& s, Action a)
    {
        actions.insert(a);
        if (a == Action::AcceptPlayerTrade && t.pilot2() && t.pendingTrade())
            secondPilotAccepted |= t.pendingTrade()->active == t.pilot1() && t.pendingTrade()->responses.at(t.pilot2()).status == PlayerTradeStatus::Accepted;
        const auto& e = t.encounter();
        if (e.complete && t.pilot2())
        {
            shared |= e.initialChoices.size() == 2 && e.pilots.size() == 2;
            global |= encounterDefinition(e.card).global && e.actors.size() > 2;
        }
        if (const auto& shake = t.flight().result)
            yellow |= ballColor(shake->first) == MovementBall::Yellow && ballColor(shake->second) == MovementBall::Yellow;
        for (int id : s.order())
        {
            maxShips = std::max(maxShips,s.boardState().shipCount(id));
            maxPorts = std::max(maxPorts,s.boardState().spaceportCount(id));
            scientist |= FriendshipCardRules::speedBonus(s.boardState(),id) > 0;
        }
        green |= !t.report().friendshipBonuses.empty();
    }
};

struct Match
{
    const board::BoardDefinition& board;
    const board::BoardTopology& topology;
    const Config c;
    Trace trace;
    ResolvedMatchSetup full;
    PublicMatchSetup view;
    HostResourceReserve bank;
    StartingColonyDraft state;
    std::optional<MatchTurnController> controller;
    Coverage& coverage;
    std::size_t peak = 0;

    static std::vector<int> seats(const Config& config)
    {
        std::vector<int> ids(config.players);
        std::iota(ids.begin(),ids.end(),1);
        return shuffledDraftOrder(ids,config.seed);
    }
    Match(const board::BoardDefinition& b, const board::BoardTopology& geometry, const SectorCatalog& catalog,
        Config config, Coverage& results)
        : board(b), topology(geometry), c(config), trace{c}, full(generateMatchSetup(b,catalog,c.discoverySeed)),
          view(publicMatchSetup(full,DiscoveryState(b))), bank(c.players,c.privateSeed,catalog.discs.at(DiscPool::Reserve)),
          state(b,calculateStartingPlacementPlan(b,c.settings(),c.players),seats(c),c.settings()),coverage(results) {}

    void setup()
    {
        while (state.phase() != MatchSetupPhase::ReadyForFirstTurn)
        {
            const auto before = state;
            setupStep(state,bank);
            check(state.revision() == before.revision()+1 && state.extends(before),"Setup did not advance");
            invariants(state,bank);
        }
        controller.emplace(state,c.seed,bank.supply(),c.encounterSeed());
        for (int id : state.order()) check(state.setupVictoryPoints(id) < c.target,"Already at target on setup");
    }

    void reject(int id, const TurnRequest& r, std::string expected = {})
    {
        auto old = *controller;
        auto reserve = bank;
        auto draft = state;
        const auto original = view.discovery;
        std::string error;
        trace.begin(r,id);
        const bool ok = controller->applyDiscovery(r,id,state,bank,topology,full,view.discovery,error);
        trace.rejected = trace.attempt + " " + error;
        check(!ok && !error.empty() && error.find(expected) != std::string::npos,"Expected rejection " + expected + ", got " + error);
        check(wire(state) == wire(draft) && wire(old) == wire(*controller) && original == view.discovery
            && FlightTestAccess::sameRandom(old,*controller) && reserve.supply() == bank.supply()
            && reserve.remaining() == bank.remaining() && reserve.productionTokensRemaining() == bank.productionTokensRemaining(),
            "Rejected action changed host state");
        auto copy = bank;
        for (int i=0; i<12; ++i)
            check(copy.randomCard({1,1,1,1,1}) == reserve.randomCard({1,1,1,1,1}),"Rejected request advanced private RNG");
        for (int p : state.order()) check(*state.privateHand(p) == *draft.privateHand(p)
            && state.privateReserveDraw(p) == draft.privateReserveDraw(p),"Rejected action changed private hand");
        coverage.rejected.insert(r.action);
    }

    void probes(const TurnRequest& next, int id)
    {
        const auto& t = *controller;
        if (next.action == Action::Roll && t.turnNumber() == 1)
        {
            reject(state.order()[1],next);
            reject(id,{Action::FinishTradeAndBuild});
        }
        if (next.action == Action::FinishTradeAndBuild)
        {
            if (id == t.pilot2() && t.turnNumber() == 1)
            {
                TurnRequest offer{Action::ProposePlayerTrade};
                offer.playerTrade = PlayerTradeRequest{0,0,0,{{1},{0,1}}};
                reject(id,offer,"unavailable");
            }
            if (!coverage.rejected.contains(Action::BuyMothershipUpgrade))
                for (auto u : {ShipUpgrade::Booster,ShipUpgrade::Cannon,ShipUpgrade::Freightpod})
                {
                    const auto cost = upgradeCost(u);
                    if (state.players().at(id).equipment[int(u)] == equipmentCaps[int(u)]
                        || state.privateHand(id)->at(int(cost.resource)) >= cost.count) continue;
                    TurnRequest purchase{Action::BuyMothershipUpgrade};
                    purchase.upgrade = u;
                    reject(id,purchase);
                    break;
                }
        }
        if (next.action == Action::FinalizePlayerTrade)
        {
            TurnRequest stale{Action::AcceptPlayerTrade};
            stale.playerTrade = next.playerTrade;
            stale.playerTrade->responseVersion = t.pendingTrade()->tradeId;
            reject(stale.playerTrade->responder,stale);
        }
        if (next.action == Action::ClaimFriendshipCard)
        {
            auto wrong = next;
            wrong.friendshipCard = static_cast<FriendshipCardId>((int(*next.friendshipCard)+5)%20);
            reject(id,wrong,"unavailable");
        }
        if (next.action == Action::MoveShip)
        {
            // Try a reachable public dock with too little freight capacity.
            // The ordinary legal move selected before this probe must still work.
            const auto& ship = *state.boardState().findShip(next.shipMove->shipId);
            if (!coverage.pods && ship.type == ShipType::Trade)
            {
                FlightRules rules(topology,view);
                for (const auto& sector : view.sectors)
                {
                    const auto node = sector.node;
                    const int required = requiredFreightPods(state.boardState(),node);
                    if (sector.type != SectorContentType::AlienOutpost || required > stationDockCount
                        || state.players().at(id).equipment[1] >= required) continue;
                    std::vector<Node> path;
                    for (auto step : next.shipMove->path)
                    {
                        if (rules.adjacent(path.empty() ? ship.position : path.back(),node))
                        {
                            path.push_back(node);
                            TurnRequest attempt{Action::MoveShip};
                            attempt.shipMove = ShipMoveRequest{ship.id,path,TradeStationDock{node,required-1}};
                            reject(id,attempt,"Freight Pods");
                            coverage.pods = true;
                            break;
                        }
                        path.push_back(step);
                    }
                }
            }
            if (!coverage.rejected.contains(Action::MoveShip))
            {
                auto invalid = next;
                invalid.shipMove->path = {state.boardState().findShip(next.shipMove->shipId)->position};
                reject(id,invalid,"edges");
                TurnRequest invalidFound{Action::FoundColony};
                invalidFound.foundingShip = next.shipMove->shipId;
                reject(id,invalidFound);
            }
            if (auto dock = next.shipMove->stationDock)
                for (const auto& [used,station] : state.boardState().tradeStations())
                    if (used.outpostCenter == dock->outpostCenter)
                    {
                        auto invalid = next;
                        invalid.shipMove->stationDock = used;
                        reject(id,invalid,"occupied");
                        coverage.occupied = true;
                        break;
                    }
        }
    }

    void snapshot(const MatchTurnController& old, const StartingColonyDraft& before, const PublicMatchSetup& previous)
    {
        const auto draft = wire(state), turn = wire(*controller);
        std::istringstream d(draft), t(turn);
        auto replica = StartingColonyDraft::read(d,board,state.plan(),state.order(),c.settings(),true);
        auto received = MatchTurnController::read(t,replica);
        for (int id : state.order()) check(!replica.privateHand(id),"Public DRAFT leaked private resources");
        const int recipient = state.order().back();
        check(replica.applyPrivateHand(recipient,*state.privateHand(recipient),state.privateReserveDraw(recipient)),
            "Recipient hand rejected");
        check(wire(replica) == draft && wire(received) == turn && received.winner(replica) == controller->winner(state)
            && replica.boardState() == state.boardState(),"Public round trip changed state");
        check(received.extends(old,replica,before),"Snapshot rejected from revision " + std::to_string(before.revision()));
        const auto json = PublicMatchSetupSerializer::toJson(view,board);
        const auto visible = PublicMatchSetupSerializer::fromJson(json,board);
        check(visible == view && received.validDiscoverySnapshot(visible,replica,topology,&previous,before.revision()),
            "Invalid discovery replay");
        check(received.validFlightSnapshot(replica,topology,visible),"Invalid flight replay");
        peak = std::max(peak,draft.size()+turn.size()+json.size());
    }

    void run()
    {
        try
        {
            setup();
            auto& t = *controller;
            auto baseTurn = t;
            const auto opening = t;
            auto base = state;
            auto previous = view;
            Action winningAction{};
            int initial = 0;
            while (!t.winner(state) && t.turnNumber() <= c.turns)
            {
                const auto old = t;
                const auto before = state;
                const auto prior = view;
                int id = actor(t,state);
                auto request = decide(t,state,topology,view,c.scenario == "Endurance");
                if (c.scenario == "Port" && t.pendingTrade())
                {
                    id = t.pilot1();
                    request = {Action::BuildSpaceport};
                    for (const auto& [node,piece] : state.boardState().settlements())
                        if (spaceportPurchaseRejection({node},id,state.boardState(),*state.privateHand(id)).empty())
                        { request.spaceportBuild = SpaceportBuildRequest{node}; break; }
                    check(request.spaceportBuild.has_value(),"Expected affordable colony during open offer");
                }
                if (c.scenario == "Fame" && t.phase() == TurnPhase::TradeAndBuild)
                    request = {Action::FinishTradeAndBuild};
                if (t.encounter().active() && c.scenario != "Victory")
                    request = encounterTestRequest(t,state,t.encounter().card == 5 ? 0 : 1);
                if (c.scenario == "Storm" && t.encounter().active() && t.encounterDecision().kind == EncounterChoiceKind::UpgradeLoss)
                    request.encounterChoice = t.encounterDecision(int(ShipUpgrade::Booster));
                probes(request,id);
                trace.begin(request,id);
                std::string error;
                if (!t.applyDiscovery(request,id,state,bank,topology,full,view.discovery,error))
                {
                    trace.rejected = trace.attempt + " " + error;
                    throw std::runtime_error("Expected accepted action: " + error);
                }
                trace.commit(state.revision());
                view = publicMatchSetup(full,view.discovery);
                const auto action = request.action;
                coverage.record(t,state,action);
                invariants(state,bank);
                check(t.supply() == bank.supply() && state.revision() == before.revision()+1 && t.recentTrades().size() <= 12,
                    "Wrong supply, revision or trade history bound");
                check(view.extends(prior) && t.extends(old,state,before),"Consecutive snapshot rewrote history");
                check(t.pilot1() == state.order()[(t.turnNumber()-1)%c.players]
                    && t.pilot2() == (c.players >= 5 ? state.order()[(t.turnNumber()+2)%c.players] : 0),"Wrong seating order");
                const bool passed = old.pilot2() && id == old.pilot1();
                check(t.turnNumber() == old.turnNumber() + (action == Action::FinishFlight && !passed),"Unexpected turn change");
                if (action == Action::Roll) check(id == old.pilot1() && t.total() >= 2 && t.total() <= 12,"Invalid Production owner or roll");
                if (action == Action::FinishTradeAndBuild)
                    check(t.phase() == (passed ? TurnPhase::TradeAndBuild : TurnPhase::Flight)
                        && t.decisionPlayer() == (passed ? t.pilot2() : t.pilot1()),"Wrong Trade & Build handoff");
                if (action == Action::FinishFlight)
                    check(passed ? t.decisionPlayer() == t.pilot2() && t.flight().result == old.flight().result
                        : t.phase() == TurnPhase::AwaitingProductionRoll,"Wrong Flight handoff");
                if (action == Action::MoveShip)
                {
                    const auto& move = t.flight().moves.back();
                    check(t.flight().spent(move.shipId) <= t.flightSpeed(id)
                        && move.interrupted == (view.sectors.size() > prior.sectors.size()),"Movement or discovery budget");
                }
                if (action == Action::FinalizePlayerTrade || action == Action::ChooseEncounter) reject(id,request);
                if (action == Action::ClaimFriendshipCard || action == Action::FinishFlight || t.winner(state)
                    || action == Action::ChooseEncounter
                    || action == Action::FinalizePlayerTrade || action == Action::FinishTradeAndBuild)
                    snapshot(baseTurn,base,previous);
                if (c.scenario == "Storm" && state.revision() == 72)
                {
                    auto forged = state;
                    check(t.encounter().card == 8 && state.players().at(id).encounterEquipmentLost[0] == 1
                        && FlightTestAccess::forgeEarlierSpeed(forged) && !t.validFlightSnapshot(forged,topology,view),
                        "A later Booster loss cannot justify an impossible historical allowance");
                }
                if (t.turnNumber() != old.turnNumber()) { baseTurn = t; base = state; previous = view; }
                if (const int winner = t.winner(state))
                {
                    initial = before.setupVictoryPoints(winner);
                    winningAction = action;
                    check(initial < c.target && state.setupVictoryPoints(winner) >= c.target && !t.pendingTrade(),
                        "Win did not cross target or retained a pending trade");
                    if (c.scenario == "Port")
                        check(winner == old.pilot1() && old.pendingTrade() && action == Action::BuildSpaceport,
                            "Pilot 1 did not win with a pending offer before Pilot 2");
                    if (c.scenario == "Fame")
                        check(winner == old.pilot1() && action == Action::ChooseEncounter
                            && state.players().at(winner).fameMedalPieces == 4,"Expected Pilot 1 encounter fame win");
                    if (c.scenario == "Marker")
                    {
                        check(action == Action::MoveShip && state.boardState().friendshipVictoryPoints(winner)
                            == before.boardState().friendshipVictoryPoints(winner)+2,"Expected station marker victory");
                        // Pure authority query with a different pilot, using the
                        // very same earned scores. No changes to the live match.
                        check(opening.pilot1() != winner && !opening.winner(state),"Off-turn score declared a winner");
                    }
                    if (c.scenario == "Victory")
                        check(action == Action::FoundColony && t.turnNumber() > 1,"Expected colony victory after a full turn");
                    if (c.scenario == "Endurance")
                        check(action == Action::MoveShip && state.boardState().liberationVictoryPoints(winner)
                            == before.boardState().liberationVictoryPoints(winner)+1,"Expected a liberation to earn the final VP");
                    const auto context = LocalActionContext::query(state,&t,winner,true);
                    check(!context.pending && !context.tradeAndBuild && !context.encounter && !context.movement
                        && !context.friendshipChoice && !context.roll && !context.finishFlight,"Gameplay still available");
                    for (int player : state.order()) reject(player,{Action::Roll},"ended");
                    check(t.winner(state) == winner,"Winner changed after rejection");
                }
            }
            const int winner = t.winner(state);
            std::cout << c.scenario << " players=" << c.players << " seed=" << c.seed << " deck=" << c.encounterSeed()
                << " completed=" << t.turnNumber()-1
                << " actions=" << trace.accepted << " rev=" << state.revision() << " peakBytes=" << peak
                << " discoveries=" << view.discovery.records().size() << " stations=" << state.boardState().tradeStationCount()
                << " colonies=" << state.boardState().foundedCount() << " liberations=" << state.boardState().liberations().size()
                << " trades=" << t.playerTradeCount() << " winner=" << winner;
            if (winner) std::cout << " VP=" << initial << "->" << state.setupVictoryPoints(winner) << " action=" << int(winningAction);
            std::cout << " ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-trace.start).count() << std::endl;
            if (c.scenario != "Rotation" && c.scenario != "Storm")
                check(winner,"Expected a legal win before turn limit");
            if (c.scenario == "Rotation") check(t.turnNumber() > c.turns && t.playerTradeCount() && !view.discovery.records().empty(),
                "Expected complete rotation, trade and discovery");
        }
        catch (...) { trace.report(state,controller ? &*controller : nullptr); throw; }
    }
};
}

int main(int argc, char** argv)
try
{
    check(argc >= 3,"Expected assets directory and scenario");
    const std::filesystem::path assets = argv[1];
    const auto board = board::BoardSerializer::load(assets/"boards/classic.json");
    const board::BoardTopology geometry(board);
    const auto catalog = SectorCatalogLoader::load(assets/"sectors/starfarers_sector_catalog.json");
    const std::string scenario = argv[2];
    Coverage results;
    if (scenario == "Authority")
    {
        Config port{"Port",5,42};
        port.target = 5;
        Match(board,geometry,catalog,port,results).run();
        Config marker{"Marker",2,42};
        marker.target = 8;
        Match(board,geometry,catalog,marker,results).run();
        Config fame{"Fame",6,42};
        fame.target = 5;
        fame.deckSeed = 1;
        Match(board,geometry,catalog,fame,results).run();
        // A maximum-speed move on turn 1, then Static Storm removes a Booster
        // at revision 72. A client used to reject the earlier ship's arrival.
        Config storm{"Storm",6,20};
        storm.turns = 2;
        storm.deckSeed = 0;
        Match(board,geometry,catalog,storm,results).run();
        check(results.global,"Expected a resolved global encounter");
        return 0;
    }
    check(scenario == "Rotation" || scenario == "Victory" || scenario == "Endurance","Unknown scenario");
    for (int n=2; n<=6; ++n)
    {
        if (argc > 3 && std::stoi(argv[3]) != n) continue;
        for (unsigned seed : {42u,73u,117u})
        {
            if (argc > 4 && std::stoul(argv[4]) != seed) continue;
            Config config{scenario,n,seed};
            if (scenario == "Rotation" && seed != 42)
            {
                config.discoverySeed = seed;
                config.privateSeed += seed;
            }
            if (scenario == "Victory") { config.target = 7; config.turns = 24; }
            if (scenario == "Endurance") { config.target = 15; config.turns = 80; config.budget = 1800; }
            Match(board,geometry,catalog,config,results).run();
            if (scenario != "Rotation") break;
        }
        if (scenario == "Endurance") break;
    }
    std::cout << "shared=" << results.shared << " global=" << results.global << " yellow=" << results.yellow
        << " scientist=" << results.scientist << " green=" << results.green << " ships=" << results.maxShips
        << " ports=" << results.maxPorts << " occupied=" << results.occupied << " pods=" << results.pods << " actions:";
    for (auto a : results.actions) std::cout << " " << int(a);
    std::cout << "\nRejected:";
    for (auto a : results.rejected) std::cout << " " << int(a);
    std::cout << '\n';
    check(!results.actions.empty(),"No matching test seed or player count");
    if (scenario == "Rotation" && argc == 3)
    {
        check(results.secondPilotAccepted,"Expected Pilot 2 to accept Pilot 1's offer");
        check(results.shared && results.yellow && results.maxShips == transportStock && results.maxPorts > 1,
            "Missing shared encounter, double Yellow, multiple ships or extra port");
        check(results.pods && results.occupied,"Missing insufficient Freight Pods or occupied dock recovery");
        for (auto action : {Action::Discard,Action::Steal,Action::CounterPlayerTrade,Action::AcceptPlayerTrade,
            Action::BuildShip,Action::TradeWithSupply,Action::BuyMothershipUpgrade,Action::ClaimFriendshipCard})
            check(results.actions.contains(action),"Missing action " + std::to_string(int(action)));
        for (auto action : {Action::BuyMothershipUpgrade,Action::AcceptPlayerTrade,Action::FinalizePlayerTrade,
            Action::MoveShip,Action::FoundColony,Action::ChooseEncounter,Action::ClaimFriendshipCard})
            check(results.rejected.contains(action),"Missing rejection " + std::to_string(int(action)));
    }
    if (scenario == "Endurance")
        check(results.scientist && results.green && results.actions.contains(Action::ChooseRelief),
            "Expected Scientist bonus, Green Folk production and Galactic Relief");
    return 0;
}
catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
