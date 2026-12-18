#include "Game.hpp"
#include "MatchUI.hpp"

bool Game::showBoard() const
{
    return !controller() || boardOpen || prompt==Prompt::Map || turnPanel.inspectingBoard_
        || turnPanel.selectingShips(lobby) || turnPanel.selectingSpaceports(lobby);
}

void Game::syncController(const LocalActionContext& actions)
{
    // Preserve the current editor while an intent is in flight. The committed
    // snapshot (or rejection) determines what to show next.
    if (actions.pending) return;
    const auto& turn=lobby.turn();
    Prompt next=Prompt::Waiting;
    std::uint64_t tradeVersion=0;
    if (actions.setupPlacement || actions.movement || (actions.encounter && turnPanel.choosingShip(lobby)))
        next=Prompt::Map;
    else if (actions.setupBonus || actions.discard || actions.steal || actions.encounter ||
             actions.friendshipChoice || actions.relief)
        next=Prompt::Decision;
    else if (actions.tradeAndBuild) next=Prompt::Actions;

    if (turn && turn->pendingTrade())
    {
        const auto& offer=*turn->pendingTrade();
        if (actions.manageTrade)
        {
            tradeVersion=offer.version;
            for (const auto& [id,response] : offer.responses)
                tradeVersion=std::max(tradeVersion,response.version);
        }
        else if (actions.respondTrade && offer.responses.at(lobby.localPlayerId()).status==PlayerTradeStatus::Waiting)
            tradeVersion=offer.version;
        if (tradeVersion) next=Prompt::Trade;
    }

    // Open once per decision, so closing an offer or inspecting the board
    // doesn't fight a per-frame popup. Other players' replies don't reopen it.
    if (next!=prompt || promptedTrade!=tradeVersion)
    {
        boardOpen=false;
        if (next==Prompt::Trade)
        {
            if (popup!=Popup::Trade) setPopup(Popup::Trade);
        }
        else if (popup!=Popup::None) setPopup(Popup::None);
        prompt=next;
        promptedTrade=tradeVersion;
    }
}

void Game::handleDisplayEvent(const SDL_Event& event)
{
    if (event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE)
    {
        setPopup(Popup::None);
        return;
    }
    if (popup==Popup::Menu)
    {
        if (closeButton.handleEvent(event)) setPopup(Popup::None);
        if (leaveButton.handleEvent(event)) lobby.leave();
        if (quitButton.handleEvent(event)) running=false;
        return;
    }
    if (menuButton.handleEvent(event)) { setPopup(Popup::Menu); return; }
    if (fitButton.handleEvent(event) && matchBoard.data())
        boardRenderer.fit(matchBoard.data()->topology,layout.board);
    boardRenderer.handleEvent(event,layout.board);
    if (event.type==SDL_EVENT_MOUSE_WHEEL) hud.handleEvent(event,layout,observer);
}

void Game::renderDisplay()
{
    using namespace ui;
    if (matchBoard.data()) renderBoard();
    else text(renderer,layout.board,"Board unavailable",28,gold,Align::Center);
    hud.display(renderer,layout,lobby,observer);
    fitButton.render(renderer);
    menuButton.render(renderer);
    if (hud.presenting()) hud.renderPresentation(renderer,layout,lobby);
    if (popup==Popup::Menu)
    {
        fill(renderer,{0,0,float(layout.width),float(layout.height)},{3,9,22,145});
        box(renderer,layout.popup,navy);
        text(renderer,{layout.popup.x+22,layout.popup.y+9,290,40},"Shared display",titleSize);
        closeButton.render(renderer);
        leaveButton.render(renderer);
        quitButton.render(renderer);
    }
}
