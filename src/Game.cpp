#include "Game.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"

#include <exception>
#include <algorithm>
#ifdef SDL_PLATFORM_IOS
#include <CoreFoundation/CoreFoundation.h>
#endif

bool Game::init(bool preview)
{
    mobile=preview;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    mobile=true;
#endif
    lobby.setMobileDevice(mobile);
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"0");
#if defined(SDL_PLATFORM_IOS)
    SDL_SetHint(SDL_HINT_ORIENTATIONS,"LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER,"1");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_Log("SDL_Init failed: %s",SDL_GetError());
        return false;
    }

#if defined(SDL_PLATFORM_IOS)
    // Check the installed bundle, including any Xcode plist processing.
    const auto description=CFBundleGetValueForInfoDictionaryKey(
        CFBundleGetMainBundle(),CFSTR("NSLocalNetworkUsageDescription"));
    if (description && CFGetTypeID(description)==CFStringGetTypeID()
        && CFStringGetLength(static_cast<CFStringRef>(description))>0)
        SDL_Log("[LAN] Installed Info.plist: NSLocalNetworkUsageDescription present");
    else
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "[LAN] Installed Info.plist: NSLocalNetworkUsageDescription missing or empty");
    const auto services=CFBundleGetValueForInfoDictionaryKey(CFBundleGetMainBundle(),CFSTR("NSBonjourServices"));
    if (services && CFGetTypeID(services)==CFArrayGetTypeID() &&
        CFArrayContainsValue(static_cast<CFArrayRef>(services),
            CFRangeMake(0,CFArrayGetCount(static_cast<CFArrayRef>(services))),CFSTR("_starfarers._tcp")))
        SDL_Log("[LAN] Installed Info.plist: Bonjour _starfarers._tcp present");
    else
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"[LAN] Missing _starfarers._tcp in NSBonjourServices");
    try
    {
        assets::verifyBundle();
        SDL_Log("Board manifest and sector catalog loaded from %s",SDL_GetBasePath());
    }
    catch (const std::exception& error)
    {
        SDL_Log("Cannot load bundled game assets: %s",error.what());
        return false;
    }
#endif
    SDL_WindowFlags flags=SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef SDL_PLATFORM_IOS
    flags|=SDL_WINDOW_BORDERLESS;
#endif
    window = SDL_CreateWindow(
        "Catan Starfarers 2D",
        preview?900:1280,
        preview?480:720,
        flags
    );

    if (!window)
    {
        SDL_Log("SDL_CreateWindow failed: %s",SDL_GetError());
        return false;
    }

    renderer = SDL_CreateRenderer(window, nullptr);

    if (!renderer)
    {
        SDL_Log("SDL_CreateRenderer failed: %s",SDL_GetError());
        return false;
    }

    SDL_SetRenderLogicalPresentation(renderer, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    if (!ui::initialize(renderer))
    {
        SDL_Log("Cannot initialize embedded HUD font: %s",SDL_GetError());
        return false;
    }
    if (!art::initialize(renderer)) SDL_Log("Starfield fallback: %s",SDL_GetError());
    SDL_SetBooleanProperty(SDL_GetRendererProperties(renderer),ui::matchButtons,true);
    autoButton.setPrimary(true);
    startButton.setPrimary(true);
    doneButton.setPrimary(true);
    if (mobile)
    {
        rejoinButton.setBounds({514,278,368,68});
        autoButton.setText("Play LAN Multiplayer");
        autoButton.setBounds({60,278,420,68});
        hostButton.setBounds({60,358,204,60});
        partyButton.setBounds({514,358,368,60});
        joinButton.setBounds({276,358,204,60});
        controlsButton.setBounds({60,430,420,58});
        profileButton.setBounds({60,202,420,60});
        editLobbyProfile.setBounds({524,316,376,66});
        identityPanel.useCompactLayout();
    }
    if (!SDL_AddEventWatch(lifecycle,this))
    {
        SDL_Log("Cannot watch lifecycle events: %s",SDL_GetError());
        return false;
    }
    layoutMatch();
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

        if (background.load() || interrupted.load()) { SDL_Delay(30); continue; }
        update(resetClock?0.f:std::clamp(deltaTime,0.f,.25f));
        resetClock=false;
        render();
    }
}

// SDL may deliver lifecycle events only to a watcher, on another thread.
// Defer SDL/UI work to the main thread, including a rapid suspend/resume pair.
bool SDLCALL Game::lifecycle(void* data,SDL_Event* event)
{
    auto& game=*static_cast<Game*>(data);
    switch (event->type)
    {
    case SDL_EVENT_TERMINATING: game.terminating=true; break;
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
    case SDL_EVENT_DID_ENTER_BACKGROUND:
        if (event->type==SDL_EVENT_DID_ENTER_BACKGROUND) game.enteredBackground=true;
        game.background=true; game.interrupted=true; break;
    case SDL_EVENT_DID_ENTER_FOREGROUND: game.interrupted=true; game.background=false; break;
    default: break;
    }
    return true;
}

void Game::cancelInput()
{
    pointerInput.cancel();
    cancelMatchInput();
    joinPanel.cancel(window);
    identityPanel.cancelInteraction(window);
    settingsPanel.cancelInteraction();
    boardSelectionPanel.cancelInteraction();
    SDL_Event lost{};
    lost.type=SDL_EVENT_WINDOW_FOCUS_LOST;
    for (auto* b:{&editLobbyProfile,&autoButton,&startButton,&settingsButton,&controlsButton,&profileButton,
                  &rejoinButton,&doneButton,&hostButton,&partyButton,&joinButton,&copyAddress,&nextAddress}) b->handleEvent(lost);
    if (results) results->handleEvent(lost);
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
    if (shipActions)
    {
        shipActions->colony.button.handleEvent(lost);
        shipActions->trade.button.handleEvent(lost);
    }
    colonyPanel.cancelPresses();
    turnPanel.cancelPresses();
    for (auto* b : {&waitButton,&skipButton,&exitPause,&viewBoard,&returnToCards,&productionButton,&closeButton,&historyButton,&menuButton,&buildButton,&offerButton}) b->handleEvent(lost);
    fitButton.handleEvent(lost);
    boardToggle.handleEvent(lost);
    leaveButton.handleEvent(lost);
    quitButton.handleEvent(lost);
}

