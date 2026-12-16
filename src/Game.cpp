#include "Game.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"

#include <iostream>
#include <algorithm>

namespace
{
// Bound long file/parser diagnostics to their panel. Full details go to stderr.
void wrappedText(SDL_Renderer* renderer, const std::string& text, float x, float y,
                 std::size_t columns, int rows)
{
    std::size_t offset = 0;
    for (int row = 0; row < rows && offset < text.size(); ++row)
    {
        const auto newline = text.find('\n', offset);
        const auto count = std::min({columns, text.size() - offset,
                                    newline == std::string::npos ? text.size() : newline - offset});
        auto line = text.substr(offset, count);
        offset += count;
        if (offset < text.size() && text[offset] == '\n') ++offset;
        if (row == rows - 1 && offset < text.size()) line = line.substr(0, columns - 3) + "...";
        SDL_RenderDebugText(renderer, x, y + row * 16.0f, line.c_str());
    }
}
}

bool Game::init()
{
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << '\n';
        return false;
    }

    window = SDL_CreateWindow(
        "Catan Starfarers 2D",
        1280,
        720,
        SDL_WINDOW_RESIZABLE
    );

    if (!window)
    {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << '\n';
        return false;
    }

    renderer = SDL_CreateRenderer(window, nullptr);

    if (!renderer)
    {
        std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << '\n';
        return false;
    }

    SDL_SetRenderLogicalPresentation(renderer, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    if (!ui::initialize(renderer))
    {
        std::cerr << "Cannot initialize embedded HUD font: " << SDL_GetError() << '\n';
        return false;
    }
    if (!art::initialize(renderer)) SDL_Log("Starfield fallback: %s",SDL_GetError());
    running = true;
    return true;
}

void Game::run()
{
    const double performanceFrequency =
        static_cast<double>(SDL_GetPerformanceFrequency());
    Uint64 previousTime = SDL_GetPerformanceCounter();

    while (running)
    {
        const Uint64 currentTime = SDL_GetPerformanceCounter();
        const float deltaTime = static_cast<float>(
            static_cast<double>(currentTime - previousTime)
            / performanceFrequency
        );
        previousTime = currentTime;

        handleEvents();

        if (!running)
        {
            break;
        }

        update(deltaTime);
        render();
    }
}

void Game::cancelMatchInput()
{
    planetPointer.reset();
    hud.clearPointer();
    capturedButton = 0;
    pointerSurface = Surface::None;
    SDL_Event lost{};
    lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    boardRenderer.handleEvent(lost,layout.board);
    colonyPanel.cancelPresses();
    turnPanel.cancelPresses();
    for (auto* b : {&closeButton,&historyButton,&menuButton,&buildButton,&offerButton}) b->handleEvent(lost);
    fitButton.handleEvent(lost);
    leaveButton.handleEvent(lost);
    quitButton.handleEvent(lost);
}

void Game::layoutMatch()
{
    const bool playing = gameRules && !results;
    int w=0, h=0;
    if (!SDL_GetRenderOutputSize(renderer,&w,&h) || w<=0 || h<=0) return;
    const auto next = MatchLayout::calculate(w,h);
    if (playing == matchCanvas && (!playing || (layout.width == next.width && layout.height == next.height))) return;
    matchCanvas = playing;
    SDL_SetBooleanProperty(SDL_GetRendererProperties(renderer),ui::matchButtons,playing);
    cancelMatchInput();
    layout = next;
    SDL_SetRenderLogicalPresentation(renderer,playing ? layout.width : 1280,playing ? layout.height : 720,
        SDL_LOGICAL_PRESENTATION_LETTERBOX);
    if (playing)
    {
        fitButton.setBounds(layout.fit);
        leaveButton.setBounds(layout.leave);
        quitButton.setBounds(layout.quit);
        // Keep a user-chosen pan/zoom. Only a fitted map tracks the new bounds.
        if (matchBoard.data() && boardRenderer.fitted())
            boardRenderer.fit(matchBoard.data()->topology,layout.board);
    }
}

void Game::setPopup(Popup next)
{
    cancelMatchInput();
    popup = next;
    auto& panel = turnPanel;
    panel.cardsView_ = next == Popup::Cards;
    if (panel.cardsView_) { panel.collectionView_=true; panel.cardsScroll_=0; }
    panel.view_ = next == Popup::Build ? TurnPanel::View::Build : next == Popup::Trade ? TurnPanel::View::Trade
        : next == Popup::Report ? TurnPanel::View::Report : TurnPanel::View::None;
    if (next != Popup::Trade)
    {
        panel.editingTrade_ = false;
        panel.reviewing_ = 0;
        panel.draftTerms_ = {};
    }
    panel.update(lobby);
}

