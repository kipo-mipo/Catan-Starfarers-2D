#include "TurnPanel.hpp"
#include "GameHUD.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"
#include <algorithm>

namespace
{
using namespace ui;
using std::to_string;

std::string playerName(const LanLobby& lobby, int id)
{
    for (const auto& p : lobby.roster()) if (p.id == id) return p.name;
    return "Player " + to_string(id);
}

SDL_Color playerColor(const LanLobby& lobby, int id)
{
    for (const auto& p : lobby.roster()) if (p.id == id) return {p.color.r,p.color.g,p.color.b,255};
    return muted;
}

// The wire and the draft always use Pilot 1's perspective.
ResourceHand& bundle(PlayerTradeTerms& terms, bool recipient, bool give)
{
    return give != recipient ? terms.offeredByActive : terms.requestedFromPartner;
}

void direction(SDL_Renderer* r, float y, bool give)
{
    const auto color = give ? gold : cyan;
    text(r,{0,y,100,68},give ? "You give" : "You receive",20,color);
}
}

bool TurnPanel::showingResponses(const LanLobby& lobby) const
{
    return lobby.turn() && lobby.turn()->pendingTrade() && view_ == View::Trade && !friendshipPanel(lobby);
}

void TurnPanel::editTerms(const LanLobby& lobby)
{
    const auto& trade = lobby.turn()->pendingTrade();
    const int local = lobby.localPlayerId();
    editingTrade_ = true;
    reviewing_ = 0;
    draftTerms_ = trade ? trade->terms : PlayerTradeTerms{};
    if (trade && trade->active != local && trade->responses.at(local).counter)
        draftTerms_ = *trade->responses.at(local).counter;
}

void TurnPanel::adjustQuantity(const LanLobby& lobby, int index, bool give, bool remove)
{
    const auto& state = *lobby.colonyDraft();
    const auto& trade = lobby.turn()->pendingTrade();
    const int local = lobby.localPlayerId();
    auto& count = bundle(draftTerms_, trade && trade->active != local, give)[index];
    const int limit = give ? state.privateHand(local)->at(index) : PlayerTradeRules::limit(state.order().size());
    count = std::clamp(count + (remove ? -1 : 1), 0, limit);
}

void TurnPanel::selectResource(const LanLobby& lobby, int index, bool remove)
{
    const auto actions = context(lobby);
    if (actions.pending || friendshipPanel(lobby) || index < 0 || index >= 5) return;
    const bool counter = drafting() && lobby.turn()->mayRespond(lobby.localPlayerId(), TurnAction::CounterPlayerTrade);
    if (!actions.tradeAndBuild && !counter) return;
    if (!lobby.colonyDraft()->privateHand(lobby.localPlayerId())->at(index)) return;
    if (remove && !drafting()) return;
    view_ = View::Trade;
    if (!editingTrade_) { editTerms(lobby); if (actions.manageTrade) draftTerms_={}; }
    adjustQuantity(lobby,index,true,remove);
    cancelPresses();
    update(lobby);
}

