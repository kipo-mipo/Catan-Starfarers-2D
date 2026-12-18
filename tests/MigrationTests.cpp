#include "FullMatchTestSupport.hpp"
#include "LanLobby.hpp"
#include <thread>

using namespace fullmatch;
using namespace std::chrono_literals;
using State = LanLobby::State;

namespace
{
constexpr std::uint16_t port = 45984;

void pump(std::vector<LanLobby*> sessions, auto done, const std::string& description)
{
    const auto deadline = Clock::now()+18s;
    do
    {
        int hosts = 0;
        for (auto* peer : sessions)
        {
            peer->update(0);
            check(peer->state()!=State::Error,description+" "+peer->status());
            if (peer->listeningPort()) ++hosts;
        }
        check(hosts<=1,"Competing hosts");
        if (done()) return;
        std::this_thread::sleep_for(2ms);
    } while (Clock::now()<deadline);
    for (auto* p : sessions)
        std::cerr << "Seat " << p->localPlayerId() << " host " << p->hostPlayerId()
            << " backup " << p->backupPlayerId() << " " << p->status() << '\n';
    throw std::runtime_error(description);
}

void join(LanLobby& host, LanLobby& peer, int seat, const std::vector<LanLobby*>& sessions)
{
    peer.joinDirect("127.0.0.1",std::to_string(host.listeningPort()));
    pump(sessions,[&]{return peer.localPlayerId()==seat;},"Join seat "+std::to_string(seat));
}

void termination()
{
    auto host = std::make_unique<LanLobby>(port);
    LanLobby phone(port), desktop(port), sleeper(port);
    phone.setMobileDevice(true);
    sleeper.setMobileDevice(true);
    host->hostGame();
    join(*host,phone,2,{host.get(),&phone});
    join(*host,desktop,3,{host.get(),&phone,&desktop});
    std::vector<LanLobby*> all{host.get(),&phone,&desktop,&sleeper};
    join(*host,sleeper,4,all);
    std::uint32_t seed = 1;
    while (shuffledDraftOrder({1,2,3,4},seed).front()!=1) ++seed;
    check(host->setBoard(board::BoardSerializer::load("assets/boards/classic.json")) && host->startMatch(seed),"Start");
    pump(all,[&]{
        return host->backupReady() && phone.backupPlayerId()==3 && desktop.backupReady() && sleeper.matchStarted();
    },"Prefer desktop over earlier mobile seat");
    const auto match = host->matchId();
    const auto roster = host->roster();
    const auto& draft = *host->colonyDraft();
    check(host->requestColony(setupSite(draft)),"Placement before crash");
    pump(all,[&]{return draft.revision()==1 && host->backupReady();},"Confirm colony");
    sleeper.leave();
    pump(all,[&]{return host->pausedFor()==4 && host->backupReady();},"Fourth device asleep");
    const auto committed = wire(draft);
    host.reset(); // Abrupt transport loss, no release or handoff.
    pump({&phone,&desktop},[&]{return desktop.migrating();},"Pause on host termination");
    check(!desktop.listeningPort() && !desktop.requestColony(setupSite(*desktop.colonyDraft())),"Lease blocks early promotion");
    pump({&phone,&desktop},[&]{
        return desktop.backupReady() && desktop.state()==State::Hosting && phone.hostPlayerId()==3 && phone.matchStarted();
    },"Automatic route and new backup");
    check(desktop.matchId()==match && desktop.roster()==roster && desktop.backupPlayerId()==2
        && desktop.pausedFor()==1 && desktop.waitForPlayer() && !desktop.canSkipPlayer()
        && wire(*desktop.colonyDraft())==committed && wire(*phone.colonyDraft())==committed,
        "Mandatory placement, original identity and confirmed history");
    desktop.leave();
    pump({&phone},[&]{return phone.state()==State::Hosting;},"Second successor");
    // The saved endpoints both belong to hosts that no longer exist.
    check(sleeper.rejoinLastLobby(),"Rejoin after missing two handoffs");
    pump({&phone,&sleeper},[&]{return sleeper.matchStarted() && phone.backupReady();},"Find current authority by match");
    check(sleeper.hostPlayerId()==2 && sleeper.localPlayerId()==4 && sleeper.matchId()==match
        && wire(*sleeper.colonyDraft())==committed && phone.pausedFor()==1,"Restore the sleeping seat");
    check(phone.returnToLobby(),"End through the new authority");
    pump({&phone,&sleeper},[&]{return !phone.matchStarted() && !sleeper.matchStarted();},"Retire successor");
    check(phone.setIdentity("New host", {150,75,3}),"Edit migrated host profile");
    pump({&phone,&sleeper},[&]{
        const auto players = sleeper.roster();
        return players.size()==2 && players.front().id==2 && players.front().name=="New host";
    },"Host edits its own seat after reset");
}

void lostDisplay()
{
    LanLobby display(port), first(port), second(port);
    const std::vector<LanLobby*> all{&display,&first,&second};
    display.hostParty();
    join(display,first,1,all);
    join(display,second,2,all);
    check(display.setBoard(board::BoardSerializer::load("assets/boards/classic.json")) &&
        display.startMatch(42),"Start party migration");
    pump(all,[&]{ return display.backupReady() && first.backupReady() && second.backupPlayerId()==1; },
        "Party checkpoint replicated");
    const auto roster=display.roster();
    const auto match=display.matchId();
    display.suspend();
    check(!display.listeningPort() && !display.rejoining(),"Display cannot resume a private seat");
    pump({&first,&second},[&]{
        return first.state()==State::Hosting && first.backupReady() && second.matchStarted() && !first.pausedFor();
    },"Controller takeover after losing the display");
    check(first.interfaceMode()==LanLobby::Interface::Standard && second.interfaceMode()==LanLobby::Interface::Standard &&
        second.hostPlayerId()==1 && first.matchId()==match && second.matchId()==match && first.roster()==roster,
        "Resume standard play without a missing display seat");
}

void lostBackup()
{
    LanLobby host(port), observer(port);
    auto backup = std::make_unique<LanLobby>(port);
    host.hostGame();
    join(host,*backup,2,{&host,backup.get()});
    join(host,observer,3,{&host,backup.get(),&observer});
    check(host.setBoard(board::BoardSerializer::load("assets/boards/classic.json")) && host.startMatch(42),
        "Start partition case");
    pump({&host,backup.get(),&observer},[&]{return host.backupReady() && observer.backupPlayerId()==2;},
        "Arm sole successor");
    backup.reset(); // No positive YIELD. The host cannot distinguish this from a partition.
    pump({&host,&observer},[&]{return host.rejoining() && observer.rejoining();},"Unsafe recovery must stop play");
    check(!host.listeningPort() && !observer.listeningPort() && !host.startMatch() && !observer.skipPlayerTurn(),
        "An ordinary replica cannot replace a lost backup");
}

void repeatedMigration()
{
    LanLobby first(port), second(port), third(port);
    first.setMobileDevice(true);
    const std::vector<LanLobby*> all{&first,&second,&third};
    first.hostGame();
    join(first,second,2,all);
    join(first,third,3,all);
    std::uint32_t seed = 1;
    for (;; ++seed)
    {
        std::mt19937 dice(seed ^ 0x44494345u);
        std::uniform_int_distribution<int> die(1,6);
        const int a = die(dice);
        if (a+die(dice)==7) break;
    }
    check(first.setBoard(board::BoardSerializer::load("assets/boards/classic.json"))
        && first.setSettings(Config{"Migration",3,seed}.settings()) && first.startMatch(seed),"Start three seats");
    const auto match = first.matchId();
    const auto roster = first.roster();
    auto sync = [&](LanLobby& host) {
        pump(all,[&]{
            if (!host.backupReady() || host.pausedFor()) return false;
            for (auto* peer : all)
                if (!peer->matchStarted() || peer->pausedFor() || peer->placementPending()
                    || peer->colonyDraft()->revision()!=host.colonyDraft()->revision()) return false;
            return true;
        },"Synchronized checkpoint");
    };
    sync(first);
    while (!first.turn())
    {
        const auto& draft = *first.colonyDraft();
        auto& owner = *all.at(draft.activePlayer()-1);
        bool ok = false;
        switch (draft.phase())
        {
        case MatchSetupPhase::StartingColonies: ok = owner.requestColony(setupSite(draft)); break;
        case MatchSetupPhase::StartingSpaceports: ok = owner.requestStartingSpaceport(setupSite(draft)); break;
        case MatchSetupPhase::StartingShips: ok = owner.requestStartingShip(startingShip(draft),setupSite(draft)); break;
        case MatchSetupPhase::StartingMothershipUpgrades:
            if (auto choice=bonus(draft)) ok = owner.requestStartingBonus(*choice);
            else ok = owner.requestSkipBonus();
            break;
        default: break;
        }
        check(ok,"Setup intent");
        sync(first);
    }
    const auto before = wire(*first.colonyDraft());
    first.suspend(); // iOS background callback closes the authority's sockets.
    check(first.rejoining() && !first.listeningPort(),"Suspended host fenced");
    pump({&second,&third},[&]{ return second.state()==State::Hosting && second.backupReady() && second.pausedFor()==1; },
        "Suspended phone replaced");
    check(second.canSkipPlayer() && second.waitForPlayer() && second.backupPlayerId()==3,"Wait or skip former host");
    sync(second);
    check(first.localPlayerId()==1 && first.state()==State::Joined && first.roster()==roster
        && wire(*first.colonyDraft())==before,"Former host restored as regular player");
    second.update(4);
    check(second.placementPending() && !second.turn()->total(),"Roll awaiting backup cannot be published");
    sync(second);
    check(second.turn()->total()==7 && second.turn()->pendingDiscards().size()==3,"RNG resumes at original roll");
    const auto pending = wire(*second.turn());
    const auto draft = wire(*second.colonyDraft());
    std::array<ResourceHand,3> hands;
    for (int id=1;id<=3;++id)
    {
        hands[id-1] = *second.colonyDraft()->privateHand(id);
        if (id!=3) check(!third.colonyDraft()->privateHand(id),"Standby player cannot read private checkpoint");
    }
    second.leave();
    pump({&first,&third},[&]{return third.state()==State::Hosting && third.pausedFor()==2 && third.backupReady();},
        "Graceful departure transfers authority");
    check(third.matchId()==match && wire(*third.turn())==pending && wire(*third.colonyDraft())==draft,
        "Pending decision, revision and board preserved");
    for (int id=1;id<=3;++id) check(*third.colonyDraft()->privateHand(id)==hands[id-1],"All private hands preserved");
    check(third.skipPlayerTurn(),"Pass former host's discard");
    pump({&first,&third},[&]{return !third.turn()->pendingDiscards().contains(2) && third.backupReady();},"Commit legal discard");
    const auto revision = third.colonyDraft()->revision();
    check(second.rejoinLastLobby(),"Manual rejoin after graceful exit");
    sync(third);
    check(second.localPlayerId()==2 && third.colonyDraft()->revision()==revision && !second.turn()->pendingDiscards().contains(2)
        && !second.colonyDraft()->privateHand(1) && !second.colonyDraft()->privateHand(3),"No rollback or duplicate seat");
    pump(all,[&]{return third.backupPlayerId()==2 && third.backupReady();},"Prefer returning desktop after explicit release");
    // Simulate one-way loss. Leave the old listener and process alive but
    // unable to renew the lease. The old process must fence itself on wake.
    pump({&first,&second},[&]{return second.state()==State::Hosting;},"Lease expiration during network loss");
    check(!third.requestTurnAction(Action::Discard,0,payment(hands[2],handSize(hands[2])/2)),"Expired authority rejects actions");
    third.update(0);
    check(third.rejoining() && !third.listeningPort(),"Stale listener closed");
    sync(second);
    check(second.matchId()==match && second.roster()==roster && second.colonyDraft()->revision()==revision,
        "One match after repeated migration");
}
}

int main()
try
{
    termination();
    lostDisplay();
    lostBackup();
    repeatedMigration();
    std::cout << "Host migration checks passed\n";
}
catch (const std::exception& e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