void Game::layoutMatch()
{
    const bool playing = gameRules && !results;
    int w=0, h=0;
    if (!SDL_GetRenderOutputSize(renderer,&w,&h) || w<=0 || h<=0) return;
    SDL_Rect safe{};
    int ww=0,wh=0;
    SDL_GetWindowSize(window,&ww,&wh);
    if (ww<=0 || wh<=0) return;
    if (!SDL_GetWindowSafeArea(window,&safe) || safe.w<=0 || safe.h<=0) safe={0,0,ww,wh};
    const auto pixels=MatchLayout::safeOutput(safe,ww,wh,w,h);
    const auto next=mobile ? MatchLayout::touch(pixels.w,pixels.h,SDL_GetWindowDisplayScale(window))
                           : MatchLayout::calculate(pixels.w,pixels.h);
    const bool hostLobby=lobby.state()==LanLobby::State::Hosting && menuView==MenuView::Home;
    const bool compactMenu=mobile && !results && !playing && !hostLobby;
    const int cw=playing?next.width:compactMenu?960:1280, ch=playing?next.height:compactMenu?520:720;
    if (playing==matchCanvas && canvas.w==cw && canvas.h==ch && layout.mobile==mobile && SDL_RectsEqual(&pixels,&safePixels)
        && layout.width==next.width && layout.height==next.height) return;
    safePixels=pixels;
    quitButton.setVisible(!mobile);
    matchCanvas=playing;
    pointerInput.cancel();
    cancelMatchInput();
    turnPanel.stackedShips_.clear();
    layout=next;
    const float scale=std::min(float(pixels.w)/cw,float(pixels.h)/ch);
    canvas={0,0,float(cw),float(ch)};
    fullScreen={0,0,w/scale,h/scale};
    if (!mobile && pixels.w==w && pixels.h==h)
    {
        SDL_SetRenderScale(renderer,1,1);
        SDL_SetRenderLogicalPresentation(renderer,cw,ch,SDL_LOGICAL_PRESENTATION_LETTERBOX);
        SDL_SetRenderViewport(renderer,nullptr);
    }
    else
    {
        // SDL's event conversion includes the viewport translation and render scale.
        SDL_SetRenderLogicalPresentation(renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_SetRenderScale(renderer,scale,scale);
        canvas.x=(pixels.x+(pixels.w-cw*scale)/2)/scale;
        canvas.y=(pixels.y+(pixels.h-ch*scale)/2)/scale;
        SDL_SetRenderViewportFloat(renderer,&canvas);
    }
    identityPanel.updateKeyboard(window,renderer);
    joinPanel.updateKeyboard(window);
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
    pointerInput.cancel();
    cancelMatchInput();
    layout.scroll=0;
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
    if (!sharedDisplay()) panel.update(lobby);
}

void Game::syncControls()
{
    if (!lobby.colonyDraft()) return;
    if (sharedDisplay())
    {
        menuButton.setBounds(layout.menu);
        layout.activity=layout.hand;
        layout.activityRows=3;
        if (popup==Popup::Menu)
        {
            layout.centerPanel(412,48);
            if (mobile) layout.leave.w=412;
            leaveButton.setBounds(layout.leave);
            quitButton.setBounds(layout.quit);
            closeButton.setBounds(layout.close);
        }
        return;
    }
    auto& panel = turnPanel;
    const auto a = panel.context(lobby);
    const auto& t = lobby.turn();
    if (inputRevision != lobby.colonyDraft()->revision())
    {
        pointerInput.cancel();
        cancelMatchInput();
        layout.scroll=0;
        inputRevision = lobby.colonyDraft()->revision();
    }
    if (a.friendshipChoice && panel.compactCards_!=mobile)
    {
        panel.compactCards_=mobile;
        panel.updateFriendship(lobby);
    }
    const bool inspecting = panel.inspectingBoard_ && a.friendshipChoice;
    if (!controller() && !inspecting && popup==Popup::Production) setPopup(Popup::None);
    if (controller()) syncController(a);
    const bool required = a.setupBonus || a.discard || (a.steal && !panel.targets_.empty()) || (a.encounter && !panel.choosingShip(lobby)) || (a.friendshipChoice && !inspecting) || a.relief;
    if (required && popup != Popup::Decision) setPopup(Popup::Decision);
    if (!required && (popup == Popup::Decision ||
        (popup == Popup::Build && !a.tradeAndBuild && !a.pending) ||
        (popup == Popup::Trade && (!t || t->phase()!=TurnPhase::TradeAndBuild ||
            (!a.pending && !a.tradeAndBuild && !t->pendingTrade()))))) setPopup(Popup::None);

    if (popup == Popup::Menu)
    {
        layout.centerPanel(412,mobile && t?112:48);
        if (mobile) layout.leave.w=412;
        if (mobile && t)
        {
            const float x=float(layout.content.x), y=layout.content.y+64.f;
            layout.history={x,y,128,46};
            layout.friends={x+140,y,132,46};
            layout.report={x+284,y,128,46};
        }
    }
    else if (popup == Popup::History) layout.historyPanel();
    else if (a.setupBonus) layout.centerPanel(520,
        colonyPanel.skipButton_.isVisible() || !lobby.placementError().empty() ? 320 : 244);
    else if (a.discard) layout.centerPanel(512,390);
    else if (a.steal) layout.centerPanel(540,37+74*int(panel.targets_.size()));
    else if (a.relief) layout.centerPanel(600,206);
    else if (a.encounter && !panel.choosingShip(lobby)) layout.centerPanel(600,int(panel.confirmEncounter_.rect().y)+44);
    else if (popup == Popup::Production) layout.centerPanel(680,284);
    else if ((a.friendshipChoice && !inspecting) || popup == Popup::Cards) layout.centerPanel(680,panel.friendshipHeight_);
    else if (popup == Popup::Report) layout.centerPanel(600,76+36*std::min(10,int(panel.reportLines(lobby).size())));
    else if (popup == Popup::Build) layout.centerPanel(600,408);
    else if (popup == Popup::Trade)
        layout.centerPanel(680,284+(panel.showingResponses(lobby) && !panel.drafting()
            ? 14+42*int(t->pendingTrade()->responses.size()) : 0));

    viewBoard.setVisible(a.friendshipChoice && popup==Popup::Decision);
    viewBoard.setBounds({layout.close.x-54,layout.close.y,142,layout.close.h});
    viewBoard.setPrimary();
    returnToCards.setVisible(inspecting && popup==Popup::None);
    returnToCards.setBounds({layout.finish.x,layout.finish.y,250,layout.finish.h});
    returnToCards.setPrimary();
    if (!controller())
    {
        productionButton.setVisible(returnToCards.isVisible());
        productionButton.setBounds({layout.finish.x+258,layout.finish.y,144,layout.finish.h});
    }
    closeButton.setBounds(layout.close);
    leaveButton.setBounds(layout.leave);
    quitButton.setBounds(layout.quit);
    menuButton.setBounds(layout.menu);
    historyButton.setBounds(layout.history);
    historyButton.setVisible(!mobile || popup==Popup::Menu);
    panel.cardsButton_.setBounds(layout.friends);
    panel.cardsButton_.setText("Friendship");
    panel.reportButton_.setBounds(layout.report);
    panel.reportButton_.setText("Report");
    panel.reportButton_.setVisible(t.has_value() && (!mobile || popup==Popup::Menu));
    panel.cardsButton_.setVisible(t.has_value() && (!mobile || popup==Popup::Menu));
    auto finish=a.discard ? SDL_FRect{0,350,512,40} : layout.finish;
    auto build=layout.build;
    auto trade=layout.trade;
    if (controller())
    {
        const float right=float(layout.width);
        boardToggle.setBounds({right-146,6,138,layout.players.h-12});
        boardToggle.setText(showBoard() ? "Controller" : "View Board");
        boardToggle.setVisible(popup==Popup::None && prompt!=Prompt::Map && !inspecting);
        productionButton.setVisible(t && popup==Popup::None);
        productionButton.setBounds({right-292,6,138,layout.players.h-12});
        if (a.tradeAndBuild && !showBoard() && popup==Popup::None)
        {
            const float x=right/2, y=layout.board.y+layout.board.h/2+12;
            trade={x-305,y,180,58};
            build={x-113,y,200,58};
            finish={x+99,y,206,58};
        }
    }
    panel.action_.setBounds(finish);
    buildButton.setBounds(build);
    buildButton.setVisible(a.tradeAndBuild);
    offerButton.setBounds(trade);
    const bool offer = t && t->pendingTrade();
    offerButton.setVisible(offer || a.tradeAndBuild);
    offerButton.setPrimary(offer);
    offerButton.setText(offer ? (a.manageTrade ? "Replies" : "Trade Offer") : "Trade");
    panel.stop_.setBounds(layout.build);
    syncConfirmation();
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
    if (sharedDisplay()) { handleDisplayEvent(e); return; }
    if (hud.presenting()) { cancelMatchInput(); return; }
    auto& panel = turnPanel;
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE)
    {
        if (popup != Popup::Decision)
        {
            setPopup(Popup::None);
            panel.encounterSelection_.reset();
            panel.stackedShips_.clear();
            panel.shipPicker_.clearSelection();
            panel.portPicker_.clearSelection();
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
    const bool onStack=popup==Popup::None && panel.choosingShip(lobby) && panel.context(lobby).encounter &&
        std::any_of(panel.stackedShips_.begin(),panel.stackedShips_.end(),
            [p](const auto& entry){return entry.second.contains(p.x,p.y);});
    const bool onConfirmation = confirmation && confirmation->contains(p.x,p.y);
    const bool onShipType = shipActions && SDL_PointInRectFloat(&p,&shipActions->bounds);
    const bool onBoard = showBoard() && !onStack && !onShipType && !onConfirmation && popup==Popup::None && matchBoard.data() && layout.onBoard(p);
    if (capturedButton && e.type==SDL_EVENT_MOUSE_WHEEL) cancelMatchInput();
    if (capturedButton && e.type==SDL_EVENT_MOUSE_BUTTON_DOWN) return;
    const auto surface=onBoard ? Surface::Board : (onConfirmation || onShipType || onStack) ? Surface::Anchor :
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
    if (onStack)
    {
        for (auto& [id,button] : panel.stackedShips_)
            if (button.handleEvent(e)) panel.encounterSelection_=id;
        if (panel.encounterSelection_)
        {
            panel.stackedShips_.clear();
            panel.update(lobby);
            syncConfirmation();
        }
        return;
    }
    if (onShipType)
    {
        for (auto* action : {&shipActions->colony,&shipActions->trade})
            if (action->button.handleEvent(e))
            {
                chooseShip(action->type);
                return;
            }
        return;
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
            if (card && !panel.inspectingBoard_ && lobby.turn() && popup!=Popup::History && (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT))
            {
                panel.selectResource(lobby,*card,e.button.button == SDL_BUTTON_RIGHT);
                if (panel.drafting()) { popup = Popup::Trade; cancelMatchInput(); syncControls(); }
                return;
            }
        }
        if (popup != Popup::None)
        {
            if (viewBoard.handleEvent(e))
            {
                panel.inspectingBoard_=true;
                setPopup(Popup::None);
                syncControls();
                return;
            }
            if (popup!=Popup::Decision && closeButton.handleEvent(e)) { setPopup(Popup::None); return; }
            if (popup==Popup::Menu)
            {
                if (mobile && lobby.turn())
                {
                    if (historyButton.handleEvent(e)) { setPopup(Popup::History); return; }
                    if (panel.cardsButton_.handleEvent(e)) { setPopup(Popup::Cards); return; }
                    if (panel.reportButton_.handleEvent(e)) { setPopup(Popup::Report); return; }
                }
                if (quitButton.handleEvent(e)) running=false;
                if (leaveButton.handleEvent(e)) lobby.leave();
            }
            else if (popup!=Popup::History && popup!=Popup::Production)
            {
                if (mobile)
                {
                    const auto b=layout.content;
                    if (p.y<b.y || p.y>=b.y+b.h || p.x<b.x || p.x>=b.x+b.w)
                    { panel.cancelPresses(); colonyPanel.cancelPresses(); return; }
                    if (e.type==SDL_EVENT_MOUSE_WHEEL && layout.overflow)
                    {
                        const int next=std::clamp(layout.scroll-ui::wheelSteps(e)*42,0,layout.overflow);
                        if (next!=layout.scroll)
                        {
                            panel.cancelPresses();
                            colonyPanel.cancelPresses();
                            layout.scroll=next;
                            return;
                        }
                    }
                }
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
        if (controller() && boardToggle.handleEvent(e))
        {
            boardOpen=!showBoard();
            open(Popup::None);
            return;
        }
        if (returnToCards.handleEvent(e))
        {
            panel.inspectingBoard_=false;
            open(Popup::Decision);
            return;
        }
        if (productionButton.handleEvent(e)) { open(Popup::Production); return; }
        if (menuButton.handleEvent(e)) { open(Popup::Menu); return; }
        if (!matchBoard.data()) return;
        if (showBoard() && fitButton.handleEvent(e)) { boardRenderer.fit(matchBoard.data()->topology,layout.board); return; }
        if (!lobby.turn()) return;
        if (historyButton.handleEvent(e)) { open(Popup::History); return; }
        if (panel.cardsButton_.handleEvent(e)) { open(Popup::Cards); return; }
        if (panel.reportButton_.handleEvent(e)) { open(Popup::Report); return; }
        if (offerButton.handleEvent(e)) { open(Popup::Trade); return; }
        if (buildButton.handleEvent(e)) { open(Popup::Build); return; }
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
    if (panel.inspectingBoard_)
    {
        boardRenderer.handleEvent(e,layout.board);
        return;
    }
    if (turnPanel.choosingShip(lobby)) panel.pickEncounterShip(e,lobby,boardRenderer,layout.board);
    else if (turnPanel.selectingShips(lobby) || turnPanel.selectingSpaceports(lobby) || turnPanel.selectingFlight(lobby))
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

    if (terminating.load()) { running=false; return; }
    if (interrupted.exchange(false))
    {
        cancelInput();
        // A temporary alert only cancels input. A suspension invalidates TCP streams.
        if (enteredBackground.exchange(false) && mobile)
        {
            lobby.suspend();
            menuView=MenuView::Home;
        }
        resetClock=true;
        SDL_FlushEvents(SDL_EVENT_FINGER_FIRST,SDL_EVENT_FINGER_LAST);
        SDL_FlushEvents(SDL_EVENT_MOUSE_MOTION,SDL_EVENT_MOUSE_WHEEL);
    }
    while (SDL_PollEvent(&event))
    {
        if (event.type == SDL_EVENT_QUIT)
        {
            running = false;
        }

        if (event.type==SDL_EVENT_RENDER_DEVICE_LOST) { SDL_Log("Renderer device lost"); running=false; break; }
        if (event.type==SDL_EVENT_RENDER_DEVICE_RESET)
        {
            cancelInput();
            art::invalidate(renderer);
            ui::invalidate(renderer);
            if (!ui::initialize(renderer)) { SDL_Log("Font reset failed: %s",SDL_GetError()); running=false; break; }
            art::initialize(renderer);
            safePixels={};
            layoutMatch();
        }
        if (background.load() || interrupted.load()) continue;
        if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_FINGER_CANCELED)
        {
            cancelInput();
            if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST) resetClock=true;
        }
        if (event.type==SDL_EVENT_WINDOW_RESIZED || event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
            event.type==SDL_EVENT_WINDOW_SAFE_AREA_CHANGED || event.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED)
        {
            pointerInput.cancel();
            layoutMatch();
        }
        // Keep hit testing aligned with rendering on high-DPI displays.
        if (!SDL_ConvertEventToRenderCoordinates(renderer, &event)) continue;
        if (PointerInput::synthetic(event)) continue;
        if (event.type>=SDL_EVENT_FINGER_FIRST && event.type<=SDL_EVENT_FINGER_LAST)
            handleFinger(event.tfinger);
        else dispatch(event);
    }
}

void Game::handleFinger(const SDL_TouchFingerEvent& finger)
{
    using Hit=PointerInput::Surface;
    using Kind=PointerInput::Kind;
    const SDL_FPoint p{finger.x,finger.y};
    Hit surface=Hit::Control;
    if (lobby.migrating()) return;
    if (lobby.pausedFor()) surface=Hit::Control;
    else if (settingsPanel.isOpen()) surface=settingsPanel.sliderAt(p) ? Hit::Slider : Hit::List;
    else if (menuView==MenuView::Profile && std::hypot(p.x-170,p.y-318)<=65) surface=Hit::Color;
    else if (matchCanvas && popup!=Popup::None) surface=Hit::List;
    else if (matchCanvas && sharedDisplay() && SDL_PointInRectFloat(&p,&layout.activity)) surface=Hit::List;
    else if (matchCanvas && showBoard() && !hud.presenting() && layout.onBoard(p)) surface=Hit::Board;
    else if (results && results->viewingBoard() && SDL_PointInRectFloat(&p,&GameOverPanel::viewport)) surface=Hit::Board;
    if (!lobby.pausedFor() && finger.type==SDL_EVENT_FINGER_DOWN && hud.presenting() && matchCanvas) { pointerInput.cancel(); return; }
    const auto gesture=pointerInput.finger(finger,surface,9.f);
    if (gesture.kind==Kind::Camera)
    {
        cancelMatchInput();
        boardRenderer.transform(gesture.from,gesture.to,gesture.scale,results?GameOverPanel::viewport:layout.board);
        planetPointer.reset();
        if (matchCanvas && !sharedDisplay()) syncConfirmation();
        return;
    }
    SDL_Event e{};
    if (gesture.kind==Kind::Scroll)
    {
        e.type=SDL_EVENT_MOUSE_WHEEL;
        e.wheel.mouse_x=gesture.from.x; e.wheel.mouse_y=gesture.from.y;
        e.wheel.y=gesture.scale;
        dispatch(e);
        return;
    }
    if (gesture.kind!=Kind::Tap && gesture.kind!=Kind::Adjust) return;
    e.type=SDL_EVENT_MOUSE_MOTION;
    e.motion.x=gesture.from.x; e.motion.y=gesture.from.y;
    dispatch(e);
    e={};
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button=SDL_BUTTON_LEFT;
    e.button.x=gesture.from.x; e.button.y=gesture.from.y;
    dispatch(e);
    e.type=SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.x=gesture.to.x; e.button.y=gesture.to.y;
    dispatch(e);
}

void Game::dispatch(SDL_Event event)
{
    if (lobby.migrating()) return;
    if (results && event.type == SDL_EVENT_MOUSE_MOTION) planetPointer = BoardPoint{event.motion.x, event.motion.y};
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) planetPointer.reset();
    const auto state = lobby.state();
    if (lobby.pausedFor())
    {
        if (pauseSeat != lobby.pausedFor()) return;
        if (state == LanLobby::State::Hosting)
        {
            if (waitButton.handleEvent(event)) { confirmEnd = false; lobby.waitForPlayer(); }
            if (lobby.canSkipPlayer() && skipButton.handleEvent(event)) { confirmEnd = false; lobby.skipPlayerTurn(); }
            if (exitPause.handleEvent(event))
            {
                if (confirmEnd) lobby.returnToLobby();
                else confirmEnd = true;
            }
        }
        else if (exitPause.handleEvent(event)) lobby.leave();
        return;
    }
    if (lobby.rejoining())
    {
        if (rejoinButton.handleEvent(event)) lobby.rejoinLastLobby();
        if (leaveButton.handleEvent(event)) lobby.leave();
        return;
    }
    const bool canEditSettings = state == LanLobby::State::Hosting && !lobby.matchStarted();
    settingsButton.setVisible(canEditSettings);
    startButton.setVisible(lobby.canStart());
    if (!canEditSettings) settingsPanel.close();
    if (settingsPanel.isOpen())
    {
        settingsPanel.setSettings(lobby.settings());
        if (settingsPanel.handleEvent(event)) lobby.setSettings(settingsPanel.settings());
        // Includes the event which closes the modal; never dispatch it below.
        return;
    }
    if (canEditSettings && menuView==MenuView::Home && settingsButton.handleEvent(event))
    {
        identityPanel.cancelInteraction(window);
        boardSelectionPanel.cancelInteraction();
        SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        startButton.handleEvent(lost); leaveButton.handleEvent(lost); quitButton.handleEvent(lost);
        settingsPanel.setSettings(lobby.settings());
        settingsPanel.open();
        return;
    }
    if (lobby.matchStarted() && !results)
    {
        // Victory or startup can commit before this event queue drains.
        if (gameRules && !(lobby.turn() && lobby.turn()->winner(*lobby.colonyDraft())))
            handleMatchEvent(event);
        return;
    }
    if (results && quitButton.handleEvent(event))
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
        return;
    }
    if (gameRules) return; // Leaving, before the next update.
    const bool home=state==LanLobby::State::Idle || state==LanLobby::State::Error;
    if (menuView==MenuView::Join)
    {
        if (joinPanel.handleEvent(event,window,lobby)) menuView=MenuView::Home;
        return;
    }
    if (menuView!=MenuView::Home)
    {
        if (menuView==MenuView::Profile)
        {
            if (identityPanel.handleEvent(event,window)) lobby.setIdentity(identityPanel.name(),identityPanel.color());
            if (event.type==SDL_EVENT_TEXT_INPUT || event.type==SDL_EVENT_KEY_DOWN) identityPanel.updateKeyboard(window,renderer);
        }
        if (doneButton.handleEvent(event) || (event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE))
        {
            identityPanel.cancelInteraction(window);
            menuView=MenuView::Home;
        }
        return;
    }
    if (home)
    {
        if (lobby.canRejoin() && rejoinButton.handleEvent(event)) { lobby.rejoinLastLobby(); return; }
        if (profileButton.handleEvent(event)) menuView=MenuView::Profile;
        if (controlsButton.handleEvent(event)) menuView=MenuView::Controls;
        if (quitButton.handleEvent(event)) running=false;
        if (joinButton.handleEvent(event)) menuView=MenuView::Join;
        if (autoButton.handleEvent(event)) lobby.begin();
        if (hostButton.handleEvent(event)) lobby.hostGame();
        if (partyButton.handleEvent(event)) lobby.hostParty();
    }
    else
    {
        if (!sharedDisplay() && (state==LanLobby::State::Joined || canEditSettings) && editLobbyProfile.handleEvent(event))
        {
            cancelInput();
            menuView=MenuView::Profile;
            return;
        }
        if (canEditSettings && !lobby.hostAddresses().empty())
        {
            if (lobby.hostAddresses().size()>1 && nextAddress.handleEvent(event))
            {
                addressIndex=(addressIndex+1)%lobby.hostAddresses().size();
                copyAddress.setText("Copy Address");
            }
            if (copyAddress.handleEvent(event))
                copyAddress.setText(SDL_SetClipboardText(hostEndpoint().c_str()) ? "Copied" : "Copy failed");
        }
        boardSelectionPanel.handleEvent(event,lobby);
        // Feed disabled/hidden buttons too, so a press cannot survive a state change.
        const bool startClicked = startButton.handleEvent(event);
        if (startClicked && lobby.canStart()) lobby.startMatch();
        if (leaveButton.handleEvent(event)) lobby.leave();
    }
}

