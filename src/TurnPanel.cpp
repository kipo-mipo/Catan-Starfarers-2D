#include "TurnPanel.hpp"
#include "MatchUI.hpp"
#include <algorithm>

namespace
{
constexpr const char* resources[]{"Ore", "Fuel", "Carbon", "Food", "Goods"};
std::string name(const LanLobby& lobby, int id)
{
    for (const auto& p : lobby.roster()) if (p.id == id) return p.name;
    return "Waiting";
}
void text(SDL_Renderer* r, float y, const std::string& s) { ui::detail(r,y,s); }
}
LocalActionContext TurnPanel::context(const LanLobby& lobby) const
{
    if (!lobby.colonyDraft()) return {};
    return LocalActionContext::query(*lobby.colonyDraft(), lobby.turn() ? &*lobby.turn() : nullptr,
        lobby.localPlayerId(), lobby.placementPending(), &topology(lobby), &*lobby.matchSetup());
}
const board::BoardTopology& TurnPanel::topology(const LanLobby& lobby) const
{
    if (!topology_ || topologyMatch_ != lobby.matchId())
    {
        topology_.emplace(*lobby.selectedBoard());
        topologyMatch_ = lobby.matchId();
    }
    return *topology_;
}
void TurnPanel::reset()
{
    for (auto* button : {&action_,&trade_,&confirmMove_,&found_,&build_,&buildPort_,&sendOffer_,
                         &confirmCard_,&confirmRelief_,&confirmHelping_,&confirmEncounter_})
        button->setPrimary();
    action_.setVisible(false);
    encounterOptions_.clear(); encounterMinus_.clear(); encounterPlus_.clear();
    encounterSelection_.reset(); encounterPayment_ = {}; encounterRevision_ = 0;
    cardsView_ = false; collectionView_ = true; cardsScroll_ = 0;
    selectedCard_.reset(); selectedRelief_.reset(); selectedHelping_.clear();
    cardOptions_.clear(); reliefOptions_.clear(); helpingOptions_.clear();
    for(int i=0;i<5;++i) {
        cardOptions_.emplace_back(SDL_FRect{0,452.0f+i*27,352,24}, "Card");
        reliefOptions_.emplace_back(SDL_FRect{i*71.f,490,68,28}, resources[i]);
    }
    for(int i=0;i<6;++i) helpingOptions_.emplace_back(SDL_FRect{(i%2)*180.f,531.0f+(i/2)*23,172,21}, "Opponent");
    discard_ = {}; revision_ = 0; reportScroll_ = 0;
    selectedDock_.reset(); inspectedOutpost_.reset(); stationFeedback_ = 0; docks_.clear();
    for (int i = 0; i < stationDockCount; ++i)
        docks_.emplace_back(SDL_FRect{i * 71.f, 538, 68, 22}, "Dock " + std::to_string(i + 1));
    selectedShip_ = 0; route_.clear(); pressedFlightNode_.reset(); selectedPosition_.reset();
    flightMatch_ = 0; flightTurn_ = flightPilot_ = 0; inFlight_ = false;
    topology_.reset(); topologyMatch_ = 0; flightReport_ = false;
    tradeView_ = 0; offered_ = ResourceCard::Ore; requested_ = ResourceCard::Food;
    portPicker_.reset(); shipPicker_.reset(); shipType_ = ShipType::Colony; shipTypes_.clear();
    for (int i = 0; i < 2; ++i)
        shipTypes_.emplace_back(SDL_FRect{i * 180.f, 482, 172, 28}, shipName(static_cast<ShipType>(i)));
    feedbackRequest_.reset(); feedback_.clear(); feedbackRevision_ = 0;
    tabs_.clear(); offers_.clear(); requests_.clear(); upgrades_.clear();
    for (int i = 0; i < 5; ++i)
    {
        constexpr const char* labels[]{"Supply", "Upgrades", "Ships", "Report", "Spaceports"};
        tabs_.emplace_back(SDL_FRect{i * 71.f, 420, 68, 26}, labels[i]);
        if (i < 3) upgrades_.emplace_back(SDL_FRect{224, 470.0f + i * 55, 128, 30}, std::string("Buy ") + upgradeName(static_cast<ShipUpgrade>(i)));
    }
    for (int i = 0; i < 5; ++i)
    {
        offers_.emplace_back(SDL_FRect{i * 71.f, 473, 68, 28}, resources[i]);
        requests_.emplace_back(SDL_FRect{i * 71.f, 522, 68, 28}, resources[i]);
    }
    tabs_.emplace_back(SDL_FRect{180, 390, 172, 24}, "Players");
    partner_ = 0; displayedVersion_ = 0; editingTrade_ = false; draftTerms_ = {};
    amounts_.clear();
    for (int row = 0; row < 5; ++row)
        for (float x : {70.f, 140.f, 238.f, 308.f})
            amounts_.emplace_back(SDL_FRect{x, 488.f + row * 23, 44, 21}, amounts_.size() % 2 ? "+" : "-");
    cancelPresses();
    minus_.clear(); plus_.clear(); targets_.clear(); enabled_ = false;
    SDL_Event event{}; event.type = SDL_EVENT_WINDOW_FOCUS_LOST; action_.handleEvent(event);
    for (int i = 0; i < 5; ++i)
    {
        const float y = 220.0f + i * 24;
        minus_.emplace_back(SDL_FRect{239, y, 50, 21}, "-");
        plus_.emplace_back(SDL_FRect{302, y, 50, 21}, "+");
    }
    for (int i = 0; i < 6; ++i) targets_.emplace_back(SDL_FRect{0, 198.f + i * 24, 352, 22}, "Steal");
}
void TurnPanel::update(const LanLobby& lobby)
{
    if (!lobby.turn()) return;
    if (plus_.empty()) reset();
    const auto& t = *lobby.turn(); const int local = lobby.localPlayerId();
    const auto actions = context(lobby);
    if (revision_ != lobby.colonyDraft()->revision() &&
        (actions.encounter || actions.discard || actions.steal || actions.friendshipChoice || actions.relief))
        cardsView_ = false;
    updatePlayerTrade(lobby, actions);
    reportButton_.setVisible(t.phase() == TurnPhase::Flight && !t.encounter().active());
    reportButton_.setText(flightReport_ ? "Flight" : "Production");
    if (!selectingShips(lobby)) shipPicker_.reset();
    if (!selectingSpaceports(lobby)) portPicker_.reset();
    updateFlight(lobby);
    if (revision_ != lobby.colonyDraft()->revision())
    {
        revision_ = lobby.colonyDraft()->revision();
        if (!t.pendingDiscards().contains(local)) discard_ = {};
        selectedHelping_.clear(); selectedRelief_.reset();
        cancelPresses();
    }
    enabled_ = actions.roll || actions.tradeAndBuild || actions.shake || actions.finishFlight;
    std::string label = t.phase() == TurnPhase::AwaitingProductionRoll ? "Roll Dice"
        : t.phase() == TurnPhase::TradeAndBuild ? "Finish Trade & Build"
        : t.phase() == TurnPhase::Flight ? "Finish Flight" : "Production pending";
    if (t.phase() == TurnPhase::Flight)
    {
        if (t.shakeRequired(*lobby.colonyDraft())) label = "Shake Mothership";
        else if (t.encounter().active()) enabled_ = false;
        else enabled_ = enabled_ && t.finishFlightRejection(*lobby.colonyDraft(),
            topology(lobby), *lobby.matchSetup()).empty();
    }
    if (t.pendingDiscards().contains(local))
    {
        enabled_ = actions.discard && handSize(discard_) == t.pendingDiscards().at(local);
        label = "Discard " + std::to_string(handSize(discard_)) + " / " + std::to_string(t.pendingDiscards().at(local));
    }
    action_.setText(lobby.placementPending() ? "Waiting for host..." : label);
    action_.setVisible(enabled_);
    const auto* hand = lobby.colonyDraft()->privateHand(local);
    for (int i = 0; i < 5; ++i)
    {
        const bool editing = actions.discard && hand;
        minus_[i].setVisible(editing && discard_[i] > 0);
        plus_[i].setVisible(editing && discard_[i] < (*hand)[i] && handSize(discard_) < t.pendingDiscards().at(local));
    }
    const auto roster = lobby.roster();
    for (std::size_t i = 0; i < roster.size(); ++i)
    {
        const int id = roster[i].id;
        targets_[i].setText("Steal from " + name(lobby, id));
        const bool allowed = actions.steal && id != local
            && lobby.colonyDraft()->players().at(id).resourceCount > 0;
        targets_[i].setVisible(allowed);
    }
    trade_.setVisible(tradeView_ == 0 && canTrade(lobby));
    for (int i = 0; i < 3; ++i) upgrades_[i].setVisible(tradeView_ == 1 && canBuy(lobby, static_cast<ShipUpgrade>(i)));
    for (int i = 0; i <= playersTab; ++i)
    {
        tabs_[i].setSelected(i == tradeView_);
        tabs_[i].setVisible(t.phase() == TurnPhase::TradeAndBuild);
    }
    for (int i = 0; i < 2; ++i)
    {
        shipTypes_[i].setSelected(i == static_cast<int>(shipType_));
        shipTypes_[i].setVisible(actions.tradeAndBuild && tradeView_ == 2);
    }
    buildPort_.setVisible(selectingSpaceports(lobby) && portRejection(lobby).empty());
    build_.setVisible(tradeView_ == 2 && buildRejection(lobby).empty());
    build_.setText(lobby.placementPending() ? "Waiting for host..." : "Confirm Build Ship");
    for (int i = 0; i < 5; ++i)
    {
        offers_[i].setSelected(i == static_cast<int>(offered_));
        requests_[i].setSelected(i == static_cast<int>(requested_));
        offers_[i].setVisible(actions.tradeAndBuild && tradeView_ == 0);
        requests_[i].setVisible(actions.tradeAndBuild && tradeView_ == 0);
    }
    if (feedbackRequest_ && !lobby.placementPending())
    {
        if (!lobby.placementError().empty()) feedback_ = "Rejected: " + lobby.placementError();
        else if (revision_ > feedbackRevision_)
        {
            if (feedbackRequest_->playerTrade) feedback_.clear();
            else if (feedbackRequest_->friendshipCard)
                feedback_ = "Claimed: " + std::string(FriendshipCardRules::definition(*feedbackRequest_->friendshipCard)->name) + ".";
            else if (feedbackRequest_->action == TurnAction::BuyFame)
                feedback_ = "Purchased one fame medal piece for 1 Goods.";
            else if (feedbackRequest_->action == TurnAction::HelpingHand)
                feedback_ = "Helping Hand completed. Your hand is updated.";
            else if (feedbackRequest_->action == TurnAction::ChooseRelief)
                feedback_ = feedbackRequest_->reliefResource ? "Galactic Relief resource received." : "Galactic Relief declined.";
            else if (feedbackRequest_->trade)
            {
                feedback_ = "Supply trade accepted at the applicable rate.";
            }
            else if (feedbackRequest_->spaceportBuild)
            {
                feedback_ = "Spaceport built (+1 VP). Open Ships to launch.";
                portPicker_.clearSelection();
            }
            else if (feedbackRequest_->shipBuild)
            {
                const auto choice = *feedbackRequest_->shipBuild;
                const auto* ship = lobby.colonyDraft()->boardState().shipAt(choice.launchNode);
                if (ship && ship->ownerPlayerId == local && ship->type == choice.type && ship->builtRevision > feedbackRevision_)
                {
                    feedback_ = std::string(shipName(ship->type)) + " constructed! ID: " + std::to_string(ship->id)
                        + " | Ships: " + std::to_string(lobby.colonyDraft()->boardState().shipCount(local)) + "/3";
                    shipPicker_.clearSelection();
                }
            }
            else if (feedbackRequest_->shipMove)
            {
                const auto id = feedbackRequest_->shipMove->shipId;
                if (lobby.colonyDraft()->boardState().tradeStationFounding(id)) stationFeedback_ = id;
                feedback_ = "Ship #" + std::to_string(id) + " movement accepted.";
                route_.clear();
            }
            else if (feedbackRequest_->foundingShip)
                feedback_ = "Colony established. Transport returned (+1 VP).";
            else if (feedbackRequest_->upgrade)
            {
                const auto choice = *feedbackRequest_->upgrade; const int i = static_cast<int>(choice);
                const auto cost = upgradeCost(choice);
                feedback_ = "Bought: -2 " + std::string(resourceName(cost.resource)) + ", +1 " + upgradeName(choice)
                    + " (" + std::to_string(lobby.colonyDraft()->players().at(local).equipment[i]) + "/" + std::to_string(equipmentCaps[i]) + ").";
            }
        }
        if (feedback_ == "Waiting for host...") feedback_.clear();
        feedbackRequest_.reset();
    }
    const int visible = t.phase() == TurnPhase::TradeAndBuild ? 11 : 13;
    reportScroll_ = std::clamp(reportScroll_, 0, std::max(0, static_cast<int>(reportLines(lobby).size()) - visible));
    updateFriendship(lobby);
    updateEncounter(lobby);
    // A concrete confirmation takes visual precedence over ending the phase.
    action_.setPrimary(!trade_.isVisible() && !build_.isVisible() && !buildPort_.isVisible()
        && !confirmMove_.isVisible() && !found_.isVisible() && !sendOffer_.isVisible());
}
void TurnPanel::handleEvent(const SDL_Event& event, LanLobby& lobby)
{
    if (!lobby.turn()) return;
    update(lobby);
    if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE || event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_RESIZED
        || event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) cancelPresses();
    if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.mouse_x >= 0 && event.wheel.mouse_x < 352
        && event.wheel.mouse_y >= (lobby.turn()->phase() == TurnPhase::TradeAndBuild ? 450 : 420) && event.wheel.mouse_y < 650
        && !friendshipPanel(lobby) && !lobby.turn()->encounter().active()
        && (lobby.turn()->phase() != TurnPhase::Flight || flightReport_)
        && (lobby.turn()->phase() != TurnPhase::TradeAndBuild || tradeView_ == 3))
    { reportScroll_ -= static_cast<int>(event.wheel.y * (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -3 : 3)); update(lobby); }
    if (handleFriendship(event,lobby)) return;
    if (handleEncounter(event,lobby)) return;
    const auto& t = *lobby.turn(); const int local = lobby.localPlayerId();
    if (t.phase() == TurnPhase::Flight)
    {
        if (reportButton_.handleEvent(event)) { flightReport_ = !flightReport_; cancelPresses(); update(lobby); return; }
        if (stop_.handleEvent(event) && context(lobby).movement && lobby.turn()->flight().interrupted(selectedShip_))
        { TurnRequest request{TurnAction::StopShip}; request.foundingShip = selectedShip_; submit(request, lobby); return; }
        if (found_.handleEvent(event) && foundingRejection(lobby).empty())
        {
            TurnRequest request{TurnAction::FoundColony}; request.foundingShip = selectedShip_;
            submit(request, lobby); return;
        }
        for (int i = 0; i < static_cast<int>(docks_.size()); ++i)
            if (docks_[i].handleEvent(event) && !route_.empty() && context(lobby).movement)
            { selectedDock_ = TradeStationDock{route_.back(), i}; update(lobby); return; }
        if (undo_.handleEvent(event) && !lobby.placementPending() && !route_.empty()) { route_.pop_back(); return; }
        if (clear_.handleEvent(event) && !lobby.placementPending()) { route_.clear(); return; }
        if (deselect_.handleEvent(event) && !lobby.placementPending())
        { selectedShip_ = 0; selectedPosition_.reset(); route_.clear(); return; }
        if (confirmMove_.handleEvent(event) && moveRejection(lobby).empty())
        {
            TurnRequest request{TurnAction::MoveShip}; request.shipMove = selectedMove();
            submit(request, lobby); return;
        }
    }
    if (t.phase() == TurnPhase::TradeAndBuild)
    {
        if (tradeView_ == playersTab && handlePlayerTrade(event, lobby)) return;
        for (int i = 0; i <= playersTab; ++i)
            if (tabs_[i].handleEvent(event)) { tradeView_ = i; cancelPresses(); update(lobby); return; }
        if (tradeView_ == 0)
        {
            for (int i = 0; i < 5; ++i)
            {
                if (offers_[i].handleEvent(event)) offered_ = static_cast<ResourceCard>(i);
                if (requests_[i].handleEvent(event)) requested_ = static_cast<ResourceCard>(i);
            }
            if (trade_.handleEvent(event) && canTrade(lobby))
            { TurnRequest request{TurnAction::TradeWithSupply}; request.trade = SupplyTrade{offered_, requested_}; submit(request,lobby); return; }
        }
        if (tradeView_ == 1)
            for (int i = 0; i < 3; ++i)
                if (upgrades_[i].handleEvent(event) && canBuy(lobby,static_cast<ShipUpgrade>(i)))
                { TurnRequest request{TurnAction::BuyMothershipUpgrade}; request.upgrade = static_cast<ShipUpgrade>(i); submit(request,lobby); return; }
        if (tradeView_ == 4 && buildPort_.handleEvent(event) && portRejection(lobby).empty())
        {
            TurnRequest request{TurnAction::BuildSpaceport};
            request.spaceportBuild = SpaceportBuildRequest{*portPicker_.selected()};
            submit(request, lobby);
            return;
        }
        if (tradeView_ == 2)
        {
            for (int i = 0; i < 2; ++i)
                if (shipTypes_[i].handleEvent(event) && !lobby.placementPending()) shipType_ = static_cast<ShipType>(i);
            if (build_.handleEvent(event) && buildRejection(lobby).empty())
            {
                TurnRequest request{TurnAction::BuildShip}; request.shipBuild = ShipBuildRequest{shipType_, *shipPicker_.selected()};
                submit(request, lobby); return;
            }
        }
    }
    if (t.pendingDiscards().contains(local) && !lobby.placementPending())
    {
        const auto* hand = lobby.colonyDraft()->privateHand(local);
        for (int i = 0; i < 5; ++i)
        {
            if (minus_[i].handleEvent(event) && discard_[i] > 0) --discard_[i];
            if (plus_[i].handleEvent(event) && hand && discard_[i] < (*hand)[i]) ++discard_[i];
        }
    }
    if (t.step() == ProductionStep::Steal)
    {
        const auto roster = lobby.roster();
        for (std::size_t i = 0; i < roster.size(); ++i)
            if (targets_[i].handleEvent(event) && !lobby.placementPending() && local == t.pilot1()
                && roster[i].id != local && lobby.colonyDraft()->players().at(roster[i].id).resourceCount)
            { lobby.requestTurnAction(TurnAction::Steal, roster[i].id); return; }
    }
    if (action_.handleEvent(event) && enabled_)
    {
        const auto action = t.pendingDiscards().contains(local) ? TurnAction::Discard
            : t.phase() == TurnPhase::AwaitingProductionRoll ? TurnAction::Roll
            : t.phase() == TurnPhase::TradeAndBuild ? TurnAction::FinishTradeAndBuild
            : t.shakeRequired(*lobby.colonyDraft()) ? TurnAction::ShakeMothership
            : TurnAction::FinishFlight;
        lobby.requestTurnAction(action, 0, action == TurnAction::Discard ? discard_ : ResourceHand{});
    }
    update(lobby);
}
std::vector<std::string> TurnPanel::reportLines(const LanLobby& lobby) const
{
    const auto& t = *lobby.turn(); const auto& report = t.report();
    std::vector<std::string> lines;
    if (!t.total()) { lines.push_back("Awaiting the production roll."); return lines; }
    lines.push_back("TURN " + std::to_string(t.turnNumber()) + " - PRODUCTION");
    if (report.reserveRequested != report.reserveCards)
        lines.push_back("RESERVE SUPPLY LOW - Production complete.");
    if (t.total() == 7)
    {
        lines.push_back("Seven: no planet production.");
        for (const auto& [id, n] : report.discarded) lines.push_back(name(lobby,id) + " discarded " + std::to_string(n) + " cards.");
        if (t.pendingDiscards().empty()) lines.push_back("Discard phase complete.");
        if (report.stolenFrom) lines.push_back("1 random card stolen from " + name(lobby, report.stolenFrom));
        if (report.stealSkipped) lines.push_back("Steal skipped: all opponents have empty hands.");
    }
    for (int i = 0; i < 5; ++i)
        if (report.shortages[i]) lines.push_back(std::string(resources[i]) + ": shortage; nobody receives production.");
    for (int id : lobby.colonyDraft()->order())
    {
        const auto awarded = report.awarded.find(id), claimed = report.claims.find(id);
        if (claimed != report.claims.end())
            for (int i = 0; i < 5; ++i)
                if (awarded != report.awarded.end() && awarded->second[i])
                    lines.push_back(name(lobby,id) + ": +" + std::to_string(awarded->second[i]) + " " + resources[i]);
        if (const auto bonus=report.friendshipBonuses.find(id); bonus!=report.friendshipBonuses.end())
            for(int i=0;i<5;++i) if(bonus->second[i] && !report.shortages[i])
                lines.push_back("  Includes +1 " + std::string(resources[i]) + " from Green Folk.");
        if(report.relief.contains(id)) lines.push_back(name(lobby,id) + (report.relief.at(id)==0 ? ": relief pending" : report.relief.at(id)==1 ? ": +1 Galactic Relief card" : ": relief declined / supply empty"));
        const auto reserve = report.reserveCards.find(id);
        if (reserve != report.reserveCards.end())
            lines.push_back(name(lobby,id).substr(0,20) + " received " + std::to_string(reserve->second)
                + " of " + std::to_string(report.reserveRequested.at(id)) + " reserve cards.");
    }
    const auto draw = lobby.colonyDraft()->privateReserveDraw(lobby.localPlayerId());
    if (handSize(draw))
    {
        std::string receipt = "Your draw";
        for (int i = 0; i < 5; ++i) if (draw[i]) receipt += "  " + std::to_string(draw[i]) + " " + resources[i];
        lines.push_back(receipt);
    }
    if (t.step() == ProductionStep::Complete) lines.push_back("Production complete.");
    return lines;
}
ResourceHand TurnPanel::emphasizedResources(const LanLobby& lobby) const
{
    ResourceHand result{};
    if (!lobby.turn()) return result;
    const auto actions = context(lobby);
    if (actions.discard) return discard_;
    if (actions.encounter) return encounterPayment_;
    if (actions.relief && selectedRelief_) result[static_cast<int>(*selectedRelief_)] = 1;
    if (friendshipPanel(lobby)) return result;
    if (actions.tradeAndBuild && tradeView_ == 2) return shipConstructionCost(shipType_);
    if (actions.tradeAndBuild && tradeView_ == 4) return spaceportCost;
    if (actions.tradeAndBuild && tradeView_ == 0)
    {
        result[static_cast<int>(offered_)] = 1;
        result[static_cast<int>(requested_)] = 1;
    }
    if (tradeView_ == playersTab &&
        (actions.offerTrade || actions.manageTrade || actions.respondTrade))
        for (int i=0;i<5;++i)
            result[i] = draftTerms_.offeredByActive[i] + draftTerms_.requestedFromPartner[i];
    return result;
}