void Game::syncControls()
{
    if (!lobby.colonyDraft()) return;
    auto& panel = turnPanel;
    const auto a = panel.context(lobby);
    const auto& t = lobby.turn();
    if (inputRevision != lobby.colonyDraft()->revision())
    {
        cancelMatchInput();
        inputRevision = lobby.colonyDraft()->revision();
    }
    const bool required = a.setupBonus || a.discard || (a.steal && !panel.targets_.empty()) || a.encounter || a.friendshipChoice || a.relief;
    if (required && popup != Popup::Decision) setPopup(Popup::Decision);
    if (!required && (popup == Popup::Decision ||
        (popup == Popup::Build && !a.tradeAndBuild && !a.pending) ||
        (popup == Popup::Trade && (!t || t->phase()!=TurnPhase::TradeAndBuild ||
            (!a.pending && !a.tradeAndBuild && !t->pendingTrade()))))) setPopup(Popup::None);

    if (popup == Popup::Menu) layout.centerPanel(412,48);
    else if (popup == Popup::History) layout.historyPanel();
    else if (a.setupBonus) layout.centerPanel(520,
        colonyPanel.skipButton_.isVisible() || !lobby.placementError().empty() ? 320 : 244);
    else if (a.discard) layout.centerPanel(512,390);
    else if (a.steal) layout.centerPanel(540,37+74*int(panel.targets_.size()));
    else if (a.relief) layout.centerPanel(600,206);
    else if (a.encounter) layout.centerPanel(600,int(panel.confirmEncounter_.rect().y)+44);
    else if (a.friendshipChoice || popup == Popup::Cards) layout.centerPanel(680,panel.friendshipHeight_);
    else if (popup == Popup::Report) layout.centerPanel(600,76+36*std::min(10,int(panel.reportLines(lobby).size())));
    else if (popup == Popup::Build) layout.centerPanel(600,408);
    else if (popup == Popup::Trade)
        layout.centerPanel(680,284+(panel.showingResponses(lobby) && !panel.drafting()
            ? 14+42*int(t->pendingTrade()->responses.size()) : 0));

    closeButton.setBounds(layout.close);
    leaveButton.setBounds(layout.leave);
    quitButton.setBounds(layout.quit);
    menuButton.setBounds(layout.menu);
    historyButton.setBounds(layout.history);
    panel.cardsButton_.setBounds(layout.friends);
    panel.cardsButton_.setText("Friendship");
    panel.reportButton_.setBounds(layout.report);
    panel.reportButton_.setText("Report");
    panel.reportButton_.setVisible(t.has_value());
    panel.cardsButton_.setVisible(t.has_value());
    panel.action_.setBounds(a.discard ? SDL_FRect{0,350,512,40} : layout.finish);
    buildButton.setBounds(layout.build);
    buildButton.setVisible(a.tradeAndBuild);
    offerButton.setBounds(layout.trade);
    const bool offer = t && t->pendingTrade();
    offerButton.setVisible(offer || a.tradeAndBuild);
    offerButton.setPrimary(offer);
    offerButton.setText(offer ? (a.manageTrade ? "Replies" : "Trade Offer") : "Trade");
    colonyPanel.colonyShipButton_.setBounds(layout.finish);
    colonyPanel.tradeShipButton_.setBounds(layout.build);
    panel.shipTypes_[0].setBounds({10,layout.hand.y-40,110,34});
    panel.shipTypes_[1].setBounds({124,layout.hand.y-40,110,34});
    panel.stop_.setBounds(layout.build);
    syncConfirmation();
}

void Game::syncConfirmation()
{
    confirmation = nullptr;
    if (popup!=Popup::None || lobby.placementPending() || !matchBoard.data()) return;
    auto& panel = turnPanel;
    auto attach = [&](Button& button, board::VertexCoord node, const char* label) {
        const auto position = boardRenderer.toScreen(BoardRenderer::world(node),layout.board);
        target = {float(position.x),float(position.y)};
        if (!layout.onBoard(target)) return;
        button.setText(label);
        std::vector<SDL_FPoint> steps;
        if (&button==&panel.confirmMove_)
        {
            const auto project=[&](board::VertexCoord step) {
                const auto p=boardRenderer.toScreen(BoardRenderer::world(step),layout.board);
                steps.push_back({float(p.x),float(p.y)});
            };
            if (panel.selectedPosition_) project(*panel.selectedPosition_);
            for (auto step : panel.route_) project(step);
        }
        button.setBounds(layout.anchor(target,steps));
        confirmation = &button;
    };
    if (!lobby.turn())
    {
        const auto phase = lobby.colonyDraft()->phase();
        if (colonyPanel.placeButton_.isVisible() && colonyPanel.canConfirm(lobby))
            attach(colonyPanel.placeButton_,*colonyPanel.picker_.selected(),
                phase==MatchSetupPhase::StartingShips ? "Deploy Ship" :
                phase==MatchSetupPhase::StartingSpaceports ? "Upgrade to Spaceport" : "Place Colony");
    }
    else if (panel.selectingShips(lobby) && panel.buildRejection(lobby).empty())
        attach(panel.build_,*panel.shipPicker_.selected(),panel.shipType_==ShipType::Trade ? "Build Trade Ship" : "Build Colony Ship");
    else if (panel.selectingSpaceports(lobby) && panel.portRejection(lobby).empty())
        attach(panel.buildPort_,*panel.portPicker_.selected(),"Upgrade to Spaceport");
    else if (panel.selectingFlight(lobby))
    {
        if (!panel.route_.empty() && panel.moveRejection(lobby).empty())
            attach(panel.confirmMove_,panel.route_.back(),panel.selectedDock_ ? "Move & Dock" : "Confirm Movement");
        else if (panel.route_.empty() && panel.foundingRejection(lobby).empty())
            attach(panel.found_,*panel.selectedPosition_,"Establish Colony");
    }
}

