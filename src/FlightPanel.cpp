#include "TurnPanel.hpp"
#include "MatchUI.hpp"
#include "TradeStationRules.hpp"
#include <algorithm>

ShipMoveRequest TurnPanel::selectedMove() const
{
    const auto dock = !route_.empty() && selectedDock_ && selectedDock_->outpostCenter == route_.back() ? selectedDock_ : std::nullopt;
    return {selectedShip_, route_, dock};
}
bool TurnPanel::selectingFlight(const LanLobby& lobby) const
{ return lobby.turn() && lobby.turn()->phase() == TurnPhase::Flight && !lobby.turn()->encounter().active() && !friendshipPanel(lobby); }
void TurnPanel::updateFlight(const LanLobby& lobby)
{
    const auto& turn = *lobby.turn();
    const bool entering = selectingFlight(lobby) && !inFlight_;
    if (!selectingFlight(lobby) || entering || flightMatch_ != lobby.matchId() || flightTurn_ != turn.turnNumber()
        || flightPilot_ != turn.decisionPlayer())
    {
        selectedShip_ = 0; selectedPosition_.reset(); route_.clear(); pressedFlightNode_.reset();
        selectedDock_.reset(); plannedShip_=0; routes_.clear();
        if (selectingFlight(lobby)) shipPicker_.reset();
        flightMatch_ = lobby.matchId(); flightTurn_ = turn.turnNumber(); flightPilot_ = turn.decisionPlayer();
    }
    if (entering) feedback_.clear();
    inFlight_ = selectingFlight(lobby);
    if (!selectingFlight(lobby))
    {
        for (auto* button : {&confirmMove_, &found_, &stop_}) button->setVisible(false);
        return;
    }
    const auto* ship = lobby.colonyDraft()->boardState().findShip(selectedShip_);
    if (!ship) { selectedShip_ = 0; selectedPosition_.reset(); route_.clear(); }
    else if (selectedPosition_ != ship->position || turn.flight().moved(ship->id))
    { selectedPosition_ = ship->position; route_.clear(); }
    if (selectedDock_ && (route_.empty() || route_.back() != selectedDock_->outpostCenter
        || lobby.colonyDraft()->boardState().tradeStations().contains(*selectedDock_))) selectedDock_.reset();
    const auto actions = context(lobby);
    const auto& state=*lobby.colonyDraft();
    if (plannedShip_!=selectedShip_ || plannedRevision_!=state.revision())
    {
        plannedShip_=selectedShip_;
        plannedRevision_=state.revision();
        routes_.clear();
        route_.clear();
        selectedDock_.reset();
        const auto& view=*lobby.matchSetup();
        if (ship && turn.movementRejection(ship->id,lobby.localPlayerId(),state,topology(lobby),view).empty())
            routes_=FlightRules(topology(lobby),view).routes(*ship,turn.remainingSpeed(ship->id,ship->ownerPlayerId),state);
    }
    confirmMove_.setVisible(moveRejection(lobby).empty());
    stop_.setVisible(actions.movement && route_.empty() && ship && ship->ownerPlayerId == lobby.localPlayerId() && turn.flight().interrupted(ship->id)
        && FlightRules(topology(lobby), *lobby.matchSetup()).destinationRejection(*ship, ship->position, *lobby.colonyDraft()).empty());
    found_.setVisible(route_.empty() && foundingRejection(lobby).empty());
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
    if ((event.type == SDL_EVENT_MOUSE_MOTION && !shipPicker_.hovered())
        || event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_RESIZED
        || event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE
        || event.type == SDL_EVENT_MOUSE_WHEEL
        || (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button != SDL_BUTTON_LEFT))
        pressedFlightNode_.reset();
    if (lobby.placementPending()) { pressedFlightNode_.reset(); return; }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
        pressedFlightNode_ = shipPicker_.hovered();
    if (event.type != SDL_EVENT_MOUSE_BUTTON_UP || event.button.button != SDL_BUTTON_LEFT) return;
    const auto pressed = pressedFlightNode_; pressedFlightNode_.reset();
    if (pressed != shipPicker_.hovered() || !context(lobby).movement) return;
    route_.clear();
    selectedDock_.reset();
    const auto& state = *lobby.colonyDraft();
    if (!pressed) { selectedShip_=0; selectedPosition_.reset(); return; }
    // An interrupted ship can share an intersection with another piece.
    for (const auto& [id,ship] : state.boardState().ships())
        if (ship.position==*pressed && ship.ownerPlayerId==lobby.localPlayerId() && lobby.turn()->flight().interrupted(id))
        { selectedShip_=id; selectedPosition_=ship.position; return; }
    if (const auto* ship=state.boardState().shipAt(*pressed); ship && ship->ownerPlayerId==lobby.localPlayerId())
    {
        selectedShip_=ship->id;
        selectedPosition_=ship->position;
    }
    else if (const auto it=routes_.find(*pressed); it!=routes_.end())
    {
        route_=it->second.path;
        selectedDock_=it->second.stationDock;
    }
}
void TurnPanel::renderRoute(SDL_Renderer* renderer, const LanLobby& lobby, const BoardRenderer& camera, SDL_FRect viewport, double seconds) const
{
    const auto* ship = lobby.colonyDraft()->boardState().findShip(selectedShip_);
    if (!ship) return;
    ui::Clip clip(renderer,viewport);
    const auto point = [&](board::VertexCoord node) { return camera.toScreen(BoardRenderer::world(node), viewport); };
    const auto mark = [&](board::VertexCoord node, float radius, SDL_Color color) {
        const auto p = point(node);
        const SDL_FRect box{static_cast<float>(p.x) - radius, static_cast<float>(p.y) - radius, radius * 2, radius * 2};
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a); SDL_RenderRect(renderer, &box);
    };
    mark(ship->position,17,ui::gold);
    if (context(lobby).movement)
        for (const auto& [node,move] : routes_)
        {
            if (!route_.empty() && node==route_.back()) continue;
            if (move.stationDock) mark(node,8,ui::gold);
            else BoardPresentation::marker(renderer,point(node),5,seconds);
        }
    auto from = ship->position; int step = 0;
    for (auto node : route_)
    {
        const auto a = point(from), b = point(node);
        SDL_SetRenderDrawColor(renderer, 255, 220, 80, 255);
        for (int dx=-1;dx<=1;++dx)
            SDL_RenderLine(renderer,float(a.x)+dx,float(a.y),float(b.x)+dx,float(b.y));
        const auto label = std::to_string(++step);
        const SDL_FRect badge{float(b.x)-8,float(b.y)-8,16,16};
        ui::box(renderer,badge,ui::navy,ui::gold);
        ui::text(renderer,badge,label,14,ui::gold,ui::Align::Center);
        from = node;
    }
    if (!route_.empty()) mark(route_.back(), 12, moveRejection(lobby).empty() ? ui::gold : SDL_Color{255,100,100,255});
}
