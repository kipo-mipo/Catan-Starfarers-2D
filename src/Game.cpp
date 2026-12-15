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
        if (event.type == SDL_EVENT_MOUSE_MOTION) planetPointer = BoardPoint{event.motion.x, event.motion.y};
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
        // A host-local click can commit victory before this event queue drains.
        if (lobby.turn() && lobby.turn()->winner(*lobby.colonyDraft())) continue;
        boardSelectionPanel.handleEvent(event, lobby);
        if (lobby.matchStarted() && matchBoard.data())
        {
            if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.mouse_x >= 500 && event.wheel.mouse_x < 835
                && event.wheel.mouse_y >= 510 && !observer.resources().empty())
            {
                const int next = static_cast<int>(resourceHistoryIndex) - static_cast<int>(event.wheel.y);
                resourceHistoryIndex = static_cast<std::size_t>(std::clamp(next, 0, static_cast<int>(observer.resources().size()) - 1));
            }
            boardRenderer.handleEvent(event, boardViewport);
            if (fitButton.handleEvent(event)) boardRenderer.fit(matchBoard.data()->topology, boardViewport);
            if (!turnPanel.selectingShips(lobby) && !turnPanel.selectingSpaceports(lobby) && !turnPanel.selectingFlight(lobby)) colonyPanel.handleEvent(event, lobby, matchBoard.data()->topology, boardRenderer, boardViewport);
            turnPanel.handleBoardEvent(event, lobby, matchBoard.data()->topology, boardRenderer, boardViewport);
            turnPanel.handleEvent(event, lobby);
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
    if (lobby.matchStarted() && (!gameRules || initializedMatchId != lobby.matchId()))
    {
        initializedMatchId = lobby.matchId();
        results.reset();
        planetPointer.reset();
        colonyPanel.reset();
        turnPanel.reset();
        observer.reset(); resourceHistoryIndex = 0;
        // The same validated host snapshot initializes the host and every client.
        gameRules.emplace(lobby.settings());
        if (lobby.selectedBoard() && matchBoard.load(*lobby.selectedBoard()))
            boardRenderer.fit(matchBoard.data()->topology, boardViewport);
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
        observer.reset(); resourceHistoryIndex = 0;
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
        const auto before = observer.resources().empty() ? 0 : observer.resources().front().revision;
        observer.observe(lobby.matchId(), lobby.localPlayerId(), *lobby.colonyDraft(), lobby.turn() ? &*lobby.turn() : nullptr, lobby.matchSetup() ? &*lobby.matchSetup() : nullptr);
        if (!observer.resources().empty() && observer.resources().front().revision != before) resourceHistoryIndex = 0;
    }
    startButton.setVisible(lobby.canStart());
    settingsButton.setVisible(lobby.state() == LanLobby::State::Hosting && !lobby.matchStarted());
    if (results)
    {
        fitButton.setBounds({32,636,176,50});
        leaveButton.setBounds({520,636,240,50});
        quitButton.setBounds({810,636,240,50});
    }
    else if (lobby.turn())
    {
        fitButton.setBounds({80,650,125,40}); leaveButton.setBounds({215,650,125,40}); quitButton.setBounds({350,650,130,40});
    }
    else
    {
        fitButton.setBounds({80,430,400,56}); leaveButton.setBounds({80,510,400,64}); quitButton.setBounds({80,590,400,64});
    }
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
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    SDL_RenderDebugText(renderer, 80, 40, "CATAN STARFARERS 2D | MATCH");
    wrappedText(renderer, lobby.status(), 80, 65, 48, 3);
    if (const auto& data = matchBoard.data())
    {
        wrappedText(renderer, "Board: " + data->definition.name, 520, 40, 90, 2);
        SDL_RenderDebugText(renderer, 520, 85, "Middle drag: pan | Wheel: zoom | Fit Board: reset view");
        boardRenderer.render(renderer, data->definition, data->topology, boardViewport,
                             lobby.matchSetup() ? &*lobby.matchSetup() : nullptr,
                             {lobby.colonyDraft() ? lobby.colonyDraft()->revision() : 0,
                              lobby.colonyDraft() ? &lobby.colonyDraft()->boardState() : nullptr});
        colonyPanel.render(renderer, lobby, boardRenderer, boardViewport, !turnPanel.selectingShips(lobby) && !turnPanel.selectingSpaceports(lobby) && !turnPanel.selectingFlight(lobby));
        turnPanel.render(renderer, lobby);
        turnPanel.renderConstructionSites(renderer, lobby, boardRenderer, boardViewport);
        renderUpdates();
        renderPlanetInfo();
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

void Game::renderPlanetInfo()
{
    if (!planetPointer || !lobby.matchSetup() || !lobby.colonyDraft()) return;
    const SDL_FPoint pointer{static_cast<float>(planetPointer->x), static_cast<float>(planetPointer->y)};
    const auto viewport = results ? GameOverPanel::viewport : boardViewport;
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
        if (!ice && !pirate) return;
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
        const float boxX = pointer.x < 880 ? 826.0f : 510.0f;
        const float boxY = pointer.y < 305 ? 400.0f : 116.0f;
        const SDL_FRect box{boxX, boxY, 424, 94};
        SDL_SetRenderDrawColor(renderer, 18, 27, 42, 245); SDL_RenderFillRect(renderer, &box);
        SDL_SetRenderDrawColor(renderer, ice ? 160 : 255, ice ? 225 : 160, ice ? 255 : 145, 255);
        for (std::size_t i = 0; i < lines.size(); ++i)
            SDL_RenderDebugText(renderer, boxX + 8, boxY + 8 + static_cast<float>(i) * 16, lines[i].c_str());
        return;
    }
}