void Game::confirmSelection()
{
    auto& panel = turnPanel;
    cancelMatchInput();
    if (confirmation==&colonyPanel.placeButton_)
    {
        const auto node = *colonyPanel.picker_.selected();
        const auto phase = lobby.colonyDraft()->phase();
        const auto revision = lobby.colonyDraft()->revision();
        const bool accepted = phase == MatchSetupPhase::StartingSpaceports ? lobby.requestStartingSpaceport(node)
            : phase == MatchSetupPhase::StartingShips ? lobby.requestStartingShip(colonyPanel.shipType_,node) : lobby.requestColony(node);
        if (accepted) { colonyPanel.submitted_=node; colonyPanel.submittedRevision_=revision; }
        colonyPanel.update(lobby);
    }
    else
    {
        TurnRequest request;
        if (confirmation==&panel.build_)
        {
            request.action=TurnAction::BuildShip;
            request.shipBuild=ShipBuildRequest{panel.shipType_,*panel.shipPicker_.selected()};
        }
        else if (confirmation==&panel.buildPort_)
        {
            request.action=TurnAction::BuildSpaceport;
            request.spaceportBuild=SpaceportBuildRequest{*panel.portPicker_.selected()};
        }
        else if (confirmation==&panel.confirmMove_)
        {
            request.action=TurnAction::MoveShip;
            request.shipMove=panel.selectedMove();
        }
        else { request.action=TurnAction::FoundColony; request.foundingShip=panel.selectedShip_; }
        panel.submit(request,lobby);
    }
    syncControls();
}

