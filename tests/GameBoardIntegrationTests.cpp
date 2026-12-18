#include "EncounterTestSupport.hpp"
#include "Game.hpp"
#include "SpaceArt.hpp"
#include "board/BoardSerializer.hpp"

#include <chrono>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <queue>
#include <source_location>
#include <thread>

using namespace std::chrono_literals;

namespace
{
void check(bool condition, const char* message)
{
    if (!condition) { std::cerr << message << ": " << SDL_GetError() << '\n'; std::exit(1); }
}
}

struct GameBoardIntegrationTest
{
    static void run(const std::filesystem::path& maps, const char* preview)
    {
        const auto originalDirectory = std::filesystem::current_path();
        const auto temporary = originalDirectory / ("game-board-test-"
            + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        const auto mapFile = temporary / "assets/boards/classic.json";
        const auto alternativeFile = temporary / "assets/boards/tagged-starts.json";
        const auto invalidFile = temporary / "assets/boards/zz-invalid.json";
        std::filesystem::create_directories(mapFile.parent_path());
        std::filesystem::copy_file(maps / "classic.json", mapFile);
        auto alternative = board::BoardSerializer::load(maps / "classic.json");
        alternative.name = "Temporary alternate layout";
        alternative.sectors.erase(std::find_if(alternative.sectors.begin(), alternative.sectors.end(), [](const auto& s) {
            return s.type == board::SectorType::OneStar;
        }));
        board::BoardSerializer::save(alternative, alternativeFile);
        const auto catalogFile = temporary / "assets/sectors/starfarers_sector_catalog.json";
        std::filesystem::create_directories(catalogFile.parent_path());
        std::filesystem::copy_file(maps.parent_path() / "sectors/starfarers_sector_catalog.json", catalogFile);
        std::ofstream(invalidFile) << "{ invalid json";
        std::filesystem::current_path(temporary);

        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        constexpr std::uint16_t port = 45875;
        Game game(port);
        Game otherGame(port, maps.parent_path() / "sectors/starfarers_sector_catalog.json");
        auto& peer = otherGame.lobby;
        check(game.lobby.setIdentity("Host", {240, 80, 90}) && peer.setIdentity("Client", {70, 180, 255}), "Choose distinct owner colors");
        check(game.init() && otherGame.init(), "Initialize two actual Games with headless SDL windows");
        const auto pump = [&](auto done, std::source_location location = std::source_location::current())
        {
            const auto deadline = std::chrono::steady_clock::now() + 8s;
            do
            {
                game.update(0.005f);
                otherGame.update(0.005f);
                if (game.lobby.state()==LanLobby::State::Error || peer.state()==LanLobby::State::Error)
                {
                    std::cerr << "LAN error at " << location.line() << " " << game.lobby.status() << " / " << peer.status() << '\n';
                    check(false,"Unexpected synchronization failure");
                }
                if (done()) return;
                std::this_thread::sleep_for(5ms);
            } while (std::chrono::steady_clock::now() < deadline);
            std::cerr << game.lobby.status() << '\n' << peer.status() << '\n';
            std::cerr << "Waiting at line " << location.line() << '\n';
            check(false, "LAN transition timed out");
        };
        const auto click = [&](float x, float y) {
            SDL_Event event{};
            event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            event.button.windowID = SDL_GetWindowID(game.window);
            event.button.button = SDL_BUTTON_LEFT;
            event.button.x = x; event.button.y = y;
            check(SDL_PushEvent(&event), "Queue button press");
            event.type = SDL_EVENT_MOUSE_BUTTON_UP;
            check(SDL_PushEvent(&event), "Queue button release");
            game.handleEvents();
        };

        const auto menuCapture=[&](const char* suffix) {
            if (!preview) return;
            game.render();
            auto* image=SDL_RenderReadPixels(game.renderer,nullptr);
            check(image && SDL_SavePNG(image,(std::string(preview)+suffix+".png").c_str()),"Menu capture");
            SDL_DestroySurface(image);
        };
        menuCapture("-menu");
        click(150,350);
        click(150,204);
        check(game.menuView==Game::MenuView::Profile,"Open profile editor");
        menuCapture("-profile");
        click(140,440);
        click(160,514);
        check(game.menuView==Game::MenuView::Controls,"Open controls");
        click(140,440);
        click(170,430);
        pump([&] { return game.lobby.state() == LanLobby::State::Hosting; });
        peer.begin();
        pump([&] { return game.lobby.canStart() && peer.roster().size() == 2; });
        const auto classicDefinition = *game.lobby.selectedBoard();
        click(800, 275);
        check(game.settingsPanel.isOpen(), "Match Settings button opens modal");
        const auto initialSettings = game.lobby.settings();
        click(810, 600);
        check(!game.lobby.matchStarted(), "Modal blocks Start Match underneath");
        click(830, 210);
        check(game.lobby.selectedBoard() == classicDefinition, "Modal blocks board selection underneath");
        click(800, 247); // Custom mode.
        click(860, 300); // Four rounds.
        game.update(0);
        check(game.settingsPanel.placementPreview()->roundsPerPlayer == 4, "Preview updates after control edits");
        pump([&] { return peer.settings() == game.lobby.settings(); });
        check(peer.startingPlacementPlan() == game.lobby.startingPlacementPlan(), "Live UI settings produce identical client plan");
        if (preview)
        {
            game.render();
            SDL_Surface* frame = SDL_RenderReadPixels(game.renderer, nullptr);
            check(frame && SDL_SavePNG(frame, (std::string(preview) + "-settings.png").c_str()), "Save settings menu preview");
            SDL_DestroySurface(frame);
        }
        click(950, 90);
        check(!game.settingsPanel.isOpen() && !game.lobby.matchStarted(), "Close is consumed without click-through");
        click(800, 275);
        check(game.settingsPanel.isOpen() && game.lobby.settings().customStartingPlacementRounds == 4, "Reopen retains values");
        SDL_Event held{}; held.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        held.button.windowID = SDL_GetWindowID(game.window);
        held.button.button = SDL_BUTTON_LEFT; held.button.x = 100; held.button.y = 460;
        SDL_PushEvent(&held); game.handleEvents(); // Press Start's location while modal owns input.
        SDL_Event escape{}; escape.type = SDL_EVENT_KEY_DOWN; escape.key.key = SDLK_ESCAPE;
        SDL_PushEvent(&escape); game.handleEvents();
        check(!game.settingsPanel.isOpen(), "Escape closes the modal through Game event routing");
        held.type = SDL_EVENT_MOUSE_BUTTON_UP;
        SDL_PushEvent(&held); game.handleEvents();
        check(!game.lobby.matchStarted(), "Release after Escape cannot activate a control beneath the modal");
        check(game.lobby.setSettings(initialSettings), "Restore classic mode for match lifecycle tests");
        SDL_SetWindowSize(game.window, 1920, 1080);
        game.render();
        click(1200, 412.5f); // Same settings button in resized physical coordinates.
        check(game.settingsPanel.isOpen(), "Logical input conversion opens menu after resize");
        SDL_Event wheel{}; wheel.type = SDL_EVENT_MOUSE_WHEEL;
        wheel.wheel.windowID = SDL_GetWindowID(game.window);
        wheel.wheel.mouse_x = 750; wheel.wheel.mouse_y = 600; wheel.wheel.y = -100;
        SDL_PushEvent(&wheel); game.handleEvents();
        check(game.settingsPanel.scrollOffset() == 540, "Wheel position converts correctly after resize");
        click(1378.5f, 840); // Goods slider: logical (919,560).
        check(game.lobby.settings().startingGoods == 10, "Scrolled slider responds correctly after resize");
        if (preview)
        {
            game.render();
            SDL_Surface* frame = SDL_RenderReadPixels(game.renderer, nullptr);
            check(frame && SDL_SavePNG(frame, (std::string(preview) + "-settings-scrolled.png").c_str()), "Save scrolled settings preview");
            SDL_DestroySurface(frame);
        }
        SDL_PushEvent(&escape); game.handleEvents();
        SDL_SetWindowSize(game.window, 1280, 720);
        game.render();
        check(game.lobby.setSettings(initialSettings), "Restore settings after resized UI checks");
        click(830, 210); // Next layout.
        const auto hostDefinition = board::BoardSerializer::load(alternativeFile);
        pump([&] { return peer.selectedBoard() == hostDefinition; });
        check(game.settingsPanel.placementPreview() == std::optional{game.lobby.startingPlacementPlan()},
            "Preview refreshes on board changes");
        check(game.lobby.selectedBoard() == hostDefinition && hostDefinition != classicDefinition,
              "Next button selects and synchronizes a different layout");
        click(830, 210); // Invalid file must preserve the previous choice.
        check(game.lobby.selectedBoard() == hostDefinition, "Invalid file preserves accepted selection");
        game.render();
        click(690, 210); // Previous returns to the valid file.
        game.render();
        if (preview)
        {
            SDL_Surface* frame = SDL_RenderReadPixels(game.renderer, nullptr);
            check(frame && SDL_SavePNG(frame, (std::string(preview) + "-lobby.png").c_str()), "Save lobby selector preview");
            SDL_DestroySurface(frame);
        }
        // The selected data is frozen in memory: no match-time filesystem dependency.
        std::filesystem::remove(mapFile);
        std::filesystem::remove(alternativeFile);
        std::filesystem::remove(invalidFile);
        auto shipSettings=game.lobby.settings();
        shipSettings.startingOre=shipSettings.startingFuel=shipSettings.startingCarbon=shipSettings.startingFood=shipSettings.startingGoods=2;
        check(game.lobby.setSettings(shipSettings),"Configure construction UI resources");
        check(game.lobby.startMatch(42), "Start host match");
        pump([&] { return peer.matchStarted() && game.matchBoard.data().has_value(); });
        check(game.lobby.matchSetup() == peer.matchSetup(), "Public starting contents agree");
        check(otherGame.matchBoard.data() && otherGame.matchBoard.data()->definition == hostDefinition,
              "Second Game initializes the same board");
        check(game.gameRules.has_value() && game.lobby.colonyDraft()->players().size() == 2, "Preserve runtime initialization");
        check(game.matchBoard.data()->definition == hostDefinition, "Match uses host-selected data after files disappear");
        const auto dockPoint = [](const Game& view, const Button& control) {
            const auto p = view.popup==Game::Popup::None ? control.center() : view.layout.toScreen(control.center());
            return BoardPoint{p.x,p.y};
        };
        const auto playDraft = [&] {
            check(game.lobby.colonyDraft()->order() == peer.colonyDraft()->order(), "Actual Games share draft order");
            const auto sites = game.lobby.colonyDraft()->plan().sites;
            const int total = game.lobby.colonyDraft()->plan().totalPlacements;
            for (int turn = 0; turn < total; ++turn)
            {
                Game& actor = game.lobby.colonyDraft()->activePlayer() == game.lobby.localPlayerId() ? game : otherGame;
                const auto clickActor = [&](BoardPoint logical) {
                    float x = 0, y = 0;
                    SDL_RenderCoordinatesToWindow(actor.renderer, static_cast<float>(logical.x), static_cast<float>(logical.y), &x, &y);
                    SDL_Event e{}; e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    e.button.windowID = SDL_GetWindowID(actor.window); e.button.button = SDL_BUTTON_LEFT;
                    e.button.x = x; e.button.y = y;
                    SDL_PushEvent(&e); e.type = SDL_EVENT_MOUSE_BUTTON_UP; SDL_PushEvent(&e);
                    actor.handleEvents();
                };
                const auto node = sites[turn];
                const auto point = actor.boardRenderer.toScreen(BoardRenderer::world(node), actor.layout.board);
                if (preview && turn==0)
                {
                    for (double seconds : {0.,.8})
                    {
                        actor.planetSeconds=seconds;
                        actor.render();
                        auto* image=SDL_RenderReadPixels(actor.renderer,nullptr);
                        const auto suffix=seconds==0 ? "-markers-min.png" : "-markers-max.png";
                        check(image && SDL_SavePNG(image,(std::string(preview)+suffix).c_str()),"Capture legal marker phase");
                        SDL_DestroySurface(image);
                        check(BoardNodePicker::pick(actor.matchBoard.data()->topology,actor.boardRenderer,actor.layout.board,point)==node
                              && actor.lobby.colonyDraft()->completedPlacements()==0,"Fixed pick center and unchanged state");
                    }
                }
                clickActor(point);
                check(actor.colonyPanel.picker().selected() == node, "Actual node click selects stable coordinate");
                check(actor.lobby.colonyDraft()->completedPlacements() == turn, "Selecting does not place");
                check(actor.colonyPanel.placeButton_.isVisible(), "Legal selection immediately shows confirmation");
                actor.render();
                if (preview && turn == 0)
                {
                    SDL_Surface* frame = SDL_RenderReadPixels(actor.renderer, nullptr);
                    check(frame && SDL_SavePNG(frame, (std::string(preview) + "-selection.png").c_str()), "Save selected-node UI");
                    SDL_DestroySurface(frame);
                }
                clickActor(dockPoint(actor,actor.colonyPanel.placeButton_));
                clickActor(dockPoint(actor,actor.colonyPanel.placeButton_)); // Rapid second confirmation cannot create another colony.
                pump([&] { return game.lobby.colonyDraft()->completedPlacements() == turn + 1
                    && peer.colonyDraft()->completedPlacements() == turn + 1; });
                check(!actor.colonyPanel.picker().selected(), "Accepted placement clears selection");
                check(game.lobby.colonyDraft()->boardState() == peer.colonyDraft()->boardState(), "Both Games agree on occupancy");
                game.render(); otherGame.render();
                for (Game* view : {&game, &otherGame})
                {
                    SDL_Surface* frame = SDL_RenderReadPixels(view->renderer, nullptr);
                    const auto center = view->boardRenderer.toScreen(BoardRenderer::world(node), view->layout.board);
                    Uint8 r = 0, g = 0, b = 0, a = 0;
                    check(frame && SDL_ReadSurfacePixel(frame, static_cast<int>(center.x), static_cast<int>(center.y), &r, &g, &b, &a), "Read colony pixel");
                    SDL_DestroySurface(frame);
                    const auto roster = view->lobby.roster();
                    const int owner = view->lobby.colonyDraft()->boardState().settlements().at(node).ownerPlayerId;
                    const auto identity = std::find_if(roster.begin(), roster.end(), [owner](const auto& p) { return p.id == owner; });
                    check(identity != roster.end() && PlayerColor{r, g, b} == identity->color, "Rendered colony RGB matches authoritative owner ID");
                }
            }
            check(game.lobby.colonyDraft()->complete() && peer.colonyDraft()->complete(), "Both Games finish the draft");
            check(game.lobby.colonyDraft()->phase() == MatchSetupPhase::StartingSpaceports
                && peer.colonyDraft()->phase() == MatchSetupPhase::StartingSpaceports, "Both Games enter spaceport selection");
            const auto clickView = [&](Game& view, BoardPoint logical) {
                float x = 0, y = 0;
                SDL_RenderCoordinatesToWindow(view.renderer, static_cast<float>(logical.x), static_cast<float>(logical.y), &x, &y);
                SDL_Event e{}; e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                e.button.windowID = SDL_GetWindowID(view.window); e.button.button = SDL_BUTTON_LEFT;
                e.button.x = x; e.button.y = y;
                SDL_PushEvent(&e); e.type = SDL_EVENT_MOUSE_BUTTON_UP; SDL_PushEvent(&e); view.handleEvents();
            };
            for (int turn = 0; turn < 2; ++turn)
            {
                const int id = game.lobby.colonyDraft()->order()[turn];
                Game& actor = id == game.lobby.localPlayerId() ? game : otherGame;
                Game& waiting = id == game.lobby.localPlayerId() ? otherGame : game;
                check(actor.lobby.colonyDraft()->activePlayer() == id, "Spaceport UI follows original order");
                const auto& settlements = actor.lobby.colonyDraft()->boardState().settlements();
                const auto own = std::find_if(settlements.begin(), settlements.end(), [id](const auto& s) {
                    return s.second.ownerPlayerId == id && s.second.type == SettlementType::Colony;
                });
                const auto other = std::find_if(settlements.begin(), settlements.end(), [id](const auto& s) {
                    return s.second.ownerPlayerId != id;
                });
                const auto node = own->first;
                const auto revision = actor.lobby.colonyDraft()->revision();
                clickView(waiting, waiting.boardRenderer.toScreen(BoardRenderer::world(other->first), waiting.layout.board));
                clickView(waiting, dockPoint(waiting,waiting.colonyPanel.placeButton_));
                check(!waiting.lobby.placementPending() && waiting.lobby.colonyDraft()->revision() == revision,
                    "Waiting player's confirm is disabled");
                // Clear the waiting player's local inspection before comparing board frames later.
                waiting.colonyPanel.reset();
                for (auto invalid : {other->first, hostDefinition.sectors.front().node})
                {
                    clickView(actor, actor.boardRenderer.toScreen(BoardRenderer::world(invalid), actor.layout.board));
                    clickView(actor, dockPoint(actor,actor.colonyPanel.placeButton_));
                    check(!actor.lobby.placementPending() && actor.lobby.colonyDraft()->revision() == revision,
                        "Foreign settlement and center cannot enable confirmation");
                }
                clickView(actor, actor.boardRenderer.toScreen(BoardRenderer::world(node), actor.layout.board));
                check(actor.colonyPanel.picker().selected() == node && actor.lobby.colonyDraft()->revision() == revision,
                    "Selecting owned colony does not auto-upgrade");
                actor.render();
                if (preview && turn == 0)
                {
                    SDL_Surface* frame = SDL_RenderReadPixels(actor.renderer, nullptr);
                    check(frame && SDL_SavePNG(frame, (std::string(preview) + "-spaceport-selection.png").c_str()), "Save upgrade selection UI");
                    SDL_DestroySurface(frame);
                }
                clickView(actor, dockPoint(actor,actor.colonyPanel.placeButton_));
                if (actor.lobby.state() == LanLobby::State::Joined)
                    check(actor.lobby.placementPending() && actor.colonyPanel.picker().selected() == node
                        && actor.lobby.colonyDraft()->boardState().settlements().at(node).type == SettlementType::Colony,
                        "Pending upgrade retains selection and waits for authoritative type change");
                clickView(actor, dockPoint(actor,actor.colonyPanel.placeButton_));
                pump([&] { return game.lobby.colonyDraft()->revision() == revision + 1
                    && peer.colonyDraft()->revision() == revision + 1; });
                check(!actor.colonyPanel.picker().selected() && !actor.lobby.placementPending(), "Accepted upgrade clears submitted selection");
                check(game.lobby.colonyDraft()->boardState() == peer.colonyDraft()->boardState(), "Both Games agree on spaceport type and owner");
                for (Game* view : {&game, &otherGame})
                {
                    view->render();
                    SDL_Surface* frame = SDL_RenderReadPixels(view->renderer, nullptr);
                    const auto center = view->boardRenderer.toScreen(BoardRenderer::world(node), view->layout.board);
                    Uint8 r = 0, g = 0, b = 0, a = 0;
                    check(frame && SDL_ReadSurfacePixel(frame, static_cast<int>(center.x), static_cast<int>(center.y), &r, &g, &b, &a), "Read spaceport center");
                    const auto roster = view->lobby.roster();
                    const auto identity = std::find_if(roster.begin(), roster.end(), [id](const auto& p) { return p.id == id; });
                    check(PlayerColor{r, g, b} == identity->color, "Spaceport preserves synchronized owner RGB");
                    check(SDL_ReadSurfacePixel(frame, static_cast<int>(center.x) + 12, static_cast<int>(center.y), &r, &g, &b, &a)
                        && r == 245 && g == 245 && b == 250, "Spaceport has an outer diamond beyond colony square");
                    SDL_DestroySurface(frame);
                }
            }
            check(game.lobby.colonyDraft()->phase() == MatchSetupPhase::StartingShips
                && peer.colonyDraft()->phase() == MatchSetupPhase::StartingShips, "Both Games enter ship deployment");
            for (int turn = 0; turn < 2; ++turn)
            {
                const int id = game.lobby.colonyDraft()->activePlayer();
                Game& actor = id == game.lobby.localPlayerId() ? game : otherGame;
                const auto node = actor.lobby.colonyDraft()->legalLaunchSites(id).front();
                const auto revision = actor.lobby.colonyDraft()->revision();
                clickView(actor, actor.boardRenderer.toScreen(BoardRenderer::world(node), actor.layout.board));
                check(actor.colonyPanel.picker().selected() == node && actor.lobby.colonyDraft()->revision() == revision,
                    "Ship node selection does not auto-deploy");
                check(actor.shipActions && !actor.confirmation && actor.shipActions->node==node &&
                    actor.shipActions->colony.button.isVisible() && actor.shipActions->trade.button.isVisible(),
                    "Two contextual actions replace the starting confirmation");
                check(!(id==game.lobby.localPlayerId()?otherGame:game).shipActions,"Waiting player cannot deploy");
                const auto mouse=[&](SDL_EventType type,SDL_FPoint p) {
                    SDL_Event event{}; event.type=type; event.button.button=SDL_BUTTON_LEFT;
                    event.button.x=p.x; event.button.y=p.y;
                    actor.handleMatchEvent(event);
                };
                mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,actor.shipActions->colony.button.center());
                mouse(SDL_EVENT_MOUSE_BUTTON_UP,actor.shipActions->trade.button.center());
                check(!actor.lobby.placementPending() && actor.lobby.colonyDraft()->revision()==revision,
                      "Press and release on different ship types cancel");
                const auto start=actor.shipActions->trade.button.center();
                mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,start);
                actor.boardRenderer.transform({0,0},{-2000,0},1,actor.layout.board);
                actor.syncConfirmation();
                check(!actor.shipActions,"Off-screen actions disappear");
                actor.boardRenderer.fit(actor.matchBoard.data()->topology,actor.layout.board);
                actor.syncConfirmation();
                mouse(SDL_EVENT_MOUSE_BUTTON_UP,start);
                check(actor.shipActions && !actor.lobby.placementPending() && actor.lobby.colonyDraft()->revision()==revision,
                      "Returning to the node cannot restore a canceled press");
                if (preview && turn == 0)
                {
                    actor.boardRenderer.transform(actor.target,{560,380},2,actor.layout.board);
                    actor.render();
                    check(actor.shipActions && actor.shipActions->bounds.y+actor.shipActions->bounds.h<actor.target.y,
                          "Ship choices follow camera above the node");
                    SDL_Surface* frame = SDL_RenderReadPixels(actor.renderer, nullptr);
                    check(frame && SDL_SavePNG(frame, (std::string(preview) + "-ship-selection.png").c_str()), "Save ship selection UI");
                    SDL_DestroySurface(frame);
                }
                const auto action=dockPoint(actor,turn==0 ? actor.shipActions->colony.button : actor.shipActions->trade.button);
                clickView(actor,action);
                check(!actor.shipActions,"Both actions disappear on submission");
                if (actor.lobby.state() == LanLobby::State::Joined)
                    check(actor.lobby.placementPending() && actor.lobby.colonyDraft()->boardState().shipCount(id) == 0,
                        "Client ship stays absent pending host approval");
                clickView(actor,action);
                actor.boardRenderer.fit(actor.matchBoard.data()->topology,actor.layout.board);
                pump([&] { return game.lobby.colonyDraft()->revision() == revision + 1 && peer.colonyDraft()->revision() == revision + 1; });
                check(!actor.colonyPanel.picker().selected(), "Accepted ship clears selection");
                const auto* ship = actor.lobby.colonyDraft()->boardState().shipAt(node);
                check(ship && ship->type == (turn == 0 ? ShipType::Colony : ShipType::Trade), "UI deploys selected ship type");
                check(game.lobby.colonyDraft()->boardState() == peer.colonyDraft()->boardState(), "Ship IDs, owners and positions synchronize");
            }
            for (int turn = 0; turn < 2; ++turn)
            {
                const int id = game.lobby.colonyDraft()->activePlayer();
                Game& actor = id == game.lobby.localPlayerId() ? game : otherGame;
                const auto revision = actor.lobby.colonyDraft()->revision();
                actor.render();
                if (preview && turn == 0)
                {
                    SDL_Surface* frame = SDL_RenderReadPixels(actor.renderer, nullptr);
                    check(frame && SDL_SavePNG(frame, (std::string(preview) + "-bonus-selection.png").c_str()), "Save bonus selection UI");
                    SDL_DestroySurface(frame);
                }
                clickView(actor, dockPoint(actor,actor.colonyPanel.bonusButtons_[0])); // Choose one of the two boosters.
                clickView(actor, dockPoint(actor,actor.colonyPanel.bonusButtons_[0]));
                pump([&] { return game.lobby.colonyDraft()->revision() > revision && peer.colonyDraft()->revision() > revision; });
                check(actor.lobby.colonyDraft()->players().at(id).equipment[0] == actor.lobby.settings().startingBoosters + 1,
                    "UI bonus adds to configured equipment");
            }
            for (Game* view : {&game, &otherGame})
            {
                const auto& setup = *view->lobby.colonyDraft();
                check(setup.phase() == MatchSetupPhase::ReadyForFirstTurn && setup.startingPlayer() == setup.order().front(),
                    "Both actual Game windows reach ready with original starting player");
                check(setup.privateHand(view->lobby.localPlayerId()) != nullptr, "Ready UI has validated own private hand");
                if (view->lobby.state() == LanLobby::State::Joined)
                    for (int id : setup.order()) if (id != view->lobby.localPlayerId())
                        check(!setup.privateHand(id), "Client Game cannot read opponent hand");
                view->colonyPanel.reset();
            }
            for (int id : game.lobby.colonyDraft()->order())
            {
                const auto& state = game.lobby.colonyDraft()->boardState();
                check(state.colonyCount(id) == game.lobby.colonyDraft()->plan().roundsPerPlayer - 1
                    && state.spaceportCount(id) == 1
                    && GameRules::settlementVictoryPoints(state, id) == game.lobby.colonyDraft()->plan().roundsPerPlayer + 1,
                    "Final piece counts and score derive from authoritative occupancy");
            }
        };
        playDraft();
        const auto capturePresentation = [&](Game& view, const char* suffix) {
            check(view.hud.presenting(),"New committed result starts presentation");
            if (preview) {
                view.render();
                auto* frame=SDL_RenderReadPixels(view.renderer,nullptr);
                check(frame && SDL_SavePNG(frame,(std::string(preview)+suffix+".png").c_str()),"Save result");
                SDL_DestroySurface(frame);
            }
        };
        const auto clickAcrossFrames = [&](Game& view, float x, float y, Uint8 button = SDL_BUTTON_LEFT) {
            view.hud.advancePresentation(5);
            SDL_Event e{}; e.type = SDL_EVENT_MOUSE_BUTTON_DOWN; e.button.button = button;
            e.button.windowID = SDL_GetWindowID(view.window);
            SDL_RenderCoordinatesToWindow(view.renderer,x,y,&e.button.x,&e.button.y);
            SDL_PushEvent(&e); view.handleEvents(); view.update(0.016f);
            e.type = SDL_EVENT_MOUSE_BUTTON_UP; SDL_PushEvent(&e); view.handleEvents();
        };
        const auto clickDock = [&](Game& view, const Button& control) {
            const auto p = view.popup==Game::Popup::None ? control.center() : view.layout.toScreen(control.center());
            clickAcrossFrames(view,p.x,p.y);
        };
        const auto clickTool = [&](Game& view, const Button& control) {
            const auto p = control.center();
            clickAcrossFrames(view,p.x,p.y);
        };
        const auto openPanel = [&](Game& view, const Button& control) {
            if (view.popup!=Game::Popup::None) clickTool(view,view.closeButton);
            clickTool(view,control);
            view.syncControls();
        };
        const auto savePanel = [&](Game& view, const char* suffix) {
            if (!preview) return;
            view.render();
            auto* frame=SDL_RenderReadPixels(view.renderer,nullptr);
            check(frame && SDL_SavePNG(frame,(std::string(preview)+suffix+".png").c_str()),"Save popup");
            SDL_DestroySurface(frame);
        };
        // Exercise real SDL window conversion in both directions, including compact mode.
        for (const auto size : {SDL_Point{800,600}, SDL_Point{1024,768}, SDL_Point{1600,900}, SDL_Point{1280,720}})
        {
            check(SDL_SetWindowSize(game.window,size.x,size.y),"Resize match");
            SDL_SyncWindow(game.window);
            game.handleEvents();
            game.render();
            const auto& l = game.layout;
            check(l.compact==(size.x<=1024),"Match responds to aspect changes");
            const auto node=game.lobby.colonyDraft()->plan().sites.front();
            const auto p=game.boardRenderer.toScreen(BoardRenderer::world(node),l.board);
            clickAcrossFrames(game,float(p.x),float(p.y));
            check(game.colonyPanel.picker().selected()==node,"Pick a stable board node after resize");
            // Releasing a button after a size change, even over the same
            // logical location, must not open the panel.
            const auto tool=game.turnPanel.cardsButton_.center();
            SDL_Event heldButton{};
            heldButton.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
            heldButton.button.button=SDL_BUTTON_LEFT;
            heldButton.button.x=tool.x; heldButton.button.y=tool.y;
            game.handleMatchEvent(heldButton);
            SDL_Event resized{}; resized.type=SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED;
            game.handleMatchEvent(resized);
            heldButton.type=SDL_EVENT_MOUSE_BUTTON_UP;
            game.handleMatchEvent(heldButton);
            check(!game.turnPanel.cardsView_,"Resizing invalidates a held panel press");
            clickDock(game,game.turnPanel.cardsButton_);
            check(game.turnPanel.cardsView_,"Translated button opens the collection after resize");
            if (size.x==800) savePanel(game,"-compact");
            clickTool(game,game.closeButton);
            check(!game.turnPanel.cardsView_,"Collection returns without click-through");
            game.colonyPanel.reset();
            game.render();
            if (preview && size.x!=1280)
            {
                auto* image=SDL_RenderReadPixels(game.renderer,nullptr);
                check(image && SDL_SavePNG(image,(std::string(preview)+"-"+std::to_string(size.x)+".png").c_str()),"Resize preview");
                SDL_DestroySurface(image);
            }
        }
        auto frozenPieces = game.lobby.colonyDraft()->boardState();
        int uiTrades = 0, uiPurchases = 0, uiShips = 0, uiMoves = 0;
        for (int round = 1; round <= 4; ++round)
        {
            check(game.lobby.turn() && peer.turn(), "Both Game interfaces have turn state");
            Game& actor = game.lobby.localPlayerId() == game.lobby.turn()->pilot1() ? game : otherGame;
            Game& waiting = &actor == &game ? otherGame : game;
            actor.turnPanel.update(actor.lobby); waiting.turnPanel.update(waiting.lobby);
            check(!actor.turnPanel.action_.isVisible() && !waiting.turnPanel.action_.isVisible(),
                "Production needs no user input");
            for (Game* screen : {&actor,&waiting})
            {
                const auto& state=*screen->lobby.colonyDraft();
                check(screen->hud.hand && *screen->hud.hand==*state.privateHand(screen->lobby.localPlayerId()),
                    "HUD uses the validated local hand for all five resource counts");
            }
            if (round==1)
            {
                waiting.render();
                auto* frame=SDL_RenderReadPixels(waiting.renderer,nullptr);
                check(frame!=nullptr,"Read waiting HUD");
                if (preview) check(SDL_SavePNG(frame,(std::string(preview)+"-waiting.png").c_str()),"Save waiting player");
                for (int i=0;i<5;++i)
                {
                    const auto card=waiting.layout.card(i);
                    const auto color=art::resources[i];
                    Uint8 r,g,b,a;
                    check(SDL_ReadSurfacePixel(frame,int(card.x+10),int(card.y+card.h-2),&r,&g,&b,&a) &&
                        r==color.r && g==color.g && b==color.b,"Card displays the game's resource color");
                    int light=0;
                    for(int y=int(card.y+7);y<card.y+card.h-9;++y)
                        for(int x=int(card.x+5);x<card.x+card.w*.45f;++x)
                        {
                            SDL_ReadSurfacePixel(frame,x,y,&r,&g,&b,&a);
                            if (std::max({r,g,b})>140) ++light;
                        }
                    check(light>70,"Distinct illustrated region on every card");
                }
                SDL_DestroySurface(frame);
                const auto before=actor.boardRenderer.toScreen({0,0},actor.layout.board);
                SDL_Event press{};
                press.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
                press.button.button=SDL_BUTTON_MIDDLE;
                press.button.x=actor.layout.history.x+10; press.button.y=actor.layout.history.y+10;
                actor.handleMatchEvent(press);
                SDL_Event motion{}; motion.type=SDL_EVENT_MOUSE_MOTION; motion.motion.state=SDL_BUTTON_MMASK;
                motion.motion.x=300; motion.motion.y=310; motion.motion.xrel=-100;
                actor.handleMatchEvent(motion);
                const auto after=actor.boardRenderer.toScreen({0,0},actor.layout.board);
                check(before.x==after.x && before.y==after.y,"UI drag cannot capture board pan");
                actor.cancelMatchInput();
            }
            const auto waitingRevision = waiting.lobby.colonyDraft()->revision();
            clickDock(waiting,waiting.turnPanel.action_);
            check(waiting.lobby.colonyDraft()->revision() == waitingRevision && !waiting.lobby.placementPending(),
                "Hidden Roll Dice cannot submit through former bounds");
            const auto waitingHand = *waiting.lobby.colonyDraft()->privateHand(waiting.lobby.localPlayerId());
            const auto revision = game.lobby.colonyDraft()->revision();
            game.lobby.update(.3f);
            pump([&] { return game.lobby.colonyDraft()->revision() > revision && peer.colonyDraft()->revision() > revision; });
            check(game.lobby.turn()->die1() == peer.turn()->die1() && game.lobby.turn()->die2() == peer.turn()->die2(), "Both Game windows show identical dice");
            if (round==1)
            {
                capturePresentation(actor,"-rolling");
                actor.hud.advancePresentation(1);
                capturePresentation(actor,"-dice");
                actor.hud.advancePresentation(2);
                actor.update(0);
                check(!actor.hud.presenting(),"Duplicate revision does not replay dice");
            }
            const auto afterHand = *waiting.lobby.colonyDraft()->privateHand(waiting.lobby.localPlayerId());
            if (waitingHand != afterHand)
            {
                check(!waiting.observer.resources().empty(), "Waiting Game shows a committed hand-change notification");
                for (int i = 0; i < 5; ++i)
                    check(waiting.observer.resources().front().delta[i] == afterHand[i] - waitingHand[i],
                        "Waiting window notification reports exact private resource delta");
            }
            while (!game.lobby.turn()->pendingDiscards().empty())
            {
                const auto [id, required] = *game.lobby.turn()->pendingDiscards().begin();
                Game& discarder = id == game.lobby.localPlayerId() ? game : otherGame;
                check(discarder.turnPanel.context(discarder.lobby).discard, "Required off-turn discard controls remain available");
                check(!actor.turnPanel.context(actor.lobby).steal, "Roller cannot steal before all discards complete");
                int left = required;
                for (int type=0;type<5 && left;++type)
                {
                    const int n = std::min(left,std::max(0,discarder.lobby.colonyDraft()->privateHand(id)->at(type)-1));
                    for (int i=0;i<n;++i) clickDock(discarder,discarder.turnPanel.plus_[type]);
                    left -= n;
                }
                const auto before = game.lobby.colonyDraft()->revision();
                clickDock(discarder,discarder.turnPanel.action_);
                pump([&] { return game.lobby.colonyDraft()->revision()>before && peer.colonyDraft()->revision()>before; });
            }
            if (game.lobby.turn()->step()==ProductionStep::Steal)
            {
                check(actor.turnPanel.targets_.size()==1 && waiting.turnPanel.targets_.empty(),"Only the real opponent is shown");
                check(actor.turnPanel.targets_.front().player.id==waiting.lobby.localPlayerId(),"Correct steal identity");
                clickDock(actor,actor.turnPanel.targets_.front().action);
                pump([&] { return game.lobby.turn()->phase()==TurnPhase::TradeAndBuild && peer.turn()->phase()==TurnPhase::TradeAndBuild; });
            }
            check(game.lobby.turn()->phase()==TurnPhase::TradeAndBuild,"Production finishes in Game UI");
            check(!waiting.turnPanel.action_.isVisible() && !waiting.turnPanel.trade_.isVisible()
                && !waiting.shipActions, "Waiting player has no Trade & Build actions");
            const int id = actor.lobby.localPlayerId();
            const auto report = actor.lobby.turn()->report();
            if (round == 1)
            {
                const int partner = waiting.lobby.localPlayerId();
                const auto mine = *actor.lobby.colonyDraft()->privateHand(id);
                const auto theirs = *waiting.lobby.colonyDraft()->privateHand(partner);
                const auto bank = actor.lobby.turn()->supply();
                const auto commit = [&](Game& view, const Button& control, std::source_location line = std::source_location::current()) {
                    if (!control.isVisible()) throw std::runtime_error("Missing control at " + std::to_string(line.line()));
                    const auto before = game.lobby.colonyDraft()->revision();
                    clickDock(view,control);
                    if (view.lobby.placementPending())
                        check(!view.turnPanel.sendOffer_.isVisible(), "No duplicate trade submissions while awaiting host");
                    pump([&] { return game.lobby.colonyDraft()->revision() == before + 1 && peer.colonyDraft()->revision() == before + 1; },line);
                };
                const auto card = [&](int i, Uint8 button = SDL_BUTTON_LEFT) {
                    const auto b = actor.layout.card(i);
                    clickAcrossFrames(actor,b.x+b.w/2,b.y+b.h/2,button);
                };
                const auto rev = actor.lobby.colonyDraft()->revision();
                card(0);
                if (mine[0]>=3 && mine[2]>=3)
                {
                    card(0); card(0); card(2); card(2); card(2);
                    clickDock(actor,actor.turnPanel.requests_[4]); clickDock(actor,actor.turnPanel.requests_[4]);
                    check(actor.turnPanel.trade_.isVisible() && actor.turnPanel.sendOffer_.isVisible(),"Both supply and player actions available");
                    if (preview)
                    {
                        actor.render(); auto* frame=SDL_RenderReadPixels(actor.renderer,nullptr);
                        check(frame && SDL_SavePNG(frame,(std::string(preview)+"-batch.png").c_str()),"Save mixed exchange"); SDL_DestroySurface(frame);
                    }
                    clickDock(actor,actor.turnPanel.clearTrade_);
                    card(0);
                }
                check(actor.turnPanel.drafting() && !actor.turnPanel.selectingShips(actor.lobby)
                    && actor.turnPanel.draftTerms_.offeredByActive[0] == 1, "Hand opens editor with one Ore and no board selection");
                for (int i = 0; i < mine[0]+1; ++i) card(0);
                check(actor.turnPanel.draftTerms_.offeredByActive[0] == mine[0], "Draft capped at hand");
                card(0,SDL_BUTTON_RIGHT);
                check(actor.turnPanel.draftTerms_.offeredByActive[0] == mine[0]-1, "Right click removes one");
                clickDock(actor,actor.turnPanel.clearTrade_);
                card(0);
                card(0);
                check(!actor.turnPanel.sendOffer_.isVisible(), "No gift action");
                clickDock(actor,actor.turnPanel.requests_[1]);
                check(actor.turnPanel.draftTerms_ == PlayerTradeTerms{{2},{0,1}}
                    && !actor.lobby.placementPending() && actor.lobby.colonyDraft()->revision() == rev
                    && *actor.lobby.colonyDraft()->privateHand(id) == mine, "Local edit only");
                commit(actor, actor.turnPanel.sendOffer_);
                check(waiting.popup==Game::Popup::None && waiting.offerButton.isVisible(),"Incoming offer allows inspection");
                openPanel(waiting,waiting.offerButton);
                check(waiting.turnPanel.sendOffer_.isVisible() && !waiting.turnPanel.action_.isVisible()
                    && waiting.turnPanel.draftTerms_ == PlayerTradeTerms{{2}, {0,1}}, "Recipient sees only the intended offer");
                if (preview)
                {
                    waiting.render(); auto* frame = SDL_RenderReadPixels(waiting.renderer, nullptr);
                    check(frame && SDL_SavePNG(frame, (std::string(preview)+"-offer.png").c_str()), "Save partner offer");
                    SDL_DestroySurface(frame);
                }
                SDL_Event press{}; press.type = SDL_EVENT_MOUSE_BUTTON_DOWN; press.button.button = SDL_BUTTON_LEFT;
                press.button.x = waiting.turnPanel.sendOffer_.center().x; press.button.y = waiting.turnPanel.sendOffer_.center().y;
                waiting.turnPanel.handleEvent(press, waiting.lobby);
                SDL_Event resize{}; resize.type = SDL_EVENT_WINDOW_RESIZED;
                waiting.turnPanel.handleEvent(resize, waiting.lobby);
                press.type = SDL_EVENT_MOUSE_BUTTON_UP;
                waiting.turnPanel.handleEvent(press, waiting.lobby);
                check(!waiting.lobby.placementPending() && !waiting.lobby.turn()->pendingTrade()->agreed(), "Resize cancels held acceptance");
                commit(waiting, waiting.turnPanel.sendOffer_);
                check(*actor.lobby.colonyDraft()->privateHand(id) == mine && *waiting.lobby.colonyDraft()->privateHand(partner) == theirs
                    && actor.turnPanel.context(actor.lobby).finalizeTrade, "Agreement alone pays nothing");
                clickDock(waiting,waiting.turnPanel.sendOffer_);
                check(!waiting.lobby.placementPending() && !waiting.turnPanel.sendOffer_.isVisible(), "Hidden Accept is inert");
                commit(actor, actor.turnPanel.responses_.front());
                check(*actor.lobby.colonyDraft()->privateHand(id) == PlayerTradeRules::after(mine, {2}, {0,1})
                    && *waiting.lobby.colonyDraft()->privateHand(partner) == PlayerTradeRules::after(theirs, {0,1}, {2}), "Atomic 2 Ore for 1 Fuel");
                for (auto* view : {&actor, &waiting})
                {
                    const auto& state = *view->lobby.colonyDraft();
                    check(state.players().at(id).resourceCount == handSize(mine)-1
                        && state.players().at(partner).resourceCount == handSize(theirs)+1 && view->lobby.turn()->supply() == bank,
                        "Public counts and ordinary supply after direct trade");
                    const auto& receipt = view->observer.resources().front();
                    check(receipt.cause == "Player trade completed." && receipt.delta == (view == &actor
                        ? ResourceHand{-2,1} : ResourceHand{2,-1}), "Both windows show signed trade receipt");
                    check(view->hud.hand==*state.privateHand(view->lobby.localPlayerId())
                        && view->hud.pulse[0]>0 && view->hud.pulse[1]>0,"Committed trade updates and pulses both cards");
                    view->update(1.f);
                    view->update(.01f);
                    check(view->hud.pulse[0]==0 && !view->hud.highlightRevision(),"Elapsed effects stay expired on duplicate revisions");
                    const auto events = view->observer.activity().size();
                    view->update(0);
                    check(view->observer.activity().size() == events, "No repeated trade notification");
                    view->render();
                }
                check(!peer.colonyDraft()->privateHand(1), "Direct trade keeps opponent hand private");
                openPanel(actor,actor.buildButton);
                savePanel(actor,"-build");
                commit(actor, actor.turnPanel.upgrades_[0]); // Buy a booster with Fuel after the trade.
                check(actor.lobby.colonyDraft()->privateHand(id)->at(1) == mine[1]-1, "Traded Fuel is spendable immediately");
                openPanel(actor,actor.offerButton);
                clickDock(actor,actor.turnPanel.offers_[3]); // Give Food, request Ore.
                clickDock(actor,actor.turnPanel.requests_[0]);
                commit(actor, actor.turnPanel.sendOffer_);
                openPanel(waiting,waiting.offerButton);
                clickDock(waiting,waiting.turnPanel.editOffer_);
                clickDock(waiting,waiting.turnPanel.offers_[0]); // Partner increases their own Ore payment.
                commit(waiting, waiting.turnPanel.sendOffer_);
                check(actor.lobby.turn()->pendingTrade()->responses.at(partner).status == PlayerTradeStatus::Countered, "Counter requires active confirmation");
                clickDock(actor,actor.turnPanel.responses_.front());
                check(actor.turnPanel.reviewing_ == partner, "Review only");
                commit(actor, actor.turnPanel.responses_.front());
                check(actor.lobby.colonyDraft()->privateHand(id)->at(0) == mine[0], "Counter uses partner perspective");
                const auto after = *actor.lobby.colonyDraft()->privateHand(id);
                clickDock(actor,actor.turnPanel.offers_[0]);
                clickDock(actor,actor.turnPanel.requests_[1]);
                commit(actor, actor.turnPanel.sendOffer_);
                commit(actor, actor.turnPanel.closeOffer_);
                check(!waiting.lobby.turn()->pendingTrade() && !waiting.turnPanel.editOffer_.isVisible()
                    && *actor.lobby.colonyDraft()->privateHand(id) == after, "Cancel closes partner controls without payment");
            }
            openPanel(actor,actor.buildButton); clickDock(actor,actor.turnPanel.shipsButton_); // Ships tab.
            if (!actor.turnPanel.selectingShips(actor.lobby))
                std::cerr<<"Ship selection failed in round "<<round<<" popup "<<int(actor.popup)<<" view "<<int(actor.turnPanel.view_)<<" pending "<<actor.lobby.placementPending()<<"\n";
            check(actor.turnPanel.selectingShips(actor.lobby),"Build Ship activates board selection");
            const auto beforeSelect=actor.lobby.colonyDraft()->revision();
            check(!actor.shipActions && actor.lobby.colonyDraft()->revision()==beforeSelect,"No-node confirmation disabled");
            const auto launchSites=actor.lobby.colonyDraft()->constructionSites(id);
            if (!launchSites.empty())
            {
                SDL_Event zoom{}; zoom.type=SDL_EVENT_MOUSE_WHEEL; zoom.wheel.mouse_x=850; zoom.wheel.mouse_y=350; zoom.wheel.y=1;
                actor.boardRenderer.handleEvent(zoom,actor.layout.board);
                SDL_Event pan{}; pan.type=SDL_EVENT_MOUSE_BUTTON_DOWN; pan.button.button=SDL_BUTTON_MIDDLE; pan.button.x=850; pan.button.y=350;
                actor.boardRenderer.handleEvent(pan,actor.layout.board);
                pan.type=SDL_EVENT_MOUSE_MOTION; pan.motion.x=865; pan.motion.y=360; pan.motion.xrel=15; pan.motion.yrel=10;
                actor.boardRenderer.handleEvent(pan,actor.layout.board);
                pan.type=SDL_EVENT_MOUSE_BUTTON_UP; pan.button.button=SDL_BUTTON_MIDDLE; actor.boardRenderer.handleEvent(pan,actor.layout.board);
                auto visible=std::find_if(launchSites.begin(),launchSites.end(),[&](auto site) {
                    const auto p=actor.boardRenderer.toScreen(BoardRenderer::world(site),actor.layout.board);
                    return BoardNodePicker::pick(actor.matchBoard.data()->topology,actor.boardRenderer,actor.layout.board,p)==site;
                });
                if(visible==launchSites.end())
                {
                    actor.boardRenderer.fit(actor.matchBoard.data()->topology,actor.layout.board);
                    visible=launchSites.begin();
                }
                const auto node=*visible;
                const auto point=actor.boardRenderer.toScreen(BoardRenderer::world(node),actor.layout.board);
                clickAcrossFrames(actor,static_cast<float>(point.x),static_cast<float>(point.y));
                check(actor.turnPanel.shipPicker_.selected()==node,"Construction click selects visible launch site after pan/zoom");
                check(actor.lobby.colonyDraft()->revision()==beforeSelect,"Selecting construction node alone never purchases");
                for (auto type : {ShipType::Trade,ShipType::Colony})
                {
                    const auto hand=*actor.lobby.colonyDraft()->privateHand(id);
                    const auto before=actor.lobby.colonyDraft()->revision();
                    const bool allowed=actor.lobby.colonyDraft()->constructionRejection(id,{type,node},*actor.lobby.colonyDraft()->privateHand(id)).empty();
                    if (preview && uiShips==0)
                    {
                        actor.render(); auto* frame=SDL_RenderReadPixels(actor.renderer,nullptr);
                        check(frame && SDL_SavePNG(frame,(std::string(preview)+"-ships.png").c_str()),"Save ship selection UI"); SDL_DestroySurface(frame);
                    }
                    const auto* action=actor.shipActions ? (type==ShipType::Colony ? &actor.shipActions->colony : &actor.shipActions->trade) : nullptr;
                    check((action && action->button.isVisible())==allowed,"Only affordable construction gets an action");
                    if (!action) continue;
                    const auto center=action->button.center();
                    if (actor.shipActions->trade.button.isVisible()!=actor.shipActions->colony.button.isVisible())
                        savePanel(actor,"-one-ship");
                    clickAcrossFrames(actor,center.x,center.y);
                    if (!allowed) { check(actor.lobby.colonyDraft()->revision()==before && !actor.lobby.placementPending(),"Illegal or unaffordable ship confirmation disabled"); continue; }
                    check(!actor.shipActions,"No extra build confirmation or pending choices");
                    if(actor.lobby.state()==LanLobby::State::Joined) clickAcrossFrames(actor,center.x,center.y);
                    pump([&] { return game.lobby.colonyDraft()->revision()==before+1 && peer.colonyDraft()->revision()==before+1; });
                    check(actor.lobby.colonyDraft()->boardState().shipAt(node)->type==type,"Selected ship type rendered from authoritative board");
                    const auto cost=shipConstructionCost(type);
                    for (int i=0;i<5;++i) check(actor.lobby.colonyDraft()->privateHand(id)->at(i)==hand[i]-cost[i],"Exact construction cost paid once");
                    clickAcrossFrames(actor,center.x,center.y);
                    check(actor.lobby.colonyDraft()->revision()==before+1 && !actor.lobby.placementPending(),"Accepted build clears selection");
                    ++uiShips; frozenPieces=actor.lobby.colonyDraft()->boardState();
                    if(preview)
                    {
                        actor.render(); auto* frame=SDL_RenderReadPixels(actor.renderer,nullptr);
                        check(frame && SDL_SavePNG(frame,(std::string(preview)+"-built-ship.png").c_str()),"Save ship feedback"); SDL_DestroySurface(frame);
                    }
                    break;
                }
                actor.boardRenderer.fit(actor.matchBoard.data()->topology,actor.layout.board);
            }
            const auto selectTrade = [&](int offered,int requested) {
                openPanel(actor,actor.offerButton);
                for(int n=0;n<supplyTradeRate(static_cast<ResourceCard>(offered));++n)
                    clickDock(actor,actor.turnPanel.offers_[offered]);
                clickDock(actor,actor.turnPanel.requests_[requested]);
            };
            const auto transactionRevision = actor.lobby.colonyDraft()->revision();
            selectTrade(0,0); clickDock(actor,actor.turnPanel.trade_);
            check(actor.lobby.colonyDraft()->revision()==transactionRevision && !actor.lobby.placementPending(),"Same-resource trade disabled");
            bool traded = false;
            for (int offered=0;offered<5 && !traded;++offered)
                for (int received=0;received<5 && !traded;++received)
                {
                    const SupplyTrade choice{static_cast<ResourceCard>(offered),static_cast<ResourceCard>(received)};
                    if (!supplyTradeRejection(choice,*actor.lobby.colonyDraft()->privateHand(id),actor.lobby.turn()->supply()).empty()) continue;
                    const auto before = actor.lobby.colonyDraft()->revision(); const auto hand = *actor.lobby.colonyDraft()->privateHand(id);
                    selectTrade(offered,received);
                    check(actor.lobby.colonyDraft()->revision()==before,"Selectors do not submit a trade");
                    clickDock(actor,actor.turnPanel.trade_);
                    if (actor.lobby.state()==LanLobby::State::Joined) clickDock(actor,actor.turnPanel.trade_);
                    pump([&] { return game.lobby.colonyDraft()->revision()==before+1 && peer.colonyDraft()->revision()==before+1; });
                    check(actor.lobby.colonyDraft()->privateHand(id)->at(offered)==hand[offered]-supplyTradeRate(choice.offered),"UI uses correct exchange rate");
                    traded=true; ++uiTrades;
                }
            openPanel(actor,actor.buildButton); // Upgrade tab.
            for (int i=0;i<3;++i)
            {
                const auto upgrade = static_cast<ShipUpgrade>(i); const auto before = actor.lobby.colonyDraft()->revision();
                const auto equipment = actor.lobby.colonyDraft()->players().at(id).equipment;
                const bool allowed = upgradePurchaseRejection(upgrade,*actor.lobby.colonyDraft()->privateHand(id),actor.lobby.colonyDraft()->players().at(id)).empty();
                clickDock(actor,actor.turnPanel.upgrades_[i]);
                if (!allowed) check(actor.lobby.colonyDraft()->revision()==before && !actor.lobby.placementPending(),"Unaffordable or capped UI purchase disabled");
                else
                {
                    if (actor.lobby.state()==LanLobby::State::Joined) clickDock(actor,actor.turnPanel.upgrades_[i]);
                    pump([&] { return game.lobby.colonyDraft()->revision()==before+1 && peer.colonyDraft()->revision()==before+1; });
                    check(actor.lobby.colonyDraft()->players().at(id).equipment[i]==equipment[i]+1,"UI purchase updates equipment once"); ++uiPurchases;
                }
            }
            if (preview && round==1)
            {
                actor.render(); auto* frame = SDL_RenderReadPixels(actor.renderer,nullptr);
                check(frame && SDL_SavePNG(frame,(std::string(preview)+"-upgrades.png").c_str()),"Save upgrade UI"); SDL_DestroySurface(frame);
            }
            // A held purchase cannot survive focus loss or a resize.
            SDL_Event held{}; held.type=SDL_EVENT_MOUSE_BUTTON_DOWN; held.button.button=SDL_BUTTON_LEFT; held.button.x=actor.turnPanel.upgrades_[0].center().x; held.button.y=actor.turnPanel.upgrades_[0].center().y;
            actor.turnPanel.handleEvent(held,actor.lobby);
            SDL_Event lost{}; lost.type=SDL_EVENT_WINDOW_FOCUS_LOST; actor.turnPanel.handleEvent(lost,actor.lobby);
            lost.type=SDL_EVENT_WINDOW_RESIZED; actor.turnPanel.handleEvent(lost,actor.lobby);
            held.type=SDL_EVENT_MOUSE_BUTTON_UP; const auto beforeLost=actor.lobby.colonyDraft()->revision(); actor.turnPanel.handleEvent(held,actor.lobby);
            check(actor.lobby.colonyDraft()->revision()==beforeLost && !actor.lobby.placementPending(),"Focus loss and resize cancel purchase press");
            if (round==1)
            {
                openPanel(actor,actor.historyButton);
                savePanel(actor,"-history");
                SDL_Event wheel{}; wheel.type=SDL_EVENT_MOUSE_WHEEL; wheel.wheel.y=-1;
                wheel.wheel.mouse_x=actor.layout.activity.x+30;
                wheel.wheel.mouse_y=actor.layout.activity.y+10;
                actor.handleMatchEvent(wheel);
                check(actor.hud.activityIndex==1 && actor.hud.resourceIndex==0,"Independent public scroll");
                wheel.wheel.mouse_y=actor.layout.receipts.y+10;
                actor.handleMatchEvent(wheel);
                check(actor.hud.activityIndex==1 && actor.hud.resourceIndex==1,"Independent private scroll");
                savePanel(actor,"-history-trade");
            }
            openPanel(actor,actor.turnPanel.reportButton_); // Report is preserved separately.
            if (round==1) savePanel(actor,"-report");
            SDL_Event scroll{}; scroll.type=SDL_EVENT_MOUSE_WHEEL; scroll.wheel.mouse_x=200; scroll.wheel.mouse_y=500; scroll.wheel.y=-20;
            const auto boardOrigin=actor.boardRenderer.toScreen({0,0},actor.layout.board);
            SDL_RenderCoordinatesToWindow(actor.renderer,actor.layout.content.x+200.f,500,&scroll.wheel.mouse_x,&scroll.wheel.mouse_y);
            SDL_PushEvent(&scroll); actor.handleEvents();
            const auto afterScroll=actor.boardRenderer.toScreen({0,0},actor.layout.board);
            check(afterScroll.x==boardOrigin.x && afterScroll.y==boardOrigin.y,"Panel scroll does not zoom board");
            check(actor.lobby.turn()->report()==report && actor.lobby.colonyDraft()->boardState()==frozenPieces,"UI transactions preserve production and board");
            clickTool(actor,actor.closeButton);
            if (preview && round == 1)
            {
                actor.render(); auto* frame = SDL_RenderReadPixels(actor.renderer,nullptr);
                check(frame && SDL_SavePNG(frame,(std::string(preview)+"-production.png").c_str()),"Save production UI"); SDL_DestroySurface(frame);
            }
            clickDock(actor,actor.turnPanel.action_);
            pump([&] { return game.lobby.turn()->phase()==TurnPhase::Flight && peer.turn()->phase()==TurnPhase::Flight; });
            check(!actor.turnPanel.trade_.isVisible() && !actor.shipActions
                && !waiting.turnPanel.action_.isVisible() && !waiting.turnPanel.confirmMove_.isVisible()
                && !waiting.turnPanel.found_.isVisible(), "Phase transition hides old actions on both Game instances");
            game.lobby.update(.3f);
            pump([&] { return game.lobby.turn()->flight().result && peer.turn()->flight().result; });
            check(game.lobby.turn()->flight().result==peer.turn()->flight().result,"Both SDL windows see shared balls and base speed");
            if (round==1)
            {
                capturePresentation(actor,"-shaking");
                actor.hud.advancePresentation(1);
                capturePresentation(actor,"-mothership");
            }
            actor.hud.advancePresentation(5); waiting.hud.advancePresentation(5);
            if(actor.lobby.turn()->flight().encounter==EncounterState::EncounterPending)
            {
                if(preview)
                {
                    actor.render(); auto* frame=SDL_RenderReadPixels(actor.renderer,nullptr);
                    check(frame && SDL_SavePNG(frame,(std::string(preview)+"-encounter.png").c_str()),"Save prototype encounter"); SDL_DestroySurface(frame);
                    waiting.render(); frame=SDL_RenderReadPixels(waiting.renderer,nullptr);
                    check(frame && SDL_SavePNG(frame,(std::string(preview)+"-encounter-waiting.png").c_str()),"Save waiting encounter view"); SDL_DestroySurface(frame);
                }
                while(game.lobby.turn()->encounter().active()) {
                    auto& responder=game.lobby.turn()->decisionPlayer()==game.lobby.localPlayerId()?game:otherGame;
                    const auto revision=game.lobby.colonyDraft()->revision();
                    const auto request=encounterTestRequest(*responder.lobby.turn(),*responder.lobby.colonyDraft());
                    if(game.lobby.turn()->automaticAction(*game.lobby.colonyDraft()))
                    {
                        if (responder.hud.presenting() && responder.hud.presentation.kind==GameHUD::Event::Outcome)
                        {
                            capturePresentation(responder,"-outcome");
                            if (responder.hud.presentation.record.combat) capturePresentation(responder,"-combat");
                        }
                        game.lobby.update(4);
                        pump([&]{return game.lobby.colonyDraft()->revision()==revision+1 && peer.colonyDraft()->revision()==revision+1;});
                        continue;
                    }
                    if(request.encounterChoice->kind==EncounterChoiceKind::Resources) {
                        for(int resource=0;resource<5;++resource) for(int n=0;n<request.encounterChoice->cards[resource];++n)
                            clickDock(responder,responder.turnPanel.encounterPlus_[resource]);
                    } else {
                        const auto options=responder.lobby.turn()->encounterChoices(*responder.lobby.colonyDraft());
                        int index=0;while(options.at(index).first!=request.encounterChoice->value)++index;
                        clickDock(responder,responder.turnPanel.encounterOptions_[index]);
                    }
                    check(responder.lobby.colonyDraft()->revision()==revision,"Selecting encounter intent requires confirmation");
                    clickDock(responder,responder.turnPanel.confirmEncounter_);
                    pump([&]{return game.lobby.colonyDraft()->revision()==revision+1&&peer.colonyDraft()->revision()==revision+1;});
                    if(preview && request.encounterChoice->kind==EncounterChoiceKind::Combat) {
                        responder.render(); auto* frame=SDL_RenderReadPixels(responder.renderer,nullptr);
                        check(frame && SDL_SavePNG(frame,(std::string(preview)+"-encounter-combat.png").c_str()),"Save public combat result"); SDL_DestroySurface(frame);
                    }
                }
            }
            const auto& topology=actor.matchBoard.data()->topology;
            const FlightRules flightRules(topology,*actor.lobby.matchSetup());
            const auto clickNode=[&](board::VertexCoord node) {
                const auto p=actor.boardRenderer.toScreen(BoardRenderer::world(node),actor.layout.board);
                clickAcrossFrames(actor,static_cast<float>(p.x),static_cast<float>(p.y));
            };
            const auto shipsBeforeFlight=actor.lobby.colonyDraft()->boardState().ships();
            for(const auto& [shipId,ship]:shipsBeforeFlight) if(ship.ownerPlayerId==id)
            {
                clickNode(ship.position);
                check(actor.turnPanel.selectedShip_==shipId && actor.turnPanel.route_.empty(),"Select owned stable ship ID");
                if (preview && uiMoves==0)
                {
                    const auto& choices=actor.turnPanel.routes_;
                    auto far=std::max_element(choices.begin(),choices.end(),[](const auto& a,const auto& b){
                        return a.second.path.size()<b.second.path.size();
                    });
                    if (far!=choices.end() && far->second.path.size()>1)
                    {
                        const auto expected=far->second;
                        const auto revision=actor.lobby.colonyDraft()->revision();
                        clickNode(far->first);
                        check(actor.turnPanel.route_==expected.path && actor.confirmation==&actor.turnPanel.confirmMove_
                            && actor.lobby.colonyDraft()->revision()==revision,"One click previews multiple steps");
                        actor.render(); auto* frame=SDL_RenderReadPixels(actor.renderer,nullptr);
                        check(frame && SDL_SavePNG(frame,(std::string(preview)+"-shortest.png").c_str()),"Save automatic route");
                        SDL_DestroySurface(frame);
                        SDL_Event escape{}; escape.type=SDL_EVENT_KEY_DOWN; escape.key.key=SDLK_ESCAPE;
                        actor.handleMatchEvent(escape); clickNode(ship.position);
                    }
                }
                for(auto next:flightRules.nextSteps(ship.position))
                {
                    if(!flightRules.destinationRejection(ship,next,*actor.lobby.colonyDraft()).empty()||flightRules.colonySite(next)) continue;
                    const auto before=actor.lobby.colonyDraft()->revision();
                    clickNode(next);
                    check(actor.turnPanel.route_==std::vector<board::VertexCoord>{next}
                        && actor.lobby.colonyDraft()->boardState().findShip(shipId)->position==ship.position,"Preview does not move authoritative ship");
                    clickNode(next);
                    check(actor.turnPanel.route_.size()==1,"Selecting a destination replaces the preview");
                    SDL_Event escape{}; escape.type=SDL_EVENT_KEY_DOWN; escape.key.key=SDLK_ESCAPE;
                    actor.handleMatchEvent(escape);
                    check(!actor.turnPanel.selectedShip_ && actor.turnPanel.route_.empty(),"Escape cancels preview and selection");
                    clickNode(ship.position);
                    // Held board click is canceled by focus/resize.
                    auto screen=actor.boardRenderer.toScreen(BoardRenderer::world(next),actor.layout.board);
                    SDL_Event heldRoute{}; heldRoute.type=SDL_EVENT_MOUSE_BUTTON_DOWN; heldRoute.button.button=SDL_BUTTON_LEFT;
                    heldRoute.button.x=static_cast<float>(screen.x); heldRoute.button.y=static_cast<float>(screen.y);
                    actor.turnPanel.handleBoardEvent(heldRoute,actor.lobby,topology,actor.boardRenderer,actor.layout.board);
                    SDL_Event cancel{}; cancel.type=SDL_EVENT_WINDOW_FOCUS_LOST;
                    actor.turnPanel.handleEvent(cancel,actor.lobby); cancel.type=SDL_EVENT_WINDOW_RESIZED;
                    actor.turnPanel.handleEvent(cancel,actor.lobby); heldRoute.type=SDL_EVENT_MOUSE_BUTTON_UP;
                    actor.turnPanel.handleBoardEvent(heldRoute,actor.lobby,topology,actor.boardRenderer,actor.layout.board);
                    check(actor.turnPanel.route_.empty(),"Focus and layout changes cancel held board steps");
                    // Illegal endpoints remain previewable so a route can pass through them.
                    for(auto occupied:flightRules.nextSteps(ship.position))
                        if(!flightRules.destinationRejection(ship,occupied,*actor.lobby.colonyDraft()).empty())
                        {
                            clickNode(occupied); check(!actor.turnPanel.moveRejection(actor.lobby).empty(),"Illegal endpoint marked/disabled");
                            check(!actor.confirmation && !actor.turnPanel.confirmMove_.isVisible(),"No confirmation at an illegal endpoint");
                            check(actor.lobby.colonyDraft()->revision()==before && !actor.lobby.placementPending(),"Illegal confirm cannot submit");
                            clickNode(ship.position); break;
                        }
                    clickNode(next);
                    check(actor.turnPanel.confirmMove_.isVisible() && actor.turnPanel.moveRejection(actor.lobby).empty(),
                        "Legal route immediately enables movement confirmation");
                    if(preview && uiMoves==0)
                    {
                        actor.render(); auto* frame=SDL_RenderReadPixels(actor.renderer,nullptr);
                        check(frame && SDL_SavePNG(frame,(std::string(preview)+"-flight-route.png").c_str()),"Save Flight route UI"); SDL_DestroySurface(frame);
                    }
                    clickDock(actor,actor.turnPanel.confirmMove_);
                    if(actor.lobby.state()==LanLobby::State::Joined) clickDock(actor,actor.turnPanel.confirmMove_);
                    pump([&] { return game.lobby.colonyDraft()->revision()==before+1 && peer.colonyDraft()->revision()==before+1; });
                    check(actor.lobby.colonyDraft()->boardState().findShip(shipId)->position==next
                        && actor.lobby.turn()->flight().moved(shipId) && actor.turnPanel.route_.empty(),"Accepted movement synchronizes and clears route");
                    clickNode(ship.position); clickDock(actor,actor.turnPanel.confirmMove_);
                    check(actor.lobby.colonyDraft()->revision()==before+1,"Moved ship cannot get another allowance");
                    ++uiMoves; break;
                }
            }
            frozenPieces=actor.lobby.colonyDraft()->boardState();
            clickDock(actor,actor.turnPanel.action_);
            pump([&] { return game.lobby.turn()->turnNumber()==round+1 && peer.turn()->turnNumber()==round+1; });
            check(game.lobby.colonyDraft()->boardState()==frozenPieces && peer.colonyDraft()->boardState()==frozenPieces,"Moved positions persist into next turn");
            check(!actor.turnPanel.selectedShip_&&actor.turnPanel.route_.empty(),"Phase changes clear local route");
        }
        check(uiTrades > 0 && uiPurchases > 0,"SDL exercised supply trading and paid upgrades");
        check(uiShips > 0,"SDL exercised confirmed ship construction");
        check(uiMoves > 1,"SDL exercised confirmed movement for multiple ships");
        int uiFoundings = 0, uiDiscoveries = 0;
        const auto startingPlacements = game.lobby.colonyDraft()->completedPlacements();
        const auto synchronizedAction = [&](Game& actor, const TurnRequest& request) {
            const auto revision = actor.lobby.colonyDraft()->revision();
            if (game.hud.presenting() && game.hud.presentation.kind==GameHUD::Event::Outcome)
            {
                capturePresentation(game,"-outcome");
                if (!game.hud.presentation.record.effects.empty()) capturePresentation(game,"-effects");
                if (game.hud.presentation.record.combat) capturePresentation(game,"-combat");
            }
            if (auto next=game.lobby.turn()->automaticAction(*game.lobby.colonyDraft()))
            {
                check(next->action==request.action,"Unexpected automatic action");
                game.lobby.update(4);
            }
            else check(actor.lobby.requestTurnAction(request), "Submit authoritative integration action");
            pump([&] { return game.lobby.colonyDraft()->revision() == revision + 1 && peer.colonyDraft()->revision() == revision + 1; });
        };
        for (int opportunity = 0; opportunity < 16 && uiFoundings < 2; ++opportunity)
        {
            Game& actor = game.lobby.turn()->pilot1() == game.lobby.localPlayerId() ? game : otherGame;
            Game& waiting = &actor == &game ? otherGame : game;
            synchronizedAction(actor, {TurnAction::Roll});
            while (!game.lobby.turn()->pendingDiscards().empty())
            {
                const auto [id, required] = *game.lobby.turn()->pendingDiscards().begin();
                Game& discarder = id == game.lobby.localPlayerId() ? game : otherGame;
                TurnRequest request{TurnAction::Discard}; int left = required;
                for (int i = 0; i < 5; ++i)
                { request.discard[i] = std::min(left, discarder.lobby.colonyDraft()->privateHand(id)->at(i)); left -= request.discard[i]; }
                synchronizedAction(discarder, request);
            }
            if (game.lobby.turn()->step() == ProductionStep::Steal)
                for (int id : game.lobby.colonyDraft()->order())
                    if (id != actor.lobby.localPlayerId() && game.lobby.colonyDraft()->players().at(id).resourceCount)
                    { TurnRequest request{TurnAction::Steal}; request.target = id; synchronizedAction(actor, request); break; }
            check(game.lobby.turn()->phase() == TurnPhase::TradeAndBuild, "Founding integration production resolves");
            // Purchase another colony carrier after retirement, using real trades
            // when necessary. This also exercises monotonic IDs after stock release.
            const int actorId = actor.lobby.localPlayerId();
            if (!actor.lobby.colonyDraft()->boardState().shipCount(actorId, ShipType::Colony)
                && actor.lobby.colonyDraft()->boardState().shipCount(actorId) < transportStock)
            {
                const auto cost = shipConstructionCost(ShipType::Colony);
                for (int resource = 0; resource < 4; ++resource)
                    if (!actor.lobby.colonyDraft()->privateHand(actorId)->at(resource))
                        for (int offered = 0; offered < 5; ++offered)
                        {
                            const SupplyTrade exchange{static_cast<ResourceCard>(offered), static_cast<ResourceCard>(resource)};
                            const auto& hand = *actor.lobby.colonyDraft()->privateHand(actorId);
                            if (hand[offered] - cost[offered] < supplyTradeRate(exchange.offered)
                                || !supplyTradeRejection(exchange, hand, actor.lobby.turn()->supply()).empty()) continue;
                            TurnRequest request{TurnAction::TradeWithSupply}; request.trade = exchange;
                            synchronizedAction(actor, request); break;
                        }
                const auto sites = actor.lobby.colonyDraft()->constructionSites(actorId);
                if (!sites.empty() && actor.lobby.colonyDraft()->constructionRejection(actorId,
                    {ShipType::Colony, sites.front()}, *actor.lobby.colonyDraft()->privateHand(actorId)).empty())
                {
                    const auto nextId = actor.lobby.colonyDraft()->boardState().nextShipId();
                    TurnRequest request{TurnAction::BuildShip}; request.shipBuild = ShipBuildRequest{ShipType::Colony, sites.front()};
                    synchronizedAction(actor, request);
                    check(actor.lobby.colonyDraft()->boardState().findShip(nextId), "Replacement carrier gets a fresh ship identity");
                }
            }
            synchronizedAction(actor, {TurnAction::FinishTradeAndBuild});
            if (actor.lobby.turn()->shakeRequired(*actor.lobby.colonyDraft()))
                synchronizedAction(actor, {TurnAction::ShakeMothership});
            while (actor.lobby.turn()->encounter().active()) {
                auto& responder=game.lobby.turn()->decisionPlayer()==game.lobby.localPlayerId()?game:otherGame;
                synchronizedAction(responder,encounterTestRequest(*responder.lobby.turn(),*responder.lobby.colonyDraft()));
            }
            const auto& topology = actor.matchBoard.data()->topology;
            const auto publicBeforeFlight = *actor.lobby.matchSetup();
            const FlightRules rules(topology, publicBeforeFlight);
            const auto ships = actor.lobby.colonyDraft()->boardState().ships();
            for (const auto& [id, ship] : ships)
            {
                if (ship.ownerPlayerId != actor.lobby.localPlayerId() || ship.type != ShipType::Colony) continue;
                std::queue<std::vector<board::VertexCoord>> paths;
                paths.push({ship.position}); std::set<board::VertexCoord> seen{ship.position};
                std::vector<board::VertexCoord> route;
                while (!paths.empty())
                {
                    auto path = paths.front(); paths.pop();
                    auto destination = ship; destination.position = path.back();
                    if (rules.foundingRejection(destination, *actor.lobby.colonyDraft()).empty()
                        || (!publicBeforeFlight.discovery.adjacentHidden(topology, destination.position).empty()
                            && rules.destinationRejection(destination, destination.position, *actor.lobby.colonyDraft()).empty()))
                    { path.erase(path.begin()); route = std::move(path); break; }
                    for (auto next : rules.nextSteps(path.back())) if (seen.insert(next).second)
                    { auto nextPath = path; nextPath.push_back(next); paths.push(std::move(nextPath)); }
                }
                if (route.empty()) continue;
                route.resize(std::min(route.size(), static_cast<std::size_t>(actor.lobby.turn()->flightSpeed(ship.ownerPlayerId))));
                while (!route.empty() && !rules.routeRejection(ship, route, actor.lobby.turn()->flightSpeed(ship.ownerPlayerId),
                    *actor.lobby.colonyDraft(), actor.lobby.turn()->mustVacate(id)).empty()) route.pop_back();
                if (route.empty()) continue;
                TurnRequest movement{TurnAction::MoveShip}; movement.shipMove = ShipMoveRequest{id, route};
                const auto oldDiscoveries = actor.lobby.matchSetup()->discovery.records().size();
                synchronizedAction(actor, movement);
                check(game.lobby.matchSetup() == peer.matchSetup(), "Movement and public discovery arrive together on both windows");
                if (actor.lobby.matchSetup()->discovery.records().size() > oldDiscoveries)
                {
                    ++uiDiscoveries;
                    const auto current = actor.lobby.colonyDraft()->boardState().findShip(id)->position;
                    check(actor.lobby.turn()->flight().moves.back().destination() == current, "Discovery snapshot commits the traveled endpoint");
                    actor.boardRenderer.fit(topology, actor.layout.board);
                    const auto point = actor.boardRenderer.toScreen(BoardRenderer::world(current), actor.layout.board);
                    clickAcrossFrames(actor, static_cast<float>(point.x), static_cast<float>(point.y));
                    actor.turnPanel.update(actor.lobby); waiting.turnPanel.update(waiting.lobby);
                    check(!waiting.turnPanel.stop_.isVisible() && !waiting.turnPanel.confirmMove_.isVisible(), "Waiting player has no discovery movement controls");
                    if (actor.lobby.turn()->flight().interrupted(id))
                        check(actor.turnPanel.stop_.isVisible(), "Exploring owner can stop with unused speed");
                    const auto events = actor.observer.activity().size();
                    actor.update(0); check(actor.observer.activity().size() == events, "Identical discovery snapshot does not duplicate notifications");
                    if (preview)
                    {
                        actor.render(); auto* frame = SDL_RenderReadPixels(actor.renderer, nullptr);
                        check(frame && SDL_SavePNG(frame, (std::string(preview) + "-discovery.png").c_str()), "Save discovery UI"); SDL_DestroySurface(frame);
                    }
                }
                if (!actor.lobby.turn()->foundingRejection(id, ship.ownerPlayerId, *actor.lobby.colonyDraft(),
                    topology, *actor.lobby.matchSetup()).empty()) continue;
                actor.boardRenderer.fit(topology, actor.layout.board);
                const auto p = actor.boardRenderer.toScreen(BoardRenderer::world(actor.lobby.colonyDraft()->boardState().findShip(id)->position), actor.layout.board);
                clickAcrossFrames(actor, static_cast<float>(p.x), static_cast<float>(p.y));
                actor.turnPanel.update(actor.lobby); waiting.turnPanel.update(waiting.lobby);
                check(actor.turnPanel.found_.isVisible() && !waiting.turnPanel.found_.isVisible(), "Only arrived Colony Ship owner sees Establish Colony");
                const auto revision = actor.lobby.colonyDraft()->revision();
                const auto hand = *actor.lobby.colonyDraft()->privateHand(ship.ownerPlayerId);
                const int vp = actor.lobby.colonyDraft()->setupVictoryPoints(ship.ownerPlayerId);
                clickDock(waiting,waiting.turnPanel.found_);
                check(!waiting.lobby.placementPending() && waiting.lobby.colonyDraft()->revision() == revision, "Hidden founding cannot be clicked");
                if (preview)
                {
                    actor.render(); auto* frame = SDL_RenderReadPixels(actor.renderer, nullptr);
                    check(frame && SDL_SavePNG(frame, (std::string(preview) + "-founding.png").c_str()), "Save founding UI"); SDL_DestroySurface(frame);
                }
                clickDock(actor,actor.turnPanel.found_);
                if (actor.lobby.state() == LanLobby::State::Joined)
                {
                    check(!actor.turnPanel.found_.isVisible(), "Pending founding hides confirmation");
                    clickDock(actor,actor.turnPanel.found_);
                }
                pump([&] { return game.lobby.colonyDraft()->revision() == revision + 1 && peer.colonyDraft()->revision() == revision + 1; });
                check(!actor.lobby.colonyDraft()->boardState().findShip(id)
                    && game.lobby.colonyDraft()->boardState() == peer.colonyDraft()->boardState()
                    && actor.lobby.colonyDraft()->setupVictoryPoints(ship.ownerPlayerId) == vp + 1
                    && *actor.lobby.colonyDraft()->privateHand(ship.ownerPlayerId) == hand,
                    "Both windows synchronize free founding, transport retirement and VP");
                check(actor.lobby.colonyDraft()->completedPlacements() == startingPlacements
                    && actor.lobby.colonyDraft()->complete(), "Multiple foundings preserve setup completion");
                ++uiFoundings;
                if (uiFoundings >= 2) break;
            }
            synchronizedAction(actor, {TurnAction::FinishFlight});
        }
        if (uiFoundings < 2) std::cerr << "Actual founding confirmations: " << uiFoundings << '\n';
        check(uiDiscoveries > 0, "SDL/LAN exercised sector discovery before founding");
        check(uiFoundings >= 2, "Two actual SDL/LAN colony founding confirmations");
        game.boardRenderer.fit(game.matchBoard.data()->topology, game.layout.board);
        otherGame.boardRenderer.fit(otherGame.matchBoard.data()->topology, otherGame.layout.board);
        const auto origin = game.boardRenderer.toScreen({0,0},game.layout.board);
        SDL_Event zoom{}; zoom.type=SDL_EVENT_MOUSE_WHEEL; zoom.wheel.mouse_x=700; zoom.wheel.mouse_y=300; zoom.wheel.y=2;
        game.boardRenderer.handleEvent(zoom,game.layout.board);
        clickTool(game,game.fitButton);
        const auto fitted = game.boardRenderer.toScreen({0,0},game.layout.board);
        check(std::abs(origin.x-fitted.x)<0.01 && std::abs(origin.y-fitted.y)<0.01,"Fit Board works across update frames during turns");
        openPanel(otherGame,otherGame.menuButton); clickTool(otherGame,otherGame.quitButton);
        clickTool(otherGame,otherGame.closeButton);
        check(!otherGame.running,"Quit works across update frames during turns");
        // Different local frame counts are expected. Compare the same presentation instant.
        game.planetSeconds=otherGame.planetSeconds=6;
        game.render();
        otherGame.render();
        const auto area = game.layout.board;
        const SDL_Rect boardPixels{int(area.x),int(area.y),int(area.w),int(area.h)};
        SDL_Surface* hostFrame = SDL_RenderReadPixels(game.renderer, &boardPixels);
        SDL_Surface* clientFrame = SDL_RenderReadPixels(otherGame.renderer, &boardPixels);
        check(hostFrame && clientFrame && hostFrame->format == clientFrame->format
            && hostFrame->w == clientFrame->w && hostFrame->h == clientFrame->h, "Read matching board frames");
        for (int row = 0; row < hostFrame->h; ++row)
            check(std::memcmp(static_cast<char*>(hostFrame->pixels) + row * hostFrame->pitch,
                              static_cast<char*>(clientFrame->pixels) + row * clientFrame->pitch,
                              hostFrame->w * SDL_BYTESPERPIXEL(hostFrame->format)) == 0,
                  "Both Game windows render pixel-identical authoritative board contents");
        SDL_DestroySurface(hostFrame); SDL_DestroySurface(clientFrame);
        if (preview)
        {
            SDL_Surface* client = SDL_RenderReadPixels(otherGame.renderer, nullptr);
            check(client && SDL_SavePNG(client, (std::string(preview) + "-client.png").c_str()), "Save client match preview");
            SDL_DestroySurface(client);
            SDL_Surface* frame = SDL_RenderReadPixels(game.renderer, nullptr);
            check(frame && SDL_SavePNG(frame, preview), "Save actual match UI preview");
            SDL_DestroySurface(frame);
        }

