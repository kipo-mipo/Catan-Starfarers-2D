#pragma once

#include <SDL3/SDL.h>

#include "Button.hpp"
#include "LanLobby.hpp"
#include "GameRules.hpp"
#include "SettingsPanel.hpp"
#include "LobbyIdentityPanel.hpp"

#include <optional>
#include <vector>

class Game
{
public:
    bool init();
    void run();
    void shutdown();

private:
    void handleEvents();
    void update(float deltaTime);
    void render();

    bool running = false;

    LanLobby lobby;
    SettingsPanel settingsPanel;
    LobbyIdentityPanel identityPanel;
    std::optional<GameRules> gameRules;
    std::vector<Player> matchPlayers;
    Button autoButton{{80.0f, 430.0f, 400.0f, 64.0f}, "Auto Host / Join"};
    Button startButton{{80.0f, 430.0f, 400.0f, 64.0f}, "Start Match"};
    Button leaveButton{{80.0f, 510.0f, 400.0f, 64.0f}, "Leave Lobby"};
    Button quitButton{{80.0f, 590.0f, 400.0f, 64.0f}, "Quit"};

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
};