void Game::handleMatchEvent(const SDL_Event& e)
{
    if (e.type==SDL_EVENT_WINDOW_MOUSE_LEAVE || e.type==SDL_EVENT_WINDOW_FOCUS_LOST ||
        e.type==SDL_EVENT_WINDOW_RESIZED || e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
    {
        cancelMatchInput();
        return;
    }
    syncControls();
    if (hud.presenting()) { cancelMatchInput(); return; }
    auto& panel = turnPanel;
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE)
    {
        if (popup != Popup::Decision)
        {
            setPopup(Popup::None);
            panel.selectedShip_ = 0;
            panel.route_.clear();
            colonyPanel.picker_.clearSelection();
        }
        return;
    }
    SDL_FPoint p{};
    if (e.type==SDL_EVENT_MOUSE_MOTION) p={e.motion.x,e.motion.y};
    else if (e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_BUTTON_UP) p={e.button.x,e.button.y};
    else if (e.type==SDL_EVENT_MOUSE_WHEEL) p={e.wheel.mouse_x,e.wheel.mouse_y};
    else return;
    const bool onConfirmation = confirmation && confirmation->contains(p.x,p.y);
    const bool onShipType=panel.selectingShips(lobby) &&
        (panel.shipTypes_[0].contains(p.x,p.y) || panel.shipTypes_[1].contains(p.x,p.y));
    const bool onBoard = !onShipType && !onConfirmation && popup==Popup::None && matchBoard.data() && layout.onBoard(p);
    if (capturedButton && (e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_WHEEL)) return;
    const auto surface=onBoard ? Surface::Board : onConfirmation ? Surface::Anchor :
        SDL_PointInRectFloat(&p,&layout.hand) ? Surface::Hand : popup!=Popup::None ? Surface::Popup : Surface::Hud;
    if (surface!=pointerSurface)
    {
        const bool held = capturedButton!=0;
        cancelMatchInput();
        pointerSurface = surface;
        if (held && e.type!=SDL_EVENT_MOUSE_MOTION) return;
    }
    if (e.type==SDL_EVENT_MOUSE_BUTTON_DOWN) capturedButton=e.button.button;
    if (e.type==SDL_EVENT_MOUSE_BUTTON_UP)
    {
        if (e.button.button!=capturedButton) return;
        capturedButton=0;
    }
    if (onConfirmation)
    {
        if (confirmation->handleEvent(e)) confirmSelection();
        return;
    }
    if (!onBoard)
    {
        if ((popup == Popup::None && e.type!=SDL_EVENT_MOUSE_WHEEL) || (popup == Popup::Trade && surface==Surface::Hand) || popup == Popup::History)
        {
            const auto card = hud.handleEvent(e,layout,observer);
            if (card && lobby.turn() && popup!=Popup::History && (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT))
            {
                panel.selectResource(lobby,*card,e.button.button == SDL_BUTTON_RIGHT);
                if (panel.drafting()) { popup = Popup::Trade; cancelMatchInput(); syncControls(); }
                return;
            }
        }
        if (popup != Popup::None)
        {
            if (popup!=Popup::Decision && closeButton.handleEvent(e)) { setPopup(Popup::None); return; }
            if (popup==Popup::Menu)
            {
                if (quitButton.handleEvent(e)) running=false;
                if (leaveButton.handleEvent(e)) lobby.leave();
            }
            else if (popup!=Popup::History)
            {
                const auto local = layout.toPanel(e);
                if (lobby.turn()) panel.handleEvent(local,lobby);
                else colonyPanel.handleEvent(local,lobby);
                if (e.type==SDL_EVENT_MOUSE_BUTTON_UP) syncControls();
                if (popup==Popup::Build && panel.view_!=TurnPanel::View::Build) { popup=Popup::None; cancelMatchInput(); }
            }
            return;
        }
        // A second click may arrive before the next update or draw.
        const auto open = [&](Popup next) { setPopup(next); syncControls(); };
        if (menuButton.handleEvent(e)) { open(Popup::Menu); return; }
        if (!matchBoard.data()) return;
        if (fitButton.handleEvent(e)) { boardRenderer.fit(matchBoard.data()->topology,layout.board); return; }
        if (!lobby.turn())
        {
            if (colonyPanel.colonyShipButton_.handleEvent(e)) colonyPanel.shipType_=ShipType::Colony;
            if (colonyPanel.tradeShipButton_.handleEvent(e)) colonyPanel.shipType_=ShipType::Trade;
            colonyPanel.update(lobby);
            return;
        }
        if (historyButton.handleEvent(e)) { open(Popup::History); return; }
        if (panel.cardsButton_.handleEvent(e)) { open(Popup::Cards); return; }
        if (panel.reportButton_.handleEvent(e)) { open(Popup::Report); return; }
        if (offerButton.handleEvent(e)) { open(Popup::Trade); return; }
        if (buildButton.handleEvent(e)) { open(Popup::Build); return; }
        if (panel.selectingShips(lobby))
            for (int i=0;i<2;++i)
                if (panel.shipTypes_[i].handleEvent(e)) { panel.shipType_=static_cast<ShipType>(i); panel.update(lobby); return; }
        if (panel.stop_.handleEvent(e) && panel.context(lobby).movement)
        {
            TurnRequest request{TurnAction::StopShip}; request.foundingShip = panel.selectedShip_;
            panel.submit(request,lobby); return;
        }
        if (panel.action_.handleEvent(e) && panel.enabled_)
        {
            const auto& t=*lobby.turn();
            lobby.requestTurnAction(t.phase()==TurnPhase::TradeAndBuild ? TurnAction::FinishTradeAndBuild : TurnAction::FinishFlight);
            cancelMatchInput();
            panel.update(lobby);
        }
        return;
    }
    planetPointer = BoardPoint{p.x,p.y};
    const auto& topology = matchBoard.data()->topology;
    if (turnPanel.selectingShips(lobby) || turnPanel.selectingSpaceports(lobby) || turnPanel.selectingFlight(lobby))
        turnPanel.handleBoardEvent(e,lobby,topology,boardRenderer,layout.board);
    else colonyPanel.handleBoardEvent(e,topology,boardRenderer,layout.board);
    boardRenderer.handleEvent(e,layout.board);
    if (e.type==SDL_EVENT_MOUSE_BUTTON_UP && e.button.button==SDL_BUTTON_LEFT)
    {
        if (lobby.turn()) turnPanel.update(lobby);
        else colonyPanel.update(lobby);
        syncConfirmation();
    }
}