        // A departure reserves the seat until the host explicitly ends the paused match.
        openPanel(otherGame,otherGame.menuButton); clickTool(otherGame,otherGame.leaveButton);
        check(peer.state()==LanLobby::State::Idle,"Leave Lobby works across update frames during turns");
        pump([&] { return game.lobby.pausedFor()==2; });
        game.render();
        clickTool(game,game.waitButton);
        check(game.lobby.waiting() && game.gameRules, "Wait retains the match");
        clickTool(game,game.exitPause);
        game.render();
        clickTool(game,game.exitPause);
        pump([&] { return !game.gameRules && game.lobby.roster().size() == 1; });
        check(game.settingsPanel.placementPreview()->playerCount == 1 && !game.settingsPanel.placementPreview()->valid,
            "Preview refreshes when a player leaves");
        check(game.planetSeconds==0,"Departure resets presentation time");
        check(!game.matchBoard.data() && game.matchBoard.error().empty() && !game.lobby.colonyDraft(),
              "Departure must release all local match data");
        game.render();

        peer.begin();
        pump([&] { return game.lobby.canStart() && peer.roster().size() == 2; });
        auto custom = game.lobby.settings(); custom.startingPlacementMode = StartingPlacementMode::CustomRounds;
        custom.customStartingPlacementRounds = 4;
        custom.startingOre = custom.startingFuel = custom.startingGoods = custom.startingCarbon = custom.startingFood = 6;
        custom.victoryPointsToWin = 25;
        // Choose a repeatable sequence with no sevens so discards do not refill
        // the supply before both real clients experience a shortage.
        std::uint32_t drySeed = 0;
        for (;; ++drySeed)
        {
            if (shuffledDraftOrder({1,2}, drySeed).front() != 2) continue;
            std::mt19937 dice(drySeed ^ 0x44494345u);
            std::uniform_int_distribution<int> die(1,6);
            int n = 0;
            for (; n < 27; ++n) { const int a = die(dice), b = die(dice); if (a + b == 7) break; }
            if (n == 27) break;
        }
        check(game.lobby.setSettings(custom), "Configure four-round restart");
        check(game.lobby.startMatch(drySeed), "Restart retains the chosen layout");
        pump([&] { return peer.matchStarted() && game.matchBoard.data().has_value(); });
        check(game.matchBoard.data()->definition == hostDefinition, "Restart preserves authoritative layout");
        check(game.lobby.colonyDraft()->revision() == 0, "Restart starts with empty occupancy");
        playDraft();
        bool shortage = false;
        for (int n=0; n<27 && !shortage; ++n)
        {
            Game& actor = game.lobby.turn()->pilot1()==game.lobby.localPlayerId() ? game : otherGame;
            Game& waiting = &actor==&game ? otherGame : game;
            const int id = actor.lobby.localPlayerId();
            synchronizedAction(actor, {TurnAction::Roll});
            const auto report = game.lobby.turn()->report();
            check(report == peer.turn()->report() && peer.turn()->phase()==TurnPhase::TradeAndBuild,
                "Both clients have the same completed public Production");
            check(peer.colonyDraft()->privateReserveDraw(1)==ResourceHand{} && !peer.colonyDraft()->privateHand(1)
                && peer.colonyDraft()->privateReserveDraw(2)==game.lobby.colonyDraft()->privateReserveDraw(2),
                "Only recipient sees the exact draw");
            if (!n)
            {
                const auto revision = peer.colonyDraft()->revision();
                const int vp = peer.colonyDraft()->setupVictoryPoints(id);
                const auto& settlements = peer.colonyDraft()->boardState().settlements();
                const auto node = std::find_if(settlements.begin(),settlements.end(),[&](const auto& item) {
                    return item.second.ownerPlayerId==id && item.second.type==SettlementType::Colony;
                })->first;
                clickTool(waiting,waiting.buildButton);
                clickDock(waiting,waiting.turnPanel.buildPort_);
                check(!waiting.turnPanel.buildPort_.isVisible() && waiting.lobby.colonyDraft()->revision()==revision,
                    "Waiting player has no Spaceport purchase control");
                openPanel(actor,actor.buildButton); clickDock(actor,actor.turnPanel.portsButton_);
                const auto point = actor.boardRenderer.toScreen(BoardRenderer::world(node),actor.layout.board);
                clickAcrossFrames(actor,static_cast<float>(point.x),static_cast<float>(point.y));
                actor.turnPanel.update(actor.lobby);
                check(actor.turnPanel.portPicker_.selected()==node && !actor.turnPanel.shipPicker_.selected()
                    && actor.turnPanel.buildPort_.isVisible() && peer.colonyDraft()->revision()==revision,
                    "Select an owned colony without buying it");
                if (preview)
                {
                    actor.render(); auto* image=SDL_RenderReadPixels(actor.renderer,nullptr);
                    check(image && SDL_SavePNG(image,(std::string(preview)+"-paid-port.png").c_str()),"Save paid Spaceport tab");
                    SDL_DestroySurface(image);
                }
                clickDock(actor,actor.turnPanel.buildPort_);
                pump([&]{return game.lobby.colonyDraft()->revision()==revision+1 && peer.colonyDraft()->revision()==revision+1;});
                check(actor.observer.resources().front().delta==ResourceHand{0,0,-3,-2,0}
                    && actor.observer.resources().front().cause=="Spaceport construction.", "Local Spaceport payment history");
                for(Game* view : {&game,&otherGame})
                {
                    check(view->lobby.colonyDraft()->setupVictoryPoints(id)==vp+1
                        && view->lobby.colonyDraft()->boardState().settlements().at(node).upgrade.has_value(),
                        "Both clients see paid Spaceport provenance and VP");
                    view->render();
                    auto* image=SDL_RenderReadPixels(view->renderer,nullptr);
                    const auto center=view->boardRenderer.toScreen(BoardRenderer::world(node),view->layout.board);
                    Uint8 r=0,g=0,b=0,a=0;
                    const auto roster=view->lobby.roster();
                    const auto owner=std::find_if(roster.begin(),roster.end(),[&](const auto& p){return p.id==id;});
                    check(image && SDL_ReadSurfacePixel(image,int(center.x),int(center.y),&r,&g,&b,&a)
                        && PlayerColor{r,g,b}==owner->color && SDL_ReadSurfacePixel(image,int(center.x)+12,int(center.y),&r,&g,&b,&a)
                        && r==245 && g==245 && b==250, "Owner color and Spaceport diamond in both windows");
                    SDL_DestroySurface(image);
                }
                openPanel(actor,actor.buildButton); clickDock(actor,actor.turnPanel.shipsButton_);
                const auto launch=peer.colonyDraft()->launchGeometry().at(node).front();
                const auto p=actor.boardRenderer.toScreen(BoardRenderer::world(launch),actor.layout.board);
                clickAcrossFrames(actor,static_cast<float>(p.x),static_cast<float>(p.y));
                check(actor.shipActions && actor.shipActions->colony.button.isVisible(),"Colony ship available at new spaceport");
                clickDock(actor,actor.shipActions->colony.button);
                pump([&]{return game.lobby.colonyDraft()->revision()==revision+2 && peer.colonyDraft()->revision()==revision+2;});
                check(peer.colonyDraft()->boardState().shipAt(launch) && game.lobby.colonyDraft()->boardState()==peer.colonyDraft()->boardState(),
                    "Immediate ship purchase at paid Spaceport");
            }
            shortage = report.reserveCards != report.reserveRequested;
            if (shortage)
                for (Game* view : {&game,&otherGame})
                {
                    const auto& events=view->observer.activity();
                    const auto size=events.size();
                    view->update(0.016f); view->render();
                    check(events.size()==size && std::count_if(events.begin(),events.end(),[](const auto& event) {
                        return event.description.find("Supply low")!=std::string::npos;
                    })==1,"One shortage notification on each Game");
                }
            synchronizedAction(actor,{TurnAction::FinishTradeAndBuild});
            synchronizedAction(actor,{TurnAction::ShakeMothership});
            while (actor.lobby.turn()->encounter().active())
            {
                auto& responder=game.lobby.turn()->decisionPlayer()==game.lobby.localPlayerId()?game:otherGame;
                synchronizedAction(responder,encounterTestRequest(*responder.lobby.turn(),*responder.lobby.colonyDraft()));
            }
            synchronizedAction(actor,{TurnAction::FinishFlight});
        }
        check(shortage,"Finite supply exhausted on loopback without blocking Production or Flight");
        peer.leave();
        pump([&] { return game.lobby.pausedFor() && game.lobby.returnToLobby(); });
        pump([&] { return !game.gameRules; });
        game.lobby.leave();
        game.update(0.005f);
        game.lobby.begin();
        pump([&] { return game.lobby.state() == LanLobby::State::Hosting; });
        peer.begin();
        pump([&] { return peer.roster().size() == 2; });
        check(!game.lobby.selectedBoard() && !game.lobby.startMatch(), "Missing files block a new lobby's start");
        check(!game.settingsPanel.placementPreview(), "No board leaves preview unavailable");
        game.render();
        std::filesystem::copy_file(maps / "classic.json", mapFile);
        click(1000, 210); // Refresh / Reload discovers repaired files.
        pump([&] { return peer.selectedBoard() == classicDefinition; });
        check(game.lobby.canStart(), "Refresh recovers from missing board files");
        peer.leave();
        pump([&] { return game.lobby.roster().size() == 1; });

