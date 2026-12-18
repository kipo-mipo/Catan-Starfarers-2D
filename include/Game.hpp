#pragma once

#include <SDL3/SDL.h>

#include "Button.hpp"
#include "LanLobby.hpp"
#include "GameRules.hpp"
#include "GameAssets.hpp"
#include "SettingsPanel.hpp"
#include "LobbyIdentityPanel.hpp"
#include "MatchBoard.hpp"
#include "BoardRenderer.hpp"
#include "BoardSelectionPanel.hpp"
#include "StartingColonyPanel.hpp"
#include "TurnPanel.hpp"
#include "GameOverPanel.hpp"
#include "GameHUD.hpp"
#include "PointerInput.hpp"
#include "JoinPanel.hpp"

#include <atomic>
#include <optional>
#include <vector>

class Game
{
public:
    explicit Game(std::uint16_t discoveryPort = LanLobby::defaultDiscoveryPort,
                  std::filesystem::path catalogPath = "assets/sectors/starfarers_sector_catalog.json")
        : lobby(discoveryPort, std::move(catalogPath),assets::catalog) {}
    bool init(bool preview=false);
    void run();
    void shutdown();

private:
    // The integration fixture exercises transitions on an isolated LAN port.
    friend struct GameBoardIntegrationTest;
    PointerInput pointerInput;
    void handleFinger(const SDL_TouchFingerEvent&);
    void dispatch(SDL_Event);
    void handleEvents();
    void update(float deltaTime);
    void render();
    void renderMatch();
    void renderBoard();
    void renderLobby();
    enum class MenuView { Home, Profile, Controls, Join };
    JoinPanel joinPanel;
    Button rejoinButton{{516,396,284,66},"Rejoin Last Lobby"};
    Button waitButton{{},"Wait for Player"}, skipButton{{},"Skip Player's Turn"};
    Button exitPause{{},"Leave Lobby"};
    int pauseSeat = 0;
    bool confirmEnd = false;
    void renderPause();
    Button joinButton{{516,556,202,54},"Join by IP"};
    Button hostButton{{80,556,420,54},"Host LAN Game"};
    Button partyButton{{516,486,284,54},"Host Party Mode (beta)"};
    Button nextAddress{{882,34,120,56},"Next IP"};
    Button copyAddress{{1016,34,204,56},"Copy Address"};
    std::size_t addressIndex=0;
    std::string hostEndpoint() const;
    void renderMobileLobby();
    MenuView menuView=MenuView::Home;
    Button profileButton{{80,316,420,60},""};
    Button editLobbyProfile{{410,102,160,46},"Edit profile"};
    Button controlsButton{{80,486,202,54},"Controls"};
    Button doneButton{{80,418,480,52},"Done"};
    double menuSeconds=0;
    void layoutMatch();
    enum class Popup { None, Menu, History, Report, Production, Cards, Build, Trade, Decision };
    Popup popup = Popup::None;
    bool sharedDisplay() const { return lobby.interfaceMode()==LanLobby::Interface::Display; }
    bool controller() const { return lobby.interfaceMode()==LanLobby::Interface::Controller; }
    Button boardToggle{{},"View Board"};
    bool boardOpen = false;
    bool showBoard() const;
    enum class Prompt { Waiting, Map, Actions, Trade, Decision };
    Prompt prompt = Prompt::Waiting;
    std::uint64_t promptedTrade = 0;
    void syncController(const LocalActionContext&);
    void renderDisplay();
    void handleDisplayEvent(const SDL_Event&);
    void setPopup(Popup);
    // A single confirmation or a pair of typed actions share one projected target.
    Button* confirmation = nullptr;
    struct ShipAction
    {
        ShipType type;
        Button button{{},""};
        std::string rejection;
    };
    struct ShipActions
    {
        board::VertexCoord node;
        bool paid;
        std::uint64_t revision;
        SDL_FRect bounds{};
        ShipAction colony{ShipType::Colony}, trade{ShipType::Trade};
    };
    std::optional<ShipActions> shipActions;
    void syncShipActions();
    void renderShipActions() const;
    void chooseShip(ShipType);
    SDL_FPoint target{};
    void syncConfirmation();
    void confirmSelection();
    void syncControls();
    void renderControls();
    Button menuButton{{},"Menu"}, historyButton{{},"History"}, closeButton{{},"Close"};
    Button viewBoard{{},"View Board"}, returnToCards{{},"Return to Card Selection"}, productionButton{{},"Production"};
    Button buildButton{{},"Build / Upgrade"}, offerButton{{},"Trade"};
    std::uint64_t inputRevision = 0;
    void handleMatchEvent(const SDL_Event&);
    void cancelMatchInput();
    void renderPlanetInfo();
    std::optional<BoardPoint> planetPointer;

    static bool SDLCALL lifecycle(void*,SDL_Event*);
    std::atomic<bool> background=false, interrupted=false, terminating=false;
    std::atomic<bool> enteredBackground=false;
    bool running=false, resetClock=false;
    void cancelInput();

    LanLobby lobby;
    SettingsPanel settingsPanel;
    LobbyIdentityPanel identityPanel;
    BoardSelectionPanel boardSelectionPanel;
    std::optional<GameRules> gameRules;
    MatchBoard matchBoard;
    BoardRenderer boardRenderer;
    double planetSeconds = 0;
    StartingColonyPanel colonyPanel;
    TurnPanel turnPanel;
    std::optional<GameOverPanel> results;
    MatchStateObserver observer;
    GameHUD hud;
    MatchLayout layout = MatchLayout::calculate(1280,720);
    bool matchCanvas = false, mobile=false;
    SDL_FRect canvas{};
    SDL_FRect fullScreen{};
    SDL_Rect safePixels{};
    enum class Surface { None, Board, Anchor, Hand, Popup, Hud };
    Surface pointerSurface = Surface::None;
    Uint8 capturedButton = 0;
    std::uint64_t initializedMatchId = 0;
    Button fitButton{{80, 430, 400, 56}, "Fit Board"};
    Button settingsButton{{620, 254, 600, 48}, "Match Settings"};
    Button autoButton{{80,396,420,66}, "Play LAN Multiplayer"};
    Button startButton{{620,570,600,60}, "Start Match"};
    Button leaveButton{{60,570,510,60}, "Leave Lobby"};
    Button quitButton{{298,486,202,54}, "Quit Game"};

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
};
