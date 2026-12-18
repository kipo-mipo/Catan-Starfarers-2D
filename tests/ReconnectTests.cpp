#include "FullMatchTestSupport.hpp"
#include "LanLobby.hpp"
#include "../src/ReconnectToken.hpp"
#include <thread>

using namespace fullmatch;
using namespace std::chrono_literals;

namespace
{
std::uint32_t seedForRotation()
{
    // Remote pilots swap roles three turns later. Keep encounters out of this
    // fixture so the four full turns can finish without any ship decisions.
    for (std::uint32_t seed = 1; ; ++seed)
    {
        auto order = shuffledDraftOrder({1,2,3,4,5,6}, seed);
        if (order[0]==1 || order[3]==1) continue;
        std::mt19937 rng(seed ^ 0x44494345u), flight(seed ^ 0x464c5954u);
        std::uniform_int_distribution<int> die(1,6);
        bool suitable = true;
        for (int n=1; n<=4; ++n)
        {
            const int a = die(rng);
            if ((a + die(rng) == 7) != (n==1) || shakeMothership(flight).encounter) suitable = false;
        }
        if (suitable) return seed;
    }
}
}

int main()
try
{
    const auto key = lan::randomToken();
    const auto nonce = lan::randomToken();
    check(lan::validToken(key) && key != nonce, "Independent credentials");
    const auto mac = lan::proof(key, "client"+nonce);
    check(lan::matches(mac, lan::proof(key, "client"+nonce))
        && !lan::matches(mac, lan::proof(key, "host"+nonce))
        && !lan::matches(mac, lan::proof(key, "client"+lan::randomToken()))
        && !lan::matches(mac, lan::proof(lan::randomToken(), "client"+nonce))
        && !lan::matches("", ""), "Proof bound to key, role and fresh challenge");

    constexpr std::uint16_t port = 45981;
    std::vector<std::unique_ptr<LanLobby>> game;
    for (int i=0; i<6; ++i) game.push_back(std::make_unique<LanLobby>(port));
    auto& host = *game.front();
    host.hostGame();
    auto seat = [&](int id) -> LanLobby& { return *game.at(id-1); };
    auto pump = [&](auto done) {
        const auto end = Clock::now()+10s;
        do {
            for (auto& peer : game)
            {
                peer->update(0);
                check(peer->state()!=LanLobby::State::Error,peer->status());
            }
            if (done()) return;
            std::this_thread::sleep_for(2ms);
        } while (Clock::now()<end);
        throw std::runtime_error("Timeout at revision " + std::to_string(host.colonyDraft()?host.colonyDraft()->revision():0)
            + " paused for " + std::to_string(host.pausedFor()) + " " + host.placementError());
    };
    for (int id=2; id<=6; ++id)
    {
        seat(id).joinDirect("127.0.0.1", std::to_string(host.listeningPort()));
        pump([&] { return seat(id).localPlayerId()==id; });
    }
    const auto seed = seedForRotation();
    check(host.setBoard(board::BoardSerializer::load("assets/boards/classic.json"))
        && host.setSettings(Config{"Rotation",6,seed}.settings()) && host.startMatch(seed),"Start six-seat fixture");
    const auto match = host.matchId();
    const auto& state = *host.colonyDraft();
    auto sync = [&] {
        pump([&] {
            for (int id : state.order()) if (host.connected(id))
            {
                auto& peer = seat(id);
                if (!peer.matchStarted() || peer.placementPending() || peer.pausedFor()!=host.pausedFor()
                    || peer.colonyDraft()->revision()!=state.revision()) return false;
            }
            return true;
        });
    };
    sync();
    while (!host.turn())
    {
        const auto revision = state.revision();
        auto& player = seat(state.activePlayer());
        bool sent = false;
        switch (state.phase())
        {
        case MatchSetupPhase::StartingColonies: sent = player.requestColony(setupSite(state)); break;
        case MatchSetupPhase::StartingSpaceports: sent = player.requestStartingSpaceport(setupSite(state)); break;
        case MatchSetupPhase::StartingShips: sent = player.requestStartingShip(startingShip(state),setupSite(state)); break;
        case MatchSetupPhase::StartingMothershipUpgrades:
            if (auto choice=bonus(state)) sent = player.requestStartingBonus(*choice);
            else sent = player.requestSkipBonus();
            break;
        default: break;
        }
        check(sent,"Submit placement");
        pump([&] { return state.revision()>revision; });
        sync();
    }

    const auto& turn = *host.turn();
    const auto pieces = state.boardState();
    const int first = turn.pilot1(), second = turn.pilot2();
    const auto roster = host.roster();
    seat(first).leave();
    seat(second).leave();
    pump([&] { return !host.connected(first) && !host.connected(second); });
    sync();
    const auto frozen = wire(state);
    host.update(20);
    check(host.pausedFor() && host.waitForPlayer() && !host.requestTurnAction(Action::FinishTradeAndBuild)
        && !seat(state.order()[1]).skipPlayerTurn() && wire(state)==frozen, "Pause freezes input and timers");
    check(host.skipPlayerTurn() && host.pausedFor() && host.skipPlayerTurn() && !host.pausedFor(), "Both pilots require consent");
    const int discard1 = state.players().at(first).resourceCount/2;
    const int discard2 = state.players().at(second).resourceCount/2;
    host.update(4);
    check(turn.total()==7 && turn.pendingDiscards().size()==6,"Normal roll includes both absent pilots");
    sync();
    check(turn.pendingDiscards().size()==4 && turn.report().discarded.at(first)==discard1 && turn.report().discarded.at(second)==discard2,
        "Only disconnected players automatically discard half");
    while (!turn.pendingDiscards().empty())
    {
        const auto [id,count] = *turn.pendingDiscards().begin();
        check(seat(id).requestTurnAction(Action::Discard,0,payment(*state.privateHand(id),count)), "Connected player owns discard");
        pump([&] { return !turn.pendingDiscards().contains(id); });
        sync();
    }
    check(turn.report().stolenFrom == state.order()[1] && turn.report().reserveCards.at(first)>0
        && turn.report().reserveCards.at(second)>0,"Automatic theft and ordinary pilot benefits");
    int repeated = 0;
    bool production = false, declined = false;
    for (int budget=0; turn.turnNumber()<=4 && budget<70; ++budget)
    {
        sync();
        if (host.pausedFor())
        {
            check(turn.turnNumber()==4 && (host.pausedFor()==first || host.pausedFor()==second)
                && host.skipPlayerTurn(),"Ask again when pilots swap");
            ++repeated;
            continue;
        }
        const int id = turn.decisionPlayer();
        if (!host.connected(id)) { host.update(4); continue; }
        if (turn.automaticAction(state)) { host.update(4); continue; }
        for (int absent : {first,second})
            if (turn.report().awarded.contains(absent) && handSize(turn.report().awarded.at(absent))) production=true;
        const auto revision = state.revision();
        if (!declined && turn.phase()==TurnPhase::TradeAndBuild && turn.pilot1()==id)
        {
            TurnRequest proposal{Action::ProposePlayerTrade};
            PlayerTradeTerms terms{};
            const auto& hand = *state.privateHand(id);
            const auto i = std::max_element(hand.begin(),hand.end()) - hand.begin();
            terms.offeredByActive[i] = 1;
            terms.requestedFromPartner[(i+1)%5] = 1;
            proposal.playerTrade = PlayerTradeRequest{0,0,0,terms};
            check(seat(id).requestTurnAction(proposal),"Offer during absence");
            pump([&]{ return state.revision()>=revision+3; });
            for (int absent : {first,second})
                check(turn.pendingTrade()->responses.at(absent).status == PlayerTradeStatus::Declined,"Auto-decline absent responders");
            declined = true;
            continue;
        }
        check(seat(id).requestTurnAction(turn.phase()==TurnPhase::TradeAndBuild
            ? Action::FinishTradeAndBuild : Action::FinishFlight),"Connected pilot retains own opportunity");
        pump([&]{ return state.revision()>revision; });
    }
    check(turn.turnNumber()==5 && repeated==2 && declined && production,"Four rotations, production and both skipped opportunities");
    const auto latest = wire(state);
    check(seat(first).rejoinLastLobby() && seat(second).rejoinLastLobby(),"Manual return");
    pump([&] { return seat(first).matchStarted() && seat(second).matchStarted(); });
    sync();
    for (int id : {first,second})
    {
        auto& peer = seat(id);
        check(peer.localPlayerId()==id && peer.matchId()==match && peer.roster()==roster
            && wire(*peer.colonyDraft())==latest && wire(*peer.turn())==wire(turn)
            && peer.colonyDraft()->boardState()==pieces && !peer.rejoinLastLobby(),"No duplication or rollback");
        for (int other : state.order())
            check(other==id ? *peer.colonyDraft()->privateHand(id)==*state.privateHand(id)
                : !peer.colonyDraft()->privateHand(other),"Only returning player's own hand");
    }
    host.suspend();
    check(host.pausedFor() && host.listeningPort() && host.matchId()==match,"Suspended host retains authority");
    pump([&]{ return !host.pausedFor() && std::all_of(game.begin(),game.end(),[](auto& g){return g->matchStarted();}); });
    sync();
    check(host.roster()==roster && wire(state)==latest,"All peers reconnect after host resumes");

    // A responder loses the link after accepting. No resources may change until
    // a new legal acceptance and an explicit finalization by the current pilot.
    host.update(4);
    sync();
    auto perform = [&](int id, const TurnRequest& request) {
        const auto before = state.revision();
        check(seat(id).requestTurnAction(request),"Submit next legal interaction");
        pump([&] { return state.revision()>before; });
        sync();
    };
    while (turn.phase()==TurnPhase::ResolvingProduction)
    {
        const int id = actor(turn,state);
        perform(id,decide(turn,*seat(id).colonyDraft(),board::BoardTopology(*host.selectedBoard()),*host.matchSetup()));
    }
    const auto active = turn.pilot1();
    const auto responder = first;
    auto& peer = seat(responder);
    PlayerTradeTerms terms{};
    const auto mine = *seat(active).colonyDraft()->privateHand(active);
    const auto theirs = *peer.colonyDraft()->privateHand(responder);
    const auto give = std::max_element(mine.begin(),mine.end()) - mine.begin();
    terms.offeredByActive[give] = 1;
    for (int i=0; i<5; ++i)
        if (i!=give && theirs[i]) { terms.requestedFromPartner[i]=1; break; }
    TurnRequest proposal{Action::ProposePlayerTrade};
    proposal.playerTrade = PlayerTradeRequest{0,0,0,terms};
    perform(active,proposal);
    TurnRequest accept{Action::AcceptPlayerTrade};
    accept.playerTrade = turn.pendingTrade()->intent(responder);
    perform(responder,accept);
    TurnRequest withdraw{Action::WithdrawPlayerTrade};
    withdraw.playerTrade = turn.pendingTrade()->intent(responder);
    check(peer.requestTurnAction(withdraw) && peer.placementPending(),"Queue an unflushed intent");
    peer.leave();
    pump([&]{return host.pausedFor()==responder;});
    check(host.skipPlayerTurn(),"Pass a pending trade response");
    sync();
    check(turn.pendingTrade()->responses.at(responder).status==PlayerTradeStatus::Withdrawn
        && !turn.playerTradeCount() && *state.privateHand(responder)==theirs,"No offline exchange");
    const auto withdrawn = state.revision();
    check(peer.rejoinLastLobby(),"Rejoin an open trade");
    pump([&]{return peer.matchStarted();});
    sync();
    check(!peer.placementPending() && state.revision()==withdrawn && *peer.colonyDraft()->privateHand(responder)==theirs,
        "Unsent intent discarded on return");
    accept.playerTrade = turn.pendingTrade()->intent(responder);
    perform(responder,accept);
    TurnRequest finish{Action::FinalizePlayerTrade};
    finish.playerTrade = turn.pendingTrade()->intent(responder);
    perform(active,finish);
    check(turn.playerTradeCount()==1 && *peer.colonyDraft()->privateHand(responder)==
        PlayerTradeRules::after(theirs,terms.requestedFromPartner,terms.offeredByActive),"Exactly one authorized transfer");
    std::cout << "Reconnect checks passed\n";
}
catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