void TurnPanel::render(SDL_Renderer* r, const LanLobby& lobby) const
{
    if (!lobby.turn()) return;
    const auto& t = *lobby.turn();
    const int local = lobby.localPlayerId();
    SDL_SetRenderDrawColor(r,240,240,250,255);
    if (t.step() == ProductionStep::Steal)
    {
        for (const auto& target : targets_) target.render(r);
    }
    else if (t.pendingDiscards().contains(local))
    {
        ui::text(r,{0,172,352,28},"Discard   "+std::to_string(handSize(discard_))+" / "+
            std::to_string(t.pendingDiscards().at(local)),22,ui::gold);
        for (int i=0;i<5;++i)
        {
            ui::text(r,{0,220.f+i*24,210,21},std::string(resources[i])+"     "+std::to_string(discard_[i]),16);
            minus_[i].render(r);
            plus_[i].render(r);
        }
    }
    action_.render(r);
    if (!action_.isVisible() && !lobby.placementError().empty())
        ui::wrap(r,{0,350,352,36},lobby.placementError(),16,ui::gold);
    else if (!action_.isVisible() && t.phase()==TurnPhase::Flight && context(lobby).movement)
        ui::wrap(r,{0,350,352,36},t.finishFlightRejection(*lobby.colonyDraft(),topology(lobby),*lobby.matchSetup()),16,ui::gold);
    else if (!action_.isVisible())
    {
        const auto actions = context(lobby);
        const char* hint = actions.encounter ? "Choose an encounter response below"
            : actions.respondTrade ? "Respond to the offer in Players"
            : actions.relief ? "Choose a resource or decline below"
            : actions.friendshipChoice ? "Choose a Friendship Card below"
            : actions.discard ? "Select the required number of cards"
            : "Hover over a player or resource to inspect";
        ui::text(r,{0,350,352,34},hint,16,ui::muted);
    }
    if (!lobby.placementError().empty() && action_.isVisible())
        ui::text(r,{0,637,352,20},lobby.placementError(),14,ui::gold);
    SDL_SetRenderDrawColor(r,210,220,235,255);
    cardsButton_.render(r);
    if (friendshipPanel(lobby)) { renderFriendship(r,lobby); return; }
    reportButton_.render(r);
    if (t.encounter().active()) { renderEncounter(r,lobby); return; }
    if (t.phase() == TurnPhase::Flight && !flightReport_) { renderFlight(r, lobby); return; }
    if (t.phase() == TurnPhase::TradeAndBuild)
    {
        renderTradeAndBuild(r,lobby);
        return;
    }
    const auto lines = reportLines(lobby);
    for (int i = 0; i < 13 && i + reportScroll_ < static_cast<int>(lines.size()); ++i)
        text(r,425.0f + i * 15,lines[i + reportScroll_]);
    if (lines.size() > 13) text(r,625,"Scroll here to read the full production report.");
}
void TurnPanel::cancelPresses()
{
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    for (auto* buttons : {&encounterOptions_, &encounterMinus_, &encounterPlus_}) for (auto& b : *buttons) b.handleEvent(lost);
    confirmEncounter_.handleEvent(lost);
    for (auto* button : {&nextPartner_, &sendOffer_, &editOffer_, &closeOffer_}) button->handleEvent(lost);
    for (auto& button : amounts_) button.handleEvent(lost);
    action_.handleEvent(lost); trade_.handleEvent(lost);
    build_.handleEvent(lost); buildPort_.handleEvent(lost);
    undo_.handleEvent(lost); clear_.handleEvent(lost); deselect_.handleEvent(lost); confirmMove_.handleEvent(lost);
    found_.handleEvent(lost); stop_.handleEvent(lost);
    reportButton_.handleEvent(lost);
    for(auto* button : {&cardsButton_, &collectionButton_, &confirmCard_, &confirmRelief_, &declineRelief_, &buyFame_, &confirmHelping_}) button->handleEvent(lost);
    for(auto* buttons : {&cardOptions_, &reliefOptions_, &helpingOptions_}) for(auto& button:*buttons) button.handleEvent(lost);
    shipPicker_.clearHover(); portPicker_.clearHover();
    pressedFlightNode_.reset();
    for (auto* buttons : {&minus_, &plus_, &targets_, &tabs_, &offers_, &requests_, &upgrades_, &shipTypes_, &docks_})
        for (auto& button : *buttons) button.handleEvent(lost);
}
bool TurnPanel::canTransact(const LanLobby& lobby) const
{
    return context(lobby).tradeAndBuild;
}
bool TurnPanel::canTrade(const LanLobby& lobby) const
{
    return canTransact(lobby) && supplyTradeRejection({offered_,requested_},
        *lobby.colonyDraft()->privateHand(lobby.localPlayerId()),lobby.turn()->supply(),lobby.turn()->tradeRate(*lobby.colonyDraft(),lobby.localPlayerId(),offered_)).empty();
}
bool TurnPanel::canBuy(const LanLobby& lobby, ShipUpgrade upgrade) const
{
    return canTransact(lobby) && upgradePurchaseRejection(upgrade,
        *lobby.colonyDraft()->privateHand(lobby.localPlayerId()),lobby.colonyDraft()->players().at(lobby.localPlayerId())).empty();
}
void TurnPanel::submit(const TurnRequest& request, LanLobby& lobby)
{
    feedbackRevision_ = lobby.colonyDraft()->revision(); feedbackRequest_ = request;
    feedback_ = "Waiting for host...";
    lobby.requestTurnAction(request);
    cancelPresses(); update(lobby);
}
void TurnPanel::renderTradeAndBuild(SDL_Renderer* r, const LanLobby& lobby) const
{
    for (const auto& tab : tabs_) tab.render(r);
    SDL_SetRenderDrawColor(r,240,240,250,255);
    const auto& state = *lobby.colonyDraft(); const int local = lobby.localPlayerId();
    if (tradeView_ == playersTab) renderPlayerTrade(r, lobby);
    else if (tradeView_ == 0)
    {
        if (!canTransact(lobby))
        {
            text(r,464,"SUPPLY");
            for (int i=0;i<5;++i)
                text(r,492.f+i*23,std::string(resources[i])+"    "+std::to_string(lobby.turn()->supply()[i]));
            return;
        }
        text(r,456,"TRADE WITH SUPPLY    /    You give");
        for (const auto& button : offers_) button.render(r);
        SDL_SetRenderDrawColor(r,240,240,250,255); text(r,507,"You receive:");
        for (const auto& button : requests_) button.render(r);
        SDL_SetRenderDrawColor(r,240,240,250,255);
        text(r,558,std::to_string(lobby.turn()->tradeRate(state,local,offered_)) + " " + resourceName(offered_) + " for 1 " + resourceName(requested_));
        if (const auto* hand = state.privateHand(local))
            text(r,576,"Your " + std::string(resourceName(offered_)) + ": " + std::to_string(hand->at(static_cast<int>(offered_)))
                + " | Supply " + resourceName(requested_) + ": " + std::to_string(lobby.turn()->supply()[static_cast<int>(requested_)]));
        if (trade_.isVisible()) trade_.render(r);
        else if (const auto* hand = state.privateHand(local))
        {
            const auto rate = lobby.turn()->tradeRate(state,local,offered_);
            const auto reason = supplyTradeRejection({offered_,requested_},*hand,lobby.turn()->supply(),rate);
            ui::text(r,{0,595,352,26},reason,16,ui::gold);
        }
        if(offered_ == ResourceCard::Goods && FriendshipCardRules::count(state.boardState(),local,FriendshipAbility::GoodsExchange))
            text(r,626,lobby.turn()->used(local,FriendshipUse::Goods) ? "Merchant special used; ordinary Goods rate 2:1." : "Merchant special exchange remaining: 1");
    }
    else if (tradeView_ == 1)
    {
        text(r,453,"MOTHERSHIP UPGRADES");
        for (int i = 0; i < 3; ++i)
        {
            SDL_SetRenderDrawColor(r,240,240,250,255);
            const auto upgrade = static_cast<ShipUpgrade>(i); const auto cost = upgradeCost(upgrade);
            text(r,473.0f + i*55, std::string(upgradeName(upgrade)) + " | Cost: " + std::to_string(cost.count) + " " + resourceName(cost.resource));
            text(r,489.0f + i*55,"Owned: " + std::to_string(state.players().at(local).equipment[i]) + " / " + std::to_string(equipmentCaps[i]));
            if (const auto* hand = state.privateHand(local); hand && !canBuy(lobby, upgrade))
                text(r,505.0f + i*55,"Have: " + std::to_string((*hand)[static_cast<int>(cost.resource)])
                    + " " + resourceName(cost.resource) + " | Need: "
                    + std::to_string(std::max(0, cost.count - (*hand)[static_cast<int>(cost.resource)])));
            upgrades_[i].render(r);
        }
    }
    else if (tradeView_ == 2)
    {
        text(r,453,"BUILD SHIP | In play: " + std::to_string(state.boardState().shipCount(local)) + " / 3");
        text(r,467,"Available transports: " + std::to_string(std::max(0,transportStock-state.boardState().shipCount(local))) + " / 3");
        for (const auto& button : shipTypes_) button.render(r);
        SDL_SetRenderDrawColor(r,240,240,250,255);
        text(r,518,std::string("Selected: ") + shipName(shipType_));
        text(r,533,"Cost: " + shipCostText(shipType_));
        if (selectingShips(lobby)) text(r,548,"Select a highlighted site at your spaceport.");
        if (shipPicker_.selected()) text(r,563,"Selected node: (" + std::to_string(shipPicker_.selected()->x) + ", " + std::to_string(shipPicker_.selected()->y) + ")");
        else text(r,563,"No node selected.");
        const auto reason = buildRejection(lobby);
        text(r,578,reason.empty() ? "Available launch site - ready to build." : reason.substr(0,50));
        if (reason.size() > 50) text(r,590,reason.substr(50,50));
        build_.render(r);
    }
    else if (tradeView_ == 4)
    {
        const auto& board = state.boardState();
        text(r,458,"BUILD SPACEPORT   |   " + std::to_string(board.spaceportCount(local)) + " / 3 built");
        text(r,480,"Cost   "+std::to_string(spaceportCost[2])+" Carbon + "+std::to_string(spaceportCost[3])+" Food     |   +1 VP");
        if (const auto* hand = state.privateHand(local))
            text(r,498,"Hand   " + std::to_string((*hand)[2]) + " Carbon, " + std::to_string((*hand)[3]) + " Food");
        if (selectingSpaceports(lobby))
        {
            text(r,528,"Select a highlighted colony on the board.");
            if (const auto node = portPicker_.selected())
                text(r,548,"Selected colony  (" + std::to_string(node->x) + ", " + std::to_string(node->y) + ")");
            const auto reason = portRejection(lobby);
            text(r,575,reason.empty() ? "Your colony will become a Spaceport." : reason);
            buildPort_.render(r);
        }
        else text(r,528,"Your Spaceports provide ship launch sites.");
    }
    else
    {
        const auto lines = reportLines(lobby);
        for (int i = 0; i < 11 && i + reportScroll_ < static_cast<int>(lines.size()); ++i)
            text(r,454.0f + i*15,lines[i+reportScroll_]);
        if (lines.size() > 11) text(r,621,"Scroll here for more production results.");
    }
    if (lobby.placementError().empty())
        ui::text(r,{0,640,352,19},feedback_,14,ui::cyan);
}