void Game::handleEvents()
{
    SDL_Event event;

    while (SDL_PollEvent(&event))
    {
        if (event.type == SDL_EVENT_QUIT)
        {
            running = false;
        }

        if (event.type==SDL_EVENT_WINDOW_RESIZED || event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
            layoutMatch();
        // Keep hit testing aligned with rendering on high-DPI displays.
        if (!SDL_ConvertEventToRenderCoordinates(renderer, &event)) continue;
        if (results && event.type == SDL_EVENT_MOUSE_MOTION) planetPointer = BoardPoint{event.motion.x, event.motion.y};
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) planetPointer.reset();
        const auto state = lobby.state();
        const bool canEditSettings = state == LanLobby::State::Hosting && !lobby.matchStarted();
        settingsButton.setVisible(canEditSettings);
        startButton.setVisible(lobby.canStart());
        if (!canEditSettings) settingsPanel.close();
        if (settingsPanel.isOpen())
        {
            settingsPanel.setSettings(lobby.settings());
            if (settingsPanel.handleEvent(event)) lobby.setSettings(settingsPanel.settings());
            // Includes the event which closes the modal; never dispatch it below.
            continue;
        }
        if (canEditSettings && settingsButton.handleEvent(event))
        {
            identityPanel.cancelInteraction(window);
            boardSelectionPanel.cancelInteraction();
            SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
            startButton.handleEvent(lost); leaveButton.handleEvent(lost); quitButton.handleEvent(lost);
            settingsPanel.setSettings(lobby.settings());
            settingsPanel.open();
            continue;
        }
        if (lobby.matchStarted() && !results)
        {
            // Victory or startup can commit before this event queue drains.
            if (gameRules && !(lobby.turn() && lobby.turn()->winner(*lobby.colonyDraft())))
                handleMatchEvent(event);
            continue;
        }
        if (quitButton.handleEvent(event))
        {
            running = false;
        }
        if (results)
        {
            results->handleEvent(event);
            if (results->viewingBoard() && matchBoard.data())
            {
                boardRenderer.handleEvent(event, GameOverPanel::viewport);
                if (fitButton.handleEvent(event)) boardRenderer.fit(matchBoard.data()->topology, GameOverPanel::viewport);
            }
            if (leaveButton.handleEvent(event)) lobby.leave();
            continue;
        }
        if (gameRules) continue; // Leaving, before the next update.
        boardSelectionPanel.handleEvent(event, lobby);
        if (!lobby.matchStarted())
        {
            if (identityPanel.handleEvent(event, window))
                lobby.setIdentity(identityPanel.name(), identityPanel.color());
        }
        else identityPanel.cancelInteraction(window);
        if (state == LanLobby::State::Idle || state == LanLobby::State::Error)
        {
            if (autoButton.handleEvent(event)) lobby.begin();
        }
        else
        {
            // Feed disabled/hidden buttons too, so a press cannot survive a state change.
            const bool startClicked = startButton.handleEvent(event);
            if (startClicked && lobby.canStart()) lobby.startMatch();
            if (leaveButton.handleEvent(event)) lobby.leave();
        }
    }
}

void Game::update(float deltaTime)
{
    lobby.update(deltaTime);
    boardSelectionPanel.update(lobby);
    if (lobby.matchStarted() && (!gameRules || initializedMatchId != lobby.matchId()))
    {
        initializedMatchId = lobby.matchId();
        results.reset();
        planetPointer.reset();
        colonyPanel.reset();
        turnPanel.reset();
        planetSeconds = 0;
        observer.reset(); hud = {}; popup=Popup::None; inputRevision=0;
        // The same validated host snapshot initializes the host and every client.
        gameRules.emplace(lobby.settings());
        if (lobby.selectedBoard() && matchBoard.load(*lobby.selectedBoard()))
            boardRenderer.fit(matchBoard.data()->topology,layout.board);
        cancelMatchInput();
    }
    else if (!lobby.matchStarted() && gameRules)
    {
        initializedMatchId = 0;
        results.reset();
        planetPointer.reset();
        gameRules.reset();
        matchBoard.reset();
        boardRenderer.reset();
        colonyPanel.reset();
        turnPanel.reset();
        planetSeconds = 0;
        observer.reset(); hud = {}; popup=Popup::None; inputRevision=0;
        fitButton.setBounds({80, 430, 400, 56});
    }

    if (lobby.state() == LanLobby::State::Hosting && !lobby.matchStarted())
    {
        settingsPanel.setSettings(lobby.settings());
        settingsPanel.setPreview(lobby.selectedBoard() ? std::optional{lobby.startingPlacementPlan()} : std::nullopt);
    }
    else
    {
        settingsPanel.close();
        SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        settingsButton.handleEvent(lost);
    }
    if (lobby.matchStarted()) identityPanel.cancelInteraction(window);
    if (!results && lobby.turn() && lobby.turn()->winner(*lobby.colonyDraft()))
    {
        turnPanel.reset();
        colonyPanel.reset();
        planetPointer.reset();
        results.emplace(lobby);
        if (matchBoard.data()) boardRenderer.fit(matchBoard.data()->topology, GameOverPanel::viewport);
    }
    if (!results)
    {
        colonyPanel.update(lobby);
        turnPanel.update(lobby);
    }
    if (lobby.matchStarted() && lobby.colonyDraft())
    {
        if (!results) planetSeconds = BoardPresentation::advance(planetSeconds,deltaTime);
        observer.observe(lobby.matchId(), lobby.localPlayerId(), *lobby.colonyDraft(), lobby.turn() ? &*lobby.turn() : nullptr, lobby.matchSetup() ? &*lobby.matchSetup() : nullptr);
        hud.update(deltaTime,lobby,observer);
    }
    layoutMatch();
    if (matchCanvas) syncControls();
    startButton.setVisible(lobby.canStart());
    settingsButton.setVisible(lobby.state() == LanLobby::State::Hosting && !lobby.matchStarted());
    if (results)
    {
        fitButton.setBounds({32,636,176,50});
        leaveButton.setBounds({520,636,240,50});
        quitButton.setBounds({810,636,240,50});
    }
    else if (!gameRules)
    {
        fitButton.setBounds({80,430,400,56}); leaveButton.setBounds({80,510,400,64}); quitButton.setBounds({80,590,400,64});
    }
}

