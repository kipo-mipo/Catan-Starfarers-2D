#include "Game.hpp"
#include "FullMatchTestSupport.hpp"
#include <cstring>
#include <thread>
#include <source_location>

using namespace fullmatch;
using namespace std::chrono_literals;

// Construct a transient shared intersection on a copy, without changing LAN state.
struct FlightTestAccess
{
    static void overlap(StartingColonyDraft& copy,Ship ship)
    {
        ship.id=copy.boardState().nextShipId();
        ship.type=ShipType::Colony;
        copy.board_.ships_.emplace(ship.id,ship);
    }
};

struct GameBoardIntegrationTest
{
    Config config;
    std::filesystem::path output;
    std::vector<std::unique_ptr<Game>> games;
    Trace trace;

    GameBoardIntegrationTest(int count, const char* directory, bool mobilePreview=false, bool direct=false)
        : config{"Loopback",count,42,734,42,9}, output(directory), trace{config}
    {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER,"software");
        const std::array<PlayerColor,6> colors{{{255,99,99},{72,186,255},{253,190,46},{175,118,230},{67,210,140},{8,8,8}}};
        const std::array names{"Morgan","Ray","Jordan","Alexandra Vega Starfield","Emery","Kai"};
        for (int i=0; i<count; ++i)
        {
            auto& game = *games.emplace_back(std::make_unique<Game>(static_cast<std::uint16_t>(45930+count)));
            check(game.init(mobilePreview || (direct && i>0)),"SDL initialization");
            check(game.lobby.setIdentity(names[i],colors[i]),"Set synchronized identity");
        }
    }
    ~GameBoardIntegrationTest()
    {
        for (auto& game : games) game->shutdown();
    }

    LanLobby& host() { return games.front()->lobby; }
    Game& owner(int id)
    {
        for (auto& game : games) if (game->lobby.localPlayerId() == id) return *game;
        throw std::runtime_error("Decision owner missing on loopback " + std::to_string(id));
    }
    void pump(auto done)
    {
        const auto until = Clock::now()+15s;
        do
        {
            for (auto& game : games)
            {
                game->update(0.005f);
                const auto& peer = game->lobby;
                check(peer.state() != LanLobby::State::Error, "Peer failed: " + peer.status());
            }
            if (done()) return;
            std::this_thread::sleep_for(2ms);
        } while (Clock::now() < until);
        for (auto& game : games)
        {
            const auto& peer = game->lobby;
            std::cerr << peer.localPlayerId() << " " << peer.status() << " " << peer.placementError()
                << " rev=" << (peer.colonyDraft() ? peer.colonyDraft()->revision() : 0) << " pending=" << peer.placementPending() << '\n';
        }
        throw std::runtime_error("Timed out waiting for loopback convergence");
    }
    void converge(std::uint64_t revision)
    {
        pump([&] {
            return std::all_of(games.begin(),games.end(),[&](const auto& game) {
                const auto& peer = game->lobby;
                return peer.colonyDraft() && peer.colonyDraft()->revision() == revision && !peer.placementPending();
            });
        });
        const auto& s = *host().colonyDraft();
        const auto draft = wire(s);
        const auto turn = host().turn() ? wire(*host().turn()) : "";
        const int winner = host().turn() ? host().turn()->winner(s) : 0;
        for (auto& game : games)
        {
            const auto& peer = game->lobby;
            const auto& local = *peer.colonyDraft();
            check(peer.matchId() == host().matchId() && peer.matchSetup() == host().matchSetup()
                && peer.settings() == host().settings() && peer.roster() == host().roster()
                && draft == wire(local) && s.boardState() == local.boardState() && s.players() == local.players(),
                "Public board, discovery or roster diverged");
            check(bool(peer.turn()) == bool(host().turn()) && bool(game->results) == bool(winner),"Wrong presentation phase");
            if (!peer.turn()) continue;
            check(wire(*peer.turn()) == turn && peer.turn()->winner(local) == winner,"Turn, decision or winner diverged");
            for (int id : s.order())
            {
                check(s.setupVictoryPoints(id) == local.setupVictoryPoints(id),"Score mismatch");
                if (peer.localPlayerId() == id)
                    check(local.privateHand(id) && *s.privateHand(id) == *local.privateHand(id)
                        && s.privateReserveDraw(id) == local.privateReserveDraw(id),"Wrong recipient hand or draw");
                else if (&peer != &host()) check(!local.privateHand(id),"Opponent hand exposed");
            }
        }
    }
    void start()
    {
        pump([&] { return host().canStart() && int(host().roster().size()) == config.players; });
        check(host().setSettings(config.settings()) && host().startMatch(config.seed),"Start seeded match");
        converge(0);
        for (const auto& game : games)
            check(!game->results && !game->hud.resourceIndex && game->observer.activity().empty()
                && !game->turnPanel.selectedShip_ && game->turnPanel.route_.empty() && !game->turnPanel.reviewing_ && !game->turnPanel.editingTrade_
                && !game->turnPanel.selectedCard_ && !game->turnPanel.encounterSelection_,"Stale UI after match start");
    }

    static void preview(Game& game,bool mobile)
    {
        game.mobile=mobile;
        SDL_SetWindowSize(game.window,mobile ? 900 : 1280,mobile ? 480 : 720);
        game.handleEvents();
        game.update(0);
    }
    static void tap(Game& game,SDL_FPoint point)
    {
        int w,h;
        SDL_GetWindowSize(game.window,&w,&h);
        SDL_Event e{};
        e.tfinger.windowID=SDL_GetWindowID(game.window);
        SDL_RenderCoordinatesToWindow(game.renderer,point.x,point.y,&e.tfinger.x,&e.tfinger.y);
        e.tfinger.x/=w; e.tfinger.y/=h;
        for (auto type : {SDL_EVENT_FINGER_DOWN,SDL_EVENT_FINGER_UP})
        {
            e.type=type;
            check(SDL_PushEvent(&e),"Queue tap");
        }
        game.handleEvents();
        game.update(0);
    }
    void tapShip(Game& game,Node node,ShipType type)
    {
        game.hud.advancePresentation(5);
        auto& peer=game.lobby;
        const auto revision=peer.colonyDraft()->revision();
        const bool paid=bool(peer.turn());
        if (paid)
        {
            tap(game,game.buildButton.center());
            tap(game,game.layout.toScreen(game.turnPanel.shipsButton_.center()));
        }
        const auto p=game.boardRenderer.toScreen(BoardRenderer::world(node),game.layout.board);
        tap(game,{float(p.x),float(p.y)});
        check(game.shipActions && game.shipActions->node==node && game.shipActions->paid==paid &&
              !game.confirmation && !peer.placementPending() && peer.colonyDraft()->revision()==revision,
              "Touch selects one launch site without spending");
        const auto choice=[&]() -> const Button& {
            return type==ShipType::Colony ? game.shipActions->colony.button : game.shipActions->trade.button;
        };
        check(choice().isVisible() && choice().rect().h>=44,"Legal touch action");
        const auto other=type==ShipType::Colony ? game.shipActions->trade.button : game.shipActions->colony.button;
        if (!other.isVisible())
        {
            tap(game,other.center());
            check(game.shipActions && !peer.placementPending() && peer.colonyDraft()->revision()==revision,"Disabled action cannot submit");
        }
        const auto prefix="mobile-"+std::to_string(config.players);
        capture(game,(game.controller()?"party-":"")+prefix+(!paid ? "-launch" : other.isVisible() ? "-build" : "-one-ship"));
        // A second finger over a button must suppress the pending tap.
        const auto center=choice().center();
        const auto finger=[&](SDL_EventType event,SDL_FingerID id,float x) {
            SDL_TouchFingerEvent e{};
            e.type=event; e.fingerID=id; e.x=x; e.y=center.y;
            game.handleFinger(e);
        };
        finger(SDL_EVENT_FINGER_DOWN,1,center.x);
        finger(SDL_EVENT_FINGER_DOWN,2,center.x+60);
        finger(SDL_EVENT_FINGER_MOTION,2,center.x+65);
        finger(SDL_EVENT_FINGER_UP,2,center.x+65);
        finger(SDL_EVENT_FINGER_UP,1,center.x);
        check(!peer.placementPending() && peer.colonyDraft()->revision()==revision,"Pinch cannot submit");
        tap(game,game.fitButton.center());
        check(game.shipActions && game.shipActions->node==node,"Fit keeps actions attached to selected site");
        tap(game,choice().center());
        check(!game.shipActions && (peer.placementPending() || peer.colonyDraft()->revision()==revision+1),
              "Single touch submits requested type and dismisses controls");
    }

    void joinByTouch()
    {
        auto& desktop=*games.front();
        auto& phone=*games.back();
        click(desktop,150,578);
        check(host().state()==LanLobby::State::Hosting && host().listeningPort(),"Explicit host");
        for (const auto& address:host().hostAddresses())
            check(!address.empty() && !address.starts_with("127.") && address!="0.0.0.0","Report adapter IPv4");
        capture(desktop,"direct-host");
        SDL_SetWindowSize(phone.window,844,390);
        phone.handleEvents();
        phone.update(0);
        check(phone.mobile && !phone.quitButton.isVisible(),"Touch menu without quit");
        capture(phone,"direct-home");
        tap(phone,phone.autoButton.center());
        check(phone.lobby.state()==LanLobby::State::Searching,"Touch starts automatic matchmaking");
        tap(phone,phone.leaveButton.center());
        check(phone.lobby.state()==LanLobby::State::Idle,"Cancel automatic matchmaking");
        tap(phone,phone.hostButton.center());
        check(phone.lobby.state()==LanLobby::State::Hosting && phone.lobby.listeningPort()
            && phone.lobby.selectedBoard(),"Touch hosts a lobby with a board");
        capture(phone,"mobile-host");
        tap(phone,phone.settingsButton.center());
        check(phone.settingsPanel.isOpen(),"Touch opens host settings");
        phone.settingsPanel.close();
        tap(phone,phone.leaveButton.center());
        check(phone.lobby.state()==LanLobby::State::Idle,"Leave mobile host");
        tap(phone,phone.hostButton.center());
        auto notify=[&](SDL_EventType type) {
            SDL_Event event{};
            event.type=type;
            Game::lifecycle(&phone,&event);
            phone.handleEvents();
        };
        notify(SDL_EVENT_WILL_ENTER_BACKGROUND);
        notify(SDL_EVENT_DID_ENTER_FOREGROUND);
        check(phone.lobby.state()==LanLobby::State::Hosting,"A temporary alert preserves the lobby");
        notify(SDL_EVENT_DID_ENTER_BACKGROUND);
        notify(SDL_EVENT_DID_ENTER_FOREGROUND);
        phone.update(0);
        check(phone.lobby.state()==LanLobby::State::Hosting && phone.lobby.listeningPort(),"Background retains mobile host");
        tap(phone,phone.leaveButton.center());
        tap(phone,phone.profileButton.center());
        tap(phone,{148,130});
        check(SDL_TextInputActive(phone.window),"Profile keyboard");
        SDL_Event reset{};
        reset.type=SDL_EVENT_RENDER_DEVICE_RESET;
        SDL_PushEvent(&reset);
        phone.handleEvents();
        check(phone.running && !SDL_TextInputActive(phone.window),"Renderer reset cancels input");
        capture(phone,"direct-profile");
        tap(phone,phone.doneButton.center());
        tap(phone,phone.joinButton.center());
        check(phone.menuView==Game::MenuView::Join && phone.lobby.state()==LanLobby::State::Idle,
              "Open form without network traffic");
        tap(phone,{460,224});
        check(phone.menuView==Game::MenuView::Home,"Back dismisses join");
        tap(phone,phone.joinButton.center());
        tap(phone,{140,130});
        check(SDL_TextInputActive(phone.window),"Address keyboard");
        SDL_Event loss{};
        loss.type=SDL_EVENT_WINDOW_FOCUS_LOST;
        SDL_PushEvent(&loss);
        phone.handleEvents();
        check(!SDL_TextInputActive(phone.window),"Interruption closes keyboard");
        auto type=[&](const std::string& value) {
            SDL_Event e{};
            e.type=SDL_EVENT_TEXT_INPUT;
            e.text.text=value.c_str();
            phone.dispatch(e);
        };
        tap(phone,{140,130});
        type("127.0.0.1");
        tap(phone,{620,128});
        tap(phone,{210,220});
        check(phone.lobby.state()==LanLobby::State::Error,"Missing port must offer retry");
        capture(phone,"direct-error");
        tap(phone,{460,130});
        type(std::to_string(host().listeningPort()));
        tap(phone,{620,128});
        check(!SDL_TextInputActive(phone.window),"Done dismisses numeric keyboard");
        tap(phone,{210,220});
        pump([&]{ return phone.lobby.state()==LanLobby::State::Joined; });
        check(phone.lobby.roster()==host().roster() && phone.lobby.selectedBoard()==host().selectedBoard(),
              "Direct join synchronizes roster and board");
        capture(phone,"direct-lobby");
        tap(phone,phone.leaveButton.center());
        pump([&]{ return host().roster().size()==1; });
        tap(phone,phone.joinButton.center());
        capture(phone,"direct-join");
        tap(phone,{210,220});
        pump([&]{ return phone.lobby.state()==LanLobby::State::Joined; });
    }

    void interruptPhone(bool manual = false)
    {
        auto& desktop = *games.front();
        auto& phone = *games.back();
        const auto match = host().matchId();
        const auto revision = host().colonyDraft()->revision();
        const auto before = wire(*host().colonyDraft());
        const auto ownerId = phone.lobby.localPlayerId();
        SDL_Event event{};
        event.type = SDL_EVENT_DID_ENTER_BACKGROUND;
        Game::lifecycle(&phone,&event);
        phone.handleEvents();
        check(phone.background && phone.lobby.rejoining(),"Mobile suspension discards TCP stream");
        const auto deadline = Clock::now()+5s;
        while (host().connected(ownerId) && Clock::now()<deadline)
        {
            desktop.update(0);
            std::this_thread::sleep_for(2ms);
        }
        check(host().pausedFor()==ownerId && !host().connected(ownerId),"Pause identifies suspended player");
        if (!host().turn()) check(!host().skipPlayerTurn(),"Starting placement cannot be skipped");
        if (host().turn() && host().turn()->requiresPresence(ownerId,*host().colonyDraft(),
            desktop.matchBoard.data()->topology,*host().matchSetup()))
            check(!host().skipPlayerTurn(),"Unsafe choice cannot be skipped");
        check(!host().requestTurnAction(Action::FinishFlight) && !host().requestSkipBonus(),"No input while paused");
        if (manual)
        {
            capture(desktop,"reconnect-pause");
            tap(desktop,desktop.waitButton.center());
            check(host().waiting(),"Host waits from pause dialog");
        }
        desktop.update(10);
        check(wire(*host().colonyDraft())==before, "Paused clock cannot advance");
        event.type = SDL_EVENT_DID_ENTER_FOREGROUND;
        Game::lifecycle(&phone,&event);
        phone.handleEvents();
        if (manual)
        {
            phone.lobby.leave();
            phone.update(0);
            capture(phone,"reconnect-home");
            tap(phone,phone.rejoinButton.center());
            check(phone.lobby.rejoining(),"Manual rejoin from mobile menu");
        }
        pump([&] { return phone.lobby.matchStarted() && !host().pausedFor(); });
        check(phone.lobby.localPlayerId()==ownerId && phone.lobby.matchId()==match &&
            !phone.lobby.placementPending() && host().connected(ownerId),"Original mobile seat restored");
        converge(revision);
    }

    void joinParty()
    {
        auto display=std::make_unique<Game>(static_cast<std::uint16_t>(45930+config.players));
        check(display->init(),"Initialize party display");
        games.insert(games.begin(),std::move(display));
        auto& tv=*games.front();
        tap(tv,tv.partyButton.center());
        check(tv.sharedDisplay() && !host().localPlayerId() && !host().hostPlayerId() &&
            host().roster().empty() && !host().canStart() && !host().setIdentity("TV",{}),"Seatless display");
        for (int i=1;i<=config.players;++i)
        {
            auto& game=*games[i];
            if (i==1) game.lobby.begin();
            else game.lobby.joinDirect("127.0.0.1",std::to_string(host().listeningPort()));
            pump([&] { return game.lobby.state()==LanLobby::State::Joined; });
            check(game.controller() && game.lobby.localPlayerId()==i && !game.lobby.hostPlayerId(),
                "Party role and seat from authenticated host route");
            if (i==1) check(!host().canStart(),"Display cannot satisfy minimum player count");
        }
        capture(tv,"party-lobby-"+std::to_string(config.players));
    }

    void setup(bool direct=false)
    {
        if (direct) joinByTouch();
        else if (!games.front()->sharedDisplay())
        {
            host().begin();
            pump([&] { return host().state() == LanLobby::State::Hosting; });
            check(host().setBoard(board::BoardSerializer::load("assets/boards/classic.json")),"Select Classic");
            for (std::size_t i=1; i<games.size(); ++i)
            {
                games[i]->lobby.begin();
                pump([&] { return games[i]->lobby.state() == LanLobby::State::Joined; });
            }
        }
        if (games.size()==6 && config.seed==42 && config.scenario=="Loopback")
        {
            games.front()->update(0);
            capture(*games.front(),"lobby-six");
        }
        start();
        if (games.front()->sharedDisplay())
        {
            auto& tv=*games.front();
            auto& idle=owner(host().colonyDraft()->activePlayer()==1 ? 2 : 1);
            check(!idle.showBoard() && !host().requestColony(setupSite(*host().colonyDraft())),
                "Waiting controller and no local placement on display");
            tap(idle,idle.boardToggle.center());
            check(idle.showBoard(),"Waiting controller inspects board");
            tap(idle,idle.boardToggle.center());
            check(!idle.showBoard(),"Return to controller");
            tap(tv,tv.menuButton.center());
            check(tv.popup==Game::Popup::Menu,"Shared menu");
            tap(tv,tv.closeButton.center());
            check(tv.popup==Game::Popup::None,"Close shared menu");
        }
        std::set<MatchSetupPhase> interrupted;
        while (!host().turn())
        {
            if (direct && interrupted.insert(host().colonyDraft()->phase()).second)
                interruptPhone(interrupted.size()==1);
            const auto& s = *host().colonyDraft();
            const auto revision = s.revision();
            auto& peer = owner(s.activePlayer()).lobby;
            if (games.front()->sharedDisplay())
            {
                const auto& active=owner(s.activePlayer());
                check(s.phase()==MatchSetupPhase::StartingMothershipUpgrades ?
                    active.popup==Game::Popup::Decision : active.showBoard(),"Automatic private setup prompt");
            }
            bool ok = false;
            switch (s.phase())
            {
            case MatchSetupPhase::StartingColonies:
                if (games.front()->sharedDisplay() && !revision)
                {
                    auto& tv=*games.front();
                    auto& active=owner(s.activePlayer());
                    const auto before=frame(tv);
                    const auto point=active.boardRenderer.toScreen(BoardRenderer::world(setupSite(s)),active.layout.board);
                    tap(active,{float(point.x),float(point.y)});
                    check(active.confirmation && !peer.placementPending(),"Private colony preview");
                    const auto after=frame(tv);
                    check(before->pitch==after->pitch && before->h==after->h &&
                        std::memcmp(before->pixels,after->pixels,before->h*before->pitch)==0,
                        "A tentative colony must not change the shared screen");
                    tap(active,active.confirmation->center());
                    ok=peer.placementPending();
                }
                else ok=peer.requestColony(setupSite(s));
                break;
            case MatchSetupPhase::StartingSpaceports: ok = peer.requestStartingSpaceport(setupSite(s)); break;
            case MatchSetupPhase::StartingShips:
                if (owner(s.activePlayer()).mobile)
                {
                    tapShip(owner(s.activePlayer()),setupSite(s),startingShip(s));
                    ok=true;
                }
                else ok = peer.requestStartingShip(startingShip(s),setupSite(s));
                break;
            case MatchSetupPhase::StartingMothershipUpgrades:
                if (auto choice = bonus(s)) ok = peer.requestStartingBonus(*choice);
                else ok = peer.requestSkipBonus();
                break;
            default: break;
            }
            check(ok,"Setup request failed");
            const auto lastChoice = s.plan().totalPlacements + 3*config.players;
            converge(revision + (revision+1 == static_cast<unsigned>(lastChoice) ? 2 : 1));
        }
    }

    static void click(Game& game, float x, float y)
    {
        game.hud.advancePresentation(5);
        SDL_Event e{};
        e.button.button = SDL_BUTTON_LEFT;
        e.button.windowID = SDL_GetWindowID(game.window);
        SDL_RenderCoordinatesToWindow(game.renderer,x,y,&e.button.x,&e.button.y);
        for (auto type : {SDL_EVENT_MOUSE_BUTTON_DOWN,SDL_EVENT_MOUSE_BUTTON_UP})
        {
            e.type = type;
            check(SDL_PushEvent(&e),"Queue click");
            game.handleEvents();
            game.update(0.016f);
        }
    }
    using Frame = std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
    Frame frame(Game& game, std::string name = {})
    {
        game.render();
        // Read the entire window, including letterbox bars outside the logical viewport.
        SDL_SetRenderLogicalPresentation(game.renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED);
        Frame image(SDL_RenderReadPixels(game.renderer,nullptr),SDL_DestroySurface);
        SDL_SetRenderLogicalPresentation(game.renderer,1280,720,SDL_LOGICAL_PRESENTATION_LETTERBOX);
        check(bool(image),"Read SDL frame");
        if (!name.empty()) check(SDL_SavePNG(image.get(),(output/("game-over-"+name+".png")).string().c_str()),"Save preview");
        return image;
    }
    void inspect()
    {
        auto& game = *games.front();
        const auto& s = *host().colonyDraft();
        const auto winner = host().turn()->winner(s);
        const auto& rows = game.results->rows_;
        check(rows.front().player.id == winner && rows.size() == games.size(),"Wrong winning identity or player count");
        for (std::size_t i=0; i<rows.size(); ++i)
        {
            const auto& row = rows[i];
            const auto roster = host().roster();
            check(row.points.total() == s.setupVictoryPoints(row.player.id) && std::find(roster.begin(),roster.end(),row.player) != roster.end(),
                "Name, color or breakdown mismatch");
            if (i > 1)
            {
                const auto seat = [&](int id) { return std::find(s.order().begin(),s.order().end(),id); };
                const auto& prev = rows[i-1];
                check(prev.points.total() > row.points.total() || (prev.points.total() == row.points.total()
                    && seat(prev.player.id) < seat(row.player.id)),"Unstable tied rank");
            }
        }
        const auto reference = frame(game,std::to_string(games.size()));
        for (auto& peer : games)
        {
            peer->update(0.016f);
            check(peer->results->rows_ == rows && !peer->turnPanel.action_.isVisible()
                && !peer->turnPanel.enabled_ && !peer->lobby.placementPending()
                && !peer->turnPanel.portPicker_.selected() && peer->turnPanel.route_.empty()
                && !peer->turnPanel.feedbackRequest_,"Results or gameplay controls differ");
            const auto& feed = peer->observer.activity();
            check(std::count_if(feed.begin(),feed.end(),[winner](const auto& item) {
                return item.player == winner && item.description == "won the game!";
            }) == 1,"Missing or duplicate victory announcement");
            const auto image = frame(*peer);
            check(image->w == 1280 && image->h == 720 && image->pitch == reference->pitch
                && std::memcmp(image->pixels,reference->pixels,image->h*image->pitch) == 0,"Final frames differ");
        }
        auto& client = *games.back();
        const auto original = wire(s);
        click(client,300,330);
        check(client.results->selected_ == 1,"Select second player's breakdown");
        if (games.size() == 6)
        {
            frame(client,"breakdown");
            check(SDL_SetWindowSize(client.window,1024,768),"Resize");
            SDL_SyncWindow(client.window);
            client.handleEvents();
            const auto resized = frame(client,"resized");
            check(resized->w == 1024 && resized->h == 768,"Expected letterboxed capture");
        }
        click(client,330,665);
        check(client.results->viewingBoard(),"View Board");
        const auto origin = [&] { return client.boardRenderer.toScreen({0,0},GameOverPanel::viewport); };
        const auto fitted = origin();
        click(client,560,340);
        SDL_Event zoom{};
        zoom.type = SDL_EVENT_MOUSE_WHEEL;
        zoom.wheel.y = 3;
        SDL_RenderCoordinatesToWindow(client.renderer,380,270,&zoom.wheel.mouse_x,&zoom.wheel.mouse_y);
        SDL_PushEvent(&zoom);
        client.handleEvents();
        client.update(0.016f);
        check(std::abs(origin().x-fitted.x)>1,"Zoom was ignored or camera reset");
        const auto zoomed = origin();
        SDL_Event drag{};
        drag.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        drag.button.button = SDL_BUTTON_MIDDLE;
        drag.button.x = zoom.wheel.mouse_x;
        drag.button.y = zoom.wheel.mouse_y;
        SDL_PushEvent(&drag);
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.state = SDL_BUTTON_MMASK;
        motion.motion.xrel = 40;
        SDL_PushEvent(&motion);
        drag.type = SDL_EVENT_MOUSE_BUTTON_UP;
        SDL_PushEvent(&drag);
        client.handleEvents();
        check(origin().x > zoomed.x+10,"Read-only pan ignored");
        click(client,115,655);
        check(std::abs(origin().x-fitted.x)<0.01,"Fit Board");
        if (games.size() == 2) frame(client,"board");
        click(client,345,662);
        check(!client.results->viewingBoard() && client.results->selected_ == 1 && !client.lobby.placementPending()
            && wire(*host().colonyDraft()) == original,"Inspection changed gameplay or lost selection");
        const auto old = host().matchId();
        if (games.size() > 2)
        {
            auto& quitter = *games[1];
            click(quitter,940,660);
            check(!quitter.running,"Quit button did not stop the Game loop");
            // shutdown() is deferred until fixture teardown so the other
            // windows can also exercise leave and restart on this SDL runtime.
        }
        click(client,620,656);
        check(client.lobby.state() == LanLobby::State::Idle && !client.results,"Leave finished lobby");
        pump([&] { return !host().connected(static_cast<int>(games.size())); });
        check(host().returnToLobby(), "Host closes completed match");
        pump([&] { return !game.results && host().roster().size()+1 == games.size(); });
        client.lobby.begin();
        start();
        check(host().matchId() != old && !host().turn(),"Fresh match identity");
    }

    void capture(Game& game,const std::string& label)
    {
        game.render();
        if (game.mobile) SDL_SetRenderViewport(game.renderer,nullptr);
        Frame image(SDL_RenderReadPixels(game.renderer,nullptr),SDL_DestroySurface);
        if (game.mobile)
        {
            SDL_SetRenderViewportFloat(game.renderer,&game.canvas);
            check(bool(image),"Read full mobile frame");
            for (int x:{0,image->w-1})
            {
                SDL_Color color{};
                check(SDL_ReadSurfacePixel(image.get(),x,image->h/2,&color.r,&color.g,&color.b,&color.a)
                    && !(color.r==30 && color.g==30 && color.b==40),"No uncovered grey edge");
            }
        }
        check(image && SDL_SavePNG(image.get(),(output/(label+".png")).string().c_str()),"Save "+label);
    }

    void encounterUI(int card)
    {
        for (;;++config.seed)
        {
            std::mt19937 dice(config.seed^0x44494345u),flight(config.seed^0x464c5954u);
            std::uniform_int_distribution<int> die(1,6);
            if (die(dice)+die(dice)!=7 && shakeMothership(flight).encounter &&
                EncounterDeck(config.encounterSeed()).draw()==card && shuffledDraftOrder({1,2},config.seed).front()==2) break;
        }
        trace.config=config;
        setup();
        auto revision=host().colonyDraft()->revision();
        auto& game=owner(2);
        auto& panel=game.turnPanel;
        auto& peer=game.lobby;
        const auto tick=[&] { host().update(4); converge(++revision); };
        const auto tap=[&](SDL_FPoint p) { GameBoardIntegrationTest::tap(game,p); };
        const auto preview=[&](bool mobile) { GameBoardIntegrationTest::preview(game,mobile); };
        tick();
        game.hud.advancePresentation(5);
        if (card==7)
        {
            preview(true);
            capture(game,"mobile-board");
            tap(game.offerButton.center());
            const auto b=panel.requests_[0].rect();
            tap(game.layout.toScreen({b.x+26,b.y+32}));
            check(panel.draftTerms_.requestedFromPartner[0]==1,"Tap adds one");
            tap(game.layout.toScreen({b.x+92,b.y+32}));
            check(panel.draftTerms_.requestedFromPartner[0]==0,"Minus subtracts one");
            tap(game.layout.toScreen(panel.requests_[1].center()));
            tap(game.layout.toScreen(panel.offers_[0].center()));
            capture(game,"mobile-trade");
            tap(game.closeButton.center());
            preview(false);
        }
        check(peer.requestTurnAction(Action::FinishTradeAndBuild),"Finish build");
        converge(++revision);
        tick();
        game.hud.advancePresentation(5);
        check(peer.turn()->encounter().card==card,"Seeded card");
        if (card==8)
        {
            const auto before=peer.colonyDraft()->players().at(2).equipment;
            const auto option=peer.turn()->encounterChoices(*peer.colonyDraft()).front().first;
            tap(game.layout.toScreen(panel.encounterOptions_.front().center()));
            check(panel.encounterSelection_==option && before==peer.colonyDraft()->players().at(2).equipment,"Physical preview only");
            capture(game,"equipment-loss");
            preview(true);
            capture(game,"mobile-encounter");
            check(game.layout.overflow>0,"Large popup scrolls");
            const auto origin=game.boardRenderer.toScreen({},game.layout.board);
            for (auto type : {SDL_EVENT_FINGER_DOWN,SDL_EVENT_FINGER_MOTION,SDL_EVENT_FINGER_UP})
            {
                SDL_TouchFingerEvent e{};
                e.type=type; e.x=400; e.y=type==SDL_EVENT_FINGER_DOWN?300.f:100.f;
                game.handleFinger(e);
            }
            check(game.layout.scroll==game.layout.overflow && !peer.placementPending()
                && origin.y==game.boardRenderer.toScreen({},game.layout.board).y,"Scroll isolated from board");
            capture(game,"mobile-encounter-scrolled");
            tap(game.layout.toScreen(panel.confirmEncounter_.center()));
            converge(++revision);
            check(host().colonyDraft()->players().at(2).equipment[option]==before[option]-1,"Exact physical removal");
            return;
        }
        check(peer.requestTurnAction(encounterTestRequest(*peer.turn(),*peer.colonyDraft(),1)),"Salvage");
        converge(++revision);
        game.hud.advancePresentation(5);
        check(panel.choosingShip(peer) && !panel.selectingFlight(peer) && !panel.encounterSelection_,"Ship mode requires explicit selection");
        capture(game,"encounter-board");
        const int id=peer.turn()->encounterChoices(*peer.colonyDraft()).front().first;
        const auto ship=*peer.colonyDraft()->boardState().findShip(id);
        const auto select=[&](const Ship& piece) {
            auto p=game.boardRenderer.toScreen(BoardRenderer::world(piece.position),game.layout.board);
            tap({float(p.x),float(p.y)});
        };
        for (const auto& [otherId,piece]:peer.colonyDraft()->boardState().ships())
            if (piece.ownerPlayerId!=2) select(piece);
        check(!game.confirmation && !panel.encounterSelection_ && !games.front()->turnPanel.context(host()).encounter,"Other ships and waiting peers ineligible");
        auto stacked=*peer.colonyDraft();
        FlightTestAccess::overlap(stacked,ship);
        panel.encounterShipsAt(ship.position,stacked,peer,game.layout.board);
        check(!panel.encounterSelection_ && panel.stackedShips_.size()==2,"Shared node requires disambiguation");
        check(panel.stackedShips_.front().first==id && panel.stackedShips_.back().first!=id,"Distinct choices for stacked ships");
        tap(panel.stackedShips_.front().second.center());
        check(panel.encounterSelection_==id && game.confirmation,"Explicit stacked choice");
        SDL_Event escape{};
        escape.type=SDL_EVENT_KEY_DOWN;
        escape.key.key=SDLK_ESCAPE;
        game.dispatch(escape);
        check(!panel.encounterSelection_ && panel.choosingShip(peer),"Escape leaves decision pending");
        select(ship);
        check(panel.encounterSelection_==id && game.confirmation && !peer.placementPending() && panel.route_.empty(),"Tap selects actual ship only");
        SDL_TouchFingerEvent down{};
        down.x=game.confirmation->center().x;
        down.y=game.confirmation->center().y;
        for (auto cancel:{SDL_EVENT_WINDOW_FOCUS_LOST,SDL_EVENT_WILL_ENTER_BACKGROUND})
        {
            down.type=SDL_EVENT_FINGER_DOWN;
            game.handleFinger(down);
            SDL_Event interruption{};
            interruption.type=cancel;
            SDL_PushEvent(&interruption);
            game.handleEvents();
            if (cancel==SDL_EVENT_WILL_ENTER_BACKGROUND)
            {
                check(game.background,"Background watch");
                interruption.type=SDL_EVENT_DID_ENTER_FOREGROUND;
                SDL_PushEvent(&interruption);
                game.handleEvents();
                check(!game.background && game.resetClock,"Resume resets delta");
            }
            down.type=SDL_EVENT_FINGER_UP;
            game.handleFinger(down);
            check(!peer.placementPending() && game.confirmation,"Interrupted tap is discarded");
        }
        const auto old=game.target;
        game.boardRenderer.transform(old,{old.x+10,old.y+5},1.1,game.layout.board);
        game.syncConfirmation();
        check(std::abs(game.target.x-old.x-10)<.01f,"Anchored through camera changes");
        capture(game,"encounter-anchored");
        tap(game.confirmation->center());
        check(peer.placementPending(),"One pending confirmation");
        converge(++revision);
        check(host().turn()->encounterRestricted(id) && !panel.encounterSelection_,"Restriction applied and selection invalidated");
        tick();
        check(host().turn()->phase()==TurnPhase::Flight,"Continuation is separate");
        host().update(.5f);
        check(host().colonyDraft()->revision()==revision,"Finish delay");
        tick();
        check(host().turn()->phase()==TurnPhase::AwaitingProductionRoll,"All restricted advances once");
        capture(game,"flight-complete");
        check(!peer.requestTurnAction(Action::FinishFlight) || peer.placementPending(),"Duplicate requires host validation");
        pump([&]{return !peer.placementPending();});
        check(host().colonyDraft()->revision()==revision,"Old opportunity cannot finish twice");
        tick();
        check(host().turn()->turnNumber()==2 && host().turn()->total(),"Next production roll");
    }

    // Choose the first private seed giving the requested Fuel hand, theft and
    // replacement on this standard library (shuffle implementations vary).
    static constexpr int fuel = static_cast<int>(ResourceCard::Fuel);
    ResourceHand keepFuel(ResourceHand hand, int keep)
    {
        int remaining=handSize(hand)/2;
        ResourceHand discard{};
        for (int i : {fuel,0,2,3,4})
        {
            discard[i]=std::min(remaining,hand[i]-(i==fuel ? keep : 0));
            remaining-=discard[i];
        }
        return discard;
    }
    void seedTheft(const std::vector<int>& order,int target,int keep,bool replacement)
    {
        const auto settings=config.settings();
        for (unsigned seed=1;seed<100000;++seed)
        {
            HostResourceReserve deck(config.players,seed);
            ResourceHand victim{};
            for (int id : order)
            {
                const auto draw=deck.drawStartingHand();
                if (id==target) victim=draw;
            }
            victim[0]+=settings.startingOre; victim[1]+=settings.startingFuel;
            victim[2]+=settings.startingCarbon; victim[3]+=settings.startingFood; victim[4]+=settings.startingGoods;
            if (victim[fuel]<keep) continue;
            const auto discard=keepFuel(victim,keep);
            for (int i=0;i<5;++i) victim[i]-=discard[i];
            if (deck.randomCard(victim)!=ResourceCard::Fuel) continue;
            int drawn=0;
            for (size_t i=1;i<order.size();++i)
            {
                auto card=deck.draw(1);
                if (order[i]==target) drawn+=card[fuel];
            }
            deck.draw(2);
            if (order.size()>=5 && order[3]==target) drawn+=deck.draw(2)[fuel];
            if (drawn!=int(replacement)) continue;
            trace.config.seed=config.seed; trace.config.privateSeed=seed;
            std::cout<<"Private fixture seed "<<seed<<" target "<<target<<std::endl;
#ifdef _WIN32
            check(_putenv_s("STARFARERS_PRIVATE_SEED",std::to_string(seed).c_str())==0,"Set fixture seed");
#else
            check(setenv("STARFARERS_PRIVATE_SEED",std::to_string(seed).c_str(),1)==0,"Set fixture seed");
#endif
            return;
        }
        throw std::runtime_error("Fuel seed not found");
    }

    void verifyCards(Game& game,const ResourceHand& expected,const std::string& label)
    {
        game.hud.advancePresentation(5);
        game.hud.clearPointer();
        check(game.hud.revision==game.lobby.colonyDraft()->revision() && game.hud.hand==expected,"HUD cache at committed revision");
        capture(game,label);
        // Compare the actual hand strip with an independent render of the
        // expected quantities, including the number glyphs and resource icons.
        SDL_Rect strip{0,int(game.layout.hand.y),game.layout.width,int(game.layout.hand.h)};
        Frame actual(SDL_RenderReadPixels(game.renderer,&strip),SDL_DestroySurface);
        SDL_SetRenderDrawBlendMode(game.renderer,SDL_BLENDMODE_BLEND);
        for (int i=0;i<5;++i)
            GameHUD::resourceCard(game.renderer,game.layout.card(i),i,expected[i],false,false,game.hud.pulse[i]);
        Frame reference(SDL_RenderReadPixels(game.renderer,&strip),SDL_DestroySurface);
        check(actual && reference && actual->pitch==reference->pitch &&
            std::memcmp(actual->pixels,reference->pixels,actual->pitch*actual->h)==0,"Rendered resource card quantities");
    }

    void stealing(bool hostSteals=false)
    {
        // Select a real remote pilot so the second click occurs before a host tick.
        std::vector<int> ids(games.size());
        std::iota(ids.begin(),ids.end(),1);
        for (;;++config.seed)
        {
            std::mt19937 rng(config.seed ^ 0x44494345u);
            std::uniform_int_distribution<int> die(1,6);
            const int first=die(rng);
            if (first+die(rng)==7 && (shuffledDraftOrder(ids,config.seed).front()==1)==hostSteals) break;
        }
        const auto order=shuffledDraftOrder(ids,config.seed);
        const int victimId=order.front()==config.players ? config.players-1 : config.players;
        const int keep=config.players<=3 ? 5 : 1;
        const bool replacement=hostSteals || config.players==3 || config.players==5;
        seedTheft(order,victimId,keep,replacement);
        setup();
        const auto initial=*host().colonyDraft();
        MatchStateObserver delayed;
        delayed.observe(host().matchId(),victimId,initial,&*host().turn());
        const int active=host().turn()->pilot1();
        auto& pilot=owner(active);
        auto& panel=pilot.turnPanel;
        auto revision=host().colonyDraft()->revision();
        host().update(4);
        converge(++revision);
        check(host().turn()->total()==7,"Seeded seven");
        while (!host().turn()->pendingDiscards().empty())
        {
            auto& peer=owner(actor(*host().turn(),*host().colonyDraft())).lobby;
            auto request=decide(*peer.turn(),*peer.colonyDraft(),pilot.matchBoard.data()->topology,*peer.matchSetup());
            if (peer.localPlayerId()==victimId) request.discard=keepFuel(*peer.colonyDraft()->privateHand(victimId),keep);
            check(peer.requestTurnAction(request),"Discard before stealing");
            converge(++revision);
        }
        check(pilot.popup==Game::Popup::Decision && panel.targets_.size()==games.size()-1,"Exactly one row per opponent");
        for (auto& game : games) if (game.get()!=&pilot)
            check(game->turnPanel.targets_.empty() && !game->turnPanel.context(game->lobby).steal,"Waiting clients have no steal controls");
        const auto roster=host().roster();
        std::set<int> shown;
        float bottom=0;
        for (const auto& row : panel.targets_)
        {
            const auto b=row.action.rect();
            check(row.player.id!=active && shown.insert(row.player.id).second && row.action.isVisible() &&
                std::find(roster.begin(),roster.end(),row.player)!=roster.end() &&
                row.cards==host().colonyDraft()->players().at(row.player.id).resourceCount,"Unique synchronized identity and public count");
            check(b.y>=bottom && b.h>=40 && b.y+b.h<=pilot.layout.content.h && b.x+b.w<=pilot.layout.content.w,"Separate accessible rows");
            bottom=b.y+b.h+8;
        }
        pilot.hud.advancePresentation(5);
        SDL_Event escape{}; escape.type=SDL_EVENT_KEY_DOWN; escape.key.key=SDLK_ESCAPE;
        pilot.handleMatchEvent(escape);
        check(pilot.popup==Game::Popup::Decision,"Escape cannot bypass mandatory theft");
        const auto before=wire(*pilot.lobby.turn());
        const auto elapsed=pilot.planetSeconds;
        pilot.update(.1f);
        check(pilot.planetSeconds>elapsed && wire(*pilot.lobby.turn())==before,"Local clock advances behind decisions without changing turn state");
        pilot.render();
        Frame image(SDL_RenderReadPixels(pilot.renderer,nullptr),SDL_DestroySurface);
        const auto file=output/("steal-"+std::to_string(games.size())+".png");
        check(image && SDL_SavePNG(image.get(),file.string().c_str()),"Save steal menu");
        const auto point=pilot.layout.toScreen(panel.targets_.back().action.center());
        const int target=panel.targets_.back().player.id;
        check(target==victimId,"Seeded opponent row");
        auto& victim=owner(target);
        const auto prior=*host().colonyDraft();
        const auto pending=*host().turn();
        const auto prefix="fuel-"+std::to_string(config.players)+(hostSteals?"-host":"");
        check(prior.privateHand(target)->at(fuel)==keep,"Expected Fuel before first theft");
        verifyCards(victim,*prior.privateHand(target),prefix+"-before");
        click(pilot,point.x,point.y);
        if (!hostSteals)
        {
            check(pilot.lobby.placementPending() && panel.targets_.empty(),"Steal locked while pending");
            click(pilot,point.x,point.y);
            check(pilot.lobby.placementPending() && host().colonyDraft()->revision()==revision,"Rapid click cannot bypass pending request");
        }
        converge(++revision);
        check(host().turn()->report().stolenFrom==target && pilot.popup==Game::Popup::None &&
            panel.targets_.empty(),"Single steal committed against displayed ID and popup closed");
        click(pilot,point.x,point.y);
        check(!pilot.lobby.placementPending() && host().colonyDraft()->revision()==revision,"Resolved target is inert");

        const auto& committed=*host().colonyDraft();
        check(committed.privateReserveDraw(target)[fuel]==int(replacement) && pending.supply()==host().turn()->supply(),"Seeded replacement and unchanged supply");
        for (int id : order)
        {
            auto expected=*prior.privateHand(id);
            if (id==target) --expected[fuel];
            if (id==active) ++expected[fuel];
            auto delta=committed.privateReserveDraw(id);
            for (int i=0;i<5;++i) expected[i]+=delta[i];
            delta[fuel]+=(id==active)-(id==target);
            check(*committed.privateHand(id)==expected && committed.players().at(id).resourceCount==handSize(expected),"Transfer + private awards = authoritative hand");
            auto& game=owner(id);
            check(game.hud.hand==expected && game.hud.revision==revision,"HUD follows each recipient");
            if (id==target || id==active)
            {
                verifyCards(game,expected,prefix+(id==target?"-after":"-pilot"));
                const auto& updates=game.observer.resources();
                check(!updates.empty() && updates.front().revision==revision && updates.front().delta==delta &&
                      updates.front().after==handSize(expected),"Private history includes even an exactly replaced theft");
                check(updates.front().cause.starts_with(id==target ? "Theft -1 Fuel" : "Stole +1 Fuel") &&
                      updates.front().cause.find("Reserve")!=std::string::npos,"Isolated theft and reserve receipt");
                const auto size=updates.size();
                game.observer.observe(host().matchId(),id,committed,&*host().turn());
                game.observer.observe(host().matchId(),id,prior,&pending);
                check(updates.size()==size && updates.front().revision==revision,"Duplicate and delayed observations ignored");
            }
        }
        delayed.observe(host().matchId(),target,committed,&*host().turn());
        check(delayed.resources().front().cause=="Combined observed hand changes.","Skipped discards and theft remain combined");
        victim.setPopup(Game::Popup::History);
        capture(victim,prefix+"-history");
        victim.setPopup(Game::Popup::None);

        // Exercise roster replacement independently of the fixed match membership.
        auto players=host().colonyDraft()->players();
        panel.updateTargets(active,roster,players);
        const auto first=panel.targets_.front().action.center();
        SDL_Event press{}; press.type=SDL_EVENT_MOUSE_BUTTON_DOWN; press.button.button=SDL_BUTTON_LEFT;
        press.button.x=first.x; press.button.y=first.y;
        panel.targets_.front().action.handleEvent(press);
        players.at(panel.targets_.front().player.id).resourceCount=0;
        panel.updateTargets(active,roster,players);
        check(panel.targets_.size()==games.size()-2,"Empty hands excluded");
        press.type=SDL_EVENT_MOUSE_BUTTON_UP;
        for (auto& row : panel.targets_) check(!row.action.handleEvent(press),"Reordered row cannot inherit a press");
        panel.reset();
        panel.updateTargets(roster.front().id,{roster.front(),roster.back()},host().colonyDraft()->players());
        check(panel.targets_.size()==1 && panel.targets_.front().player==roster.back(),"Restart with two players has no stale buttons");
    }

    void broadcast()
    {
        if (games.size() == 4)
            while (shuffledDraftOrder({1,2,3,4},config.seed).front() != 1) ++config.seed;
        setup();
        const int active = host().turn()->pilot1();
        auto& pilot = owner(active);
        const auto card = [&](Game& game, int i) {
            const auto b = game.layout.card(i);
            click(game,b.x+b.w/2,b.y+b.h/2);
        };
        const auto dock = [&](Game& game, const Button& button, std::source_location line=std::source_location::current()) {
            check(button.isVisible(),"Missing trade control at "+std::to_string(line.line()));
            const auto p = game.popup==Game::Popup::None ? button.center() : game.layout.toScreen(button.center());
            click(game,p.x,p.y);
        };
        const auto commit = [&](Game& game, const Button& button) {
            const auto revision = host().colonyDraft()->revision();
            dock(game,button);
            converge(revision+1);
        };
        const auto save = [&](Game& game, const std::string& name) {
            game.render();
            Frame image(SDL_RenderReadPixels(game.renderer,nullptr),SDL_DestroySurface);
            const auto file = output/("trade-"+std::to_string(games.size())+"-"+name+".png");
            check(image && SDL_SavePNG(image.get(),file.string().c_str()),"Save trade preview");
        };
        card(pilot,0);
        check(!pilot.turnPanel.drafting(),"No premature trade");
        while (host().turn()->phase() != TurnPhase::TradeAndBuild)
        {
            const auto revision = host().colonyDraft()->revision();
            auto& peer = owner(actor(*host().turn(),*host().colonyDraft())).lobby;
            const auto request = decide(*peer.turn(),*peer.colonyDraft(),pilot.matchBoard.data()->topology,*peer.matchSetup());
            if (host().turn()->automaticAction(*host().colonyDraft())) host().update(4);
            else check(peer.requestTurnAction(request),"Resolve production");
            converge(revision+1);
        }
        std::vector<int> ids;
        std::map<int,ResourceHand> before;
        for (const auto& p : host().roster())
        {
            before[p.id] = *host().colonyDraft()->privateHand(p.id);
            if (p.id != active) ids.push_back(p.id);
        }
        std::sort(ids.begin(),ids.end()); // Response controls follow the stable ID map.
        const bool six = games.size() == 6;
        if (six)
        {
            check(SDL_SetWindowSize(pilot.window,1024,768),"Compact trade view");
            SDL_SyncWindow(pilot.window);
            pilot.handleEvents();
            pilot.update(0);
            check(pilot.layout.compact,"Resized before clicking");
        }
        auto& panel = pilot.turnPanel;
        const auto cancel=panel.closeOffer_.rect();
        for (auto* other : {&panel.sendOffer_,&panel.clearTrade_,&panel.editOffer_,&panel.trade_})
        {
            const auto b=other->rect();
            check(!SDL_HasRectIntersectionFloat(&b,&cancel),"Cancel and decline have unambiguous targets");
        }
        const auto start = host().colonyDraft()->revision();
        card(pilot,0);
        card(pilot,0);
        dock(pilot,panel.requests_[2]);
        check(panel.draftTerms_ == PlayerTradeTerms{{2},{0,0,1}} && !pilot.lobby.placementPending()
            && host().colonyDraft()->revision() == start,"Two Ore for one Carbon is local");
        save(pilot,"composer");
        if (six)
        {
            dock(pilot,panel.clearTrade_);
            for(int i=0;i<3;++i) card(pilot,2);
            card(pilot,4); card(pilot,4);
            dock(pilot,panel.requests_[1]); dock(pilot,panel.requests_[1]);
            check(panel.trade_.isVisible() && panel.sendOffer_.isVisible(),"Bundle qualifies for both destinations");
            save(pilot,"mixed");
            dock(pilot,panel.clearTrade_);
            card(pilot,0); card(pilot,0); dock(pilot,panel.requests_[2]);
        }
        commit(pilot,panel.sendOffer_);
        const auto original = *host().turn()->pendingTrade();
        check(original.responses.size() == ids.size() && original.tradeId == start+1,"One shared broadcast");
        for (int id : ids)
        {
            auto& recipient = owner(id);
            dock(recipient,recipient.offerButton);
            check(recipient.turnPanel.sendOffer_.isVisible() && recipient.turnPanel.editOffer_.isVisible()
                && recipient.turnPanel.closeOffer_.isVisible() && !recipient.turnPanel.action_.isVisible(),
                "Each recipient sees response controls only");
        }
        auto& first = owner(ids[0]);
        save(first,"incoming");
        SDL_Event escape{};
        escape.type = SDL_EVENT_KEY_DOWN;
        escape.key.key = SDLK_ESCAPE;
        check(SDL_PushEvent(&escape),"Queue Escape");
        first.handleEvents();
        check(!first.turnPanel.showingResponses(first.lobby) && first.lobby.turn()->pendingTrade() == original,
            "Dismissal is local");
        dock(first,first.offerButton);
        commit(first,first.turnPanel.sendOffer_);
        save(first,"accepted");
        commit(owner(ids[1]),owner(ids[1]).turnPanel.closeOffer_);
        commit(owner(ids[2]),owner(ids[2]).turnPanel.sendOffer_);
        if (six)
        {
            auto& counter = owner(ids[3]);
            dock(counter,counter.turnPanel.editOffer_);
            dock(counter,counter.turnPanel.clearTrade_);
            dock(counter,counter.turnPanel.requests_[0]);
            card(counter,2);
            commit(counter,counter.turnPanel.sendOffer_);
            dock(pilot,panel.responses_[3]);
            check(panel.reviewing_ == ids[3] && !pilot.lobby.placementPending(),"Counter review is local");
            save(pilot,"counter");
            dock(pilot,panel.editOffer_);
        }
        check(panel.responses_[0].isVisible() && panel.responses_[2].isVisible()
            && !panel.responses_[1].isVisible(), "Two separate confirmations and a decline");
        for (const auto& [id,hand] : before) check(*host().colonyDraft()->privateHand(id) == hand,"No prepayment");
        save(pilot,"responses");
        commit(pilot,panel.responses_[2]);
        for (const auto& [id,hand] : before)
        {
            auto& game = owner(id);
            const auto& turn = *game.lobby.turn();
            const auto expected = id == active ? PlayerTradeRules::after(hand,{2},{0,0,1})
                : id == ids[2] ? PlayerTradeRules::after(hand,{0,0,1},{2}) : hand;
            check(*game.lobby.colonyDraft()->privateHand(id) == expected && !turn.pendingTrade()
                && turn.playerTradeCount() == 1 && turn.recentTrades().back().agreement.partner == ids[2]
                && game.hud.completed > 0 && !game.turnPanel.showingResponses(game.lobby),
                "Selected pair alone paid, every screen completed");
        }
        save(pilot,"completed");
        if (six)
        {
            // Two remote clients submit against the same global revision before
            // the host pumps sockets. The stale one must be able to retry.
            card(pilot,2);
            dock(pilot,panel.requests_[0]);
            commit(pilot,panel.sendOffer_);
            const auto rev = host().colonyDraft()->revision();
            for (int id : ids) dock(owner(id),owner(id).offerButton);
            auto& a = owner(ids[1]);
            auto& b = owner(ids[2]);
            check(&a.lobby != &host() && &b.lobby != &host(),"Remote racing clients");
            dock(a,a.turnPanel.closeOffer_);
            dock(b,b.turnPanel.closeOffer_);
            converge(rev+1);
            auto& retry = a.lobby.placementError().empty() ? b : a;
            check(!retry.lobby.placementError().empty() && retry.turnPanel.closeOffer_.isVisible(),
                "Stale decline releases pending controls");
            commit(retry,retry.turnPanel.closeOffer_);
            // Revise to a request the first player cannot cover. Only that
            // player's UI knows why Accept is missing.
            dock(pilot,panel.editOffer_);
            const int ore = first.lobby.colonyDraft()->privateHand(ids[0])->at(0);
            for (int i = 0; i < ore; ++i) dock(pilot,panel.requests_[0]);
            commit(pilot,panel.sendOffer_);
            check(!first.turnPanel.sendOffer_.isVisible() && first.turnPanel.editOffer_.isVisible()
                && first.turnPanel.closeOffer_.isVisible(),"Unaffordable offers still allow counter or decline");
            for (const auto& [id,row] : host().turn()->pendingTrade()->responses)
                check(row.status == PlayerTradeStatus::Waiting,"Revision resets all rows without automatic declines");
            dock(first,first.turnPanel.editOffer_);
            dock(first,first.turnPanel.clearTrade_);
            dock(first,first.turnPanel.requests_[2]);
            card(first,0);
            commit(first,first.turnPanel.sendOffer_);
            commit(first,first.turnPanel.closeOffer_);
            check(host().turn()->pendingTrade()->responses.at(ids[0]).status == PlayerTradeStatus::Withdrawn,
                "Withdraw leaves other players' decisions open");
            commit(pilot,panel.closeOffer_);
            click(pilot,pilot.closeButton.center().x,pilot.closeButton.center().y);
            commit(pilot,panel.action_);
            auto& second = owner(host().turn()->pilot2());
            card(second,2);
            check(second.turnPanel.drafting() && !second.turnPanel.sendOffer_.isVisible()
                && second.lobby.turn()->tradingPermission()==TradingPermission::SupplyOnly,"Pilot 2 card opens only Supply");
            save(second,"supply");
            dock(second,second.turnPanel.clearTrade_);
            const int id=second.lobby.localPlayerId();
            const auto hand=*second.lobby.colonyDraft()->privateHand(id);
            ResourceHand give{},take{};
            int groups=0;
            for (int i=0;i<5 && groups<2;++i)
            {
                const int cost=second.lobby.turn()->tradeRate(*second.lobby.colonyDraft(),id,static_cast<ResourceCard>(i));
                if (hand[i]<cost) continue;
                give[i]=cost;
                for (int n=0;n<cost;++n) card(second,i);
                ++groups;
            }
            for (int i=0;i<5 && handSize(take)<2;++i)
                if (!give[i] && second.lobby.turn()->supply()[i])
                { ++take[i]; dock(second,second.turnPanel.requests_[i]); }
            check(groups==2 && second.turnPanel.trade_.isVisible() && !second.turnPanel.sendOffer_.isVisible(),
                "Pilot 2 can confirm a mixed batch without broadcasting");
            const auto transactions=host().turn()->transactionCount();
            commit(second,second.turnPanel.trade_);
            check(*host().colonyDraft()->privateHand(id)==PlayerTradeRules::after(hand,give,take)
                && host().turn()->transactionCount()==transactions+1,"Atomic mixed exchange synchronized on six peers");
        }
    }

    void checkParty(const TurnRequest& request, Game& active)
    {
        auto& tv=*games.front();
        check(!tv.hud.hand && tv.observer.resources().empty() && tv.popup==Game::Popup::None &&
            !tv.confirmation && !tv.shipActions && !tv.turnPanel.action_.isVisible() &&
            tv.hud.presentation.kind!=GameHUD::Event::Outcome && !host().requestTurnAction(request),
            "Display is read-only and has no hand, choice panel or encounter outcome");
        for (const auto& event:tv.observer.activity())
            check(event.description.find("offer")==std::string::npos && event.description.find("claimed")==std::string::npos
                && event.description.find("cards")==std::string::npos,"Private detail on display");
        const auto actions=active.turnPanel.context(active.lobby);
        if (actions.discard || actions.steal || actions.friendshipChoice || actions.relief ||
            (actions.encounter && !active.turnPanel.choosingShip(active.lobby)))
            check(active.popup==Game::Popup::Decision,"Automatic private decision panel");
        if (actions.movement || (actions.encounter && active.turnPanel.choosingShip(active.lobby)))
            check(active.showBoard() && active.popup==Game::Popup::None,"Automatic map prompt");
        if (request.action==Action::AcceptPlayerTrade || request.action==Action::CounterPlayerTrade ||
            request.action==Action::FinalizePlayerTrade)
            check(active.popup==Game::Popup::Trade,"Automatic private trade panel");
    }

    void run(bool direct=false)
    {
        setup(direct);
        const bool party=games.front()->sharedDisplay();
        for (auto& game : games)
            if (!direct && !party && game->mobile) preview(*game,false);
        if (party)
        {
            interruptPhone();
            auto& idle=*games.back();
            check(idle.controller() && !idle.showBoard(),"Rejoin restores controller mode");
            capture(idle,"party-waiting-"+std::to_string(config.players));
            tap(idle,idle.productionButton.center());
            check(idle.popup==Game::Popup::Production,"Private production overview");
            idle.render();
            tap(idle,idle.closeButton.center());
            capture(*games.front(),"party-display-"+std::to_string(config.players));
        }
        for (auto& game : games)
        {
            if (game->sharedDisplay()) continue;
            const auto& lobby = game->lobby;
            const auto& turn = *lobby.turn();
            const auto context = game->turnPanel.context(lobby);
            check(context.decisionPlayer==turn.pilot1() && !game->turnPanel.action_.isVisible()
                && turn.automaticAction(*lobby.colonyDraft())->action==Action::Roll,"Production belongs to host clock");
            check(game->hud.hand && *game->hud.hand==*lobby.colonyDraft()->privateHand(lobby.localPlayerId()),
                "Recipient-specific hand on every screen");
        }
        if (games.size()==6)
        {
            const auto& turn = *host().turn();
            check(turn.pilot2() && turn.pilot2()!=turn.pilot1(), "Six players have both pilots");
            auto& second = owner(turn.pilot2());
            second.render();
            Frame image(SDL_RenderReadPixels(second.renderer,nullptr),SDL_DestroySurface);
            check(image && SDL_SavePNG(image.get(),(output/"six-player-hud.png").string().c_str()),"Save Pilot 2 HUD");
            const auto roster = second.lobby.roster();
            for (int i=0;i<6;++i)
            {
                const auto b = second.layout.player(i,6);
                Uint8 r,g,blue,a;
                check(SDL_ReadSurfacePixel(image.get(),int(b.x+7),int(b.y+14),&r,&g,&blue,&a)
                    && PlayerColor{r,g,blue}==roster[i].color,"All six player swatches retain exact synchronized RGB");
            }
        }
        auto& client = games.back()->lobby;
        const auto initial = host().colonyDraft()->revision();
        check(client.requestTurnAction(Action::FinishFlight) && client.placementPending(),"Queue rejected request");
        pump([&] { return !client.placementPending(); });
        check(!client.placementError().empty() && host().colonyDraft()->revision() == initial,"Rejected request did not recover");
        trace.rejected = client.placementError();
        std::set<Action> actions;
        std::set<Action> interrupted;
        while (!host().turn()->winner(*host().colonyDraft()))
        {
            const auto& state = *host().colonyDraft();
            const auto revision = state.revision();
            const int id = actor(*host().turn(),state);
            const int beforeVP = state.setupVictoryPoints(id);
            auto& game = owner(id);
            auto& peer = game.lobby;
            const auto request = decide(*peer.turn(),*peer.colonyDraft(),game.matchBoard.data()->topology,*peer.matchSetup());
            if (party)
            {
                checkParty(request,game);
                if (!actions.contains(request.action))
                {
                    games.front()->render();
                    game.render();
                    if (request.action==Action::ProposePlayerTrade)
                        capture(game,"party-actions-"+std::to_string(config.players));
                }
            }
            if (direct && interrupted.insert(request.action).second) interruptPhone();
            trace.begin(request,id);
            actions.insert(request.action);
            const auto automatic=host().turn()->automaticAction(state);
            if (automatic)
            {
                check(automatic->action==request.action,"Unexpected forced transition");
                host().update(4);
            }
            else if (request.action == Action::BuildShip)
            {
                const bool alreadyMobile=game.mobile;
                if (!alreadyMobile) preview(game,true);
                tapShip(game,request.shipBuild->launchNode,request.shipBuild->type);
                if (!alreadyMobile) preview(game,false);
            }
            else if (request.action == Action::BuildSpaceport)
            {
                // This includes the winning request in the six-player game.
                click(game,game.buildButton.center().x,game.buildButton.center().y);
                const auto tab = game.layout.toScreen(game.turnPanel.portsButton_.center());
                click(game,tab.x,tab.y);
                const auto node = request.spaceportBuild->colonyNode;
                const auto point = game.boardRenderer.toScreen(BoardRenderer::world(node),game.layout.board);
                click(game,static_cast<float>(point.x),static_cast<float>(point.y));
                check(game.turnPanel.portPicker_.selected() == node && game.turnPanel.buildPort_.isVisible()
                    && peer.colonyDraft()->revision() == revision,"Select Spaceport before committing");
                const auto confirm = game.turnPanel.buildPort_.center();
                click(game,confirm.x,confirm.y);
            }
            else if (!peer.requestTurnAction(request))
                throw std::runtime_error("Rejected legal request " + peer.placementError());
            if (!automatic && &peer != &host()) check(peer.placementPending() && peer.colonyDraft()->revision() == revision
                && !game.results && !peer.requestTurnAction(request),"Premature acknowledgment or duplicate submission");
            converge(revision+1);
            if (request.shipBuild)
            {
                const auto* ship=host().colonyDraft()->boardState().shipAt(request.shipBuild->launchNode);
                check(ship && ship->type==request.shipBuild->type && ship->ownerPlayerId==id,"Touch purchased correct type and site");
            }
            trace.commit(revision+1);
            if (const int winner = host().turn()->winner(*host().colonyDraft()))
            {
                check(id == winner && host().colonyDraft()->setupVictoryPoints(winner) >= config.target,
                    "Winning request did not earn the configured score");
                check(beforeVP < config.target,"Already winning before authoritative commit");
                check(request.action == (config.players==6 ? Action::BuildSpaceport : Action::FoundColony),
                    "Unexpected LAN victory path");
            }
        }
        const auto& s = *host().colonyDraft();
        std::cout << "LAN players=" << config.players << " completed=" << host().turn()->turnNumber()-1
            << " actions=" << trace.accepted << " revision=" << s.revision() << " winner=" << host().turn()->winner(s)
            << " stations=" << s.boardState().tradeStationCount() << " actions:";
        for (auto a : actions) std::cout << " " << int(a);
        std::cout << std::endl;
        check(host().turn()->turnNumber() >= 3 && host().turn()->playerTradeCount() && s.builtShipCount()
            && actions.contains(Action::ChooseEncounter) && actions.contains(Action::MoveShip)
            && host().matchSetup()->sectors.size() < host().selectedBoard()->sectors.size(),"Incomplete LAN lifecycle or missing fog");
        if (config.players == 2) check(actions.contains(Action::ClaimFriendshipCard),"Missing LAN station and claim");
        if (config.players == 6) check(host().turn()->turnNumber() >= 7 && actions.contains(Action::CounterPlayerTrade)
            && actions.contains(Action::BuildSpaceport),"Expected full extension rotation, counter and Spaceport");
        if (party)
        {
            auto& tv=*games.front();
            check(int(tv.results->rows_.size())==config.players && tv.observer.activity().front().description=="won the game!",
                "Public standings and victory");
            tv.render();
            tap(tv,tv.results->toggle_.center());
            tv.render();
            check(tv.results->viewingBoard(),"Final public board");
            return;
        }
        if (direct)
        {
            auto& phone=*games.back();
            check(phone.mobile && !phone.quitButton.isVisible(),"Direct client stayed compact through victory");
            capture(phone,"direct-victory");
            preview(phone,false); // Compare both final frames at the same desktop resolution.
        }
        inspect();
        if (direct)
        {
            // inspect() started another match. Exercise the same SDL callback
            // with the phone now running the authority, before placement.
            auto& original = *games.front();
            auto& successor = *games.back();
            preview(original,true);
            pump([&]{ return original.lobby.backupReady(); });
            const auto id = original.lobby.matchId();
            SDL_Event event{};
            event.type = SDL_EVENT_DID_ENTER_BACKGROUND;
            Game::lifecycle(&original,&event);
            original.handleEvents();
            check(original.background && original.lobby.rejoining() && !original.lobby.listeningPort(),
                "iOS host suspension closes the listener");
            const auto end = Clock::now()+12s;
            while (!successor.lobby.listeningPort() && Clock::now()<end)
            {
                successor.update(0);
                std::this_thread::sleep_for(2ms);
            }
            check(successor.lobby.pausedFor()==1 && !successor.lobby.canSkipPlayer(),
                "Mobile host seat still required during setup");
            event.type = SDL_EVENT_DID_ENTER_FOREGROUND;
            Game::lifecycle(&original,&event);
            original.handleEvents();
            pump([&]{ return original.lobby.matchStarted() && !successor.lobby.pausedFor() && successor.lobby.backupReady(); });
            check(original.lobby.state()==LanLobby::State::Joined && original.lobby.localPlayerId()==1
                && original.lobby.matchId()==id && original.lobby.hostPlayerId()==2
                && original.lobby.colonyDraft()->revision()==0,"Foreground restores seat without a fresh match");
        }
    }
};

int main(int argc, char** argv)
try
{
    check(argc == 3 || argc == 4,"Expected player count and output directory");
    if (argc==4 && std::string_view(argv[3])=="steal" && std::stoi(argv[1])==2)
    {
        GameBoardIntegrationTest hostPilot(2,argv[2]);
        hostPilot.stealing(true);
    }
    const bool direct=argc==4 && std::string_view(argv[3])=="direct";
    const bool party=argc==4 && std::string_view(argv[3])=="party";
    GameBoardIntegrationTest test(std::stoi(argv[1]),argv[2],party || (argc==3 && std::stoi(argv[1])==2),direct);
    if (party) { test.joinParty(); test.run(); return 0; }
    try { if (argc == 3 || direct) test.run(direct); else if (std::string_view(argv[3])=="cargo") test.encounterUI(7); else if (std::string_view(argv[3])=="storm") test.encounterUI(8); else if (std::string_view(argv[3])=="steal") test.stealing(); else test.broadcast(); }
    catch (...)
    {
        if (test.host().colonyDraft()) test.trace.report(*test.host().colonyDraft(),test.host().turn() ? &*test.host().turn() : nullptr);
        throw;
    }
    return 0;
}
catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
