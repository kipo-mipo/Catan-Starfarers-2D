#include "TurnPanel.hpp"
#include "TradeStationRules.hpp"
#include <algorithm>

namespace
{
void text(SDL_Renderer* r, float y, const std::string& value) { SDL_RenderDebugText(r, 80, y, value.c_str()); }
}
ShipMoveRequest TurnPanel::selectedMove() const
{
    const auto dock = !route_.empty() && selectedDock_ && selectedDock_->outpostCenter == route_.back() ? selectedDock_ : std::nullopt;
    return {selectedShip_, route_, dock};
}
bool TurnPanel::selectingFlight(const LanLobby& lobby) const
{ return lobby.turn() && lobby.turn()->phase() == TurnPhase::Flight && !friendshipPanel(lobby); }
void TurnPanel::updateFlight(const LanLobby& lobby)
{
    const auto& turn = *lobby.turn();
    const bool entering = selectingFlight(lobby) && !inFlight_;
    if (!selectingFlight(lobby) || entering || flightMatch_ != lobby.matchId() || flightTurn_ != turn.turnNumber()
        || flightPilot_ != turn.decisionPlayer())
    {
        selectedShip_ = 0; selectedPosition_.reset(); route_.clear(); pressedFlightNode_.reset();
        flightReport_ = false; selectedDock_.reset(); inspectedOutpost_.reset(); stationFeedback_ = 0;
        if (selectingFlight(lobby)) shipPicker_.reset();
        flightMatch_ = lobby.matchId(); flightTurn_ = turn.turnNumber(); flightPilot_ = turn.decisionPlayer();
    }
    if (entering) feedback_.clear();
    inFlight_ = selectingFlight(lobby);
    if (!selectingFlight(lobby))
    {
        for (auto& dock : docks_) dock.setVisible(false);
        for (auto* button : {&undo_, &clear_, &deselect_, &confirmMove_, &found_, &stop_}) button->setVisible(false);
        return;
    }
    const auto* ship = lobby.colonyDraft()->boardState().findShip(selectedShip_);
    if (!ship) { selectedShip_ = 0; selectedPosition_.reset(); route_.clear(); }
    else if (selectedPosition_ != ship->position || turn.flight().moved(ship->id))
    { selectedPosition_ = ship->position; route_.clear(); }
    if (selectedDock_ && (route_.empty() || route_.back() != selectedDock_->outpostCenter
        || lobby.colonyDraft()->boardState().tradeStations().contains(*selectedDock_))) selectedDock_.reset();
    const auto actions = context(lobby);
    const bool choosingDock = !flightReport_ && actions.movement && ship && ship->ownerPlayerId == lobby.localPlayerId()
        && ship->type == ShipType::Trade && !route_.empty() && visibleOutpost(*lobby.matchSetup(), route_.back());
    for (int i = 0; i < static_cast<int>(docks_.size()); ++i)
    {
        const bool available = choosingDock && !lobby.colonyDraft()->boardState().tradeStations().contains({route_.back(), i});
        docks_[i].setVisible(available);
        docks_[i].setText(std::string(selectedDock_ && selectedDock_->dockIndex == i ? "*Dock " : "Dock ") + std::to_string(i + 1));
    }
    undo_.setVisible(actions.movement && !route_.empty());
    clear_.setVisible(actions.movement && !route_.empty());
    deselect_.setVisible(selectedShip_ && !lobby.placementPending()); // Inspection utility.
    confirmMove_.setVisible(moveRejection(lobby).empty());
    stop_.setVisible(actions.movement && route_.empty() && ship && ship->ownerPlayerId == lobby.localPlayerId() && turn.flight().interrupted(ship->id)
        && FlightRules(topology(lobby), *lobby.matchSetup()).destinationRejection(*ship, ship->position, *lobby.colonyDraft()).empty());
    found_.setVisible(route_.empty() && foundingRejection(lobby).empty());
    if (flightReport_)
        for (auto* button : {&undo_, &clear_, &deselect_, &confirmMove_, &found_, &stop_}) button->setVisible(false);
    confirmMove_.setText(lobby.placementPending() ? "Waiting for host..." : selectedMove().stationDock ? "Dock & Establish Trade Station" : (ship && turn.flight().interrupted(ship->id) ? "Continue Flight" : "Confirm Movement"));
}
std::string TurnPanel::foundingRejection(const LanLobby& lobby) const
{
    if (lobby.placementPending()) return "Waiting for host confirmation...";
    if (!selectedShip_) return "Select a Colony Ship to inspect founding.";
    return lobby.turn()->foundingRejection(selectedShip_, lobby.localPlayerId(), *lobby.colonyDraft(),
        topology(lobby), *lobby.matchSetup());
}
std::string TurnPanel::moveRejection(const LanLobby& lobby) const
{
    if (lobby.placementPending()) return "Waiting for host...";
    if (!selectedShip_) return "Click a ship on the board to select it.";
    return lobby.turn()->moveRejection(selectedMove(), lobby.localPlayerId(), *lobby.colonyDraft(),
        topology(lobby), *lobby.matchSetup());
}
void TurnPanel::handleFlightBoardEvent(const SDL_Event& event, const LanLobby& lobby,
    const board::BoardTopology& topology, const BoardRenderer& camera, SDL_FRect viewport)
{
    shipPicker_.handleEvent(event, topology, camera, viewport);
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_RESIZED
        || event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE
        || event.type == SDL_EVENT_MOUSE_WHEEL
        || (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button != SDL_BUTTON_LEFT))
        pressedFlightNode_.reset();
    if (lobby.placementPending()) { pressedFlightNode_.reset(); return; }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
        pressedFlightNode_ = shipPicker_.hovered();
    if (event.type != SDL_EVENT_MOUSE_BUTTON_UP || event.button.button != SDL_BUTTON_LEFT) return;
    const auto pressed = pressedFlightNode_; pressedFlightNode_.reset();
    if (!pressed || pressed != shipPicker_.hovered()) return;
    const auto& state = *lobby.colonyDraft(); const auto& turn = *lobby.turn();
    const auto* selected = state.boardState().findShip(selectedShip_);
    const FlightRules rules(topology, *lobby.matchSetup());
    if (visibleOutpost(*lobby.matchSetup(), *pressed)) inspectedOutpost_ = *pressed;
    else inspectedOutpost_.reset();
    if (selected && selected->ownerPlayerId == lobby.localPlayerId() && context(lobby).movement && !turn.flight().moved(selectedShip_)
        && route_.size() < static_cast<std::size_t>(turn.remainingSpeed(selected->id, selected->ownerPlayerId))
        && rules.adjacent(route_.empty() ? selected->position : route_.back(), *pressed))
    {
        stationFeedback_ = 0; selectedDock_.reset(); route_.push_back(*pressed); return;
    }
    for (const auto& [id, ship] : state.boardState().ships())
        if (ship.position == *pressed && ship.ownerPlayerId == lobby.localPlayerId() && turn.flight().interrupted(id))
        { selectedShip_ = id; selectedPosition_ = ship.position; route_.clear(); return; }
    if (const auto* ship = state.boardState().shipAt(*pressed))
    {
        stationFeedback_ = 0; selectedDock_.reset(); selectedShip_ = ship->id; selectedPosition_ = ship->position; route_.clear();
    }
}
void TurnPanel::renderFlight(SDL_Renderer* renderer, const LanLobby& lobby) const
{
    const auto& turn = *lobby.turn(); const auto& flight = turn.flight(); const auto& state = *lobby.colonyDraft();
    SDL_SetRenderDrawColor(renderer, 225, 235, 250, 255);
    const auto name = [&](int id) {
        for (const auto& p : lobby.roster()) if (p.id == id) return p.name;
        return std::string("Unclaimed");
    };
    if (const auto* station = state.boardState().tradeStationFounding(stationFeedback_); station && !selectedShip_)
    {
        text(renderer, 425, "TRADE STATION ESTABLISHED!");
        text(renderer, 445, station->civilization + " outpost");
        int required = 1;
        for (const auto& [dock, prior] : state.boardState().tradeStations())
            if (prior.civilization == station->civilization && prior.foundingRevision < station->foundingRevision) ++required;
        text(renderer, 465, "Freight Pods: " + std::to_string(required) + " required / " + std::to_string(station->freightPodsAtFounding) + " owned");
        text(renderer, 485, "Transport returned to your supply.");
        text(renderer, 505, "Friendship marker: " + name(state.boardState().friendshipMarkers().at(station->civilization)));
        text(renderer, 525, "Your victory points: " + std::to_string(state.setupVictoryPoints(lobby.localPlayerId())));
        text(renderer, 550, "Friendship Card earned: " + station->civilization);
        text(renderer, 570, station->friendshipCard ? std::string(FriendshipCardRules::definition(*station->friendshipCard)->name) : "Choose the pending Friendship Card.");
        return;
    }
    if (flight.encounter == EncounterState::EncounterPending)
    {
        text(renderer, 425, "ENCOUNTER TRIGGERED");
        text(renderer, 445, "The black ball was revealed.");
        text(renderer, 465, "Base movement speed: 3");
        text(renderer, 480, std::string("Balls: ") + movementBallName(flight.result->first) + " + " + movementBallName(flight.result->second));
        text(renderer, 505, "Encounter cards are not implemented yet.");
        text(renderer, 530, "Pilot 1 must use the testing-only skip above.");
        return;
    }
    if (!flight.result)
    {
        text(renderer, 425, "FLIGHT - waiting for Pilot 1's mothership.");
        text(renderer, 450, turn.shakeRequired(state) ? "Both pilots share the base speed." : "No ships: you may finish without shaking.");
        return;
    }
    text(renderer, 421, std::string(movementBallName(flight.result->first)) + " + " + movementBallName(flight.result->second)
        + " | Base speed: " + std::to_string(flight.result->baseSpeed));
    const int pilot = turn.decisionPlayer();
    text(renderer, 436, "Pilot #" + std::to_string(pilot) + " Boosters: " + std::to_string(state.players().at(pilot).equipment[0])
        + " | Scientist +" + std::to_string(FriendshipCardRules::speedBonus(state.boardState(),pilot))
        + " | Speed: " + std::to_string(turn.flightSpeed(pilot)));
    std::string ships = "Ships:";
    for (const auto& [id, ship] : state.boardState().ships()) if (ship.ownerPlayerId == pilot)
        ships += " #" + std::to_string(id) + (flight.moved(id) ? " moved" : " ready");
    text(renderer, 451, ships);
    const auto* selected = state.boardState().findShip(selectedShip_);
    const auto center = !route_.empty() ? std::optional{route_.back()} : inspectedOutpost_;
    const auto* outpost = center ? visibleOutpost(*lobby.matchSetup(), *center) : nullptr;
    if (outpost)
    {
        const auto& board = state.boardState();
        text(renderer, 474, outpost->civilization + " | Stations: " + std::to_string(board.outpostStationCount(*center)) + " / 5");
        text(renderer, 489, "Freight Pods: " + std::to_string(requiredFreightPods(board, *center)) + " required / "
            + std::to_string(state.players().at(lobby.localPlayerId()).equipment[1]) + " owned");
        const auto markers = board.friendshipMarkers();
        text(renderer, 504, "Marker: " + (markers.contains(outpost->civilization) ? name(markers.at(outpost->civilization)) : "Unclaimed") + " (2 VP)");
        std::string owners;
        for (int i = 0; i < stationDockCount; ++i)
        {
            const auto station = board.tradeStations().find({*center, i});
            owners += std::to_string(i + 1) + ":" + (station == board.tradeStations().end() ? "free" : name(station->second.ship.ownerPlayerId).substr(0, 5)) + " ";
        }
        text(renderer, 519, owners);
        for (const auto& dock : docks_) dock.render(renderer);
        undo_.render(renderer); clear_.render(renderer); deselect_.render(renderer); confirmMove_.render(renderer);
        const auto reason = moveRejection(lobby);
        if (context(lobby).movement)
        {
            text(renderer, 635, reason.empty() ? "Ready to dock and establish a station." : reason.substr(0, 50));
            if (reason.size() > 50) text(renderer, 648, reason.substr(50, 50));
        }
        return;
    }
    if (selected)
    {
        text(renderer, 474, std::string(shipName(selected->type)) + " #" + std::to_string(selected->id)
            + " | Owner #" + std::to_string(selected->ownerPlayerId) + (flight.moved(selected->id) ? " | Moved" : ""));
        text(renderer, 489, "Movement spent: " + std::to_string(flight.spent(selected->id)) + " / "
            + std::to_string(turn.flightSpeed(selected->ownerPlayerId)) + (flight.moved(selected->id) ? " | Unused: " : " | Remaining: ")
            + std::to_string(turn.remainingSpeed(selected->id, selected->ownerPlayerId)));
        if (route_.empty() && turn.pendingFounding().contains(selectedShip_))
        {
            const auto* system = FlightRules(topology(lobby), *lobby.matchSetup()).colonySystem(selected->position);
            text(renderer, 504, "Planetary system: " + (system ? system->catalogId : std::string("Unknown")));
        }
        else text(renderer, 504, "Route: " + std::to_string(route_.size()) + " steps | Remaining: "
            + std::to_string(std::max(0, turn.remainingSpeed(selected->id, selected->ownerPlayerId) - static_cast<int>(route_.size()))));
    }
    const bool arrived = selected && turn.pendingFounding().contains(selectedShip_);
    const auto reason = arrived && route_.empty() ? foundingRejection(lobby) : moveRejection(lobby);
    SDL_SetRenderDrawColor(renderer, reason.empty() ? 135 : 255, reason.empty() ? 240 : 185, 150, 255);
    text(renderer, 521, reason.empty() ? (arrived ? "You may establish a colony here (free)." : "Legal destination - ready to confirm.") : reason.substr(0, 50));
    if (reason.size() > 50) text(renderer, 536, reason.substr(50, 50));
    const auto finishReason = turn.finishFlightRejection(state, topology(lobby), *lobby.matchSetup());
    if (selected && state.boardState().findShip(selectedShip_) && turn.pendingFounding().contains(selectedShip_))
        text(renderer, 550, turn.mustVacate(selectedShip_) ? "Found a colony or vacate if possible." : "If you wait: found or vacate next Flight.");
    else if (!finishReason.empty()) text(renderer, 550, finishReason.substr(0, 50));
    else if (selected && !route_.empty() && FlightRules(topology(lobby), *lobby.matchSetup()).colonySite(route_.back()))
        text(renderer, 550, "Confirm arrival to check colony founding.");
    stop_.render(renderer);
    undo_.render(renderer); clear_.render(renderer); deselect_.render(renderer); confirmMove_.render(renderer); found_.render(renderer);
    SDL_SetRenderDrawColor(renderer, 160, 230, 190, 255); text(renderer, 638, flight.interrupted(selectedShip_) ? "NEW SECTOR DISCOVERED - plan remaining movement" : feedback_.substr(0, 50));
}
void TurnPanel::renderRoute(SDL_Renderer* renderer, const LanLobby& lobby, const BoardRenderer& camera, SDL_FRect viewport) const
{
    const auto* ship = lobby.colonyDraft()->boardState().findShip(selectedShip_);
    if (!ship) return;
    SDL_Rect previous; const bool clipped = SDL_RenderClipEnabled(renderer); SDL_GetRenderClipRect(renderer, &previous);
    const SDL_Rect clip{static_cast<int>(viewport.x), static_cast<int>(viewport.y), static_cast<int>(viewport.w), static_cast<int>(viewport.h)};
    SDL_SetRenderClipRect(renderer, &clip);
    const auto point = [&](board::VertexCoord node) { return camera.toScreen(BoardRenderer::world(node), viewport); };
    const auto mark = [&](board::VertexCoord node, float radius, SDL_Color color) {
        const auto p = point(node);
        const SDL_FRect box{static_cast<float>(p.x) - radius, static_cast<float>(p.y) - radius, radius * 2, radius * 2};
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a); SDL_RenderRect(renderer, &box);
    };
    const FlightRules rules(topology(lobby), *lobby.matchSetup());
    const auto& turn = *lobby.turn();
    mark(ship->position, 17, {255, 220, 80, 255});
    if (turn.decisionPlayer() == lobby.localPlayerId() && ship->ownerPlayerId == lobby.localPlayerId()
        && turn.flight().result && turn.flight().encounter != EncounterState::EncounterPending
        && !turn.flight().moved(ship->id) && route_.size() < static_cast<std::size_t>(turn.remainingSpeed(ship->id, ship->ownerPlayerId)))
        for (auto next : rules.nextSteps(route_.empty() ? ship->position : route_.back()))
        {
            bool endpoint = rules.destinationRejection(*ship, next, *lobby.colonyDraft()).empty();
            if (visibleOutpost(*lobby.matchSetup(), next))
                for (int dock = 0; dock < stationDockCount; ++dock)
                    endpoint = endpoint || rules.destinationRejection(*ship, next, *lobby.colonyDraft(), TradeStationDock{next, dock}).empty();
            const bool legal = endpoint
                && !(turn.mustVacate(ship->id) && next == ship->position);
            mark(next, 7, legal ? SDL_Color{95,230,175,255} : SDL_Color{255,130,110,255});
        }
    auto from = ship->position; int step = 0;
    for (auto node : route_)
    {
        const auto a = point(from), b = point(node);
        SDL_SetRenderDrawColor(renderer, 255, 220, 80, 255);
        SDL_RenderLine(renderer, static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(b.x), static_cast<float>(b.y));
        const auto label = std::to_string(++step);
        SDL_RenderDebugText(renderer, static_cast<float>(b.x) + 8, static_cast<float>(b.y) - 12, label.c_str());
        from = node;
    }
    if (!route_.empty()) mark(route_.back(), 12, moveRejection(lobby).empty() ? SDL_Color{100,255,160,255} : SDL_Color{255,100,100,255});
    SDL_SetRenderClipRect(renderer, clipped ? &previous : nullptr);
}