void Game::update(float deltaTime)
{
    menuSeconds=BoardPresentation::advance(menuSeconds,deltaTime);
    const auto previousState=lobby.state();
    lobby.update(deltaTime);
#ifdef SDL_PLATFORM_IOS
    const bool hosting=lobby.state()==LanLobby::State::Hosting;
    if (hosting && SDL_ScreenSaverEnabled()) SDL_DisableScreenSaver();
    if (!hosting && !SDL_ScreenSaverEnabled()) SDL_EnableScreenSaver();
#endif
    if (lobby.migrating()) cancelInput();
    if (pauseSeat != lobby.pausedFor())
    {
        cancelInput();
        pauseSeat = lobby.pausedFor();
        confirmEnd = false;
    }
    if (lobby.rejoining()) menuView = MenuView::Home;
    if (previousState!=lobby.state())
    {
        cancelInput();
        if (menuView==MenuView::Join && lobby.state()==LanLobby::State::Joined) menuView=MenuView::Home;
    }
    if (lobby.state()!=LanLobby::State::Hosting)
    {
        addressIndex=0;
        copyAddress.setText("Copy Address");
    }
    boardSelectionPanel.update(lobby);
    if (lobby.matchStarted() && (!gameRules || initializedMatchId != lobby.matchId()))
    {
        pointerInput.cancel();
        initializedMatchId = lobby.matchId();
        prompt=Prompt::Waiting;
        promptedTrade=0;
        boardOpen=false;
        results.reset();
        planetPointer.reset();
        colonyPanel.reset();
        turnPanel.reset();
        planetSeconds = 0;
        observer.reset(); hud = {}; popup=Popup::None; inputRevision=0;
        shipActions.reset(); confirmation=nullptr;
        // The same validated host snapshot initializes the host and every client.
        gameRules.emplace(lobby.settings());
        if (lobby.selectedBoard() && matchBoard.load(*lobby.selectedBoard()))
            boardRenderer.fit(matchBoard.data()->topology,layout.board);
        cancelMatchInput();
    }
    else if (!lobby.matchStarted() && gameRules)
    {
        pointerInput.cancel();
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
        shipActions.reset(); confirmation=nullptr;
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
    if (lobby.matchStarted())
    {
        menuView=MenuView::Home;
        identityPanel.cancelInteraction(window);
    }
    if (lobby.matchStarted() && !results && lobby.turn() && lobby.turn()->winner(*lobby.colonyDraft()))
    {
        turnPanel.reset();
        colonyPanel.reset();
        planetPointer.reset();
        cancelInput();
        shipActions.reset(); confirmation=nullptr;
        results.emplace(lobby);
        if (matchBoard.data()) boardRenderer.fit(matchBoard.data()->topology, GameOverPanel::viewport);
    }
    if (!results && !sharedDisplay())
    {
        colonyPanel.update(lobby);
        turnPanel.update(lobby);
    }
    if (lobby.matchStarted() && lobby.colonyDraft())
    {
        if (!results) planetSeconds = BoardPresentation::advance(planetSeconds,deltaTime);
        const auto* turn=lobby.turn() ? &*lobby.turn() : nullptr;
        if (sharedDisplay()) observer.observeDisplay(lobby.matchId(),*lobby.colonyDraft(),turn,*lobby.matchSetup());
        else observer.observe(lobby.matchId(),lobby.localPlayerId(),*lobby.colonyDraft(),turn,lobby.matchSetup() ? &*lobby.matchSetup() : nullptr);
        hud.update(deltaTime,lobby,observer);
    }
    layoutMatch();
    if (matchCanvas) syncControls();
    if (lobby.pausedFor())
    {
        const float x = layout.width/2.f, y = layout.height/2.f;
        waitButton.setBounds({x-268,y+42,256,58});
        skipButton.setBounds({x+12,y+42,256,58});
        exitPause.setBounds({x-135,y+116,270,48});
    }
    rejoinButton.setBounds(lobby.rejoining() ? (mobile ? SDL_FRect{524,316,376,66} : SDL_FRect{60,476,510,64})
        : (mobile ? SDL_FRect{514,278,368,68} : SDL_FRect{516,396,284,66}));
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
        const bool compact=mobile && lobby.state()!=LanLobby::State::Hosting;
        editLobbyProfile.setBounds(compact?SDL_FRect{524,316,376,66}:SDL_FRect{410,102,160,46});
        leaveButton.setBounds(compact?SDL_FRect{524,398,376,66}:SDL_FRect{60,570,510,60});
        quitButton.setBounds({298,486,202,54});
    }
}