void TurnPanel::updatePlayerTrade(const LanLobby& lobby, const LocalActionContext& actions)
{
    const auto& turn = *lobby.turn();
    const auto& trade = turn.pendingTrade();
    const int local = lobby.localPlayerId();
    const auto& state = *lobby.colonyDraft();
    const auto* hand = state.privateHand(local);
    const bool recipient = trade && trade->active != local;
    const auto* mine = recipient ? &trade->responses.at(local) : nullptr;
    const bool phase = turn.phase() == TurnPhase::TradeAndBuild;
    const auto version = trade ? trade->version : 0;
    if (!phase || displayedVersion_ != version || localResponse_ != (mine ? mine->version : 0))
    {
        displayedVersion_ = version;
        localResponse_ = mine ? mine->version : 0;
        editingTrade_ = false;
        reviewing_ = 0;
        draftTerms_ = trade ? trade->terms : PlayerTradeTerms{};
    }
    if (reviewing_ && (!trade || trade->responses.at(reviewing_).version != reviewVersion_))
        reviewing_ = 0;
    if (actions.tradeAndBuild && !trade && view_ == View::Trade && !editingTrade_) editTerms(lobby);
    if (editingTrade_ && hand)
    {
        auto& give = bundle(draftTerms_,recipient,true);
        for (int i = 0; i < 5; ++i) give[i] = std::min(give[i],(*hand)[i]);
    }
    const bool visible = phase && !friendshipPanel(lobby);
    const bool panelOpen = visible && view_ == View::Trade;
    const bool enabled = panelOpen && !actions.pending;
    const bool editing = enabled && editingTrade_;
    const bool counter = turn.mayRespond(local,TurnAction::CounterPlayerTrade);
    const bool valid = editing && hand && (actions.offerTrade || actions.manageTrade || counter)
        && PlayerTradeRules::valid(draftTerms_, state.order().size())
        && (!trade || draftTerms_ != trade->terms) && (!mine || mine->counter != draftTerms_)
        && PlayerTradeRules::covers(*hand,bundle(draftTerms_,recipient,true));

    const bool supply=editing && !recipient && canTrade(lobby);
    trade_.setVisible(supply);
    sendOffer_.setPrimary(!supply);
    clearTrade_.setVisible(editing);
    sendOffer_.setVisible(valid || (enabled && !editing && actions.respondTrade
        && PlayerTradeRules::covers(*hand,trade->terms.requestedFromPartner)));
    sendOffer_.setText(!editingTrade_ ? "Accept" : recipient ? "Send Counter" : trade ? "Send Revision" : "Offer to Players");
    editOffer_.setVisible(enabled && !editing && (actions.manageTrade || counter));
    editOffer_.setText(reviewing_ ? "Original Offer" : recipient ? (mine->counter ? "Replace" : "Counteroffer") : "Revise");
    closeOffer_.setVisible(enabled && trade && (editing || actions.manageTrade || actions.withdrawTrade
        || turn.mayRespond(local,TurnAction::RejectPlayerTrade)));
    closeOffer_.setText(editing ? "Back" : !recipient ? "Cancel Offer" : actions.withdrawTrade ? "Withdraw" : "Decline");
    std::size_t index = 0;
    if (trade)
        for (const auto& [id,row] : trade->responses)
        {
            auto& button = responses_[index++];
            const bool review = row.counter && reviewing_ != id;
            const bool covered = hand && PlayerTradeRules::covers(*hand,(row.counter ? *row.counter : trade->terms).offeredByActive);
            button.setText(review ? "Review" : "Confirm Trade");
            button.setPrimary(!review);
            button.setVisible(enabled && actions.manageTrade && !editing && row.agreed()
                && (!reviewing_ || reviewing_ == id) && (review || covered));
        }
    while (index < responses_.size()) responses_[index++].setVisible(false);
    for (int i = 0; i < 5; ++i)
    {
        offers_[i].setVisible(editing);
        requests_[i].setVisible(editing);
    }
}

