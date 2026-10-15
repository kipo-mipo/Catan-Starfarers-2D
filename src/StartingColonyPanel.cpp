#include "StartingColonyPanel.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace
{
void ring(SDL_Renderer* renderer, BoardPoint center, float radius, SDL_Color color)
{
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    std::array<SDL_FPoint, 25> points;
    for (int i = 0; i <= 24; ++i)
    {
        const double angle = i * 6.283185307179586 / 24;
        points[i] = {static_cast<float>(center.x + radius * std::cos(angle)),
                     static_cast<float>(center.y + radius * std::sin(angle))};
    }
    SDL_RenderLines(renderer, points.data(), static_cast<int>(points.size()));
}
void text(SDL_Renderer* renderer, float y, const std::string& value)
{
    SDL_RenderDebugText(renderer, 80, y, value.c_str());
}
}
bool StartingColonyPanel::canPlace(const LanLobby& lobby) const
{
    return lobby.colonyDraft() && picker_.selected() && !lobby.placementPending()
        && lobby.colonyDraft()->rejection(lobby.localPlayerId(), *picker_.selected()).empty();
}
void StartingColonyPanel::handleEvent(const SDL_Event& event, LanLobby& lobby,
    const board::BoardTopology& topology, const BoardRenderer& camera, SDL_FRect viewport)
{
    picker_.handleEvent(event, topology, camera, viewport);
    const bool confirm = placeButton_.handleEvent(event);
    if (confirm && canPlace(lobby))
    {
        const auto node = *picker_.selected();
        if (lobby.requestColony(node)) submitted_ = node;
        update(lobby);
    }
    placeButton_.setColors(canPlace(lobby) ? ButtonColors{} : ButtonColors{
        {48, 48, 58, 255}, {48, 48, 58, 255}, {150, 150, 160, 255}});
}
void StartingColonyPanel::update(const LanLobby& lobby)
{
    if (submitted_ && lobby.colonyDraft())
    {
        const auto& colonies = lobby.colonyDraft()->boardState().colonies();
        const auto found = colonies.find(*submitted_);
        if (found != colonies.end() && found->second.ownerPlayerId == lobby.localPlayerId())
        { if (picker_.selected() == submitted_) picker_.clearSelection(); submitted_.reset(); }
        else if (!lobby.placementPending()) submitted_.reset();
    }
    placeButton_.setColors(canPlace(lobby) ? ButtonColors{} : ButtonColors{
        {48, 48, 58, 255}, {48, 48, 58, 255}, {150, 150, 160, 255}});
    placeButton_.setText(lobby.placementPending() ? "Waiting for Host..." : "Place Colony");
}
void StartingColonyPanel::reset()
{
    picker_.reset(); submitted_.reset();
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST; placeButton_.handleEvent(lost);
}
void StartingColonyPanel::render(SDL_Renderer* renderer, const LanLobby& lobby,
    const BoardRenderer& camera, SDL_FRect viewport) const
{
    if (!lobby.colonyDraft()) return;
    const auto& draft = *lobby.colonyDraft();
    const auto roster = lobby.roster();
    const auto name = [&](int id) {
        const auto found = std::find_if(roster.begin(), roster.end(), [id](const auto& p) { return p.id == id; });
        return found == roster.end() ? std::string("Unknown") : found->name;
    };
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    text(renderer, 115, draft.complete() ? "STARTING COLONIES COMPLETE" : "STARTING COLONY PLACEMENT");
    if (draft.complete())
    {
        text(renderer, 140, "All players placed their starting colonies.");
        text(renderer, 160, "Next phase: Choose Starting Spaceport");
        text(renderer, 180, "(Not implemented yet)");
    }
    else
    {
        text(renderer, 140, "Round " + std::to_string(draft.round()) + " of " + std::to_string(draft.plan().roundsPerPlayer));
        text(renderer, 160, "Current player: " + name(draft.activePlayer()));
        text(renderer, 180, draft.activePlayer() == lobby.localPlayerId() ? "Your turn! Select a highlighted node." : "Waiting for the current player to place.");
    }
    text(renderer, 205, "Your colonies: " + std::to_string(draft.boardState().colonyCount(lobby.localPlayerId()))
        + " / " + std::to_string(draft.plan().roundsPerPlayer) + " | Total: "
        + std::to_string(draft.completedPlacements()) + " / " + std::to_string(draft.plan().totalPlacements));
    std::string order = "Order (alternates):";
    for (int id : draft.order()) order += " " + std::to_string(id);
    text(renderer, 225, order);
    // Compact ID/name key makes the actual synchronized order visible for six players too.
    for (std::size_t i = 0; i < roster.size(); ++i)
    {
        const auto& player = roster[i];
        SDL_SetRenderDrawColor(renderer, player.color.r, player.color.g, player.color.b, 255);
        const bool local = player.id == lobby.localPlayerId();
        const auto label = std::to_string(player.id) + ":" + player.name.substr(0, local ? 13 : 19)
            + (local ? " (You)" : "");
        SDL_RenderDebugText(renderer, 80 + static_cast<float>(i % 2) * 208, 245 + static_cast<float>(i / 2) * 16, label.c_str());
    }
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    if (picker_.selected())
    {
        const auto node = *picker_.selected();
        text(renderer, 300, "Selected node: (" + std::to_string(node.x) + ", " + std::to_string(node.y) + ")");
        const auto occupied = draft.boardState().colonies().find(node);
        std::string description;
        if (occupied != draft.boardState().colonies().end()) description = "Occupied by " + name(occupied->second.ownerPlayerId);
        else if (draft.isCenter(node)) description = "Planetary sector center - unavailable";
        else if (draft.closedStartingSite(node)) description = "Unused starting site - closed";
        else if (draft.isSite(node)) description = "Available starting colony site";
        else description = "Ordinary node - not a starting colony site";
        const SDL_Color status = draft.isCenter(node) ? SDL_Color{255, 170, 155, 255}
            : occupied != draft.boardState().colonies().end() ? SDL_Color{255, 210, 65, 255}
            : draft.isSite(node) && !draft.complete() ? SDL_Color{97, 221, 163, 255}
            : SDL_Color{170, 180, 195, 255};
        SDL_SetRenderDrawColor(renderer, status.r, status.g, status.b, status.a);
        text(renderer, 320, description);
    }
    else text(renderer, 300, "Select a node to inspect it.");
    SDL_SetRenderDrawColor(renderer, 255, 170, 155, 255);
    text(renderer, 342, lobby.placementError().substr(0, 50));
    if (!draft.complete()) placeButton_.render(renderer);

    SDL_Rect previous{}; const bool clipped = SDL_RenderClipEnabled(renderer);
    SDL_GetRenderClipRect(renderer, &previous);
    const SDL_Rect clip{static_cast<int>(viewport.x), static_cast<int>(viewport.y), static_cast<int>(viewport.w), static_cast<int>(viewport.h)};
    SDL_SetRenderClipRect(renderer, &clip);
    const auto point = [&](board::VertexCoord node) { return camera.toScreen(BoardRenderer::world(node), viewport); };
    for (auto node : draft.plan().sites)
        if (!draft.boardState().occupied(node))
            ring(renderer, point(node), 5, draft.complete() ? SDL_Color{100, 100, 110, 255} : SDL_Color{97, 221, 163, 255});
    for (const auto& [node, settlement] : draft.boardState().colonies())
    {
        const auto owner = std::find_if(roster.begin(), roster.end(), [&](const auto& p) { return p.id == settlement.ownerPlayerId; });
        if (owner == roster.end()) continue;
        const auto p = point(node);
        // Square settlement silhouette differs from circular planets and number discs.
        SDL_FRect backing{static_cast<float>(p.x) - 8, static_cast<float>(p.y) - 8, 16, 16};
        SDL_SetRenderDrawColor(renderer, 8, 12, 20, 255); SDL_RenderFillRect(renderer, &backing);
        SDL_FRect fill{backing.x + 2, backing.y + 2, 12, 12};
        SDL_SetRenderDrawColor(renderer, owner->color.r, owner->color.g, owner->color.b, 255); SDL_RenderFillRect(renderer, &fill);
        SDL_SetRenderDrawColor(renderer, 245, 245, 250, 255); SDL_RenderRect(renderer, &backing);
    }
    if (picker_.hovered()) ring(renderer, point(*picker_.hovered()), 10, {255, 255, 255, 255});
    if (picker_.selected())
    {
        ring(renderer, point(*picker_.selected()), 13, {255, 210, 65, 255});
        ring(renderer, point(*picker_.selected()), 15, {255, 210, 65, 255});
    }
    SDL_SetRenderClipRect(renderer, clipped ? &previous : nullptr);
}
