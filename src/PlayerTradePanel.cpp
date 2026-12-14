#include "TurnPanel.hpp"
#include <algorithm>

namespace
{
std::string playerName(const LanLobby& lobby, int id)
{
    for (const auto& player : lobby.roster())
        if (player.id == id) return player.name.substr(0, 16);
    return "Player " + std::to_string(id);
}

// Editors and summaries share the same two columns. Only the partner sees
// the reversed perspective. A spectator sees the two players' names.
ResourceHand& column(PlayerTradeTerms& terms, bool partner, int side)
{
    return (side == 0) != partner ? terms.offeredByActive : terms.requestedFromPartner;
}
}

void TurnPanel::updatePlayerTrade(const LanLobby& lobby, const LocalActionContext& actions)
{
    const auto& turn = *lobby.turn();
    const auto& trade = turn.pendingTrade();
    const int local = lobby.localPlayerId();
    const auto& state = *lobby.colonyDraft();
    const bool partner = trade && trade->partner == local;
    const auto version = trade ? trade->version : 0;
    tabs_[playersTab].setText(trade && tradeView_ != playersTab
        ? (trade->agreed() ? "Agreed" : "Offer") : "Players");
    if (version != displayedVersion_ || turn.phase() != TurnPhase::TradeAndBuild)
    {
        displayedVersion_ = version;
        editingTrade_ = false;
        draftTerms_ = trade ? trade->terms : PlayerTradeTerms{};
        if (partner && !trade->agreed())
        {
            cardsView_ = false;
            tradeView_ = playersTab;
        }
        if (turn.phase() != TurnPhase::TradeAndBuild) partner_ = 0;
    }
    if (!partner_)
        for (int id : state.order()) if (id != local) { partner_ = id; break; }

    const bool visible = tradeView_ == playersTab && !friendshipPanel(lobby) && !actions.pending;
    const bool editing = visible && (actions.offerTrade || (editingTrade_ && (actions.manageTrade || actions.respondTrade)));
    const auto* hand = state.privateHand(local);
    nextPartner_.setVisible(visible && actions.offerTrade && state.order().size() > 2);
    for (int i = 0; i < 20; ++i)
    {
        const int row = i / 4, side = i % 4 / 2;
        const int amount = column(draftTerms_, partner, side)[row];
        const int maximum = side || !hand ? PlayerTradeRules::limit(state.order().size()) : (*hand)[row];
        amounts_[i].setVisible(editing && (i % 2 ? amount < maximum : amount > 0));
    }
    const bool valid = editing && PlayerTradeRules::valid(draftTerms_, state.order().size())
        && (!trade || draftTerms_ != trade->terms) && PlayerTradeRules::covers(*hand, column(draftTerms_, partner, 0));
    const bool affordable = trade && hand && PlayerTradeRules::covers(*hand,
        partner ? trade->terms.requestedFromPartner : trade->terms.offeredByActive);
    sendOffer_.setVisible(valid || (visible && !editing && affordable && (actions.respondTrade || actions.finalizeTrade)));
    sendOffer_.setText(editing ? (partner ? "Send Counter" : trade ? "Send Revision" : "Send Offer")
        : partner ? "Accept" : "Finalize Trade");
    editOffer_.setVisible(visible && (actions.manageTrade || actions.respondTrade));
    editOffer_.setText(editing ? "Back" : partner ? "Counteroffer" : "Revise");
    closeOffer_.setVisible(visible && (actions.manageTrade || actions.respondTrade || actions.withdrawTrade));
    closeOffer_.setText(actions.withdrawTrade ? "Withdraw" : partner ? "Decline" : "Cancel");
}