void Game::render()
{
    layoutMatch();
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    SDL_RenderClear(renderer);
    if (lobby.matchStarted() && gameRules)
    {
        renderMatch();
        SDL_RenderPresent(renderer);
        return;
    }
    SDL_SetRenderScale(renderer, 2.0f, 2.0f);
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    SDL_RenderDebugText(renderer, 220, 28, "CATAN STARFARERS 2D");
    SDL_RenderDebugText(renderer, 220, 50, "LAN LOBBY  |  2-6 PLAYERS");
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    wrappedText(renderer, lobby.setupError().empty() ? lobby.status() : "Setup failed. See details below and console.", 80, 130, 64, 2);
    if (!lobby.matchStarted()) identityPanel.render(renderer);
    const auto players = lobby.roster();
    if (!players.empty())
    {
        const std::string count = "Players: " + std::to_string(players.size()) + " / 6";
        SDL_RenderDebugText(renderer, 285, 240, count.c_str());
        for (std::size_t i = 0; i < players.size(); ++i)
        {
            const auto& player = players[i];
            const int id = player.id;
            const std::string label = player.name
                + (id == 1 ? "  (Host)" : "") + (id == lobby.localPlayerId() ? "  (You)" : "");
            const float y = 260 + static_cast<float>(i) * 25;
            const auto color = player.color;
            const SDL_FRect row{281, y - 4, 330, 21};
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderFillRect(renderer, &row);
            SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255);
            SDL_RenderDebugText(renderer, 285, y, label.c_str());
        }
    }
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    const auto state = lobby.state();
    boardSelectionPanel.render(renderer, lobby);
    if (state == LanLobby::State::Idle || state == LanLobby::State::Error)
        autoButton.render(renderer);
    else
    {
        if (state == LanLobby::State::Hosting && !lobby.matchStarted())
        {
            settingsButton.render(renderer);
            const bool ready = lobby.canStart();
            startButton.setText("Start Match");
            startButton.render(renderer);
            if (!ready) SDL_RenderDebugText(renderer, 80, 450, "Complete setup and connect at least two players.");
        }
        leaveButton.render(renderer);
    }
    quitButton.render(renderer);
    if (state == LanLobby::State::Hosting || state == LanLobby::State::Joined)
    {
        const auto plan = lobby.startingPlacementPlan();
        SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
        const auto summary = std::string("Starting setup: ") + startingPlacementModeName(plan.mode)
            + (plan.valid ? " | " + std::to_string(plan.roundsPerPlayer) + " rounds/player" : " | Invalid");
        wrappedText(renderer, summary, 640, 330, 70, 2);
        if (!plan.valid)
        {
            SDL_SetRenderDrawColor(renderer, 255, 170, 155, 255);
            wrappedText(renderer, plan.error, 640, 430, 70, 5);
        }
    }
    if (!lobby.setupError().empty())
    {
        SDL_SetRenderDrawColor(renderer, 255, 170, 155, 255);
        wrappedText(renderer, lobby.setupError(), 80, 665, 140, 3);
    }
    settingsPanel.render(renderer);
    SDL_RenderPresent(renderer);
}