void Game::renderUpdates()
{
    if (!lobby.colonyDraft()) return;
    const auto& state = *lobby.colonyDraft();
    const auto roster = lobby.roster();
    const auto name = [&](int id) {
        for (const auto& p : roster) if (p.id == id) return p.name;
        return std::string("Player");
    };
    const SDL_FRect background{500, 510, 760, 190};
    SDL_SetRenderDrawColor(renderer, 24, 31, 44, 255); SDL_RenderFillRect(renderer, &background);
    SDL_SetRenderDrawColor(renderer, 225, 235, 250, 255);
    SDL_RenderDebugText(renderer, 510, 518, "YOUR RESOURCE UPDATES");
    const auto& updates = observer.resources();
    if (updates.empty()) SDL_RenderDebugText(renderer, 510, 540, "No resource changes yet.");
    else
    {
        const auto index = std::min(resourceHistoryIndex, updates.size() - 1);
        const auto& update = updates[index];
        const auto total = "Cards: " + std::to_string(update.before) + " -> " + std::to_string(update.after)
            + " | Update " + std::to_string(index + 1) + "/" + std::to_string(updates.size());
        SDL_RenderDebugText(renderer, 510, 536, total.c_str());
        float y = 554;
        for (int i = 0; i < 5; ++i) if (update.delta[i])
        {
            const SDL_FRect row{507, y - 2, 315, 15};
            SDL_SetRenderDrawColor(renderer, update.delta[i] > 0 ? 30 : 65, 53, 55, 255); SDL_RenderFillRect(renderer, &row);
            SDL_SetRenderDrawColor(renderer, update.delta[i] > 0 ? 130 : 255, 230, 185, 255);
            const auto line = std::string(update.delta[i] > 0 ? "+" : "") + std::to_string(update.delta[i])
                + " " + resourceName(static_cast<ResourceCard>(i));
            SDL_RenderDebugText(renderer, 510, y, line.c_str()); y += 17;
        }
        SDL_SetRenderDrawColor(renderer, 225, 235, 250, 255);
        wrappedText(renderer, (update.sourcePlayer ? name(update.sourcePlayer) + " " : "") + update.cause, 510, 644, 39, 2);
        SDL_RenderDebugText(renderer, 510, 681, "Wheel here: recent resource history");
    }
    SDL_SetRenderDrawColor(renderer, 225, 235, 250, 255);
    SDL_RenderDebugText(renderer, 838, 518, "PLAYER     Cards VP B/P/C Ship Col Port F L");
    for (std::size_t i = 0; i < roster.size(); ++i)
    {
        const auto& identity = roster[i]; const auto& p = state.players().at(identity.id);
        auto label = identity.name.substr(0, 10); label.resize(11, ' ');
        label += std::to_string(p.resourceCount) + "   " + std::to_string(state.setupVictoryPoints(identity.id))
            + "  " + std::to_string(p.equipment[0]) + "/" + std::to_string(p.equipment[1]) + "/" + std::to_string(p.equipment[2])
            + "   " + std::to_string(state.boardState().shipCount(identity.id))
            + "   " + std::to_string(state.boardState().colonyCount(identity.id))
            + "   " + std::to_string(state.boardState().spaceportCount(identity.id))
            + "   " + std::to_string(p.fameMedalPieces)
            + " " + std::to_string(state.boardState().liberationVictoryPoints(identity.id));
        if (observer.changedPlayers().contains(identity.id))
        {
            const SDL_FRect row{835, 533 + static_cast<float>(i) * 15, 420, 15};
            SDL_SetRenderDrawColor(renderer, 42, 65, 67, 255); SDL_RenderFillRect(renderer, &row);
        }
        SDL_SetRenderDrawColor(renderer, identity.color.r, identity.color.g, identity.color.b, 255);
        SDL_RenderDebugText(renderer, 838, 536 + static_cast<float>(i) * 15, label.c_str());
    }
    SDL_SetRenderDrawColor(renderer, 225, 235, 250, 255);
    SDL_RenderDebugText(renderer, 838, 635, "PUBLIC ACTIVITY | L = liberation medals");
    int row = 0;
    for (const auto& event : observer.activity())
    {
        if (row == 3) break;
        const auto label = event.partner ? name(event.player).substr(0, 12) + " " + event.description + " " + name(event.partner).substr(0, 12)
            : name(event.player).substr(0, 16) + " " + event.description;
        SDL_RenderDebugText(renderer, 838, 652 + row++ * 15.0f, label.substr(0, 52).c_str());
    }
}

void Game::shutdown()
{
    running = false;
    lobby.leave();
    results.reset();
    observer.reset();
    initializedMatchId = 0;
    resourceHistoryIndex = 0;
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