bool TurnPanel::handlePlayerTrade(const SDL_Event& event, LanLobby& lobby)
{
    if (friendshipPanel(lobby) || lobby.placementPending()) return false;
    const auto& trade = lobby.turn()->pendingTrade();
    const bool partner = trade && trade->partner == lobby.localPlayerId();
    if (nextPartner_.handleEvent(event))
    {
        const auto& order = lobby.colonyDraft()->order();
        auto it = std::find(order.begin(), order.end(), partner_);
        do {
            if (it == order.end() || ++it == order.end()) it = order.begin();
        } while (*it == lobby.localPlayerId());
        partner_ = *it;
    }
    else if (editOffer_.handleEvent(event))
    {
        editingTrade_ = !editingTrade_;
        draftTerms_ = trade->terms;
    }
    else if (sendOffer_.handleEvent(event))
    {
        TurnRequest request;
        auto& intent = request.playerTrade.emplace();
        if (!trade)
        {
            request.action = TurnAction::ProposePlayerTrade;
            intent.partner = partner_;
            intent.terms = draftTerms_;
        }
        else
        {
            intent.tradeId = trade->tradeId;
            intent.version = displayedVersion_;
            if (editingTrade_)
            {
                request.action = partner ? TurnAction::CounterPlayerTrade : TurnAction::RevisePlayerTrade;
                intent.terms = draftTerms_;
            }
            else request.action = partner ? TurnAction::AcceptPlayerTrade : TurnAction::FinalizePlayerTrade;
        }
        submit(request, lobby);
        return true;
    }
    else if (closeOffer_.handleEvent(event))
    {
        TurnRequest request{!partner ? TurnAction::CancelPlayerTrade
            : trade->agreed() ? TurnAction::WithdrawPlayerTrade : TurnAction::RejectPlayerTrade};
        request.playerTrade = PlayerTradeRequest{0, trade->tradeId, displayedVersion_};
        submit(request, lobby);
        return true;
    }
    else
    {
        for (int i = 0; i < 20; ++i)
            if (amounts_[i].handleEvent(event))
            {
                column(draftTerms_, partner, i % 4 / 2)[i / 4] += i % 2 ? 1 : -1;
                update(lobby);
                return true;
            }
        return false;
    }
    cancelPresses();
    update(lobby);
    return true;
}

void TurnPanel::renderPlayerTrade(SDL_Renderer* renderer, const LanLobby& lobby) const
{
    const auto& turn = *lobby.turn();
    const auto& trade = turn.pendingTrade();
    const int local = lobby.localPlayerId();
    const bool partner = trade && trade->partner == local;
    const bool spectator = trade && !partner && trade->active != local;
    const auto line = [&](float x, float y, const std::string& label) {
        SDL_RenderDebugText(renderer, x, y, label.c_str());
    };
    if (!trade && !context(lobby).offerTrade)
    {
        line(80, 458, lobby.placementPending() ? "Waiting for host confirmation..."
            : turn.tradingPermission() == TradingPermission::SupplyOnly ? "Pilot 2 may trade with the supply only."
            : "No open player trade.");
        int row = 0;
        for (auto it = turn.recentTrades().rbegin(); it != turn.recentTrades().rend() && row < 7; ++it)
            line(80, 484.f + 19 * row++, "Trade " + std::to_string(it->revision) + "  "
                + playerName(lobby, it->agreement.active) + " / " + playerName(lobby, it->agreement.partner));
        return;
    }
    std::string title;
    if (!trade) title = "Partner   " + playerName(lobby, partner_) + "  #" + std::to_string(partner_);
    else if (editingTrade_) title = partner ? "Edit counteroffer" : "Revise offer";
    else if (spectator) title = trade->agreed() ? "Agreed. Awaiting finalization." : "Waiting for partner response.";
    else if (partner)
    {
        const auto active = playerName(lobby, trade->active);
        title = !trade->agreed() ? "Trade offer from " + active
            : (trade->status == PlayerTradeStatus::Countered ? "Counter sent. Waiting for " : "Agreed. Waiting for ") + active;
    }
    else
    {
        const auto other = playerName(lobby, trade->partner);
        title = !trade->agreed() ? "Waiting for " + other : other
            + (trade->status == PlayerTradeStatus::Countered ? " proposed a counteroffer" : " accepted your offer");
    }
    line(80, 456, title);
    nextPartner_.render(renderer);
    line(spectator ? 146.f : 158.f, 475, spectator ? playerName(lobby, trade->active).substr(0, 12) + " gives" : "YOU GIVE");
    line(315, 475, spectator ? playerName(lobby, trade->partner).substr(0, 12) + " gives" : "YOU RECEIVE");
    auto terms = draftTerms_;
    for (int row = 0; row < 5; ++row)
    {
        const float y = 494.f + 23 * row;
        line(80, y, resourceName(static_cast<ResourceCard>(row)));
        for (int side = 0; side < 2; ++side)
            line(210.f + 192 * side, y, std::to_string(column(terms, partner, side)[row]));
    }
    for (const auto& button : amounts_) button.render(renderer);
    sendOffer_.render(renderer);
    editOffer_.render(renderer);
    closeOffer_.render(renderer);
    if (!sendOffer_.isVisible() && !spectator && !lobby.placementPending())
    {
        if (!trade) line(80, 614, "Choose two different, nonempty bundles.");
        else if (editingTrade_) line(80, 614, "Change the terms");
        else if ((partner && !trade->agreed()) || (!partner && trade->agreed()))
            line(80, 614, "Insufficient cards");
    }
}