void Game::renderMatch()
{
    if (results)
    {
        results->render(renderer);
        const auto& data = matchBoard.data();
        if (results->viewingBoard() && data)
        {
            boardRenderer.render(renderer, data->definition, data->topology, GameOverPanel::viewport,
                &*lobby.matchSetup(), {0, &lobby.colonyDraft()->boardState()});
            colonyPanel.render(renderer, lobby, boardRenderer, GameOverPanel::viewport, false);
            renderPlanetInfo();
            fitButton.render(renderer);
        }
        leaveButton.render(renderer);
        quitButton.render(renderer);
        return;
    }
    syncControls();
    SDL_BlendMode previous{};
    SDL_GetRenderDrawBlendMode(renderer,&previous);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    if (const auto& data = matchBoard.data(); data && lobby.colonyDraft())
    {
        const auto board = layout.board;
        boardRenderer.render(renderer,data->definition,data->topology,board,
            lobby.matchSetup() ? &*lobby.matchSetup() : nullptr,
            {hud.highlightRevision(), &lobby.colonyDraft()->boardState(), planetSeconds});
        colonyPanel.render(renderer,lobby,boardRenderer,board,!turnPanel.selectingShips(lobby)
            && !turnPanel.selectingSpaceports(lobby) && !turnPanel.selectingFlight(lobby));
        turnPanel.renderConstructionSites(renderer,lobby,boardRenderer,board);
        hud.render(renderer,layout,lobby,observer,turnPanel.context(lobby),turnPanel.emphasizedResources(lobby),
            turnPanel.drafting());
        if (popup==Popup::None) renderPlanetInfo();
    }
    else
    {
        ui::text(renderer,{24,38,layout.board.w-48,42},"Board unavailable",28,ui::gold);
        ui::wrap(renderer,{24,100,layout.board.w-48,320},matchBoard.error(),18);
        ui::text(renderer,{24,430,layout.board.w-48,26},"Fix the map, leave and start a new match to retry.",18);
    }
    renderControls();
    SDL_SetRenderDrawBlendMode(renderer,previous);
}

void Game::renderControls()
{
    auto& panel = turnPanel;
    const auto a = panel.context(lobby);
    fitButton.render(renderer);
    menuButton.render(renderer);
    if (lobby.turn())
    {
        historyButton.render(renderer);
        panel.cardsButton_.render(renderer);
        panel.reportButton_.render(renderer);
        offerButton.render(renderer);
        buildButton.render(renderer);
        if (!a.discard) panel.action_.render(renderer);
        panel.stop_.render(renderer);
        if (panel.selectingShips(lobby))
            for (const auto& button : panel.shipTypes_) button.render(renderer);
    }
    else
    {
        colonyPanel.colonyShipButton_.render(renderer);
        colonyPanel.tradeShipButton_.render(renderer);
    }
    if (hud.presenting()) { hud.renderPresentation(renderer,layout,lobby); return; }
    if (popup==Popup::None)
    {
        std::string hint;
        if (a.setupPlacement && !confirmation) hint = a.setupShips ? "Select a launch site" :
            lobby.colonyDraft()->phase()==MatchSetupPhase::StartingSpaceports ? "Choose a colony to upgrade" : "Choose a highlighted colony site";
        if (panel.selectingShips(lobby))
            hint = shipCostText(panel.shipType_) + (confirmation ? "" : "   /   "+panel.buildRejection(lobby));
        if (panel.selectingSpaceports(lobby)) hint = std::string("Spaceport   /   3 Carbon + 2 Food") + (confirmation ? "" : "   /   "+panel.portRejection(lobby));
        if (a.movement)
        {
            const auto& t=*lobby.turn();
            hint = "Flight   /   " + std::to_string(t.remainingSpeed(panel.selectedShip_,lobby.localPlayerId())) + " moves";
            if (!panel.route_.empty()) hint += "     Cost  " + std::to_string(panel.route_.size());
            else if (panel.selectedShip_ && t.flight().moved(panel.selectedShip_))
                hint = t.pendingFounding().contains(panel.selectedShip_) ? "Colony site   /   "+panel.foundingRejection(lobby) : "Ship already moved";
            else if (t.flight().interrupted(panel.selectedShip_)) hint += "     Sector discovered. Choose again.";
            else hint += "     " + t.finishFlightRejection(*lobby.colonyDraft(),panel.topology(lobby),*lobby.matchSetup());
        }
        if (!lobby.placementError().empty()) hint=lobby.placementError();
        if (!hint.empty())
        {
            SDL_FRect stamp{(layout.board.w-464)/2,layout.hand.y-34,464,28};
            ui::box(renderer,stamp,{10,24,42,228});
            ui::text(renderer,stamp,hint,16,ui::cyan,ui::Align::Center);
        }
        if (confirmation)
        {
            const auto center = confirmation->center();
            SDL_SetRenderDrawColor(renderer,97,230,222,180);
            SDL_RenderLine(renderer,center.x,center.y,target.x,target.y+(target.y>center.y ? -11 : 11));
            confirmation->render(renderer);
        }
        return;
    }
    ui::fill(renderer,{0,0,float(layout.width),layout.hand.y},{3,9,22,145});
    const auto b=layout.popup;
    ui::fill(renderer,{b.x+4,b.y+6,b.w,b.h},{2,8,18,125});
    ui::box(renderer,b,{10,21,38,255},{57,87,113,255});
    const char* title = popup==Popup::Menu ? "Game menu" : popup==Popup::History ? "History" :
        popup==Popup::Report ? "Production report" : popup==Popup::Cards ? "Friendship" :
        popup==Popup::Trade ? "Trade" : popup==Popup::Build ? "Build / Upgrade" :
        a.steal ? "Choose a player to steal from" : a.encounter ? "Encounter" :
        a.setupBonus ? "Choose starting equipment" : a.discard ? "Discard resources" :
        a.relief ? "Galactic Relief" : "Choose a Friendship Card";
    ui::text(renderer,{b.x+22,b.y+9,b.w-142,40},title,ui::titleSize);
    if (popup!=Popup::Decision) closeButton.render(renderer);
    if (popup==Popup::Menu) { leaveButton.render(renderer); quitButton.render(renderer); return; }
    if (popup==Popup::History) { hud.history(renderer,layout,lobby,observer); return; }
    SDL_SetRenderViewport(renderer,&layout.content);
    if (lobby.turn()) panel.render(renderer,lobby);
    else colonyPanel.renderControls(renderer,lobby);
    SDL_SetRenderViewport(renderer,nullptr);
}

