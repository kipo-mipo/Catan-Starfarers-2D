#include "Game.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"
#include <cmath>

std::string Game::hostEndpoint() const
{
    const auto& addresses=lobby.hostAddresses();
    const auto ip=addresses.empty() ? "No active IPv4 address" : addresses[addressIndex%addresses.size()];
    return ip+":"+std::to_string(lobby.listeningPort());
}

void Game::renderMobileLobby()
{
    using namespace ui;
    const auto players=lobby.roster();
    box(renderer,{36,32,452,456},navy,line);
    text(renderer,{60,48,400,44},"Players    /    "+std::to_string(players.size())+" of 6",26,cyan);
    for (int i=0;i<int(players.size());++i)
    {
        const auto& p=players[i];
        const float y=102.f+i*62;
        box(renderer,{56,y,412,56},panel,line);
        art::piece(renderer,{86,y+28},{p.color.r,p.color.g,p.color.b,255},art::Piece::ColonyShip);
        text(renderer,{116,y,262,34},p.name,22);
        text(renderer,{116,y+31,262,22},"Online",15,cyan);
        if (p.id==lobby.hostPlayerId()) text(renderer,{398,y,66,56},"HOST",18,gold);
        if (p.id==lobby.localPlayerId()) text(renderer,{398,y,66,56},"YOU",18,cyan);
    }
    box(renderer,{524,32,376,256},navy,line);
    const bool joined=lobby.state()==LanLobby::State::Joined;
    text(renderer,{548,48,328,42},controller()?"Party controller":joined?"Connected to host":"LAN Multiplayer",28,cyan);
    if (!joined)
    {
        wrap(renderer,{548,100,328,160},lobby.discoveryError().empty()?lobby.status():lobby.discoveryError(),21,muted);
        leaveButton.render(renderer);
        return;
    }
    const auto& board=lobby.selectedBoard();
    text(renderer,{548,104,328,36},board?board->name:"Waiting for a board",24);
    text(renderer,{548,148,328,36},std::to_string(lobby.settings().victoryPointsToWin)+" VP to win",22);
    wrap(renderer,{548,202,328,66},"Waiting for the host to start the match.",21,muted);
    editLobbyProfile.render(renderer);
    leaveButton.render(renderer);
}