        std::filesystem::remove(catalogFile); // Client initialization must not need a local catalog.

        // Reverse roles to exercise the same initialization on a connected client.
        game.lobby.leave();
        game.update(0.005f);
        std::filesystem::remove(mapFile);
        peer.begin();
        pump([&] { return peer.state() == LanLobby::State::Hosting; });
        check(peer.setBoard(hostDefinition), "Peer selects a board absent from the game filesystem");
        game.lobby.begin();
        pump([&] { return peer.canStart() && game.lobby.roster().size() == 2; });
        click(830, 210);
        click(1000, 210);
        check(game.lobby.selectedBoard() == hostDefinition, "Client selector controls cannot change the host board");
        auto fill = peer.settings(); fill.startingPlacementMode = StartingPlacementMode::FillEvenly;
        check(peer.setSettings(fill), "Configure Fill Evenly");
        check(peer.startMatch(42), "Start peer-hosted match");
        pump([&] { return game.matchBoard.data().has_value(); });
        check(game.lobby.state() == LanLobby::State::Joined && game.lobby.colonyDraft()->players().size() == 2,
              "Client must initialize its own runtime players and board");
        check(game.matchBoard.data()->definition == hostDefinition, "Client match uses received layout without any local files");
        check(game.lobby.matchSetup() == peer.matchSetup(), "Client receives setup without any catalog file");
        playDraft();
        game.render();