void Game::renderPlanetInfo()
{
    if (!planetPointer || !lobby.matchSetup() || !lobby.colonyDraft()) return;
    const SDL_FPoint pointer{static_cast<float>(planetPointer->x), static_cast<float>(planetPointer->y)};
    const auto viewport = results ? GameOverPanel::viewport : layout.board;
    if (!SDL_PointInRectFloat(&pointer, &viewport)) return;
    const auto world = boardRenderer.toWorld(*planetPointer, viewport);
    const auto& state = *lobby.colonyDraft();
    for (const auto& sector : lobby.matchSetup()->sectors) for (const auto& planet : sector.planets)
    {
        const auto center = BoardRenderer::world({2 * planet.hex.q + planet.hex.r, 3 * planet.hex.r});
        const auto dx = world.x - center.x, dy = world.y - center.y;
        if (dx * dx + dy * dy > 0.55 * 0.55) continue;
        const auto* ice = std::get_if<IcePlanetDisc>(&planet.disc.content);
        const auto* pirate = std::get_if<PirateBaseDisc>(&planet.disc.content);
        if (!ice && !pirate)
        {
            const float x = viewport.x+10;
            const float y = pointer.y < viewport.y+viewport.h/2 ? viewport.y+viewport.h-53 : viewport.y+10;
            ui::box(renderer,{x,y,260,43},ui::navy,ui::line);
            ui::text(renderer,{x+12,y,236,43},std::string(resourceName(static_cast<ResourceCard>(planet.resource)))
                +"    /    Production   "+discLabel(planet.disc),18);
            return;
        }
        const auto* record = state.boardState().liberation(planet.hex);
        const auto& player = state.players().at(lobby.localPlayerId());
        const int physical = player.equipment[static_cast<int>(ice ? ShipUpgrade::Freightpod : ShipUpgrade::Cannon)];
        const int bonus = ice ? 0 : FriendshipCardRules::cannonBonus(state.boardState(), player.playerId);
        const int required = ice ? ice->requirement : pirate->cannonStrength;
        std::vector<std::string> lines;
        lines.push_back(std::string(ice ? "ICE PLANET" : "PIRATE BASE") + " | "
            + resourceName(static_cast<ResourceCard>(planet.resource)) + " (" + std::to_string(planet.hex.q) + "," + std::to_string(planet.hex.r) + ")");
        if (record)
        {
            lines.push_back("Liberated | Production: " + discLabel(record->production));
            lines.push_back("Permanent medal: Player " + std::to_string(record->player) + " (+1 VP)");
            if (!results) lines.push_back("Any eligible player may colonize.");
        }
        else
        {
            lines.push_back(std::string(ice ? "Freight pods" : "Cannons") + " required: " + std::to_string(required)
                + " | Yours: " + std::to_string(physical) + (bonus ? " + " + std::to_string(bonus) + " card" : ""));
            lines.push_back(physical + bonus >= required ? "Requirements met | Reward: 1 permanent VP" : "Insufficient upgrades | Reward: 1 permanent VP");
            if (!results) lines.push_back("Move a ship to an adjacent node to liberate.");
            lines.push_back("No production or adjacent colonies until freed.");
        }
        const float x = viewport.x + 10;
        const float y = pointer.y < viewport.y + viewport.h/2 ? viewport.y + viewport.h - 119 : viewport.y+10;
        ui::box(renderer,{x,y,420,109},ui::navy,ice ? ui::cyan : ui::gold);
        for (std::size_t i=0;i<lines.size();++i)
            ui::text(renderer,{x+12,y+6+static_cast<float>(i)*19,396,19},lines[i],16,i ? ui::ink : ui::cyan);
        return;
    }
}

void Game::shutdown()
{
    running = false;
    lobby.leave();
    results.reset();
    observer.reset();
    initializedMatchId = 0;
    hud = {};
    matchBoard.reset();
    boardRenderer.reset();
    colonyPanel.reset();
    turnPanel.reset();
    gameRules.reset();
    identityPanel.cancelInteraction(window);

    SDL_DestroyRenderer(renderer);
    renderer = nullptr;

    SDL_DestroyWindow(window);
    window = nullptr;

    SDL_Quit();
}