void Game::renderLobby()
{
    using namespace ui;
    using std::to_string;
    auto* r=renderer;
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
    if (!mobile) art::stars(r,{-24+20*float(std::sin(menuSeconds*.05236)),0,1328,720});
    const auto state=lobby.state();
    const bool home=state==LanLobby::State::Idle || state==LanLobby::State::Error;
    // Menu artwork can cross the safe edges. Restore the control viewport before input/UI.
    if (mobile) SDL_SetRenderViewport(r,nullptr);
    const SDL_FPoint large=mobile ? SDL_FPoint{fullScreen.w-60,fullScreen.h+40} : SDL_FPoint{1160,726};
    const SDL_FPoint small=mobile ? SDL_FPoint{canvas.x+656,canvas.y+78} : SDL_FPoint{794,152};
    art::planet(r,large,mobile?286.f:415.f,{74,132,213,255},2381,menuSeconds);
    art::planet(r,small,58,{239,163,101,255},791,menuSeconds);
    if (mobile) SDL_SetRenderViewportFloat(r,&canvas);
    if (lobby.rejoining())
    {
        const float x=mobile ? 524.f : 60.f;
        box(r,{x-20,94,mobile?416.f:550.f,mobile?390.f:562.f},navy,line);
        text(r,{x,116,372,52},"Reconnecting",30,cyan);
        wrap(r,{x,182,368,120},"Looking for the current host. Play waits for safe recovery. You can retry now or rejoin later.",21,ink);
        rejoinButton.render(r);
        leaveButton.render(r);
        return;
    }
    if (menuView==MenuView::Join) { joinPanel.render(r,lobby); return; }
    if (home || menuView!=MenuView::Home)
    {
        art::freighter(r,{mobile?766.f:918.f,(mobile?236:323)+5*float(std::sin(menuSeconds*.5236))});
        if (menuView!=MenuView::Home)
        {
            const bool profile=menuView==MenuView::Profile;
            const bool compactProfile=mobile && profile;
            box(r,compactProfile?SDL_FRect{52,16,536,482}:SDL_FRect{52,78,536,420},navy,line);
            text(r,{80,compactProfile?24.f:96.f,480,46},profile?"Player profile":"Controls",32);
            if (profile) identityPanel.render(r);
            else
            {
                const char* help[]={"Select a site or ship, then confirm beside it.",
                    "Drag with one finger or the middle mouse button to pan.",
                    "Pinch or use the wheel to zoom. Fit Board resets the view.",
                    "Tap a player or planet for details.",
                    "Tap cards to trade. Use minus or right-click to subtract.",
                    "Drag lists or use the wheel to scroll.",
                    "Close or Escape dismisses optional panels."};
                for (int i=0;i<7;++i) text(r,{80,154.f+i*35,480,32},help[i],18,i%2?muted:ink);
            }
            doneButton.render(r);
            return;
        }
        const float x=mobile?60.f:80.f, y=mobile?32.f:120.f;
        fill(r,{x+2,y,46,4},cyan);
        text(r,{x,y+22,500,46},"CATAN",36,cyan);
        text(r,{x-4,y+61,mobile?500.f:620.f,100},"STARFARERS 2D",mobile?68:84);
        profileButton.render(r);
        const auto color=identityPanel.color();
        const auto profile=profileButton.rect();
        art::piece(r,{x+32,profile.y+30},{color.r,color.g,color.b,255},art::Piece::ColonyShip);
        text(r,{x+64,profile.y,206,60},identityPanel.name(),21);
        text(r,{x+272,profile.y,128,60},"Edit profile",18,cyan,Align::Right);
        autoButton.render(r);
        if (lobby.canRejoin()) rejoinButton.render(r);
        controlsButton.render(r);
        quitButton.render(r);
        hostButton.render(r);
        partyButton.render(r);
        joinButton.render(r);
        if (state==LanLobby::State::Error)
            wrap(r,mobile?SDL_FRect{500,422,430,94}:SDL_FRect{x,616,560,90},"Connection error   /   "+lobby.status(),19,gold);
        return;
    }
    if (mobile && state!=LanLobby::State::Hosting) { renderMobileLobby(); return; }
    fill(r,{0,0,1280,720},{5,13,27,173});
    const bool host=state==LanLobby::State::Hosting;
    const bool joined=state==LanLobby::State::Joined;
    text(r,{60,34,500,56},sharedDisplay()?"Party display":controller()?"Party controller":"LAN lobby",40);
    if (host)
    {
        text(r,{312,34,554,56},std::string("Hosting   /   ")+LanLobby::protocol+"   /   TCP "+hostEndpoint(),22,cyan,Align::Right);
        if (lobby.hostAddresses().size()>1) nextAddress.render(r);
        if (!lobby.hostAddresses().empty()) copyAddress.render(r);
    }
    else text(r,{620,34,600,56},joined?"Connected to host":lobby.status(),22,cyan,Align::Right);
    const auto players=lobby.roster();
    text(r,{60,109,510,38},"Players    /    "+to_string(players.size())+" of 6",22,cyan);
    for (int i=0;i<6;++i)
    {
        const float y=158.f+i*64;
        const bool occupied=i<int(players.size());
        box(r,{60,y,510,56},occupied?panel:navy,line);
        if (!occupied) { text(r,{84,y,450,56},"Waiting for player",17,muted); continue; }
        const auto& p=players[i];
        const SDL_Color color{p.color.r,p.color.g,p.color.b,255};
        fill(r,{60,y,5,56},color);
        art::piece(r,{94,y+28},color,art::Piece::ColonyShip);
        text(r,{126,y,276,34},p.name,20);
        text(r,{126,y+31,276,22},"Online",15,cyan);
        if (p.id==lobby.hostPlayerId()) text(r,{428,y,64,56},"HOST",16,gold);
        if (p.id==lobby.localPlayerId()) text(r,{506,y,50,56},"YOU",16,cyan);
    }
    if (sharedDisplay()) text(r,{320,109,250,38},"No local seat",18,muted,Align::Right);
    else editLobbyProfile.render(r);
    leaveButton.render(r);
    if (!host && !joined) return;
    boardSelectionPanel.render(r,lobby);
    if (host) settingsButton.render(r);
    const auto plan=lobby.startingPlacementPlan();
    const auto& s=lobby.settings();
    box(r,{620,320,600,222},navy,line);
    text(r,{644,334,552,34},std::string(startingPlacementModeName(plan.mode))+"    /    "+to_string(s.victoryPointsToWin)+" VP to win",22);
    text(r,{644,370,552,28},plan.valid?to_string(plan.roundsPerPlayer)+" rounds per player":"Check starting setup",18,plan.valid?muted:gold);
    for (int i=0;i<3;++i)
    {
        art::icon(r,static_cast<art::Icon>(i),{644.f+i*108,408,44,44});
        const int counts[]={s.startingBoosters,s.startingFreightPods,s.startingCannons};
        text(r,{696.f+i*108,408,48,44},to_string(counts[i]),20);
    }
    for (int i=0;i<5;++i)
    {
        art::resource(r,i,{644.f+i*108,468,44,44});
        text(r,{696.f+i*108,468,48,44},to_string(s.*gameSettingSpecs[4+i].value),20);
    }
    if (lobby.canStart()) startButton.render(r);
    else wrap(r,{620,568,600,64},host && !plan.valid ? plan.error : lobby.status(),19,host?gold:muted);
    if (!lobby.setupError().empty()) wrap(r,{60,640,1160,70},lobby.setupError(),17,gold);
    else if (!lobby.discoveryError().empty()) wrap(r,{60,640,1160,70},lobby.discoveryError(),19,gold);
    else if (sharedDisplay()) text(r,{60,640,1160,48},"On each controller, choose Play LAN Multiplayer or Join by IP. Keep this display connected.",20,cyan);
    else if (mobile && host) text(r,{60,640,1160,48},"Keep the app open while hosting. Backgrounding interrupts connections.",20,gold);
    else if (lobby.canStart()) text(r,{620,642,600,32},"Ready to start",17,cyan,Align::Center);
    settingsPanel.render(r);
}