bool TurnPanel::handlePlayerTrade(const SDL_Event& event, LanLobby& lobby)
{
    if (trade_.handleEvent(event) && canTrade(lobby))
    {
        TurnRequest request{TurnAction::TradeWithSupply};
        request.trade=SupplyTrade{SupplyBundle{draftTerms_.offeredByActive,draftTerms_.requestedFromPartner}};
        submit(request,lobby);
        return true;
    }
    if (lobby.placementPending()) return false;
    const auto& trade = lobby.turn()->pendingTrade();
    const int local = lobby.localPlayerId();
    const bool recipient = trade && trade->active != local;
    const auto send = [&](TurnAction action, int id = 0, PlayerTradeTerms terms = {}) {
        TurnRequest request{action};
        request.playerTrade = trade ? trade->intent(id,terms) : PlayerTradeRequest{0,0,0,terms};
        submit(request,lobby);
    };
    if (clearTrade_.handleEvent(event)) draftTerms_ = {};
    else if (editOffer_.handleEvent(event))
    {
        if (reviewing_) reviewing_ = 0;
        else editTerms(lobby);
    }
    else if (sendOffer_.handleEvent(event))
    {
        if (!trade) send(TurnAction::ProposePlayerTrade,0,draftTerms_);
        else if (editingTrade_) send(recipient ? TurnAction::CounterPlayerTrade : TurnAction::RevisePlayerTrade,
            recipient ? local : 0,draftTerms_);
        else send(TurnAction::AcceptPlayerTrade,local);
        return true;
    }
    else if (closeOffer_.handleEvent(event))
    {
        if (editingTrade_) editingTrade_ = false;
        else
        {
            if (!recipient) send(TurnAction::CancelPlayerTrade);
            else send(trade->responses.at(local).agreed() ? TurnAction::WithdrawPlayerTrade : TurnAction::RejectPlayerTrade,local);
            return true;
        }
    }
    else
    {
        if (trade)
        {
            int index = 0;
            for (const auto& [id,row] : trade->responses)
                if (responses_[index++].handleEvent(event))
                {
                    if (row.counter && reviewing_ != id)
                    {
                        reviewing_ = id;
                        reviewVersion_ = row.version;
                        cancelPresses();
                        update(lobby);
                    }
                    else send(TurnAction::FinalizePlayerTrade,id);
                    return true;
                }
        }
        // Reuse Button's press / release and resize cancellation for both directions.
        auto click = event;
        const bool right = (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP)
            && event.button.button == SDL_BUTTON_RIGHT;
        if (right && drafting()) click.button.button = SDL_BUTTON_LEFT;
        for (int i = 0; i < 5; ++i)
        {
            const bool give = offers_[i].handleEvent(click);
            if (!give && !requests_[i].handleEvent(click)) continue;
            const auto rect=(give?offers_:requests_)[i].rect();
            adjustQuantity(lobby,i,give,right || click.button.x>=rect.x+rect.w-42);
            update(lobby);
            return true;
        }
        return false;
    }
    cancelPresses();
    update(lobby);
    return true;
}

