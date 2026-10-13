#include "Game.hpp"

#include <iostream>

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
        0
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

void Game::handleEvents()
{
    SDL_Event event;

    while (SDL_PollEvent(&event))
    {
        if (event.type == SDL_EVENT_QUIT)
        {
            running = false;
        }

        // Keep hit testing aligned with rendering on high-DPI displays.
        if (!SDL_ConvertEventToRenderCoordinates(renderer, &event)) continue;
        if (quitButton.handleEvent(event))
        {
            running = false;
        }
        const auto state = lobby.state();
        if (!lobby.matchStarted())
        {
            if (identityPanel.handleEvent(event, window))
                lobby.setIdentity(identityPanel.name(), identityPanel.color());
        }
        else identityPanel.cancelInteraction(window);
        const bool canEditSettings = state == LanLobby::State::Hosting && !lobby.matchStarted();
        if (canEditSettings)
        {
            settingsPanel.setSettings(lobby.settings());
            if (settingsPanel.handleEvent(event)) lobby.setSettings(settingsPanel.settings());
        }
        else settingsPanel.cancelInteraction();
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

void Game::update(float /* deltaTime */)
{
    lobby.update();
    if (lobby.matchStarted() && !gameRules)
    {
        // The same validated host snapshot initializes the host and every client.
        gameRules.emplace(lobby.settings());
        matchPlayers.clear();
        for (const auto& player : lobby.roster())
        {
            matchPlayers.emplace_back(player.name, player.color);
            gameRules->setupPlayer(matchPlayers.back());
        }
    }
    else if (!lobby.matchStarted())
    {
        gameRules.reset();
        matchPlayers.clear();
    }

    if (lobby.state() == LanLobby::State::Hosting && !lobby.matchStarted())
        settingsPanel.setSettings(lobby.settings());
    else
        settingsPanel.cancelInteraction();
    if (lobby.matchStarted()) identityPanel.cancelInteraction(window);
}

void Game::render()
{
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    SDL_RenderClear(renderer);
    SDL_SetRenderScale(renderer, 2.0f, 2.0f);
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    SDL_RenderDebugText(renderer, 220, 28, "CATAN STARFARERS 2D");
    SDL_RenderDebugText(renderer, 220, 50, "LAN LOBBY  |  2-6 PLAYERS");
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_RenderDebugText(renderer, 80, 140, lobby.status().c_str());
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
    if (state == LanLobby::State::Idle || state == LanLobby::State::Error)
        autoButton.render(renderer);
    else
    {
        if (state == LanLobby::State::Hosting && !lobby.matchStarted())
        {
            settingsPanel.render(renderer);
            const bool ready = lobby.canStart();
            startButton.setText(ready ? "Start Match" : "Waiting for 2 Players");
            startButton.setColors(ready ? ButtonColors{} : ButtonColors{
                {48, 48, 58, 255}, {48, 48, 58, 255}, {150, 150, 160, 255}});
            startButton.render(renderer);
        }
        if (lobby.matchStarted() && gameRules)
        {
            SDL_RenderDebugText(renderer, 80, 430, "Match initialized. Board gameplay is still TODO.");
            const std::string target = "Victory points to win: "
                + std::to_string(gameRules->settings().victoryPointsToWin);
            SDL_RenderDebugText(renderer, 80, 450, target.c_str());
        }
        leaveButton.render(renderer);
    }
    quitButton.render(renderer);
    SDL_RenderPresent(renderer);
}

void Game::shutdown()
{
    running = false;
    lobby.leave();
    identityPanel.cancelInteraction(window);

    SDL_DestroyRenderer(renderer);
    renderer = nullptr;

    SDL_DestroyWindow(window);
    window = nullptr;

    SDL_Quit();
}
