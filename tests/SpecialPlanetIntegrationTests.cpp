#include "EncounterTestSupport.hpp"
#include "Game.hpp"
#include "TradeStationRules.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <queue>
#include <source_location>
#include <thread>

namespace
{
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
std::vector<board::VertexCoord> pathTo(const FlightRules& rules, board::VertexCoord start, board::VertexCoord target)
{
    std::queue<std::vector<board::VertexCoord>> paths; paths.push({start}); std::set<board::VertexCoord> seen{start};
    while (!paths.empty())
    {
        auto path = paths.front(); paths.pop();
        if (path.back() == target) { path.erase(path.begin()); return path; }
        for (auto next : rules.nextSteps(path.back())) if (seen.insert(next).second)
        { auto copy = path; copy.push_back(next); paths.push(std::move(copy)); }
    }
    return {};
}
}
// Same narrow friend used by the existing two-Game SDL suite.
struct GameBoardIntegrationTest
{
    static void run(const std::filesystem::path& boardFile, const std::filesystem::path& catalog, const std::filesystem::path& preview)
    {
        using namespace std::chrono_literals;
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy"); SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        const auto originalDirectory = std::filesystem::current_path();
        std::filesystem::current_path(boardFile.parent_path().parent_path().parent_path());
        Game host(45881, catalog), client(45881, catalog);
        check(host.init() && client.init(), "Initialize two headless SDL Games");
        host.lobby.setIdentity("Alex", {240,80,90}); client.lobby.setIdentity("Morgan", {70,180,255});
        const auto pump = [&](auto done, std::source_location loc = std::source_location::current()) {
            const auto deadline = std::chrono::steady_clock::now() + 10s;
            do {
                host.update(0.005f); client.update(0.005f);
                if (done()) return;
                std::this_thread::sleep_for(5ms);
            } while (std::chrono::steady_clock::now() < deadline);
            std::cerr << "Line " << loc.line() << ": " << host.lobby.status() << " / " << client.lobby.status() << '\n';
            check(false, "Station LAN transition timed out");
        };
        const auto click = [&](Game& game, float x, float y) {
            game.hud.advancePresentation(5);
            SDL_Event e{}; e.type = SDL_EVENT_MOUSE_BUTTON_DOWN; e.button.button = SDL_BUTTON_LEFT;
            e.button.windowID = SDL_GetWindowID(game.window);
            SDL_RenderCoordinatesToWindow(game.renderer, x, y, &e.button.x, &e.button.y);
            SDL_PushEvent(&e); game.handleEvents(); game.update(0.016f);
            e.type = SDL_EVENT_MOUSE_BUTTON_UP; SDL_PushEvent(&e); game.handleEvents(); game.update(0.016f);
        };
        const auto clickNode = [&](Game& game, board::VertexCoord node) {
            const auto p = game.boardRenderer.toScreen(BoardRenderer::world(node), game.layout.board);
            click(game, static_cast<float>(p.x), static_cast<float>(p.y));
        };
        host.lobby.begin(); pump([&] { return host.lobby.state() == LanLobby::State::Hosting; });
        check(host.lobby.setBoard(board::BoardSerializer::load(boardFile)), "Select station test board");
        client.lobby.begin(); pump([&] { return host.lobby.canStart() && client.lobby.roster().size() == 2; });
        GameSettings settings; settings.startingBoosters = 6; settings.startingFreightPods = 5; settings.startingCannons = 6; settings.victoryPointsToWin = 25;
        settings.startingOre = settings.startingFuel = settings.startingGoods = 2;
        settings.startingPlacementMode = StartingPlacementMode::CustomRounds; settings.customStartingPlacementRounds = 1;
        check(host.lobby.setSettings(settings) && host.lobby.startMatch(42), "Start station match");
        pump([&] { return client.lobby.colonyDraft().has_value(); });
        const auto gameFor = [&](int id) -> Game& { return id == host.lobby.localPlayerId() ? host : client; };
        const auto synchronized = [&](Game& game, const TurnRequest& request) {
            const auto revision = host.lobby.colonyDraft()->revision();
            if (auto next=host.lobby.turn()->automaticAction(*host.lobby.colonyDraft()))
            {
                check(next->action==request.action,"Expected automatic step");
                host.lobby.update(4);
            }
            else check(game.lobby.requestTurnAction(request), "Submit station integration action");
            pump([&] { return host.lobby.colonyDraft()->revision() == revision + 1 && client.lobby.colonyDraft()->revision() == revision + 1; });
        };
        while (host.lobby.colonyDraft()->phase() != MatchSetupPhase::ReadyForFirstTurn)
        {
            const auto& state = *host.lobby.colonyDraft(); const auto revision = state.revision();
            const int id = state.activePlayer(); auto& game = gameFor(id); bool accepted = false;
            switch (state.phase())
            {
            case MatchSetupPhase::StartingColonies:
                for (auto node : state.plan().sites) if (state.rejection(id, node).empty()) { accepted = game.lobby.requestColony(node); break; }
                break;
            case MatchSetupPhase::StartingSpaceports:
                for (const auto& [node, piece] : state.boardState().settlements()) if (state.spaceportRejection(id, node).empty())
                { accepted = game.lobby.requestStartingSpaceport(node); break; }
                break;
            case MatchSetupPhase::StartingShips: accepted = game.lobby.requestStartingShip(ShipType::Trade, state.legalLaunchSites(id).front()); break;
            case MatchSetupPhase::StartingMothershipUpgrades:
                for (int i = 0; i < 3; ++i) if (state.bonusRejection(id, static_cast<ShipUpgrade>(i)).empty())
                { accepted = game.lobby.requestStartingBonus(static_cast<ShipUpgrade>(i)); break; }
                if (!accepted) accepted = game.lobby.requestSkipBonus();
                break;
            default: break;
            }
            check(accepted, "Complete station match setup");
            pump([&] { return host.lobby.colonyDraft()->revision() > revision && client.lobby.colonyDraft()->revision() == host.lobby.colonyDraft()->revision(); });
        }
        bool sawIce=false, sawPirate=false, sameArrival=false;
        for (int opportunity=0; opportunity<40 && !(sawIce && sawPirate); ++opportunity)
        {
            auto& game=gameFor(host.lobby.turn()->pilot1());
            const int owner=game.lobby.localPlayerId();
            synchronized(game,{TurnAction::Roll});
            while(!host.lobby.turn()->pendingDiscards().empty()) {
                const auto [id,n]=*host.lobby.turn()->pendingDiscards().begin(); auto& discarder=gameFor(id);
                TurnRequest r{TurnAction::Discard}; int left=n;
                for(int i=0;i<5;++i) { r.discard[i]=std::min(left,discarder.lobby.colonyDraft()->privateHand(id)->at(i)); left-=r.discard[i]; }
                synchronized(discarder,r);
            }
            if(host.lobby.turn()->step()==ProductionStep::Steal) {
                TurnRequest r{TurnAction::Steal};
                for(int id:host.lobby.colonyDraft()->order()) if(id!=owner && host.lobby.colonyDraft()->players().at(id).resourceCount) { r.target=id; break; }
                synchronized(game,r);
            }
            synchronized(game,{TurnAction::FinishTradeAndBuild});
            if(game.lobby.turn()->shakeRequired(*game.lobby.colonyDraft())) synchronized(game,{TurnAction::ShakeMothership});
            while(game.lobby.turn()->encounter().active()) {
                auto& responder=gameFor(game.lobby.turn()->decisionPlayer());
                synchronized(responder,encounterTestRequest(*responder.lobby.turn(),*responder.lobby.colonyDraft()));
            }
            const auto& topology=game.matchBoard.data()->topology;
            std::uint32_t shipId=0;
            for(const auto& [id,ship]:game.lobby.colonyDraft()->boardState().ships()) if(ship.ownerPlayerId==owner) { shipId=id; break; }
            for(int segment=0;shipId && segment<maximumFlightSpeed && !game.lobby.turn()->flight().moved(shipId);++segment) {
                const auto& state=*game.lobby.colonyDraft(); const auto ship=*state.boardState().findShip(shipId);
                const auto view=*game.lobby.matchSetup(); const FlightRules rules(topology,view);
                std::vector<board::VertexCoord> route;
                const auto consider=[&](board::VertexCoord node) {
                    if(!rules.destinationRejection(ship,node,state).empty()) return;
                    auto candidate=pathTo(rules,ship.position,node);
                    if(!candidate.empty() && (route.empty() || candidate.size()<route.size())) route=std::move(candidate);
                };
                for(const auto& sector:view.sectors) for(const auto& planet:sector.planets)
                    if(!std::holds_alternative<ProductionDisc>(planet.disc.content) && !state.boardState().liberation(planet.hex))
                        for(auto corner:board::corners(planet.hex)) consider(corner);
                if(route.empty()) for(const auto& node:topology.nodes())
                    if(!view.discovery.adjacentHidden(topology,node.coord).empty()) consider(node.coord);
                route.resize(std::min(route.size(),static_cast<std::size_t>(game.lobby.turn()->remainingSpeed(shipId,owner))));
                while(!route.empty() && !rules.routeRejection(ship,route,game.lobby.turn()->remainingSpeed(shipId,owner),state).empty()) route.pop_back();
                if(route.empty()) break;
                const auto before=state; const auto inventory=*state.privateHand(owner);
                const int oldPoints=state.setupVictoryPoints(owner);
                TurnRequest r{TurnAction::MoveShip}; r.shipMove=ShipMoveRequest{shipId,route}; synchronized(game,r);
                const auto& after=*host.lobby.colonyDraft();
                check(after.boardState()==client.lobby.colonyDraft()->boardState(),"Liberation state identical over two real TCP clients");
                const auto added=after.boardState().liberations().size()-before.boardState().liberations().size();
                check(after.setupVictoryPoints(owner)==oldPoints+static_cast<int>(added),"Both clients score permanent liberation medals");
                check(*game.lobby.colonyDraft()->privateHand(owner)==inventory && after.players().at(owner).equipment==before.players().at(owner).equipment,"Movement grants no cards and consumes no upgrades");
                for(const auto& sector:host.lobby.matchSetup()->sectors) for(const auto& planet:sector.planets)
                    if(const auto* record=after.boardState().liberation(planet.hex);record && !before.boardState().liberation(planet.hex)) {
                        const bool ice=std::holds_alternative<IcePlanetDisc>(planet.disc.content);
                        sawIce|=ice; sawPirate|=!ice;
                        const auto discovery=host.lobby.matchSetup()->discovery.records().at(sector.node);
                        sameArrival|=discovery.revision==record->revision;
                        for(Game* screen:{&host,&client}) {
                            const auto& events=screen->observer.activity();
                            check(std::any_of(events.begin(),events.end(),[](const auto& e){return e.description.find("permanent VP")!=std::string::npos;}),"Both observers announce liberation");
                            const auto pixel=screen->boardRenderer.toScreen(BoardRenderer::world({2*planet.hex.q+planet.hex.r,3*planet.hex.r}),screen->layout.board);
                            screen->planetPointer=pixel; screen->render();
                            auto* image=SDL_RenderReadPixels(screen->renderer,nullptr);
                            check(image && SDL_SavePNG(image,(preview.string()+(ice?"-ice":"-pirate")+(screen==&host?"-host.png":"-client.png")).c_str()),"Capture liberated appearance and contextual information");
                            SDL_DestroySurface(image); screen->planetPointer.reset();
                            const auto collection=screen->turnPanel.friendshipLines(screen->lobby);
                            check(std::any_of(collection.begin(),collection.end(),[](const auto& line){return line.find("PERMANENT LIBERATION")!=std::string::npos;}),"Public medal collection is inspectable");
                        }
                    }
            }
            synchronized(game,{TurnAction::FinishFlight});
        }
        check(sawIce && sawPirate && sameArrival,"Trade ships discover and immediately liberate both planet types on LAN");
        host.lobby.leave(); client.lobby.leave(); host.shutdown(); client.shutdown();
        std::filesystem::current_path(originalDirectory);
        std::cout<<"Two-player TCP and headless SDL special planet smoke test passed\n";
    }
};
int main(int argc,char** argv)
{
    try { check(argc==4,"Board/catalog/preview arguments"); GameBoardIntegrationTest::run(argv[1],argv[2],argv[3]); }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