bool TurnPanel::selectingSpaceports(const LanLobby& lobby) const
{
    return tradeView_ == 4 && !cardsView_ && context(lobby).tradeAndBuild;
}
std::string TurnPanel::portRejection(const LanLobby& lobby) const
{
    if (!selectingSpaceports(lobby)) return "Wait for your Trade & Build opportunity.";
    const auto& state = *lobby.colonyDraft();
    const int local = lobby.localPlayerId();
    if (!availableShipyards(state.boardState(), local)) return "No shipyards left.";
    const auto& hand = *state.privateHand(local);
    if (const auto node = portPicker_.selected())
        return spaceportPurchaseRejection({*node}, local, state.boardState(), hand);
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.ownerPlayerId == local && settlement.type == SettlementType::Colony)
        {
            const auto reason = spaceportPurchaseRejection({node}, local, state.boardState(), hand);
            return reason.empty() ? "Choose a colony to enable confirmation." : reason;
        }
    return "No colonies to upgrade.";
}
bool TurnPanel::selectingShips(const LanLobby& lobby) const
{
    return !cardsView_ && context(lobby).tradeAndBuild && tradeView_ == 2;
}
std::string TurnPanel::buildRejection(const LanLobby& lobby) const
{
    if (lobby.placementPending()) return "Waiting for host...";
    if (!canTransact(lobby)) return "Wait for your Trade & Build opportunity.";
    const auto& state = *lobby.colonyDraft(); const int local = lobby.localPlayerId();
    if (const auto stock = shipStockRejection(shipType_, state.boardState(), local); !stock.empty()) return stock;
    if (state.constructionSites(local).empty()) return "No open launch sites at your spaceports.";
    if (!shipPicker_.selected()) return "Select a highlighted launch site.";
    return state.constructionRejection(local, {shipType_, *shipPicker_.selected()}, *state.privateHand(local));
}
void TurnPanel::handleBoardEvent(const SDL_Event& event, const LanLobby& lobby, const board::BoardTopology& topology,
    const BoardRenderer& camera, SDL_FRect viewport)
{
    update(lobby);
    if (selectingFlight(lobby)) { handleFlightBoardEvent(event, lobby, topology, camera, viewport); return; }
    if (selectingSpaceports(lobby)) portPicker_.handleEvent(event, topology, camera, viewport);
    if (selectingShips(lobby) && !lobby.placementPending()) shipPicker_.handleEvent(event,topology,camera,viewport);
}
void TurnPanel::renderConstructionSites(SDL_Renderer* renderer, const LanLobby& lobby, const BoardRenderer& camera, SDL_FRect viewport) const
{
    if (selectingFlight(lobby)) { renderRoute(renderer, lobby, camera, viewport); return; }
    const bool ports = selectingSpaceports(lobby);
    if (!ports && !selectingShips(lobby)) return;
    ui::Clip clip(renderer,viewport);
    const auto mark = [&](board::VertexCoord node, float radius, SDL_Color color) {
        const auto p = camera.toScreen(BoardRenderer::world(node),viewport);
        const SDL_FRect rect{static_cast<float>(p.x)-radius,static_cast<float>(p.y)-radius,2*radius,2*radius};
        SDL_SetRenderDrawColor(renderer,color.r,color.g,color.b,color.a); SDL_RenderRect(renderer,&rect);
    };
    const auto& state = *lobby.colonyDraft();
    if (ports)
    {
        for (const auto& [node, settlement] : state.boardState().settlements())
            if (spaceportPurchaseRejection({node}, lobby.localPlayerId(), state.boardState(), spaceportCost).empty())
                mark(node,11,{97,221,163,255});
    }
    else for (auto node : state.constructionSites(lobby.localPlayerId())) mark(node,9,{97,221,163,255});
    const auto& picker = ports ? portPicker_ : shipPicker_;
    if (picker.hovered()) mark(*picker.hovered(),12,{255,255,255,255});
    if (picker.selected()) mark(*picker.selected(),14,{255,210,65,255});
}
