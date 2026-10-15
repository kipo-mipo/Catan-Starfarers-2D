#include "Game.hpp"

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
        const auto state = lobby.state();
        const bool canEditSettings = state == LanLobby::State::Hosting && !lobby.matchStarted();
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
        if (quitButton.handleEvent(event))
        {
            running = false;
        }
        boardSelectionPanel.handleEvent(event, lobby);
        if (lobby.matchStarted() && matchBoard.data())
        {
            boardRenderer.handleEvent(event, boardViewport);
            if (fitButton.handleEvent(event)) boardRenderer.fit(matchBoard.data()->topology, boardViewport);
        }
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

void Game::update(float /* deltaTime */)
{
    lobby.update();
    boardSelectionPanel.update(lobby);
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
        if (lobby.selectedBoard() && matchBoard.load(*lobby.selectedBoard()))
            boardRenderer.fit(matchBoard.data()->topology, boardViewport);
    }
    else if (!lobby.matchStarted() && gameRules)
    {
        gameRules.reset();
        matchPlayers.clear();
        matchBoard.reset();
        boardRenderer.reset();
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
}

void Game::render()
{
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
            startButton.setText(ready ? "Start Match" : "Start Unavailable - See Setup");
            startButton.setColors(ready ? ButtonColors{} : ButtonColors{
                {48, 48, 58, 255}, {48, 48, 58, 255}, {150, 150, 160, 255}});
            startButton.render(renderer);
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
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    SDL_RenderDebugText(renderer, 80, 40, "CATAN STARFARERS 2D | MATCH");
    wrappedText(renderer, lobby.status(), 80, 65, 48, 3);
    const std::string target = "Victory points to win: "
        + std::to_string(gameRules->settings().victoryPointsToWin);
    SDL_RenderDebugText(renderer, 80, 125, target.c_str());
    SDL_SetRenderDrawColor(renderer, 97, 221, 163, 255);
    SDL_RenderDebugText(renderer, 80, 165, "Ore:red Fuel:orange Carbon:blue");
    SDL_SetRenderDrawColor(renderer, 250, 198, 83, 255);
    SDL_RenderDebugText(renderer, 80, 185, "Food:green Goods:violet (temporary)");
    SDL_SetRenderDrawColor(renderer, 121, 177, 255, 255);
    SDL_RenderDebugText(renderer, 80, 205, "P:pirate cannon / I:ice requirement");
    SDL_SetRenderDrawColor(renderer, 181, 119, 228, 255);
    SDL_RenderDebugText(renderer, 80, 225, "o-o Wormhole connection");
    if (lobby.matchSetup())
    {
        const auto seed = "Seed: " + std::to_string(lobby.matchSetup()->seed) + " | All sectors revealed";
        SDL_RenderDebugText(renderer, 80, 245, seed.c_str());
    }
    const auto players = lobby.roster();
    for (std::size_t i = 0; i < players.size(); ++i)
    {
        const auto& player = players[i];
        const std::string label = player.name + (player.id == 1 ? " (Host)" : "")
            + (player.id == lobby.localPlayerId() ? " (You)" : "");
        const float y = 265 + static_cast<float>(i) * 25;
        const SDL_FRect row{76, y - 4, 404, 21};
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderFillRect(renderer, &row);
        SDL_SetRenderDrawColor(renderer, player.color.r, player.color.g, player.color.b, 255);
        SDL_RenderDebugText(renderer, 80, y, label.c_str());
    }
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    if (const auto& data = matchBoard.data())
    {
        wrappedText(renderer, "Board: " + data->definition.name, 520, 40, 90, 2);
        SDL_RenderDebugText(renderer, 520, 85, "Middle drag: pan | Wheel: zoom | Fit Board: reset view");
        boardRenderer.render(renderer, data->definition, data->topology, boardViewport,
                             lobby.matchSetup() ? &*lobby.matchSetup() : nullptr);
        fitButton.render(renderer);
    }
    else
    {
        SDL_SetRenderDrawColor(renderer, 255, 170, 155, 255);
        SDL_RenderDebugText(renderer, 520, 120, "BOARD LOAD FAILED");
        wrappedText(renderer, matchBoard.error(), 520, 155, 88, 25);
        SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
        SDL_RenderDebugText(renderer, 520, 610, "See the console for full details. Fix the map, then leave");
        SDL_RenderDebugText(renderer, 520, 630, "and start a new match to retry. LAN updates remain active.");
    }
    leaveButton.render(renderer);
    quitButton.render(renderer);
}

void Game::shutdown()
{
    running = false;
    lobby.leave();
    matchBoard.reset();
    boardRenderer.reset();
    gameRules.reset();
    matchPlayers.clear();
    identityPanel.cancelInteraction(window);

    SDL_DestroyRenderer(renderer);
    renderer = nullptr;

    SDL_DestroyWindow(window);
    window = nullptr;

    SDL_Quit();
}
