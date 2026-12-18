#include "EncounterTestSupport.hpp"
#include "LanLobby.hpp"
#include "../src/LanDiscovery.hpp"
#include "board/BoardSerializer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
void check(bool condition, const char* message)
{
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
template<class Predicate>
void pump(const std::vector<LanLobby*>& lobbies, Predicate done, const char* message,
          std::chrono::seconds timeout = 8s)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do
    {
        for (auto* lobby : lobbies) lobby->update(0);
        if (done()) return;
        std::this_thread::sleep_for(5ms);
    } while (std::chrono::steady_clock::now() < deadline);
    for (auto* lobby : lobbies) std::cerr << lobby->status() << '\n';
    check(false, message);
}

int main(int argc, char** argv)
{
    {
        using lan::Role;
        const auto label=lan::name(Role::Host,UINT64_MAX);
        const auto decoded=lan::parse(label);
        check(decoded && decoded->role==Role::Host && decoded->id==UINT64_MAX,"DNS-SD label round trip");
        for (auto bad:{"CSF22-H-1","CSF25-B-2","CSF25-C-","CSF25-H-1suffix","CSF25-A-18446744073709551616"})
            check(!lan::parse(bad),"Reject incompatible or malformed advertisements");
        auto recovery = lan::parse(lan::name(Role::Recovery,17));
        check(recovery && recovery->role==Role::Recovery && recovery->id==17 &&
            !lan::winner({{Role::Recovery,17,1,3333}},Role::Candidate,22),
            "Private match lookup cannot win a new lobby election");
        std::vector<lan::Service> offers{{Role::Candidate,7,1,2222},{Role::Candidate,3,1,3333},
                                         {Role::Candidate,5,1,4444},{Role::Host,1,0,1234}};
        do
        {
            for (auto id:{3u,5u,7u})
            {
                const auto selected=lan::winner(offers,Role::Candidate,id);
                check(id==3 ? !selected : selected && selected->id==3,"Simultaneous searches elect one listener");
            }
            std::rotate(offers.begin(),offers.begin()+1,offers.end());
        } while (offers.front().id!=7);
        offers.push_back({Role::Automatic,8,1,1111});
        check(lan::winner(offers,Role::Candidate,3).value().id==8,"Prefer existing automatic lobby");
        check(!lan::winner(offers,Role::Automatic,3),"Empty automatic hosts converge on lowest ID");
        offers.push_back({Role::Host,9,1,3333});
        check(lan::winner(offers,Role::Automatic,3).value().id==9,"Prefer populated or explicit host");
        check(!lan::winner(offers,Role::Host,10),"Never migrate an established lobby");
    }
    check(argc >= 2, "Supply the sample map directory");
    auto selected = board::BoardSerializer::load(std::filesystem::path(argv[1]) / "classic.json");
    selected.name = "Host custom \"map\" \\ with\nnewline";
    // Exceeds the old 1 KiB receive buffer and spans many TCP reads.
    selected.hexes.front().name = std::string(180000, 'x');
    // A separate discovery port prevents tests from joining a running game.
    constexpr std::uint16_t port = 45874;
    {
        LanLobby client(port);
        for (const auto* invalid : {"","localhost","127.1","1.2.3.256","127.0.0.1:80",
                                    "0.0.0.0","224.0.0.1","255.255.255.255","::1","1.2.3.4 "})
        {
            client.joinDirect(invalid,"1234");
            check(client.state()==LanLobby::State::Error,"Reject invalid IPv4");
        }
        for (const auto* invalid : {"","0","-1","+1","1a","65536"," 42","9999999999"})
        {
            client.joinDirect("127.0.0.1",invalid);
            check(client.state()==LanLobby::State::Error,"Reject invalid TCP port");
        }
        LanLobby closed(port);
        closed.hostGame();
        const auto tcp=closed.listeningPort();
        check(tcp!=0 && closed.state()==LanLobby::State::Hosting,"Report bound TCP port");
        closed.leave();
        check(!closed.listeningPort() && closed.hostAddresses().empty(),"Clear stale addresses");
        client.joinDirect("127.0.0.1",std::to_string(tcp));
        pump({&client},[&] {
            check(client.state()!=LanLobby::State::Searching && client.state()!=LanLobby::State::Hosting,
                  "Failed direct join must never enter discovery or host");
            return client.state()==LanLobby::State::Error;
        },"Closed TCP port must fail",18s);
        check(client.status().find("TCP connect")!=std::string::npos &&
              (client.status().find("socket error")!=std::string::npos || client.status().find("timed out")!=std::string::npos),
              "Report the failing stage and socket code or timeout");
        client.update(30);
        check(client.state()==LanLobby::State::Error && client.roster().empty(),"Wait for explicit retry");
    }
    const auto catalogPath = std::filesystem::path(argv[1]).parent_path() / "sectors/starfarers_sector_catalog.json";
    LanLobby host(port, catalogPath);
    check(host.setIdentity("Kiera \"Star\" \\ Captain", {10, 180, 255}), "Allow names with spaces, quotes and backslashes");
    check(!host.setIdentity("", {0, 0, 0}) && !host.setIdentity("   ", {0, 0, 0})
        && !host.setIdentity(std::string(25, 'x'), {0, 0, 0})
        && !host.setIdentity("Bad\nName", {0, 0, 0}), "Reject empty, long and control-character names");
    std::vector<LanLobby*> active{&host};
    host.begin();
    pump(active, [&] { return host.state() == LanLobby::State::Hosting; }, "Auto-host failed");
    check(host.players() == std::vector<int>{1}, "The host must occupy one slot");
    check(host.roster()[0] == LobbyPlayer{1, "Kiera \"Star\" \\ Captain", {10, 180, 255}},
        "Hosting must retain the local identity");
    check(!host.canStart() && !host.startMatch(), "One player must not start");
    check(!host.selectedBoard(), "A new lobby has no implicit local-file selection");
    check(host.setBoard(selected), "Host may select a custom layout before joins");
    auto invalidBoard = selected;
    invalidBoard.hexes.clear();
    check(!host.setBoard(invalidBoard) && host.selectedBoard() == selected && !host.boardError().empty(),
        "Reject invalid board without replacing the selection");
    invalidBoard = selected;
    invalidBoard.hexes.front().name = std::string(LanLobby::maxBoardBytes, 'x');
    check(!host.setBoard(invalidBoard) && host.selectedBoard() == selected, "Reject oversized LAN boards");

    GameSettings chosen;
    chosen.victoryPointsToWin = 25;
    chosen.startingCannons = 6;
    chosen.startingBoosters = 5;
    chosen.startingFreightPods = 4;
    chosen.startingOre = 10;
    chosen.startingFuel = 9;
    chosen.startingCarbon = 8;
    chosen.startingFood = 7;
    chosen.startingGoods = 6;
    chosen.startingPlacementMode = StartingPlacementMode::CustomRounds;
    chosen.customStartingPlacementRounds = 4;
    check(host.setSettings(chosen), "Host should edit settings before players join");
    for (const auto& spec : gameSettingSpecs)
    {
        auto invalid = chosen;
        invalid.*(spec.value) = spec.minimum - 1;
        check(!host.setSettings(invalid), "Settings below the hard cap must fail");
        invalid.*(spec.value) = spec.maximum + 1;
        check(!host.setSettings(invalid), "Settings above the hard cap must fail");
        check(host.settings() == chosen, "Invalid edits must preserve the previous settings");
    }

    std::vector<std::unique_ptr<LanLobby>> clients;
    for (int count = 2; count <= LanLobby::maxPlayers; ++count)
    {
        clients.push_back(std::make_unique<LanLobby>(port));
        check(clients.back()->setIdentity("Pilot " + std::to_string(count), {255, 40, 90}), "Choose identity before joining");
        active.push_back(clients.back().get());
        clients.back()->begin();
        pump(active, [&] {
            return std::all_of(active.begin(), active.end(), [&](const auto* lobby) {
                return lobby->players().size() == static_cast<std::size_t>(count);
            });
        }, "Auto-join or roster synchronization failed");
        if (count == 4)
        {
            check(!host.canStart() && !host.startMatch() && host.settings() == chosen,
                "Fourth player invalidates four-round setup without changing settings");
            check(!clients.back()->startingPlacementPlan().valid, "Joining client sees capacity incompatibility");
            chosen.customStartingPlacementRounds = 2;
            check(host.setSettings(chosen), "Host fixes capacity after player joins");
            pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) { return l->settings() == chosen; }); },
                "Corrected rounds synchronize after join");
        }
        check(host.canStart(), "Host should be able to start with compatible settings and 2-6 players");
        check(!clients.back()->startMatch(), "Clients must not start a match");
        check(clients.back()->settings() == chosen, "New clients must receive all host settings");
        check(clients.back()->startingPlacementPlan() == host.startingPlacementPlan(), "Peers calculate identical plans from received board");
        check(!clients.back()->setSettings(GameSettings{}), "Clients must not edit settings");
        check(clients.back()->selectedBoard() == selected, "Late joins receive complete custom layout data");
        check(!clients.back()->setBoard(selected), "Clients must not select boards");
        check(clients.back()->roster() == host.roster(), "New clients must receive the complete identities");
        check(host.roster().back().name == "Pilot " + std::to_string(count), "Join must publish chosen name");
    }
    std::set<int> ids;
    for (const auto* lobby : active) ids.insert(lobby->localPlayerId());
    check(ids == std::set<int>({1, 2, 3, 4, 5, 6}), "Players need unique host-assigned slots");
    auto incompatible = chosen;
    incompatible.customStartingPlacementRounds = 3;
    check(host.setSettings(incompatible), "Contextually incompatible settings remain editable");
    check(!host.canStart() && !host.startMatch() && !host.setupError().empty(), "Capacity blocks authoritative start with diagnostic");
    pump(active, [&] { return clients.front()->settings() == incompatible; }, "Invalid capacity still synchronizes");
    check(clients.front()->state() == LanLobby::State::Joined, "Incompatible lobby does not disconnect clients");
    auto small = selected;
    int starts = 0;
    std::erase_if(small.sectors, [&](const auto& sector) {
        return sector.type == board::SectorType::StartingPlanet && ++starts > 2;
    });
    check(host.setBoard(small) && host.settings() == incompatible, "Board switch cannot mutate chosen rounds");
    incompatible.startingPlacementMode = StartingPlacementMode::FillEvenly;
    check(host.setSettings(incompatible) && host.startingPlacementPlan().roundsPerPlayer == 1,
        "Fill derives capacity from alternate board");
    pump(active, [&] { return clients.front()->selectedBoard() == small && clients.front()->settings() == incompatible; },
        "Alternate layout and mode synchronize");
    check(clients.front()->startingPlacementPlan() == host.startingPlacementPlan(), "Alternate board plans agree");
    check(host.setBoard(selected) && host.setSettings(chosen), "Restore chosen layout and settings");
    const auto originalHost = host.roster().front();
    for (int i = 0; i < 200; ++i)
        check(clients.front()->setIdentity("Edited " + std::to_string(i), {0, 0, 0}), "Allow rapid client edits");
    pump(active, [&] {
        return host.roster()[1].name == "Edited 199"
            && std::all_of(active.begin(), active.end(), [&](auto* l) { return l->roster() == host.roster(); });
    }, "Name and RGB edits must synchronize to all six players");
    check(host.roster()[1].color == PlayerColor{0, 0, 0}, "Black is a valid RGB player color");
    check(host.roster()[0] == originalHost, "A client edit must preserve the host identity");
    check(host.setIdentity(std::string(24, 'H'), {255, 255, 255}), "Host may choose a maximum-length name");
    pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) {
        return l->roster() == host.roster();
    }); }, "Host identity must synchronize");

    // A full lobby must not advertise an available seat.
    LanLobby extra(port); extra.begin(); active.push_back(&extra);
    pump(active, [&] { return extra.state() == LanLobby::State::Hosting; }, "Seventh player should host a separate lobby");
    check(host.players().size() == 6 && extra.players().size() == 1, "Lobby exceeded six players");
    extra.leave(); active.pop_back();

    chosen.startingFreightPods = 5;
    chosen.victoryPointsToWin = 5;
    check(host.setSettings(chosen), "Host should edit a populated lobby");
    pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) {
        return l->settings() == chosen;
    }); }, "Settings edits were not synchronized before start");
    chosen.startingFood = 10;
    check(host.setSettings(chosen), "Host should edit immediately before start");
    check(!host.startMatch(123456) && host.setupError().find("Reduce configured") != std::string::npos,
        "Reject configured cards exceeding finite physical inventory");
    chosen.startingOre = 2; chosen.startingFuel = 1; chosen.startingCarbon = 1;
    chosen.startingFood = 2; chosen.startingGoods = 1;
    check(host.setSettings(chosen), "Use finite starting grants while retaining settings ranges");
    selected = board::BoardSerializer::load(std::filesystem::path(argv[1]) / "classic.json");
    for (int edit = 0; edit < 20; ++edit)
    {
        selected.name = "Latest layout " + std::to_string(edit);
        check(host.setBoard(selected), "Rapid host board edits should coalesce");
    }
    check(host.startMatch(123456), "Six players should start");
    pump(active, [&] { return std::all_of(active.begin(), active.end(), [](auto* l) { return l->matchStarted(); }); },
         "Start was not synchronized");
    const auto firstSetup = host.matchSetup();
    check(firstSetup.has_value(), "Host exposes public setup");
    check(!host.startMatch(999) && host.matchSetup() == firstSetup, "Already started match cannot reroll");
    const auto expectedSetup = publicMatchSetup(generateMatchSetup(selected, SectorCatalogLoader::load(catalogPath), 42), DiscoveryState(selected));
    check(*firstSetup == expectedSetup, "Host generated the requested deterministic setup");
    for (const auto* lobby : active)
        check(lobby->matchSetup() == firstSetup, "Every client receives actual resolved positions, offsets, resources and physical discs");
    for (const auto* lobby : active)
        check(lobby->settings() == chosen, "Start must use the latest host settings everywhere");
    check(!host.setSettings(GameSettings{}), "Settings must freeze once a match starts");
    check(!host.setBoard(selected), "The selected board freezes at match start");
    const auto finalizedRoster = host.roster();
    for (auto* lobby : active)
    {
        check(lobby->roster() == finalizedRoster, "Start must preserve the final identities everywhere");
        check(lobby->selectedBoard() == selected, "Start uses the latest complete board on every client");
        check(!lobby->setIdentity("Too late", {1, 2, 3}), "Identity edits must freeze at start");
    }

    for (auto* lobby : active)
        check(lobby->colonyDraft()->order() == host.colonyDraft()->order(), "All clients receive host draft order");
    const auto sites = host.colonyDraft()->plan().sites;
    for (int turn = 0; turn < host.colonyDraft()->plan().totalPlacements; ++turn)
    {
        auto* actor = *std::find_if(active.begin(), active.end(), [&](auto* l) { return l->localPlayerId() == host.colonyDraft()->activePlayer(); });
        auto* inactive = *std::find_if(active.begin(), active.end(), [&](auto* l) { return l != actor; });
        check(!inactive->requestColony(sites[turn]), "Local out-of-turn feedback");
        check(!actor->requestColony({2147483647, 2147483647}), "Invalid coordinate feedback");
        check(actor->requestColony(sites[turn]), "Active player requests a colony");
        check(!actor->requestColony(sites[turn]), "Rapid repeat cannot duplicate a colony");
        pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) {
            return l->colonyDraft()->completedPlacements() == turn + 1;
        }); }, "Colony did not synchronize");
        for (auto* lobby : active)
            check(lobby->colonyDraft()->boardState() == host.colonyDraft()->boardState()
                && lobby->colonyDraft()->activePlayer() == host.colonyDraft()->activePlayer(), "Occupancy and active player agree");
    }
    check(host.colonyDraft()->complete(), "Six-player draft completes");
    // Exercise spaceport selection and synchronized public ownership.
    for (int turn = 0; turn < 3; ++turn)
    {
        const int id = host.colonyDraft()->order()[turn];
        auto* actor = *std::find_if(active.begin(), active.end(), [id](auto* l) { return l->localPlayerId() == id; });
        const auto& settlements = actor->colonyDraft()->boardState().settlements();
        const auto own = std::find_if(settlements.begin(), settlements.end(), [id](const auto& s) {
            return s.second.ownerPlayerId == id;
        });
        check(actor->requestStartingSpaceport(own->first), "Choose spaceport in six-player match");
        pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) {
            return l->colonyDraft()->completedSpaceports() == turn + 1;
        }); }, "Spaceport did not synchronize");
        for (auto* lobby : active)
            check(lobby->colonyDraft()->boardState() == host.colonyDraft()->boardState()
                && lobby->colonyDraft()->phase() == MatchSetupPhase::StartingSpaceports, "Partial upgrade state agrees");
    }
    // Continue this six-player match all the way through personalized private delivery.
    for (int turn = 3; turn < 6; ++turn)
    {
        const int id = host.colonyDraft()->activePlayer();
        auto* actor = *std::find_if(active.begin(), active.end(), [id](auto* l) { return l->localPlayerId() == id; });
        bool accepted = false;
        for (const auto& [node, piece] : actor->colonyDraft()->boardState().settlements())
            if (piece.ownerPlayerId == id && actor->colonyDraft()->spaceportRejection(id, node).empty())
            { accepted = actor->requestStartingSpaceport(node); break; }
        check(accepted, "Complete six-player ports");
        pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) {
            return l->colonyDraft()->completedSpaceports() == turn + 1;
        }); }, "Remaining ports synchronize");
    }
    for (int turn = 0; turn < 6; ++turn)
    {
        const int id = host.colonyDraft()->activePlayer();
        auto* actor = *std::find_if(active.begin(), active.end(), [id](auto* l) { return l->localPlayerId() == id; });
        const auto node = actor->colonyDraft()->legalLaunchSites(id).front();
        check(actor->requestStartingShip(turn % 2 ? ShipType::Colony : ShipType::Trade, node), "Six-player starting ship");
        check(!actor->requestStartingShip(ShipType::Colony, node), "Duplicate starting ship rejected");
        pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) {
            return l->colonyDraft()->boardState().ships().size() == static_cast<std::size_t>(turn + 1);
        }); }, "Ships synchronize to six connections");
    }
    for (int turn = 0; turn < 6; ++turn)
    {
        const int id = host.colonyDraft()->activePlayer();
        auto* actor = *std::find_if(active.begin(), active.end(), [id](auto* l) { return l->localPlayerId() == id; });
        bool accepted = false;
        for (int type = 0; type < 3; ++type)
            if (actor->colonyDraft()->bonusRejection(id, static_cast<ShipUpgrade>(type)).empty())
            { accepted = actor->requestStartingBonus(static_cast<ShipUpgrade>(type)); break; }
        if (!accepted) accepted = actor->requestSkipBonus();
        check(accepted, "Choose or explicitly skip capped six-player bonus");
        pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) {
            return l->colonyDraft()->resolvedBonuses() == turn + 1;
        }); }, "Bonuses and final grants synchronize");
    }
    for (auto* lobby : active)
    {
        const auto& setup = *lobby->colonyDraft();
        check(setup.phase() == MatchSetupPhase::ReadyForFirstTurn && setup.startingPlayer() == host.colonyDraft()->startingPlayer(),
            "All six peers ready with original starting player");
        check(setup.boardState() == host.colonyDraft()->boardState() && setup.players() == host.colonyDraft()->players(),
            "Six peers agree on all public state");
        const int local = lobby->localPlayerId();
        check(setup.privateHand(local) && *setup.privateHand(local) == *host.colonyDraft()->privateHand(local),
            "Each peer receives its exact authoritative hand");
        check(handSize(*setup.privateHand(local)) == 10 && setup.players().at(local).fameMedalPieces == 3,
            "Configured seven cards plus three reserve cards and extension fame");
        if (lobby != &host) for (int id : setup.order())
            if (id != local) check(!setup.privateHand(id), "Each client stores only its own exact hand");
    }
    const auto originalPieces = host.colonyDraft()->boardState();
    const auto synchronizeTurn = [&](std::uint64_t revision) {
        pump(active, [&] { return std::all_of(active.begin(), active.end(), [&](auto* l) {
            return l->turn() && l->colonyDraft()->revision() == revision && !l->placementPending();
        }); }, "Turn and private hands did not synchronize");
        std::ostringstream expected; host.turn()->write(expected);
        for (auto* l : active)
        {
            std::ostringstream actual; l->turn()->write(actual);
            check(actual.str() == expected.str() && l->colonyDraft()->players() == host.colonyDraft()->players(), "Identical public turn results");
            const int id = l->localPlayerId();
            check(*l->colonyDraft()->privateHand(id) == *host.colonyDraft()->privateHand(id), "Revision-matched recipient hand");
            if (l != &host) for (int other : l->players()) if (id != other)
                check(!l->colonyDraft()->privateHand(other), "Opponent hands stay private during turns");
            check(l->colonyDraft()->boardState() == host.colonyDraft()->boardState(), "Ships synchronize with public/private transaction");
            for (const auto& [shipId,ship] : originalPieces.ships())
            {
                const auto* current=l->colonyDraft()->boardState().findShip(shipId);
                check(current!=nullptr,"Starting ship persists");
                auto identity=*current; identity.position=ship.position; identity.lastFlight=ship.lastFlight;
                check(identity==ship,"Starting identities remain immutable after movement");
            }
        }
    };
    const auto act = [&](int id, TurnAction action, int target = 0, ResourceHand discard = {}) {
        auto* actor = *std::find_if(active.begin(),active.end(),[&](auto* l) { return l->localPlayerId()==id; });
        const auto revision = host.colonyDraft()->revision();
        if (auto next=host.turn()->automaticAction(*host.colonyDraft()))
        {
            check(next->action==action && !actor->requestTurnAction(action),"Only the host clock triggers production and shake");
            host.update(4);
        }
        else check(actor->requestTurnAction(action,target,discard), "Authorized network turn action");
        synchronizeTurn(revision+1);
    };
    int networkTrades = 0, networkPurchases = 0, networkShips = 0, networkMoves = 0;
    const auto transact = [&](int id) {
        auto* actor = *std::find_if(active.begin(),active.end(),[&](auto* l) { return l->localPlayerId()==id; });
        const auto report = host.turn()->report();
        for (auto node : actor->colonyDraft()->constructionSites(id))
            for (auto type : {ShipType::Colony,ShipType::Trade})
            {
                if (!actor->colonyDraft()->constructionRejection(id,{type,node},*actor->colonyDraft()->privateHand(id)).empty()) continue;
                TurnRequest request{TurnAction::BuildShip}; request.shipBuild=ShipBuildRequest{type,node};
                const auto revision=host.colonyDraft()->revision();
                check(actor->requestTurnAction(request),"LAN ship request");
                if(actor!=&host) check(!actor->requestTurnAction(request),"Pending ship request cannot repeat");
                synchronizeTurn(revision+1); ++networkShips;
            }
        for (int attempt=0;attempt<3;++attempt)
        {
            std::optional<TurnRequest> request;
            const auto& hand = *actor->colonyDraft()->privateHand(id);
            if (attempt == 1)
            {
                for (int i=0;i<3;++i)
                    if (upgradePurchaseRejection(static_cast<ShipUpgrade>(i),hand,actor->colonyDraft()->players().at(id)).empty())
                    { request=TurnRequest{TurnAction::BuyMothershipUpgrade}; request->upgrade=static_cast<ShipUpgrade>(i); break; }
            }
            else
            {
                for (int offered=0;offered<5 && !request;++offered)
                    for (int received=0;received<5 && !request;++received)
                    {
                        SupplyTrade choice{static_cast<ResourceCard>(offered),static_cast<ResourceCard>(received)};
                        if (supplyTradeRejection(choice,hand,actor->turn()->supply()).empty())
                        { request=TurnRequest{TurnAction::TradeWithSupply}; request->trade=choice; }
                    }
            }
            if (!request) continue;
            const auto revision = host.colonyDraft()->revision();
            check(actor->requestTurnAction(*request),"Network transaction request");
            if (actor != &host) check(!actor->requestTurnAction(*request),"Pending transaction prevents rapid duplicate");
            synchronizeTurn(revision+1);
            check(host.turn()->phase()==TurnPhase::TradeAndBuild && host.turn()->decisionPlayer()==id
                && host.turn()->report()==report,"Network transactions preserve opportunity and production");
            if (request->trade) ++networkTrades; else ++networkPurchases;
        }
    };
    synchronizeTurn(host.colonyDraft()->revision());
    for (int number = 1; number <= 3; ++number)
    {
        check(host.turn()->turnNumber()==number && host.turn()->pilot2()==host.colonyDraft()->order()[(number+2)%6], "Six-player pilot rotation");
        act(host.turn()->pilot1(),TurnAction::Roll);
        while (!host.turn()->pendingDiscards().empty())
        {
            const auto [id, required] = *host.turn()->pendingDiscards().begin(); ResourceHand choice{}; int left=required;
            for (int i=0;i<5;++i) { choice[i]=std::min(left,host.colonyDraft()->privateHand(id)->at(i)); left-=choice[i]; }
            act(id,TurnAction::Discard,0,choice);
        }
        if (host.turn()->step()==ProductionStep::Steal)
            for (int id : host.colonyDraft()->order())
                if (id != host.turn()->pilot1() && host.colonyDraft()->players().at(id).resourceCount)
                { act(host.turn()->pilot1(),TurnAction::Steal,id); break; }
        check(host.turn()->phase()==TurnPhase::TradeAndBuild,"Production completes before placeholders");
        if (number == 1)
        {
            const int first = host.turn()->pilot1(), second = host.turn()->pilot2();
            const auto direct = [&](int sender, TurnAction action, PlayerTradeTerms terms = {}) {
                auto* actor = *std::find_if(active.begin(), active.end(), [sender](auto* l) { return l->localPlayerId() == sender; });
                const auto revision = host.colonyDraft()->revision();
                TurnRequest request{action};
                const auto& pending = actor->turn()->pendingTrade();
                if (pending) request.playerTrade = pending->intent(action == TurnAction::FinalizePlayerTrade ? second : sender, terms);
                else request.playerTrade = PlayerTradeRequest{0, 0, 0, terms};
                check(actor->requestTurnAction(request), "Six-player trade request");
                synchronizeTurn(revision + 1);
            };
            PlayerTradeTerms exchange;
            const auto mine = *host.colonyDraft()->privateHand(first);
            const auto theirs = *host.colonyDraft()->privateHand(second);
            for (int i = 0; i < 5; ++i) for (int j = 0; j < 5; ++j)
                if (i != j && mine[i] && theirs[j])
                {
                    exchange = {};
                    exchange.offeredByActive[i] = exchange.requestedFromPartner[j] = 1;
                }
            for (int pass = 0; pass < 2; ++pass)
            {
                direct(first, TurnAction::ProposePlayerTrade, exchange);
                for (auto* peer : active)
                    check(peer->turn()->pendingTrade()->responses.size() == 5, "All five responses broadcast together");
                direct(second, TurnAction::AcceptPlayerTrade);
                const auto seats = host.colonyDraft()->order();
                for (int id : seats)
                    if (id != first && id != second) direct(id, TurnAction::RejectPlayerTrade);
                check(host.turn()->pendingTrade()->responses.at(second).agreed(), "Declines preserve Pilot 2's acceptance");
                direct(first, TurnAction::FinalizePlayerTrade);
                std::swap(exchange.offeredByActive, exchange.requestedFromPartner);
            }
            check(host.turn()->playerTradeCount() == 2 && *host.colonyDraft()->privateHand(first) == mine
                && *host.colonyDraft()->privateHand(second) == theirs, "Pilot 2 participates in Pilot 1 trades with four spectators");
            direct(first, TurnAction::ProposePlayerTrade, exchange); // Ignored during the remaining purchases.
        }
        transact(host.turn()->pilot1());
        act(host.turn()->pilot1(),TurnAction::FinishTradeAndBuild);
        check(!host.turn()->pendingTrade() && host.turn()->tradingPermission() == TradingPermission::SupplyOnly,
            "Pilot change cancels outstanding negotiation and preserves supply trading");
        transact(host.turn()->pilot2());
        act(host.turn()->pilot2(),TurnAction::FinishTradeAndBuild);
        act(host.turn()->pilot1(),TurnAction::ShakeMothership);
        while(host.turn()->encounter().active()) {
            const auto revision=host.colonyDraft()->revision();
            auto* responder=*std::find_if(active.begin(),active.end(),[&](auto* l){return l->localPlayerId()==host.turn()->decisionPlayer();});
            const auto& encounter=responder->turn()->encounter();
            const int preferred=encounter.choosingInitial()&&encounter.initialChoices.empty()?1:0;
            if (host.turn()->automaticAction(*host.colonyDraft())) host.update(4);
            else check(responder->requestTurnAction(encounterTestRequest(*responder->turn(),*responder->colonyDraft(),preferred)),"Network encounter decision");
            synchronizeTurn(revision+1);
        }
        const auto shared=host.turn()->flight().result;
        for(int stage=0;stage<2;++stage)
        {
            const int id=host.turn()->decisionPlayer();
            auto* actor=*std::find_if(active.begin(),active.end(),[&](auto* l) { return l->localPlayerId()==id; });
            const board::BoardTopology topology(*host.selectedBoard()); const FlightRules rules(topology,*host.matchSetup());
            const auto ships=host.colonyDraft()->boardState().ships();
            for(const auto& [shipId,ship]:ships) if(ship.ownerPlayerId==id)
                for(auto node:rules.nextSteps(ship.position))
                {
                    TurnRequest request{TurnAction::MoveShip}; request.shipMove=ShipMoveRequest{shipId,{node}};
                    if(!host.turn()->moveRejection(*request.shipMove,id,*host.colonyDraft(),topology,*host.matchSetup()).empty()
                        || rules.colonySite(node)) continue;
                    const auto revision=host.colonyDraft()->revision();
                    check(actor->requestTurnAction(request),"LAN move request");
                    if(actor!=&host) check(!actor->requestTurnAction(request),"Pending movement cannot repeat");
                    synchronizeTurn(revision+1); ++networkMoves;
                    check(host.colonyDraft()->boardState().findShip(shipId)->position==node,"All replicas receive new position");
                    break;
                }
            check(host.turn()->flight().result==shared,"Both pilots share synchronized balls and speed");
            act(id,TurnAction::FinishFlight);
        }
    }
    check(networkTrades > 0 && networkPurchases > 0,"LAN exercised trades and purchases");
    check(networkShips > 0,"LAN exercised construction");
    check(networkMoves > 0,"LAN exercised actual displacement for both pilots");
    clients.back()->leave();
    pump(active, [&] { return host.pausedFor() && clients.front()->pausedFor() == host.pausedFor(); }, "Departure pauses all seats");
    check(host.players().size() == 6 && host.returnToLobby(), "Only host can end a paused match");
    pump(active, [&] { return host.players().size() == 5 && !host.matchStarted()
        && !clients.front()->matchStarted() && clients.front()->players().size() == 5; }, "Departure not synchronized");
    for (const auto* lobby : active) check(!lobby->matchSetup(), "Return to lobby clears old setup");
    for (const auto* lobby : active) check(!lobby->colonyDraft() && !lobby->placementPending(), "Departure clears draft and pending actions");
    auto fill = chosen; fill.startingPlacementMode = StartingPlacementMode::FillEvenly;
    check(host.setSettings(fill) && !host.canStart() && !host.startMatch(), "Twelve sites cannot divide among five players");
    check(host.setupError().find("divide equally") != std::string::npos, "Non-divisible diagnostic explains disabled start");
    check(host.setSettings(chosen), "Host can fix invalid placement without disconnecting players");
    check(host.startMatch(123456), "Host can restart with the same seed");
    pump(active, [&] { return clients.front()->matchStarted(); }, "Restart did not synchronize");
    check(host.matchSetup() == firstSetup && clients.front()->matchSetup() == firstSetup, "Fixed-seed restart reproduces setup");
    check(host.colonyDraft()->revision() == 0 && clients.front()->colonyDraft()->revision() == 0, "Restart clears old colonies");
    check(host.colonyDraft()->completedSpaceports() == 0
        && clients.front()->colonyDraft()->phase() == MatchSetupPhase::StartingColonies, "Restart clears spaceports and setup phase");
    // Leave a retained client unpumped across a rapid reset, board edit and start.
    // Its next update must consume the reset boundary and initialize the newer match.
    const auto previousMatch = host.matchId();
    clients[3]->leave();
    const auto resetDeadline = std::chrono::steady_clock::now() + 5s;
    while (!host.pausedFor() && std::chrono::steady_clock::now() < resetDeadline)
    { host.update(); std::this_thread::sleep_for(2ms); }
    check(host.pausedFor() && host.returnToLobby(), "Host ends paused match before rapid restart");
    // Completing an end request requires the sole successor to disarm.
    // Keep other replicas unpumped until after the rapid restart.
    auto* standby = *std::find_if(active.begin(),active.end(),[&](auto* p) {return p->localPlayerId()==host.backupPlayerId();});
    pump({&host,standby},[&]{ return !host.matchStarted(); },"Disarm recovery before reset");
    auto changedBoard = selected; changedBoard.name = "Rapid restart layout";
    check(host.setBoard(changedBoard) && host.startMatch(123456), "Rapid restart with changed board");
    pump(active, [&] { return clients.front()->matchStarted() && clients.front()->matchId() > previousMatch; }, "Rapid restart must commit a new match");
    check(clients.front()->selectedBoard() == changedBoard && clients.front()->colonyDraft()->revision() == 0,
        "Rapid restart synchronizes new board and fresh draft");
    clients.front()->leave();
    pump(active, [&] { return host.pausedFor() && host.returnToLobby(); }, "End replay match");
    pump(active, [&] { return !host.matchStarted(); }, "Successor released replay match");
    check(host.setBoard(selected), "Restore layout after rapid restart test");
    clients[3]->begin();
    pump(active, [&] { return clients[3]->state() == LanLobby::State::Joined; }, "Rejoin after rapid restart");
    clients.front()->begin();
    pump(active, [&] { return clients.front()->state() == LanLobby::State::Joined; }, "Rejoin after replay");
    clients.back()->begin();
    pump(active, [&] { return clients.back()->state() == LanLobby::State::Joined && host.players().size() == 6; },
         "Vacated slot was not reusable");
    pump(active, [&] { return clients.back()->roster() == host.roster(); }, "Rejoined roster must synchronize");
    check(host.roster().back().name == "Pilot 6", "Rejoining must preserve the player's chosen identity");
    check(clients.back()->selectedBoard() == selected, "Rejoining receives the retained host board");
    host.leave();
    check(host.settings() == GameSettings{}, "Leaving must reset settings for the next lobby");
    check(!host.selectedBoard(), "Leaving clears the selected layout");
    pump(active, [&] { return std::all_of(clients.begin(), clients.end(), [](const auto& l) {
        return l->rejoining() && l->players().empty();
    }); }, "Host loss did not clear clients");
    for (const auto& client : clients)
    {
        check(client->settings() == GameSettings{}, "Host loss must clear the old settings");
        check(!client->selectedBoard(), "Host loss must clear the old layout");
    }

    // Starting together must converge on one host, including multiple local instances.
    LanLobby a(port), b(port), c(port);
    a.begin(); b.begin(); c.begin();
    pump({&a, &b, &c}, [&] { return a.players().size() == 3 && b.players().size() == 3 && c.players().size() == 3; },
         "Simultaneous discovery did not converge");
    const int hosts = (a.state() == LanLobby::State::Hosting) + (b.state() == LanLobby::State::Hosting)
        + (c.state() == LanLobby::State::Hosting);
    check(hosts == 1, "There should be exactly one host");
    a.leave(); b.leave(); c.leave();
    a.begin(); a.leave();
    check(a.state() == LanLobby::State::Idle && a.players().empty(), "Cancel must release the lobby");

    // All six candidates receive an offer before the host processes their joins.
    // Capacity must also be enforced during admission, not only in discovery.
    host.begin();
    active = {&host};
    clients.clear();
    pump(active, [&] { return host.state() == LanLobby::State::Hosting; }, "Host restart failed");
    for (int i = 0; i < 6; ++i)
    {
        clients.push_back(std::make_unique<LanLobby>(port));
        active.push_back(clients.back().get());
        clients.back()->begin();
    }
    pump(active, [&] {
        for (const auto* lobby : active)
            check(lobby->players().size() <= 6, "Concurrent joins exceeded capacity");
        return host.players().size() == 6
            && std::count_if(clients.begin(), clients.end(), [](const auto& lobby) {
                return lobby->state() == LanLobby::State::Joined;
            }) == 5
            && std::count_if(clients.begin(), clients.end(), [](const auto& lobby) {
                return lobby->state() == LanLobby::State::Hosting && lobby->players().size() == 1;
            }) == 1;
    }, "Concurrent joins did not respect the six-player limit");
    for (auto& client : clients) client->leave();
    pump(active, [&] { return host.players().size() == 1; }, "Client cleanup failed");
    clients.clear();
    active = {&host, &a};
    a.begin();
    pump(active, [&] { return a.state() == LanLobby::State::Joined && host.players().size() == 2; }, "Two-player join failed");
    check(!host.canStart() && !host.startMatch(), "Two players cannot start without a valid board");
    check(host.setBoard(selected), "Select a layout for the restarted host");
    check(host.startMatch(), "Exactly two players should be able to start");
    check(host.matchSetup() && host.matchSetup()->discovery.records().empty(), "Restart resets discovery baseline even with fixed secret test seed");
    pump(active, [&] { return a.matchStarted(); }, "Two-player start was not synchronized");
    b.begin(); active.push_back(&b);
    pump(active, [&] { return b.state() == LanLobby::State::Hosting; }, "A started match must not accept late joins");
    check(host.players().size() == 2 && b.players().size() == 1, "A late join changed the started match");
    b.leave();

    // Simulate a stalled client without closing its TCP connection.
    pump({&host}, [&] { return host.rejoining(); }, "Silent standby must fence the old host");
    check(!host.listeningPort() && !host.canSkipPlayer(), "No independent play without the witness");
    pump(active, [&] { return host.connected(2) && a.state()==LanLobby::State::Hosting && !a.pausedFor(); },
         "Automatic resume after heartbeat timeout", 15s);
    check(a.matchId() == host.matchId() && a.localPlayerId() == 2, "Timeout restored original match and seat");
    a.leave(); host.leave();
    std::cout << "LAN lobby checks passed\n";
}
