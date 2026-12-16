#pragma once

#include <SDL3/SDL.h>

#include "Button.hpp"
#include "LanLobby.hpp"
#include "GameRules.hpp"
#include "SettingsPanel.hpp"
#include "LobbyIdentityPanel.hpp"
#include "MatchBoard.hpp"
#include "BoardRenderer.hpp"
#include "BoardSelectionPanel.hpp"
#include "StartingColonyPanel.hpp"
#include "TurnPanel.hpp"
#include "GameOverPanel.hpp"
#include "GameHUD.hpp"

#include <optional>
#include <vector>

class Game
{
public:
    explicit Game(std::uint16_t discoveryPort = LanLobby::defaultDiscoveryPort,
                  std::filesystem::path catalogPath = "assets/sectors/starfarers_sector_catalog.json")
        : lobby(discoveryPort, std::move(catalogPath)) {}
    bool init();
    void run();
    void shutdown();

private:
    // The integration fixture exercises transitions on an isolated LAN port.
    friend struct GameBoardIntegrationTest;
    void handleEvents();
    void update(float deltaTime);
    void render();
    void renderMatch();
    void layoutMatch();
    enum class Popup { None, Menu, History, Report, Cards, Build, Trade, Decision };
    Popup popup = Popup::None;
    void setPopup(Popup);
    Button* confirmation = nullptr;
    SDL_FPoint target{};
    void syncConfirmation();
    void confirmSelection();
    void syncControls();
    void renderControls();
    Button menuButton{{},"Menu"}, historyButton{{},"History"}, closeButton{{},"Close"};
    Button buildButton{{},"Build / Upgrade"}, offerButton{{},"Trade"};
    std::uint64_t inputRevision = 0;
    void handleMatchEvent(const SDL_Event&);
    void cancelMatchInput();
    void renderPlanetInfo();
    std::optional<BoardPoint> planetPointer;

    bool running = false;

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
    bool matchCanvas = false;
    enum class Surface { None, Board, Anchor, Hand, Popup, Hud };
    Surface pointerSurface = Surface::None;
    Uint8 capturedButton = 0;
    std::uint64_t initializedMatchId = 0;
    Button fitButton{{80, 430, 400, 56}, "Fit Board"};
    Button settingsButton{{620, 254, 600, 48}, "Match Settings"};
    Button autoButton{{80.0f, 430.0f, 400.0f, 64.0f}, "Auto Host / Join"};
    Button startButton{{80.0f, 430.0f, 400.0f, 64.0f}, "Start Match"};
    Button leaveButton{{80.0f, 510.0f, 400.0f, 64.0f}, "Leave Lobby"};
    Button quitButton{{80.0f, 590.0f, 400.0f, 64.0f}, "Quit"};

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
};
