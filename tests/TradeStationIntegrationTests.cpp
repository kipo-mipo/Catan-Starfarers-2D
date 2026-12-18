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
        Game host(45879, catalog), client(45879, catalog);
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
        const auto clickDock = [&](Game& game, const Button& control) {
            const auto p=game.popup==Game::Popup::None ? control.center() : game.layout.toScreen(control.center());
            click(game,p.x,p.y);
        };
        const auto clickNode = [&](Game& game, board::VertexCoord node) {
            const auto p = game.boardRenderer.toScreen(BoardRenderer::world(node), game.layout.board);
            click(game, static_cast<float>(p.x), static_cast<float>(p.y));
        };
        host.lobby.begin(); pump([&] { return host.lobby.state() == LanLobby::State::Hosting; });
        check(host.lobby.setBoard(board::BoardSerializer::load(boardFile)), "Select station test board");
        client.lobby.begin(); pump([&] { return host.lobby.canStart() && client.lobby.roster().size() == 2; });
        GameSettings settings; settings.startingBoosters = 6; settings.startingFreightPods = 5;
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
        const int first = host.lobby.colonyDraft()->order()[0], second = host.lobby.colonyDraft()->order()[1];
        const int initialPoints = host.lobby.colonyDraft()->setupVictoryPoints(first);
        const std::array<int,3> owners{first,second,second};
        std::optional<board::VertexCoord> target;
        int established = 0, discoveries = 0;
        for (int opportunity = 0; opportunity < 28 && established < 3; ++opportunity)
        {
            auto& game = gameFor(host.lobby.turn()->pilot1()); auto& waiting = &game == &host ? client : host;
            const int owner = game.lobby.localPlayerId();
            synchronized(game, {TurnAction::Roll});
            while (!host.lobby.turn()->pendingDiscards().empty())
            {
                const auto [id,n] = *host.lobby.turn()->pendingDiscards().begin(); auto& discarder = gameFor(id);
                TurnRequest request{TurnAction::Discard}; int left = n;
                for (int i : {2,3,0,1,4}) { request.discard[i] = std::min(left, discarder.lobby.colonyDraft()->privateHand(id)->at(i)); left -= request.discard[i]; }
                synchronized(discarder, request);
            }
            if (host.lobby.turn()->step() == ProductionStep::Steal)
            {
                TurnRequest request{TurnAction::Steal}; request.target = waiting.lobby.localPlayerId(); synchronized(game, request);
            }
            check(host.lobby.turn()->phase() == TurnPhase::TradeAndBuild, "Station production completes");
            if (owner == owners[established] && !game.lobby.colonyDraft()->boardState().shipCount(owner, ShipType::Trade))
            {
                const auto cost = shipConstructionCost(ShipType::Trade);
                for (int resource = 0; resource < 5; ++resource)
                    while (game.lobby.colonyDraft()->privateHand(owner)->at(resource) < cost[resource])
                    {
                        bool traded = false;
                        for (int offered = 0; offered < 5; ++offered)
                        {
                            SupplyTrade trade{static_cast<ResourceCard>(offered), static_cast<ResourceCard>(resource)};
                            const auto& hand = *game.lobby.colonyDraft()->privateHand(owner);
                            if (hand[offered] - cost[offered] < supplyTradeRate(trade.offered)
                                || !supplyTradeRejection(trade, hand, game.lobby.turn()->supply()).empty()) continue;
                            TurnRequest request{TurnAction::TradeWithSupply}; request.trade = trade; synchronized(game, request); traded = true; break;
                        }
                        if (!traded) break;
                    }
                const auto sites = game.lobby.colonyDraft()->constructionSites(owner);
                if (!sites.empty() && game.lobby.colonyDraft()->constructionRejection(owner, {ShipType::Trade,sites.front()}, *game.lobby.colonyDraft()->privateHand(owner)).empty())
                {
                    TurnRequest request{TurnAction::BuildShip}; request.shipBuild = ShipBuildRequest{ShipType::Trade,sites.front()}; synchronized(game, request);
                }
            }
            synchronized(game, {TurnAction::FinishTradeAndBuild});
            if (game.lobby.turn()->shakeRequired(*game.lobby.colonyDraft())) synchronized(game, {TurnAction::ShakeMothership});
            while(game.lobby.turn()->encounter().active()) {
                auto& responder=gameFor(game.lobby.turn()->decisionPlayer());
                synchronized(responder,encounterTestRequest(*responder.lobby.turn(),*responder.lobby.colonyDraft()));
            }
            if (owner == owners[established])
            {
                const auto& topology = game.matchBoard.data()->topology;
                std::uint32_t shipId = 0;
                for (const auto& [id, ship] : game.lobby.colonyDraft()->boardState().ships()) if (ship.ownerPlayerId == owner) { shipId = id; break; }
                for (int segment = 0; shipId && segment < maximumFlightSpeed && !game.lobby.turn()->flight().moved(shipId); ++segment)
                {
                    const auto* ship = game.lobby.colonyDraft()->boardState().findShip(shipId); if (!ship) break;
                    const auto view = *game.lobby.matchSetup(); const FlightRules rules(topology, view);
                    std::vector<board::VertexCoord> route;
                    if (!target)
                        for (const auto& sector : view.sectors) if (sector.type == SectorContentType::AlienOutpost)
                        { target = sector.node; break; }
                    if (target) route = pathTo(rules, ship->position, *target);
                    else for (const auto& node : topology.nodes())
                    {
                        if (view.discovery.adjacentHidden(topology, node.coord).empty() || !rules.destinationRejection(*ship, node.coord, *game.lobby.colonyDraft()).empty()) continue;
                        auto path = pathTo(rules, ship->position, node.coord);
                        if (!path.empty() && (route.empty() || path.size() < route.size())) route = path;
                    }
                    route.resize(std::min(route.size(), static_cast<std::size_t>(game.lobby.turn()->remainingSpeed(shipId, owner))));
                    while (!route.empty())
                    {
                        const auto dock = target && route.back() == *target ? std::optional{TradeStationDock{*target, established}} : std::nullopt;
                        if (rules.routeRejection(*ship, route, game.lobby.turn()->remainingSpeed(shipId,owner), *game.lobby.colonyDraft(), false, dock).empty()) break;
                        route.pop_back();
                    }
                    check(!route.empty(), "Public route to exploration or docking");
                    clickNode(game, ship->position);
                    clickNode(game, route.back());
                    check(game.turnPanel.route_.size()==route.size() && game.turnPanel.route_.back()==route.back()
                        && game.turnPanel.moveRejection(game.lobby).empty(),"One destination click previews a shortest legal path");
                    const bool docking = target && route.back() == *target;
                    if (docking)
                    {
                        check(!waiting.turnPanel.selectedDock_ && !waiting.turnPanel.confirmMove_.isVisible(), "Waiting player cannot dock");
                        check(game.turnPanel.selectedDock_ == TradeStationDock{*target,established} && game.turnPanel.confirmMove_.isVisible(), "First legal dock selected automatically");
                        if (established == 0)
                        {
                            game.render(); auto* image = SDL_RenderReadPixels(game.renderer, nullptr);
                            check(image && SDL_SavePNG(image, (preview.string() + "-selection.png").c_str()), "Save station selection screenshot"); SDL_DestroySurface(image);
                        }
                    }
                    const auto revision = game.lobby.colonyDraft()->revision(); const auto hand = *game.lobby.colonyDraft()->privateHand(owner);
                    const auto oldRecords = view.discovery.records().size();
                    clickDock(game,game.turnPanel.confirmMove_);
                    pump([&] { return host.lobby.colonyDraft()->revision() == revision + 1 && client.lobby.colonyDraft()->revision() == revision + 1; });
                    discoveries += static_cast<int>(game.lobby.matchSetup()->discovery.records().size() - oldRecords);
                    check(host.lobby.colonyDraft()->boardState() == client.lobby.colonyDraft()->boardState(), "Atomic station outcome synchronized");
                    if (!game.lobby.colonyDraft()->boardState().findShip(shipId))
                    {
                        ++established;
                        const auto& board = game.lobby.colonyDraft()->boardState();
                        check(hand == *game.lobby.colonyDraft()->privateHand(owner), "SDL founding costs no resources");
                        check(board.tradeStationCount() == established && board.friendshipCardEntitlements().size() == static_cast<std::size_t>(established), "One station and saved entitlement on both instances");
                        const auto& station = *board.tradeStationFounding(shipId);
                        check(board.friendshipMarkers().at(station.civilization) == (established < 3 ? first : second), "Socket clients agree on award, tie and transfer");
                        clickNode(waiting, *target);
                        for (Game* screen : {&host,&client})
                        {
                            // Ships may now earn permanent medals while travelling to an
                            // outpost. Keep this assertion specific to the marker transfer.
                            check(screen->lobby.colonyDraft()->setupVictoryPoints(first)
                                    == initialPoints + board.liberationVictoryPoints(first) + (established < 3 ? 2 : 0)
                                && screen->lobby.colonyDraft()->setupVictoryPoints(second)
                                    == initialPoints + board.liberationVictoryPoints(second) + (established < 3 ? 0 : 2),
                                "Public scores include permanent medals and exactly one friendship marker");
                            const auto activity = screen->observer.activity();
                            check(std::any_of(activity.begin(), activity.end(), [](const auto& e) { return e.description.find("station.") != std::string::npos; }), "Both observers announce station");
                            screen->render();
                            // Inspect ownership on the board layer beneath the mandatory choice.
                            screen->colonyPanel.render(screen->renderer,screen->lobby,screen->boardRenderer,screen->layout.board,false);
                            auto* image = SDL_RenderReadPixels(screen->renderer, nullptr);
                            const auto p = screen->boardRenderer.toScreen(BoardRenderer::stationSlotWorld(*target, established - 1), screen->layout.board);
                            Uint8 r=0,g=0,b=0,a=0;
                            check(image && SDL_ReadSurfacePixel(image, static_cast<int>(p.x),static_cast<int>(p.y), &r,&g,&b,&a), "Read station marker pixel");
                            const auto roster = screen->lobby.roster();
                            const auto identity = std::find_if(roster.begin(), roster.end(), [&](const auto& p) { return p.id == owner; });
                            check(PlayerColor{r,g,b} == identity->color, "Permanent station uses synchronized owner RGB");
                            check(SDL_SavePNG(image, (preview.string() + (screen == &game ? "-established.png" : "-waiting.png")).c_str()), "Save station result screenshot");
                            SDL_DestroySurface(image);
                            if (established == 3)
                            {
                                SDL_Event zoom{}; zoom.type = SDL_EVENT_MOUSE_WHEEL;
                                zoom.wheel.mouse_x = 850; zoom.wheel.mouse_y = 300; zoom.wheel.y = 1;
                                screen->boardRenderer.handleEvent(zoom, screen->layout.board);
                                SDL_Event drag{}; drag.type = SDL_EVENT_MOUSE_BUTTON_DOWN; drag.button.button = SDL_BUTTON_MIDDLE;
                                drag.button.x = 850; drag.button.y = 300; screen->boardRenderer.handleEvent(drag, screen->layout.board);
                                drag.type = SDL_EVENT_MOUSE_MOTION; drag.motion.state = SDL_BUTTON_MMASK; drag.motion.x = 862; drag.motion.y = 306;
                                drag.motion.xrel = 12; drag.motion.yrel = 6; screen->boardRenderer.handleEvent(drag, screen->layout.board);
                                drag.type = SDL_EVENT_MOUSE_BUTTON_UP; drag.button.button = SDL_BUTTON_MIDDLE;
                                screen->boardRenderer.handleEvent(drag, screen->layout.board);
                                SDL_SetWindowSize(screen->window,1440,900); screen->render();
                                screen->colonyPanel.render(screen->renderer,screen->lobby,screen->boardRenderer,screen->layout.board,false);
                                const auto transformed = screen->boardRenderer.toScreen(BoardRenderer::stationSlotWorld(*target,2),screen->layout.board);
                                float x = 0, y = 0;
                                SDL_RenderCoordinatesToWindow(screen->renderer,static_cast<float>(transformed.x),static_cast<float>(transformed.y),&x,&y);
                                // ReadPixels returns the content viewport, excluding
                                // letterbox bars; window coordinates include those bars.
                                SDL_FRect presentation{};
                                SDL_GetRenderLogicalPresentationRect(screen->renderer,&presentation);
                                x -= std::floor(presentation.x); y -= std::floor(presentation.y);
                                image = SDL_RenderReadPixels(screen->renderer,nullptr);
                                if (image) SDL_SavePNG(image,(preview.string() + "-resized.png").c_str());
                                check(image && SDL_ReadSurfacePixel(image,static_cast<int>(x),static_cast<int>(y),&r,&g,&b,&a)
                                    && PlayerColor{r,g,b} == identity->color,"Station follows pan, zoom and resized letterboxing");
                                SDL_DestroySurface(image); SDL_SetWindowSize(screen->window,1280,720);
                                screen->boardRenderer.fit(topology,screen->layout.board);
                            }
                        }
                        game.update(0.016f); waiting.update(0.016f);
                        check(game.turnPanel.context(game.lobby).friendshipChoice,"Founder sees mandatory card controls");
                        check(!waiting.turnPanel.context(waiting.lobby).friendshipChoice,"Waiting player cannot claim");
                        check(!game.turnPanel.action_.isVisible(),"Cannot finish Flight before choosing");
                        const auto choiceRevision=game.lobby.colonyDraft()->revision();
                        game.turnPanel.selectedCard_=static_cast<FriendshipCardId>(99);
                        game.update(0);
                        check(!game.turnPanel.selectedCard_ && !game.turnPanel.confirmCard_.isVisible(),"Unavailable card invalidated");
                        clickDock(game,game.turnPanel.cardOptions_[0]);
                        check(game.lobby.colonyDraft()->revision()==choiceRevision && game.turnPanel.confirmCard_.isVisible(),"Selection is local until confirmed");
                        game.render(); auto* previewImage=SDL_RenderReadPixels(game.renderer,nullptr);
                        check(previewImage && SDL_SavePNG(previewImage,(preview.string()+"-friendship.png").c_str()),"Save card choice screenshot"); SDL_DestroySurface(previewImage);
                        const auto chosen=game.turnPanel.selectedCard_;
                        const auto finger=[&](SDL_EventType type,SDL_FPoint p,SDL_FingerID id=1) {
                            SDL_TouchFingerEvent e{};
                            e.type=type; e.fingerID=id; e.x=p.x; e.y=p.y;
                            game.handleFinger(e);
                        };
                        for (bool mobile : {false,true})
                        {
                            game.mobile=mobile;
                            SDL_SetWindowSize(game.window,mobile?900:1280,mobile?480:720);
                            game.handleEvents();
                            game.update(0);
                            const auto press=[&](const Button& button) {
                                waiting.update(0);
                                const auto p=button.center();
                                if (!mobile) click(game,p.x,p.y);
                                else { finger(SDL_EVENT_FINGER_DOWN,p); finger(SDL_EVENT_FINGER_UP,p); }
                                game.update(.016f);
                            };
                            const auto save=[&](const char* suffix) {
                                // Saving frames is slow in Debug. Keep both devices
                                // servicing lease traffic while inspecting locally.
                                waiting.update(0);
                                game.update(0);
                                waiting.update(0);
                                game.render();
                                auto* frame=SDL_RenderReadPixels(game.renderer,nullptr);
                                const auto file=preview.string()+(mobile?"-mobile":"")+suffix+".png";
                                check(frame && SDL_SavePNG(frame,file.c_str()),"Save inspection screenshot");
                                SDL_DestroySurface(frame);
                            };
                            save("-friendship");
                            press(game.viewBoard);
                            game.update(.25f);
                            check(game.popup==Game::Popup::None && game.returnToCards.isVisible() &&
                                game.turnPanel.inspectingBoard_ && !game.turnPanel.selectingFlight(game.lobby) &&
                                !game.buildButton.isVisible() && !game.offerButton.isVisible() && !game.confirmation &&
                                game.lobby.turn()->pendingFriendship(*game.lobby.colonyDraft()),"Inspection preserves mandatory choice");
                            save("-inspection");
                            const auto before=game.boardRenderer.toScreen({},game.layout.board);
                            finger(SDL_EVENT_FINGER_DOWN,{200,180});
                            finger(SDL_EVENT_FINGER_MOTION,{240,190});
                            check(game.boardRenderer.toScreen({},game.layout.board).x>before.x,"Pan while inspecting");
                            finger(SDL_EVENT_FINGER_DOWN,{400,190},2);
                            finger(SDL_EVENT_FINGER_MOTION,{520,190},2);
                            finger(SDL_EVENT_FINGER_UP,{520,190},2);
                            finger(SDL_EVENT_FINGER_UP,{240,190});
                            check(!game.boardRenderer.fitted(),"Pinch while inspecting");
                            press(game.fitButton);
                            check(game.boardRenderer.fitted(),"Fit while inspecting");
                            press(game.productionButton);
                            check(game.popup==Game::Popup::Production,"Open local production overview");
                            save("-production");
                            press(game.closeButton);
                            press(game.returnToCards);
                            check(game.popup==Game::Popup::Decision && !game.turnPanel.inspectingBoard_ &&
                                game.turnPanel.selectedCard_==chosen && game.turnPanel.confirmCard_.isVisible() &&
                                game.lobby.colonyDraft()->revision()==choiceRevision && !game.lobby.placementPending(),
                                "Inspection restores selection without sending actions");
                        }
                        game.mobile=false;
                        SDL_SetWindowSize(game.window,1280,720);
                        game.handleEvents(); game.update(0);
                        clickDock(game,game.turnPanel.confirmCard_);
                        pump([&]{return host.lobby.colonyDraft()->revision()==choiceRevision+1 && client.lobby.colonyDraft()->revision()==choiceRevision+1;});
                        check(host.lobby.colonyDraft()->boardState()==client.lobby.colonyDraft()->boardState(),"Physical card claim synchronized");
                        check(!game.turnPanel.pendingCard_ && !game.turnPanel.selectedCard_ && !game.turnPanel.inspectingBoard_,
                              "Claim clears all inspection state");
                        check(!game.lobby.turn()->pendingFriendship(*game.lobby.colonyDraft()),"Card choice releases Flight");
                        check(game.turnPanel.feedback_.find("Claimed:")!=std::string::npos,"Accepted card choice replaces pending feedback");
                        clickDock(game,game.turnPanel.cardsButton_);
                        check(game.turnPanel.cardsView_ && game.turnPanel.collectionView_,"Public collection opens after claim");
                        const auto collection=game.turnPanel.collectionRows(game.lobby);
                        check(std::any_of(collection.begin(),collection.end(),[](const auto& line){return line.card && line.card->name.find("Exchange")!=std::string_view::npos;}),"Owned card names are inspectable");
                        game.render(); previewImage=SDL_RenderReadPixels(game.renderer,nullptr);
                        check(previewImage && SDL_SavePNG(previewImage,(preview.string()+"-collection.png").c_str()),"Save public card collection screenshot"); SDL_DestroySurface(previewImage);
                        clickDock(game,game.turnPanel.collectionButton_);
                        check(!game.turnPanel.collectionView_,"Open local card abilities");
                        game.render(); previewImage=SDL_RenderReadPixels(game.renderer,nullptr);
                        check(previewImage && SDL_SavePNG(previewImage,(preview.string()+"-abilities.png").c_str()),"Save abilities");
                        SDL_DestroySurface(previewImage);
                        click(game,game.closeButton.center().x,game.closeButton.center().y);
                        check(!game.turnPanel.cardsView_,"Return to normal Flight controls");

                        break;
                    }
                }
            }
            synchronized(game, {TurnAction::FinishFlight});
        }
        check(established == 3 && discoveries > 0, "Three explicit SDL station confirmations after discovery");
        host.lobby.leave(); client.lobby.leave();
        host.shutdown(); client.shutdown();
        std::filesystem::current_path(originalDirectory);
    }
};
int main(int argc, char** argv)
{
    try { check(argc == 4, "Board/catalog/preview arguments"); GameBoardIntegrationTest::run(argv[1],argv[2],argv[3]); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