void TurnPanel::renderPlayerTrade(SDL_Renderer* r, const LanLobby& lobby) const
{
    const auto& turn = *lobby.turn();
    const auto& trade = turn.pendingTrade();
    const auto& state = *lobby.colonyDraft();
    const int local = lobby.localPlayerId();
    const auto* hand = state.privateHand(local);
    const bool recipient = trade && trade->active != local;
    const auto* mine = recipient ? &trade->responses.at(local) : nullptr;
    const bool editing = drafting();
    if (showingResponses(lobby) && !editing)
    {
        int index = 0;
        for (const auto& [id,row] : trade->responses)
        {
            const auto& button = responses_[index++];
            const float y = button.rect().y-2;
            const bool declined = row.status == PlayerTradeStatus::Declined;
            const auto color = row.counter ? gold : row.agreed() ? cyan : declined ? SDL_Color{255,143,137,255} : muted;
            const char* label = row.counter ? "Counteroffer" : row.agreed() ? "Accepted"
                : declined ? "Declined" : row.status == PlayerTradeStatus::Withdrawn ? "Withdrawn" : "Waiting";
            fill(r,{0,y,680,38},reviewing_==id || row.version==state.revision() ? SDL_Color{29,53,75,255} : panel);
            ui::identity(r,{12,y,286,38},playerName(lobby,id),playerColor(lobby,id));
            text(r,{318,y,180,38},label,18,color);
            button.render(r);
            if (!recipient && row.agreed() && !button.isVisible() && !lobby.placementPending()
                && (!reviewing_ || reviewing_ == id))
                text(r,{514,y,158,38},"Short of cards",16,gold,Align::Center);
        }
    }

    PlayerTradeTerms shown = draftTerms_;
    std::string title, hint;
    int owner = 0;
    if (editing)
    {
        title = recipient ? "Your counteroffer" : trade ? "Revise offer" : "Choose cards";
        hint = "Tap a card to add   /   Minus to remove";
        if (!recipient && hand)
        {
            const auto quote = quoteSupply({shown.offeredByActive,shown.requestedFromPartner},*hand,turn.supply(),
                state.boardState(),local,turn.used(local,FriendshipUse::Goods));
            title = trade_.isVisible() ? "Supply exchange" : sendOffer_.isVisible() ? "Player offer" : "Choose cards";
            if (handSize(shown.offeredByActive) || handSize(shown.requestedFromPartner))
                hint = quote.error.empty() ? to_string(handSize(quote.groups))+" credits   /   "+
                    to_string(handSize(shown.requestedFromPartner))+" requested" + (quote.specialGoods ? "   /   One Goods at 1:1" : "") : quote.error;
            for (int i=0;i<5;++i)
            {
                const auto rate=turn.tradeRate(state,local,static_cast<ResourceCard>(i));
                text(r,{108.f+i*116,0,108,34},rate==1 ? "1 then 2 : 1" : to_string(rate)+" : 1",18,ink,Align::Center);
            }
            text(r,{0,0,106,34},"Supply rates",18,muted);
            trade_.render(r);
        }
        clearTrade_.render(r);
    }
    else if (trade)
    {
        owner = reviewing_ ? reviewing_ : trade->active;
        title = reviewing_ ? "Counter from " + playerName(lobby,owner)
            : recipient ? "Offer from " + playerName(lobby,owner) : "Your offer to all players";
        shown = reviewing_ ? *trade->responses.at(reviewing_).counter : trade->terms;
        if (mine && mine->counter)
        {
            shown = *mine->counter;
            title = "Counter to " + playerName(lobby,owner);
        }
        if (!recipient) hint = reviewing_ ? "Review these terms before confirming."
            : trade->agreed() ? "Choose one agreement to confirm." : "Revise the offer or wait for an agreement.";
        else if (mine->agreed()) hint = "waiting for " + playerName(lobby,owner) + " to confirm.";
        else if (hand && !PlayerTradeRules::covers(*hand,shown.requestedFromPartner))
            hint = "You lack the requested cards. You can still counter.";
        else hint = "Accepting reserves no cards. The sender confirms.";
    }
    if (owner) ui::identity(r,{0,0,680,34},title,playerColor(lobby,owner));
    else if (recipient) text(r,{0,0,680,34},title,22,cyan);
    else text(r,{0,192,180,40},title,18,cyan);

    for (bool give : {false,true})
    {
        const auto& cards = give ? offers_ : requests_;
        direction(r,cards.front().rect().y,give);
        for (int i = 0; i < 5; ++i)
        {
            const int amount = bundle(shown,recipient,give)[i];
            const auto b=cards[i].rect();
            if (!editing) GameHUD::resourceCard(r,b,i,amount,cards[i].isHovered(),amount>0);
            else
            {
                box(r,b,cards[i].isHovered()?SDL_Color{31,53,74,255}:panel,amount?art::resources[i]:line);
                art::resource(r,i,{b.x+3,b.y+7,34,34});
                text(r,{b.x+36,b.y+4,28,40},to_string(amount),20,amount?ink:muted,Align::Center);
                text(r,{b.x+3,b.y+40,60,24},resourceName(static_cast<ResourceCard>(i)),16,ink,Align::Center);
                const SDL_FRect minus{b.x+b.w-42,b.y+2,40,b.h-4};
                box(r,minus,navy,line);
                text(r,minus,"-",26,amount?cyan:muted,Align::Center);
            }
        }
    }
    if (mine && mine->agreed() && !editing)
        hint = (mine->counter ? "Counter sent, " : "Accepted, ")+hint;
    const float x = editing && !recipient ? 182.f : 0.f;
    text(r,{x,192,680-x,40},lobby.placementPending() ? "Waiting for host confirmation..." : hint,
        18,recipient && !sendOffer_.isVisible() ? gold : muted);
    sendOffer_.render(r);
    editOffer_.render(r);
    closeOffer_.render(r);
}
