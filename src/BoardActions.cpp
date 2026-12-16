#include "Game.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"

void Game::syncConfirmation()
{
    confirmation = nullptr;
    syncShipActions();
    if (shipActions || popup!=Popup::None || lobby.placementPending() || !matchBoard.data()) return;
    auto& panel = turnPanel;
    auto attach = [&](Button& button, board::VertexCoord node, const char* label) {
        const auto position = boardRenderer.toScreen(BoardRenderer::world(node),layout.board);
        target = {float(position.x),float(position.y)};
        if (!layout.onBoard(target)) return;
        button.setText(label);
        std::vector<SDL_FPoint> steps;
        if (&button==&panel.confirmMove_)
        {
            const auto project=[&](board::VertexCoord step) {
                const auto p=boardRenderer.toScreen(BoardRenderer::world(step),layout.board);
                steps.push_back({float(p.x),float(p.y)});
            };
            if (panel.selectedPosition_) project(*panel.selectedPosition_);
            for (auto step : panel.route_) project(step);
        }
        button.setBounds(layout.anchor(target,steps));
        confirmation = &button;
    };
    if (!lobby.turn())
    {
        const auto phase = lobby.colonyDraft()->phase();
        if (colonyPanel.placeButton_.isVisible() && colonyPanel.canConfirm(lobby))
            attach(colonyPanel.placeButton_,*colonyPanel.picker_.selected(),
                phase==MatchSetupPhase::StartingSpaceports ? "Upgrade to Spaceport" : "Place Colony");
    }
    else if (panel.selectingSpaceports(lobby) && panel.portRejection(lobby).empty())
        attach(panel.buildPort_,*panel.portPicker_.selected(),"Upgrade to Spaceport");
    else if (panel.choosingShip(lobby) && panel.context(lobby).encounter && panel.encounterSelection_)
    {
        const auto* ship=lobby.colonyDraft()->boardState().findShip(*panel.encounterSelection_);
        if (ship) attach(panel.confirmEncounter_,ship->position,ship->type==ShipType::Trade ? "Select Trade Ship" : "Select Colony Ship");
    }
    else if (panel.selectingFlight(lobby))
    {
        if (!panel.route_.empty() && panel.moveRejection(lobby).empty())
            attach(panel.confirmMove_,panel.route_.back(),panel.selectedDock_ ? "Move & Dock" : "Confirm Movement");
        else if (panel.route_.empty() && panel.foundingRejection(lobby).empty())
            attach(panel.found_,*panel.selectedPosition_,"Establish Colony");
    }
}

void Game::confirmSelection()
{
    auto& panel = turnPanel;
    cancelMatchInput();
    if (confirmation==&colonyPanel.placeButton_)
    {
        const auto node = *colonyPanel.picker_.selected();
        const auto phase = lobby.colonyDraft()->phase();
        const auto revision = lobby.colonyDraft()->revision();
        const bool accepted = phase == MatchSetupPhase::StartingSpaceports ? lobby.requestStartingSpaceport(node)
            : lobby.requestColony(node);
        if (accepted) { colonyPanel.submitted_=node; colonyPanel.submittedRevision_=revision; }
        colonyPanel.update(lobby);
    }
    else
    {
        TurnRequest request;
        if (confirmation==&panel.confirmEncounter_)
        {
            request.action=TurnAction::ChooseEncounter;
            request.encounterChoice=lobby.turn()->encounterDecision(*panel.encounterSelection_);
        }
        else if (confirmation==&panel.buildPort_)
        {
            request.action=TurnAction::BuildSpaceport;
            request.spaceportBuild=SpaceportBuildRequest{*panel.portPicker_.selected()};
        }
        else if (confirmation==&panel.confirmMove_)
        {
            request.action=TurnAction::MoveShip;
            request.shipMove=panel.selectedMove();
        }
        else { request.action=TurnAction::FoundColony; request.foundingShip=panel.selectedShip_; }
        panel.submit(request,lobby);
    }
    syncControls();
}

