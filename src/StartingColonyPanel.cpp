#include "StartingColonyPanel.hpp"
#include "GameRules.hpp"
#include "LocalActionContext.hpp"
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
std::string StartingColonyPanel::selectionRejection(const LanLobby& lobby) const
{
    if (!lobby.colonyDraft()) return "Setup is unavailable.";
    if (lobby.placementPending()) return "Waiting for host approval...";
    if (!picker_.selected()) return "Select a highlighted board node.";
    const auto& draft = *lobby.colonyDraft();
    const int id = lobby.localPlayerId();
    switch (draft.phase())
    {
    case MatchSetupPhase::StartingColonies: return draft.rejection(id, *picker_.selected());
    case MatchSetupPhase::StartingSpaceports: return draft.spaceportRejection(id, *picker_.selected());
    case MatchSetupPhase::StartingShips: return draft.shipRejection(id, shipType_, *picker_.selected());
    default: return "Board selection is for inspection only.";
    }
}
bool StartingColonyPanel::canConfirm(const LanLobby& lobby) const
{
    return selectionRejection(lobby).empty();
}
void StartingColonyPanel::handleEvent(const SDL_Event& event, LanLobby& lobby,
    const board::BoardTopology& topology, const BoardRenderer& camera, SDL_FRect viewport)
{
    if (!lobby.colonyDraft()) return;
    update(lobby);
    picker_.handleEvent(event, topology, camera, viewport);
    const auto phase = lobby.colonyDraft()->phase();
    if (phase == MatchSetupPhase::StartingShips)
    {
        if (colonyShipButton_.handleEvent(event) && !lobby.placementPending()) shipType_ = ShipType::Colony;
        if (tradeShipButton_.handleEvent(event) && !lobby.placementPending()) shipType_ = ShipType::Trade;
    }
    if (phase == MatchSetupPhase::StartingMothershipUpgrades)
    {
        for (int type = 0; type < 3; ++type)
            if (bonusButtons_[type].handleEvent(event) && !lobby.placementPending()
                && lobby.colonyDraft()->bonusRejection(lobby.localPlayerId(), static_cast<ShipUpgrade>(type)).empty())
                lobby.requestStartingBonus(static_cast<ShipUpgrade>(type));
        if (skipButton_.handleEvent(event) && !lobby.placementPending()
            && lobby.colonyDraft()->bonusRejection(lobby.localPlayerId(), std::nullopt).empty()) lobby.requestSkipBonus();
    }
    if (placeButton_.handleEvent(event) && canConfirm(lobby))
    {
        const auto node = *picker_.selected();
        const auto revision = lobby.colonyDraft()->revision();
        const bool accepted = phase == MatchSetupPhase::StartingSpaceports ? lobby.requestStartingSpaceport(node)
            : phase == MatchSetupPhase::StartingShips ? lobby.requestStartingShip(shipType_, node) : lobby.requestColony(node);
        if (accepted) { submitted_ = node; submittedRevision_ = revision; }
    }
    update(lobby);
}
void StartingColonyPanel::update(const LanLobby& lobby)
{
    if (!lobby.colonyDraft()) return;
    const auto& draft = *lobby.colonyDraft();
    if (submitted_)
    {
        if (draft.revision() > submittedRevision_)
        { if (picker_.selected() == submitted_) picker_.clearSelection(); submitted_.reset(); }
        else if (!lobby.placementPending()) submitted_.reset();
    }
    const auto actions = LocalActionContext::query(draft, lobby.turn() ? &*lobby.turn() : nullptr,
        lobby.localPlayerId(), lobby.placementPending());
    placeButton_.setVisible(actions.setupPlacement && canConfirm(lobby));
    placeButton_.setText(lobby.placementPending() ? "Waiting for host..."
        : draft.phase() == MatchSetupPhase::StartingSpaceports ? "Upgrade to Spaceport"
        : draft.phase() == MatchSetupPhase::StartingShips ? "Deploy Starting Ship" : "Place Colony");
    colonyShipButton_.setText(shipType_ == ShipType::Colony ? "[Colony Ship]" : "Colony Ship");
    tradeShipButton_.setText(shipType_ == ShipType::Trade ? "[Trade Ship]" : "Trade Ship");
    colonyShipButton_.setVisible(actions.setupShips && shipStockRejection(ShipType::Colony, draft.boardState(), lobby.localPlayerId()).empty());
    tradeShipButton_.setVisible(actions.setupShips && shipStockRejection(ShipType::Trade, draft.boardState(), lobby.localPlayerId()).empty());
    const char* names[]{"Booster", "Freight Pod", "Cannon"};
    for (int type = 0; type < 3; ++type)
    {
        bonusButtons_[type].setText(std::string("Choose ") + names[type] + " (" + std::to_string(draft.bonusPool()[type]) + " left)");
        bonusButtons_[type].setVisible(actions.setupBonus
            && draft.bonusRejection(lobby.localPlayerId(), static_cast<ShipUpgrade>(type)).empty());
    }
    skipButton_.setVisible(actions.setupBonus && draft.bonusRejection(lobby.localPlayerId(), std::nullopt).empty());
}
void StartingColonyPanel::reset()
{
    picker_.reset(); submitted_.reset(); shipType_ = ShipType::Colony;
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    placeButton_.handleEvent(lost); colonyShipButton_.handleEvent(lost); tradeShipButton_.handleEvent(lost);
    for (auto& button : bonusButtons_) button.handleEvent(lost);
    skipButton_.handleEvent(lost);
}
void StartingColonyPanel::render(SDL_Renderer* renderer, const LanLobby& lobby,
    const BoardRenderer& camera, SDL_FRect viewport, bool showInspection) const
{
    if (!lobby.colonyDraft()) return;
    const auto& draft = *lobby.colonyDraft();
    const auto roster = lobby.roster();
    const auto name = [&](int id) {
        const auto found = std::find_if(roster.begin(), roster.end(), [id](const auto& p) { return p.id == id; });
        return found == roster.end() ? std::string("Unknown") : found->name;
    };
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    const bool ports = draft.phase() == MatchSetupPhase::StartingSpaceports;
    const bool ships = draft.phase() == MatchSetupPhase::StartingShips;
    const bool bonuses = draft.phase() == MatchSetupPhase::StartingMothershipUpgrades;
    const bool finished = draft.phase() == MatchSetupPhase::ReadyForFirstTurn;
    const int local = lobby.localPlayerId();
    const auto& player = draft.players().at(local);
    const auto equipment = "Boosters " + std::to_string(player.equipment[0]) + "/6  Cannons "
        + std::to_string(player.equipment[2]) + "/6  Pods " + std::to_string(player.equipment[1]) + "/5";
    if (finished && !lobby.turn())
    {
        text(renderer, 115, "SETUP COMPLETE - READY FOR FIRST TURN");
        text(renderer, 130, "Starting player: " + name(draft.startingPlayer()));
        text(renderer, 145, "Waiting for the synchronized turn state.");
        text(renderer, 160, "Yours: " + std::to_string(draft.boardState().colonyCount(local)) + " colonies, 1 spaceport");
        for (const auto& [id, ship] : draft.boardState().ships())
            if (ship.ownerPlayerId == local) text(renderer, 175, ship.type == ShipType::Colony ? "Your ship: Colony Ship" : "Your ship: Trade Ship");
        text(renderer, 190, equipment);
        text(renderer, 205, "Fame medals: " + std::to_string(player.fameMedalPieces)
            + "   Victory points: " + std::to_string(draft.setupVictoryPoints(local)));
        text(renderer, 220, "YOUR RESOURCES");
        if (const auto* hand = draft.privateHand(local))
        {
            const char* names[]{"Ore", "Fuel", "Carbon", "Food", "Goods"};
            for (int type = 0; type < 5; ++type) text(renderer, 235.0f + type * 14.0f, std::string(names[type]) + "  " + std::to_string((*hand)[type]));
            text(renderer, 305, "Total cards: " + std::to_string(handSize(*hand)));
        }
        text(renderer, 320, "PUBLIC: Name       B/P/C  Cards Fame VP");
        for (std::size_t i = 0; i < roster.size(); ++i)
        {
            const auto& identity = roster[i]; const auto& p = draft.players().at(identity.id);
            auto label = identity.name.substr(0, 13); label.resize(14, ' ');
            label += std::to_string(p.equipment[0]) + "/" + std::to_string(p.equipment[1]) + "/" + std::to_string(p.equipment[2])
                + "    " + std::to_string(p.resourceCount) + "    " + std::to_string(p.fameMedalPieces)
                + "   " + std::to_string(draft.setupVictoryPoints(identity.id));
            SDL_SetRenderDrawColor(renderer, identity.color.r, identity.color.g, identity.color.b, 255);
            text(renderer, 334.0f + static_cast<float>(i) * 14, label);
        }
    }
    else if (!finished)
    {
        text(renderer, 115, ports ? "STARTING SPACEPORT SELECTION" : ships ? "STARTING SHIPS"
            : bonuses ? "STARTING MOTHERSHIP UPGRADES" : "STARTING COLONY PLACEMENT");
        text(renderer, 140, "Current player: " + name(draft.activePlayer()));
        std::string order = "Order:"; for (int id : draft.order()) order += " " + std::to_string(id);
        text(renderer, 156, order + (draft.complete() ? "" : " (snake draft)"));
        text(renderer, 174, "Yours: " + std::to_string(draft.boardState().colonyCount(local)) + " colonies, "
            + std::to_string(draft.boardState().spaceportCount(local)) + " ports | " + std::to_string(draft.setupVictoryPoints(local)) + " VP");
        if (bonuses)
        {
            text(renderer, 194, equipment);
            text(renderer, 210, "Bonus is additional to configured equipment.");
            text(renderer, 226, "Chosen: " + std::to_string(draft.resolvedBonuses()) + " / " + std::to_string(draft.order().size()));
            for (const auto& button : bonusButtons_) button.render(renderer);
            skipButton_.render(renderer);
            SDL_SetRenderDrawColor(renderer, 255, 210, 150, 255);
            text(renderer, 396, lobby.placementPending() ? "Waiting for host..."
                : draft.bonusRejection(local, std::nullopt).empty() ? "Skip allowed: no remaining bonus fits your caps."
                : draft.activePlayer() != local ? ""
                : "Only available bonuses are shown.");
        }
        else
        {
            for (std::size_t i = 0; i < roster.size(); ++i)
            {
                const auto& p = roster[i];
                SDL_SetRenderDrawColor(renderer, p.color.r, p.color.g, p.color.b, 255);
                const auto label = std::to_string(p.id) + ":" + p.name.substr(0, 16) + (p.id == local ? " *" : "");
                SDL_RenderDebugText(renderer, 80 + static_cast<float>(i % 2) * 208, 195 + static_cast<float>(i / 2) * 14, label.c_str());
            }
            SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
            if (ships)
            {
                colonyShipButton_.render(renderer); tradeShipButton_.render(renderer);
                text(renderer, 286, shipType_ == ShipType::Colony ? "Selected type: Colony Ship (free)" : "Selected type: Trade Ship (free)");
            }
            else text(renderer, 260, ports ? "Select one of your colonies to upgrade."
                : "Round " + std::to_string(draft.round()) + " / " + std::to_string(draft.plan().roundsPerPlayer));
            if (picker_.selected()) text(renderer, 302, "Selected node: (" + std::to_string(picker_.selected()->x)
                + ", " + std::to_string(picker_.selected()->y) + ")");
            else text(renderer, 302, "Select a highlighted node.");
            const auto reason = selectionRejection(lobby);
            SDL_SetRenderDrawColor(renderer, reason.empty() ? 97 : 255, reason.empty() ? 221 : 170, 155, 255);
            // Two lines keep actionable custom-map errors readable in this fixed panel.
            text(renderer, 318, reason.empty() ? "Ready to confirm." : reason.substr(0, 50));
            if (reason.size() > 50) text(renderer, 330, reason.substr(50, 50));
            text(renderer, 345, lobby.placementError().substr(0, 50));
            placeButton_.render(renderer);
        }
        if (draft.activePlayer() != local || lobby.placementPending())
        {
            SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
            const auto actions = LocalActionContext::query(draft, nullptr, local, lobby.placementPending());
            const auto message = actions.message(name(actions.decisionPlayer), local);
            text(renderer, 366, message.substr(0, 50));
            if (message.size() > 50) text(renderer, 380, message.substr(50, 50));
        }
    }

    SDL_Rect previous{}; const bool clipped = SDL_RenderClipEnabled(renderer);
    SDL_GetRenderClipRect(renderer, &previous);
    const SDL_Rect clip{static_cast<int>(viewport.x), static_cast<int>(viewport.y), static_cast<int>(viewport.w), static_cast<int>(viewport.h)};
    SDL_SetRenderClipRect(renderer, &clip);
    const auto point = [&](board::VertexCoord node) { return camera.toScreen(BoardRenderer::world(node), viewport); };
    for (auto node : draft.plan().sites)
        if (!draft.boardState().occupied(node))
            ring(renderer, point(node), 5, draft.complete() ? SDL_Color{100, 100, 110, 255} : SDL_Color{97, 221, 163, 255});
    for (const auto& [node, settlement] : draft.boardState().settlements())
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
        if (settlement.type == SettlementType::Spaceport)
        {
            // A white diamond around the square identifies type independently of owner color.
            const float x = static_cast<float>(p.x), y = static_cast<float>(p.y);
            const SDL_FPoint diamond[]{{x, y - 12}, {x + 12, y}, {x, y + 12}, {x - 12, y}, {x, y - 12}};
            SDL_RenderLines(renderer, diamond, 5);
        }
        else if (ports && draft.spaceportRejection(lobby.localPlayerId(), node).empty())
            ring(renderer, p, 11, {97, 221, 163, 255});
    }
    // Permanent station slots are camera-space decorations, never graph nodes.
    for (const auto& [dock, station] : draft.boardState().tradeStations())
    {
        if (!lobby.matchSetup() || !lobby.matchSetup()->discovery.discovered(dock.outpostCenter)) continue;
        const auto owner = std::find_if(roster.begin(), roster.end(), [&](const auto& p) { return p.id == station.ship.ownerPlayerId; });
        if (owner == roster.end()) continue;
        const auto world = BoardRenderer::stationSlotWorld(dock.outpostCenter, dock.dockIndex);
        const auto p = camera.toScreen(world, viewport);
        const auto edge = camera.toScreen({world.x + 0.16, world.y}, viewport);
        const float radius = static_cast<float>(edge.x - p.x);
        const float x = static_cast<float>(p.x), y = static_cast<float>(p.y);
        const SDL_FRect body{x - radius, y - radius, radius * 2, radius * 2};
        SDL_SetRenderDrawColor(renderer, owner->color.r, owner->color.g, owner->color.b, 255);
        SDL_RenderFillRect(renderer, &body);
        SDL_RenderLine(renderer, x - radius * 2, y, x + radius * 2, y);
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255); SDL_RenderRect(renderer, &body);
    }
    if (ships && draft.activePlayer() == local)
        for (auto node : draft.legalLaunchSites(local)) ring(renderer, point(node), 9, {97, 221, 163, 255});
    for (const auto& [id, ship] : draft.boardState().ships())
    {
        const auto owner = std::find_if(roster.begin(), roster.end(), [&](const auto& p) { return p.id == ship.ownerPlayerId; });
        if (owner == roster.end()) continue;
        const auto p = point(ship.position);
        const float x = static_cast<float>(p.x), y = static_cast<float>(p.y);
        std::vector<SDL_FPoint> shape = ship.type == ShipType::Colony
            ? std::vector<SDL_FPoint>{{x, y - 10}, {x + 10, y + 8}, {x - 10, y + 8}}
            : std::vector<SDL_FPoint>{{x, y - 11}, {x + 9, y}, {x, y + 11}, {x - 9, y}};
        std::vector<SDL_Vertex> vertices;
        for (auto vertex : shape) vertices.push_back({vertex,
            {owner->color.r / 255.0f, owner->color.g / 255.0f, owner->color.b / 255.0f, 1.0f}, {0, 0}});
        const int indices[]{0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), indices, shape.size() == 3 ? 3 : 6);
        shape.push_back(shape.front());
        SDL_SetRenderDrawColor(renderer, 8, 12, 20, 255); SDL_RenderLines(renderer, shape.data(), static_cast<int>(shape.size()));
        for (auto& vertex : shape) { vertex.x = x + (vertex.x - x) * 1.18f; vertex.y = y + (vertex.y - y) * 1.18f; }
        SDL_SetRenderDrawColor(renderer, 245, 245, 250, 255); SDL_RenderLines(renderer, shape.data(), static_cast<int>(shape.size()));
    }
    if (showInspection && picker_.hovered()) ring(renderer, point(*picker_.hovered()), 10, {255, 255, 255, 255});
    if (showInspection && picker_.selected())
    {
        ring(renderer, point(*picker_.selected()), 13, {255, 210, 65, 255});
        ring(renderer, point(*picker_.selected()), 15, {255, 210, 65, 255});
    }
    SDL_SetRenderClipRect(renderer, clipped ? &previous : nullptr);
}