        // Use the actual Leave Lobby button event path for the final departure.
        openPanel(game,game.menuButton); clickTool(game,game.leaveButton);
        game.update(0.005f);
        check(game.lobby.state() == LanLobby::State::Idle && !game.matchBoard.data() && !game.gameRules,
              "Leave button returns to idle lobby and unloads the board");
        game.render();
        peer.leave();
        // SDL_Quit is process-wide: destroy the second window first, then shut SDL down once.
        SDL_DestroyRenderer(otherGame.renderer); otherGame.renderer = nullptr;
        SDL_DestroyWindow(otherGame.window); otherGame.window = nullptr;
        game.shutdown();
        std::filesystem::current_path(originalDirectory);
        std::filesystem::remove(mapFile);
        std::filesystem::remove(mapFile.parent_path());
        std::filesystem::remove(catalogFile.parent_path());
        std::filesystem::remove(temporary / "assets");
        std::filesystem::remove(temporary);
    }
};

int main(int argc, char** argv)
{
    check(argc >= 2, "Supply the sample map directory");
    const auto maps = std::filesystem::absolute(argv[1]);
    const auto preview = argc >= 3 ? std::filesystem::absolute(argv[2]).string() : std::string{};
    GameBoardIntegrationTest::run(maps, preview.empty() ? nullptr : preview.c_str());
    std::cout << "Game board selection, LAN layout synchronization, reload recovery and leave UI checks passed\n";
}