void Game::render()
{
    layoutMatch();
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    SDL_RenderClear(renderer);
    if (mobile)
    {
        SDL_SetRenderViewport(renderer,nullptr);
        art::stars(renderer,fullScreen);
        SDL_SetRenderViewportFloat(renderer,&canvas);
    }
    if (lobby.matchStarted() && gameRules)
    {
        renderMatch();
        if (lobby.migrating() || lobby.pausedFor()) renderPause();
        SDL_RenderPresent(renderer);
        return;
    }
    renderLobby();
    SDL_RenderPresent(renderer);
}

void Game::renderPause()
{
    using namespace ui;
    const float x = layout.width/2.f, y = layout.height/2.f;
    fill(renderer,{0,0,float(layout.width),float(layout.height)},{3,9,20,194});
    if (lobby.migrating())
    {
        box(renderer,{x-298,y-96,596,192},navy,line);
        text(renderer,{x-268,y-72,536,38},"Match paused",30,cyan,Align::Center);
        wrap(renderer,{x-250,y-15,500,90},lobby.status(),21,ink);
        return;
    }
    box(renderer,{x-298,y-183,596,366},navy,line);
    text(renderer,{x-268,y-165,536,36},lobby.waiting() ? "Waiting for player" : "Match paused",30,cyan,Align::Center);
    std::string name;
    for (const auto& p : lobby.roster()) if (p.id == lobby.pausedFor()) name = p.name;
    text(renderer,{x-268,y-115,536,36},name+" disconnected",24,gold,Align::Center);
    const bool host = lobby.state() == LanLobby::State::Hosting;
    const bool skip = lobby.canSkipPlayer();
    const char* hint = !host ? "Waiting for the host or the player's return. Your seat and progress are saved."
        : confirmEnd ? "End the match for everyone? Wait for Player cancels this choice."
        : !lobby.turn() ? "Starting setup requires every player. Play resumes automatically when everyone reconnects."
        : !skip ? "This decision requires the player. Play resumes automatically when they reconnect."
        : "Wait for them to reconnect or pass their remaining opportunities this turn. They still collect production.";
    wrap(renderer,{x-256,y-56,512,88},hint,20,ink);
    if (host)
    {
        waitButton.setSelected(lobby.waiting());
        waitButton.render(renderer);
        if (skip) skipButton.render(renderer);
        else text(renderer,skipButton.rect(),"Skip unavailable",19,muted,Align::Center);
    }
    exitPause.setText(host ? (confirmEnd ? "Confirm End Match" : "End Match...") : "Leave Lobby");
    exitPause.render(renderer);
}

