#include "StartingColonyPanel.hpp"
#include "GameRules.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"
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
void StartingColonyPanel::handleEvent(const SDL_Event& event, LanLobby& lobby)
{
    if (!lobby.colonyDraft()) return;
    update(lobby);

    const auto phase = lobby.colonyDraft()->phase();
    if (phase == MatchSetupPhase::StartingMothershipUpgrades)
    {
        for (int type = 0; type < 3; ++type)
            if (bonusButtons_[type].handleEvent(event) && !lobby.placementPending()
                && lobby.colonyDraft()->bonusRejection(lobby.localPlayerId(), static_cast<ShipUpgrade>(type)).empty())
                lobby.requestStartingBonus(static_cast<ShipUpgrade>(type));
        if (skipButton_.handleEvent(event) && !lobby.placementPending()
            && lobby.colonyDraft()->bonusRejection(lobby.localPlayerId(), std::nullopt).empty()) lobby.requestSkipBonus();
    }
    update(lobby);
}
void StartingColonyPanel::update(const LanLobby& lobby)
{
    if (!lobby.colonyDraft()) return;
    const auto& draft = *lobby.colonyDraft();
    if (revision_ != draft.revision())
    {
        cancelPresses();
        revision_ = draft.revision();
    }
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
    colonyShipButton_.setSelected(shipType_ == ShipType::Colony);
    tradeShipButton_.setSelected(shipType_ == ShipType::Trade);
    colonyShipButton_.setVisible(actions.setupShips && shipStockRejection(ShipType::Colony, draft.boardState(), lobby.localPlayerId()).empty());
    tradeShipButton_.setVisible(actions.setupShips && shipStockRejection(ShipType::Trade, draft.boardState(), lobby.localPlayerId()).empty());
    for (int type = 0; type < 3; ++type)
    {
        bonusButtons_[type].setText("Choose");
        bonusButtons_[type].setVisible(actions.setupBonus
            && draft.bonusRejection(lobby.localPlayerId(), static_cast<ShipUpgrade>(type)).empty());
    }
    skipButton_.setVisible(actions.setupBonus && draft.bonusRejection(lobby.localPlayerId(), std::nullopt).empty());
}
void StartingColonyPanel::reset()
{
    picker_.reset(); submitted_.reset(); shipType_ = ShipType::Colony;
    placeButton_.setPrimary();
    revision_ = 0;
    cancelPresses();
}
void StartingColonyPanel::cancelPresses()
{
    picker_.clearHover();
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    placeButton_.handleEvent(lost); colonyShipButton_.handleEvent(lost); tradeShipButton_.handleEvent(lost);
    for (auto& button : bonusButtons_) button.handleEvent(lost);
    skipButton_.handleEvent(lost);
}
void StartingColonyPanel::renderControls(SDL_Renderer* r, const LanLobby& lobby) const
{
    using namespace ui;
    const auto& draft = *lobby.colonyDraft();
    text(r,{0,0,280,28},std::to_string(draft.resolvedBonuses())+" of "+std::to_string(draft.order().size())+" players have chosen",18,muted);
    progress(r,{304,10,216,8},draft.resolvedBonuses(),int(draft.order().size()));
    for (int i=0;i<3;++i)
    {
        const float y=bonusButtons_[i].rect().y-10;
        box(r,{0,y,520,64});
        art::icon(r,static_cast<art::Icon>(i),{8,y+4,56,56});
        text(r,{80,y,144,64},upgradeName(static_cast<ShipUpgrade>(i)),20);
        text(r,{222,y,104,64},std::to_string(draft.bonusPool()[i])+" left",18,muted);
        bonusButtons_[i].render(r);
    }
    skipButton_.render(r);
    if (skipButton_.isVisible()) wrap(r,{0,264,320,50},"No remaining upgrade fits your equipment limits.",18,gold);
    else wrap(r,{0,264,520,50},lobby.placementError(),18,gold);
}

void StartingColonyPanel::render(SDL_Renderer* renderer, const LanLobby& lobby,
    const BoardRenderer& camera, SDL_FRect viewport, bool showInspection) const
{
    if (!lobby.colonyDraft()) return;
    const auto& draft = *lobby.colonyDraft();
    const auto roster = lobby.roster();
    const bool ports = draft.phase() == MatchSetupPhase::StartingSpaceports;
    const bool ships = draft.phase() == MatchSetupPhase::StartingShips;
    const int local = lobby.localPlayerId();
    ui::Clip clip(renderer,viewport);
    const auto point = [&](board::VertexCoord node) { return camera.toScreen(BoardRenderer::world(node), viewport); };
    if (draft.phase()==MatchSetupPhase::StartingColonies)
        for (auto node : draft.plan().sites)
            if (!draft.boardState().occupied(node)) ring(renderer,point(node),6,ui::cyan);
    for (const auto& [node, settlement] : draft.boardState().settlements())
    {
        const auto owner = std::find_if(roster.begin(), roster.end(), [&](const auto& p) { return p.id == settlement.ownerPlayerId; });
        if (owner == roster.end()) continue;
        const auto p = point(node);
        art::piece(renderer,{static_cast<float>(p.x),static_cast<float>(p.y)},
            {owner->color.r,owner->color.g,owner->color.b,255},settlement.type==SettlementType::Spaceport
                ? art::Piece::Spaceport : art::Piece::Colony);
        if (ports && draft.spaceportRejection(lobby.localPlayerId(), node).empty())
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
        art::piece(renderer,{static_cast<float>(p.x),static_cast<float>(p.y)},
            {owner->color.r,owner->color.g,owner->color.b,255},ship.type==ShipType::Colony
                ? art::Piece::ColonyShip : art::Piece::TradeShip);
    }
    if (showInspection && picker_.hovered()) ring(renderer, point(*picker_.hovered()), 10, {255, 255, 255, 255});
    if (showInspection && picker_.selected())
    {
        if (canConfirm(lobby))
        {
            const auto p=point(*picker_.selected());
            for (const auto& player : roster) if (player.id==local)
                art::piece(renderer,{float(p.x),float(p.y)},{player.color.r,player.color.g,player.color.b,180},
                    ports ? art::Piece::Spaceport : ships ? (shipType_==ShipType::Trade ? art::Piece::TradeShip : art::Piece::ColonyShip) : art::Piece::Colony);
        }
        ring(renderer, point(*picker_.selected()), 13, {255, 210, 65, 255});
        ring(renderer, point(*picker_.selected()), 15, {255, 210, 65, 255});
    }
}