void Game::syncShipActions()
{
    const auto selected = [&]() -> std::optional<board::VertexCoord> {
        if (popup!=Popup::None || lobby.placementPending() || !matchBoard.data()) return {};
        if (turnPanel.selectingShips(lobby)) return turnPanel.shipPicker_.selected();
        if (!lobby.turn() && turnPanel.context(lobby).setupShips) return colonyPanel.picker_.selected();
        return {};
    }();
    if (!selected) { shipActions.reset(); return; }

    const auto& state=*lobby.colonyDraft();
    const int local=lobby.localPlayerId();
    const bool paid=lobby.turn().has_value();
    const auto position=boardRenderer.toScreen(BoardRenderer::world(*selected),layout.board);
    target={float(position.x),float(position.y)};
    if (!layout.onBoard(target) || !LocalActionContext::canLaunch(state,local,*selected))
    {
        shipActions.reset();
        return;
    }

    // Only preserve button presses for the same launch and revision.
    if (!shipActions || shipActions->node!=*selected || shipActions->paid!=paid || shipActions->revision!=state.revision())
        shipActions=ShipActions{*selected,paid,state.revision()};
    auto& group=*shipActions;
    group.bounds=layout.shipAnchor(target,paid);
    const auto b=group.bounds;
    const float width=(b.w-16)/2;
    float x=b.x+5;
    for (auto* action : {&group.colony,&group.trade})
    {
        action->rejection=LocalActionContext::shipRejection(state,local,action->type,*selected);
        action->button.setVisible(action->rejection.empty());
        action->button.setBounds({x,b.y+5,width,b.h-10});
        x+=width+6;
    }
}

void Game::chooseShip(ShipType type)
{
    if (!shipActions || lobby.placementPending()) return;
    const auto& state=*lobby.colonyDraft();
    const auto node=shipActions->node;
    const auto revision=state.revision();
    if (shipActions->revision!=revision ||
        !LocalActionContext::shipRejection(state,lobby.localPlayerId(),type,node).empty()) return;

    cancelMatchInput();
    if (shipActions->paid)
    {
        if (!turnPanel.selectingShips(lobby) || turnPanel.shipPicker_.selected()!=node) return;
        TurnRequest request{TurnAction::BuildShip};
        request.shipBuild=ShipBuildRequest{type,node};
        turnPanel.submit(request,lobby);
    }
    else
    {
        if (!turnPanel.context(lobby).setupShips || colonyPanel.picker_.selected()!=node) return;
        if (lobby.requestStartingShip(type,node))
        {
            colonyPanel.submitted_=node;
            colonyPanel.submittedRevision_=revision;
        }
        colonyPanel.update(lobby);
    }
    syncControls();
}

void Game::renderShipActions() const
{
    using namespace ui;
    const auto& group=*shipActions;
    const auto b=group.bounds;
    const bool above=b.y<target.y;
    const float x=std::clamp(target.x,b.x+12,b.x+b.w-12);
    SDL_SetRenderDrawColor(renderer,gold.r,gold.g,gold.b,255);
    for (int dx=-1;dx<=1;++dx)
        SDL_RenderLine(renderer,x+dx,above ? b.y+b.h : b.y,target.x+dx,target.y+(above ? -15 : 15));
    box(renderer,b,navy,gold);
    const int id=lobby.localPlayerId();
    SDL_Color tint=ink;
    for (const auto& player : lobby.roster())
        if (player.id==id) tint={player.color.r,player.color.g,player.color.b,255};
    for (const auto* action : {&group.colony,&group.trade})
    {
        const auto rect=action->button.rect();
        const bool enabled=action->button.isVisible();
        const bool colony=action->type==ShipType::Colony;
        if (enabled) action->button.render(renderer);
        else box(renderer,rect,panel,line);
        art::piece(renderer,{rect.x+21,rect.y+17},enabled ? tint : muted,
                   colony ? art::Piece::ColonyShip : art::Piece::TradeShip);
        text(renderer,{rect.x+40,rect.y+2,rect.w-46,28},shipName(action->type),19,enabled ? ink : muted);
        bool missingResources=false;
        if (group.paid)
        {
            const auto cost=shipConstructionCost(action->type);
            const auto& hand=*lobby.colonyDraft()->privateHand(id);
            float left=rect.x+8;
            for (int i=0;i<5;++i) if (cost[i])
            {
                if (hand[i]<cost[i]) missingResources=true;
                art::resource(renderer,i,{left,rect.y+30,28,28});
                text(renderer,{left+28,rect.y+30,16,28},std::to_string(cost[i]),17,
                     hand[i]<cost[i] ? SDL_Color{255,136,115,255} : ink);
                left+=44;
            }
        }
        std::string status=action->rejection;
        if (enabled && group.paid) status="Build";
        else if (enabled)
        {
            const auto& board=lobby.colonyDraft()->boardState();
            const int pieces=colony ? availableColonyPieces(board,id) : availableTradeStationPieces(board,id);
            status=std::to_string(pieces)+(pieces==1 ? " piece available" : " pieces available");
        }
        else if (missingResources && shipStockRejection(action->type,lobby.colonyDraft()->boardState(),id).empty()) status="Insufficient resources";
        text(renderer,{rect.x+4,rect.y+rect.h-23,rect.w-8,21},status,15,enabled ? cyan : gold,Align::Center);
    }
}