void Game::renderMatch()
{
    if (results)
    {
        results->render(renderer,lobby);
        const auto& data = matchBoard.data();
        if (results->viewingBoard() && data)
        {
            auto paint=GameOverPanel::viewport;
            if (mobile)
            {
                SDL_SetRenderViewport(renderer,nullptr);
                paint=MatchLayout::extendedBoard(paint,canvas,fullScreen.w);
            }
            boardRenderer.render(renderer, data->definition, data->topology, paint,
                &*lobby.matchSetup(), {0, &lobby.colonyDraft()->boardState()});
            colonyPanel.render(renderer, lobby, boardRenderer, paint, false);
            if (mobile) SDL_SetRenderViewportFloat(renderer,&canvas);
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
    if (sharedDisplay())
    {
        renderDisplay();
        SDL_SetRenderDrawBlendMode(renderer,previous);
        return;
    }
    if (matchBoard.data() && lobby.colonyDraft())
    {
        if (showBoard()) renderBoard();
        else hud.controllerHome(renderer,layout,lobby,turnPanel.context(lobby));
        hud.render(renderer,layout,lobby,observer,turnPanel.context(lobby),turnPanel.emphasizedResources(lobby),
            turnPanel.drafting(),shipActions ? shipActions->bounds : confirmation ? confirmation->rect() : SDL_FRect{});
        if (showBoard() && popup==Popup::None) renderPlanetInfo();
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

void Game::renderBoard()
{
    const auto& data=*matchBoard.data();
    auto paint=layout.board;
    if (mobile)
    {
        SDL_SetRenderViewport(renderer,nullptr);
        paint=MatchLayout::extendedBoard(layout.board,canvas,fullScreen.w);
    }
    const bool interactive=!sharedDisplay() && popup==Popup::None;
    const bool inspecting=!sharedDisplay() && turnPanel.inspectingBoard_;
    boardRenderer.render(renderer,data.definition,data.topology,paint,
        lobby.matchSetup() ? &*lobby.matchSetup() : nullptr,
        {hud.highlightRevision(), &lobby.colonyDraft()->boardState(), planetSeconds,
         inspecting ? lobby.localPlayerId() : 0});
    colonyPanel.render(renderer,lobby,boardRenderer,paint,interactive && !turnPanel.selectingShips(lobby)
        && !turnPanel.selectingSpaceports(lobby) && !turnPanel.selectingFlight(lobby) && !turnPanel.choosingShip(lobby),
        planetSeconds,inspecting);
    if (mobile) SDL_SetRenderViewportFloat(renderer,&canvas);
    if (interactive) turnPanel.renderConstructionSites(renderer,lobby,boardRenderer,layout.board,planetSeconds);
}

void Game::renderControls()
{
    auto& panel = turnPanel;
    const auto a = panel.context(lobby);
    if (showBoard()) fitButton.render(renderer);
    if (controller()) boardToggle.render(renderer);
    menuButton.render(renderer);
    returnToCards.render(renderer);
    productionButton.render(renderer);
    if (lobby.turn())
    {
        if (!mobile)
        {
            historyButton.render(renderer);
            panel.cardsButton_.render(renderer);
            panel.reportButton_.render(renderer);
        }
        offerButton.render(renderer);
        buildButton.render(renderer);
        if (!a.discard) panel.action_.render(renderer);
        panel.stop_.render(renderer);
    }
    if (hud.presenting()) { hud.renderPresentation(renderer,layout,lobby); return; }
    if (popup==Popup::None)
    {
        std::string hint;
        if (a.setupPlacement && !confirmation && !shipActions) hint = a.setupShips ? "Select a launch site" :
            lobby.colonyDraft()->phase()==MatchSetupPhase::StartingSpaceports ? "Choose a colony to upgrade" : "Choose a highlighted colony site";
        if (panel.selectingShips(lobby) && !shipActions) hint = panel.shipHint(lobby);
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
        if (panel.choosingShip(lobby) && (!controller() || a.encounter))
        {
            const auto& t=*lobby.turn();
            const auto& encounter=t.encounter();
            const auto& def=encounterDefinition(encounter.card);
            const float x=layout.finish.x;
            const float width=(mobile?layout.fit.x:layout.report.x)-x-8;
            std::string title=def.title;
            if (a.encounter && panel.encounterSelection_)
                title+="    /    Speed "+std::to_string(t.remainingSpeed(*panel.encounterSelection_,lobby.localPlayerId()));
            ui::text(renderer,{x,layout.bar.y,width,20},title,16,ui::gold,ui::Align::Center);
            const auto shipPrompt=a.encounter ? def.nodes[encounter.choosingInitial()?0:encounter.node].prompt
                : a.pending ? "Waiting for host confirmation" : "Waiting for the pilot to select a ship";
            ui::text(renderer,{x,layout.bar.y+20,width,22},shipPrompt,17,ui::cyan,ui::Align::Center);
            for (auto& [id,button] : panel.stackedShips_) button.render(renderer);
        }
        if (!lobby.placementError().empty()) hint=lobby.placementError();
        if (!hint.empty())
        {
            const float width=std::min(layout.board.w,640.f);
            SDL_FRect stamp{(layout.board.w-width)/2,layout.hand.y-34,width,28};
            if ((confirmation && confirmation->rect().y+confirmation->rect().h>stamp.y) ||
                (shipActions && SDL_HasRectIntersectionFloat(&stamp,&shipActions->bounds))) stamp.y=layout.board.y+4;
            ui::box(renderer,stamp,{10,24,42,228});
            ui::text(renderer,stamp,hint,16,ui::cyan,ui::Align::Center);
        }
        if (shipActions) renderShipActions();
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
        popup==Popup::Production ? "Your production" : popup==Popup::Report ? "Production report" : popup==Popup::Cards ? "Friendship" :
        popup==Popup::Trade ? "Trade" : popup==Popup::Build ? "Build / Upgrade" :
        a.steal ? "Choose a player to steal from" : a.encounter ? "Encounter" :
        a.setupBonus ? "Choose starting equipment" : a.discard ? "Discard resources" :
        a.relief ? "Galactic Relief" : "Choose a Friendship Card";
    ui::text(renderer,{b.x+22,b.y+9,b.w-142,40},title,ui::titleSize);
    if (popup!=Popup::Decision) closeButton.render(renderer);
    viewBoard.render(renderer);
    if (popup==Popup::Menu)
    {
        leaveButton.render(renderer);
        quitButton.render(renderer);
        if (mobile && lobby.turn())
        {
            historyButton.render(renderer);
            panel.cardsButton_.render(renderer);
            panel.reportButton_.render(renderer);
        }
        return;
    }
    if (popup==Popup::History) { hud.history(renderer,layout,lobby,observer); return; }
    auto body=layout.content;
    ui::scrollbar(renderer,{float(body.x),float(body.y),body.w+14.f,float(body.h)},layout.scroll,body.h,body.h+layout.overflow);
    const SDL_FRect scrolled{body.x+canvas.x,body.y+canvas.y-layout.scroll,float(body.w),float(body.h+layout.overflow)};
    SDL_SetRenderViewportFloat(renderer,&scrolled);
    SDL_Rect clip{0,layout.scroll,body.w,layout.content.h};
    SDL_SetRenderClipRect(renderer,&clip);
    if (popup==Popup::Production) panel.renderProductionOverview(renderer,lobby);
    else if (lobby.turn()) panel.render(renderer,lobby);
    else colonyPanel.renderControls(renderer,lobby);
    SDL_SetRenderClipRect(renderer,nullptr);
    SDL_SetRenderViewportFloat(renderer,mobile||canvas.x||canvas.y?&canvas:nullptr);
}

void Game::renderPlanetInfo()
{
    if (sharedDisplay() || !planetPointer || !lobby.matchSetup() || !lobby.colonyDraft() || !matchBoard.data()) return;
    const SDL_FPoint pointer{static_cast<float>(planetPointer->x), static_cast<float>(planetPointer->y)};
    const auto viewport = results ? GameOverPanel::viewport : layout.board;
    if (!SDL_PointInRectFloat(&pointer, &viewport)) return;
    const auto world = boardRenderer.toWorld(*planetPointer, viewport);
    const auto& state = *lobby.colonyDraft();
    if (const auto node=BoardNodePicker::pick(matchBoard.data()->topology,boardRenderer,viewport,*planetPointer))
    {
        const auto& board=state.boardState();
        std::string detail;
        const auto describe=[&](int owner,const char* type) {
            for (const auto& p:lobby.roster()) if (p.id==owner)
            {
                if (!detail.empty()) detail+="   /   ";
                detail+=p.name+"   "+type;
            }
        };
        for (const auto& [id,ship]:board.ships())
            if (ship.position==*node) describe(ship.ownerPlayerId,shipName(ship.type));
        if (const auto it=board.settlements().find(*node);it!=board.settlements().end())
            describe(it->second.ownerPlayerId,it->second.type==SettlementType::Colony?"Colony":"Spaceport");
        if (!detail.empty())
        {
            const float x=pointer.x<viewport.x+viewport.w/2 ? viewport.x+viewport.w-340 : viewport.x+10;
            const SDL_FRect tip{x,viewport.y+8,330,38};
            ui::box(renderer,tip,ui::navy,ui::line);
            ui::text(renderer,{x+12,tip.y,306,38},detail,17,ui::ink,ui::Align::Center);
            return;
        }
    }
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
    SDL_RemoveEventWatch(lifecycle,this);
#ifdef SDL_PLATFORM_IOS
    SDL_EnableScreenSaver();
#endif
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
    joinPanel.cancel(window);
    identityPanel.cancelInteraction(window);

    SDL_DestroyRenderer(renderer);
    renderer = nullptr;

    SDL_DestroyWindow(window);
    window = nullptr;

    SDL_Quit();
}
