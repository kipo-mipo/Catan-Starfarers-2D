#include "TurnPanel.hpp"
#include <algorithm>

namespace
{
void text(SDL_Renderer* r, float y, const std::string& value) { SDL_RenderDebugText(r, 80, y, value.c_str()); }
}
bool TurnPanel::selectingFlight(const LanLobby& lobby) const
{ return lobby.turn() && lobby.turn()->phase() == TurnPhase::Flight; }
void TurnPanel::updateFlight(const LanLobby& lobby)
{
    const auto& turn = *lobby.turn();
    const bool entering = selectingFlight(lobby) && !inFlight_;
    if (!selectingFlight(lobby) || entering || flightMatch_ != lobby.matchId() || flightTurn_ != turn.turnNumber()
        || flightPilot_ != turn.decisionPlayer())
    {
        selectedShip_ = 0; selectedPosition_.reset(); route_.clear(); pressedFlightNode_.reset();
        flightReport_ = false;
        if (selectingFlight(lobby)) shipPicker_.reset();
        flightMatch_ = lobby.matchId(); flightTurn_ = turn.turnNumber(); flightPilot_ = turn.decisionPlayer();
    }
    if (entering) feedback_.clear();
    inFlight_ = selectingFlight(lobby);
    if (!selectingFlight(lobby))
    {
        for (auto* button : {&undo_, &clear_, &deselect_, &confirmMove_, &found_}) button->setVisible(false);
        return;
    }
    const auto* ship = lobby.colonyDraft()->boardState().findShip(selectedShip_);
    if (!ship) { selectedShip_ = 0; selectedPosition_.reset(); route_.clear(); }
    else if (selectedPosition_ != ship->position || turn.flight().moved(ship->id))
    { selectedPosition_ = ship->position; route_.clear(); }
    const auto actions = context(lobby);
    undo_.setVisible(actions.movement && !route_.empty());
    clear_.setVisible(actions.movement && !route_.empty());
    deselect_.setVisible(selectedShip_ && !lobby.placementPending()); // Inspection utility.
    confirmMove_.setVisible(moveRejection(lobby).empty());
    found_.setVisible(route_.empty() && foundingRejection(lobby).empty());
    if (flightReport_)
        for (auto* button : {&undo_, &clear_, &deselect_, &confirmMove_, &found_}) button->setVisible(false);
    confirmMove_.setText(lobby.placementPending() ? "Waiting for host..." : "Confirm Movement");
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
    return lobby.turn()->moveRejection({selectedShip_, route_}, lobby.localPlayerId(), *lobby.colonyDraft(),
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
    if (selected && selected->ownerPlayerId == lobby.localPlayerId() && context(lobby).movement && !turn.flight().moved(selectedShip_)
        && route_.size() < static_cast<std::size_t>(turn.flightSpeed(selected->ownerPlayerId))
        && rules.adjacent(route_.empty() ? selected->position : route_.back(), *pressed))
    {
        route_.push_back(*pressed); return;
    }
    if (const auto* ship = state.boardState().shipAt(*pressed))
    {
        selectedShip_ = ship->id; selectedPosition_ = ship->position; route_.clear();
    }
}
void TurnPanel::renderFlight(SDL_Renderer* renderer, const LanLobby& lobby) const
{
    const auto& turn = *lobby.turn(); const auto& flight = turn.flight(); const auto& state = *lobby.colonyDraft();
    SDL_SetRenderDrawColor(renderer, 225, 235, 250, 255);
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
        + " | Ship speed: " + std::to_string(turn.flightSpeed(pilot)));
    std::string ships = "Ships:";
    for (const auto& [id, ship] : state.boardState().ships()) if (ship.ownerPlayerId == pilot)
        ships += " #" + std::to_string(id) + (flight.moved(id) ? " moved" : " ready");
    text(renderer, 451, ships);
    const auto* selected = state.boardState().findShip(selectedShip_);
    if (selected)
    {
        text(renderer, 474, std::string(shipName(selected->type)) + " #" + std::to_string(selected->id)
            + " | Owner #" + std::to_string(selected->ownerPlayerId) + (flight.moved(selected->id) ? " | Moved" : ""));
        text(renderer, 489, "Current node: (" + std::to_string(selected->position.x) + ", " + std::to_string(selected->position.y) + ")");
        if (route_.empty() && turn.pendingFounding().contains(selectedShip_))
        {
            const auto* system = FlightRules(topology(lobby), *lobby.matchSetup()).colonySystem(selected->position);
            text(renderer, 504, "Planetary system: " + (system ? system->catalogId : std::string("Unknown")));
        }
        else text(renderer, 504, "Route: " + std::to_string(route_.size()) + " steps | Remaining: "
            + std::to_string(std::max(0, turn.flightSpeed(selected->ownerPlayerId) - static_cast<int>(route_.size()))));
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
    undo_.render(renderer); clear_.render(renderer); deselect_.render(renderer); confirmMove_.render(renderer); found_.render(renderer);
    SDL_SetRenderDrawColor(renderer, 160, 230, 190, 255); text(renderer, 638, feedback_.substr(0, 50));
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
        && !turn.flight().moved(ship->id) && route_.size() < static_cast<std::size_t>(turn.flightSpeed(ship->ownerPlayerId)))
        for (auto next : rules.nextSteps(route_.empty() ? ship->position : route_.back()))
        {
            const bool legal = rules.destinationRejection(*ship, next, *lobby.colonyDraft()).empty()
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
