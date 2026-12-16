#include "TurnPanel.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"
#include <algorithm>

namespace
{
constexpr const char* resources[]{"Ore", "Fuel", "Carbon", "Food", "Goods"};
std::string name(const LanLobby& lobby, int id)
{
    for (const auto& p : lobby.roster()) if (p.id == id) return p.name;
    return "Waiting";
}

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
    stackedShips_.clear(); encounterOptions_.clear(); encounterMinus_.clear(); encounterPlus_.clear();
    encounterSelection_.reset(); encounterPayment_ = {}; encounterRevision_ = 0;
    cardsView_ = false; collectionView_ = true; cardsScroll_ = 0;
    selectedCard_.reset(); selectedRelief_.reset(); selectedHelping_.clear();
    cardOptions_.clear(); reliefOptions_.clear(); helpingOptions_.clear();
    for(int i=0;i<5;++i) {
        cardOptions_.emplace_back(SDL_FRect{0,38.f+i*76,680,70}, "");
        reliefOptions_.emplace_back(SDL_FRect{i*122.f,44,112,100}, "");
    }
    for(int i=0;i<6;++i) helpingOptions_.emplace_back(SDL_FRect{(i%2)*344.f,248.f+(i/2)*54,336,46}, "");
    discard_ = {}; revision_ = 0; reportScroll_ = 0;
    selectedDock_.reset(); routes_.clear(); plannedShip_=0;
    selectedShip_ = 0; route_.clear(); pressedFlightNode_.reset(); selectedPosition_.reset();
    flightMatch_ = 0; flightTurn_ = flightPilot_ = 0; inFlight_ = false;
    topology_.reset(); topologyMatch_ = 0;
    view_ = View::None;
    portPicker_.reset(); shipPicker_.reset(); shipType_ = ShipType::Colony; shipTypes_.clear();
    for (int i = 0; i < 2; ++i)
        shipTypes_.emplace_back(SDL_FRect{i * 180.f, 482, 172, 28}, shipName(static_cast<ShipType>(i)));
    feedbackRequest_.reset(); feedback_.clear(); feedbackRevision_ = 0;
    offers_.clear(); requests_.clear(); upgrades_.clear();
    for (int i = 0; i < 3; ++i)
    {
        upgrades_.emplace_back(SDL_FRect{454,151.f+i*96,128,42}, "Purchase");
        upgrades_.back().setPrimary();
    }
    responses_.clear();
    for (int i = 0; i < 5; ++i)
    {
        requests_.emplace_back(SDL_FRect{108.f + i*116,42,108,68}, resources[i]);
        offers_.emplace_back(SDL_FRect{108.f + i*116,118,108,68}, resources[i]);
        responses_.emplace_back(SDL_FRect{514,299.f+i*42,158,34}, "Confirm Trade");
    }
    displayedVersion_ = localResponse_ = reviewVersion_ = 0;
    reviewing_ = 0;
    editingTrade_ = false;
    draftTerms_ = {};
    cancelPresses();
    minus_.clear(); plus_.clear(); targets_.clear(); enabled_ = false;
    SDL_Event event{}; event.type = SDL_EVENT_WINDOW_FOCUS_LOST; action_.handleEvent(event);
    for (int i = 0; i < 5; ++i)
    {
        const float y = 56.f + i*58;
        minus_.emplace_back(SDL_FRect{326,y,54,40}, "-");
        plus_.emplace_back(SDL_FRect{446,y,54,40}, "+");
    }
}

void TurnPanel::updateTargets(int local, const std::vector<LobbyPlayer>& roster,
                              const std::map<int,MatchPlayerState>& players)
{
    // Preserve a held press only while the same player occupies the same row.
    std::size_t index = 0;
    for (const auto& player : roster)
    {
        const auto it = players.find(player.id);
        if (player.id == local || it == players.end() || it->second.resourceCount <= 0) continue;
        if (index < targets_.size() && targets_[index].player != player)
            targets_.erase(targets_.begin()+index,targets_.end());
        if (index == targets_.size())
        {
            const SDL_FRect bounds{420,58.f+index*74,102,42};
            targets_.push_back({player,0,Button{bounds,"Steal"}});
            targets_.back().action.setPrimary();
        }
        targets_[index++].cards = it->second.resourceCount;
    }
    targets_.erase(targets_.begin()+index,targets_.end());
}

void TurnPanel::update(const LanLobby& lobby)
{
    if (!lobby.turn()) return;
    if (plus_.empty()) reset();
    if (lobby.turn()->phase()!=TurnPhase::TradeAndBuild && (view_==View::Ships || view_==View::Spaceports)) view_=View::None;
    const auto& t = *lobby.turn(); const int local = lobby.localPlayerId();
    const auto actions = context(lobby);
    if (revision_ != lobby.colonyDraft()->revision() &&
        (actions.encounter || actions.discard || actions.steal || actions.friendshipChoice || actions.relief))
        cardsView_ = false;
    updatePlayerTrade(lobby, actions);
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
    enabled_ = actions.tradeAndBuild || actions.finishFlight;
    std::string label = t.phase()==TurnPhase::TradeAndBuild ? "Finish Trade & Build" : "Finish Flight";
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
    if (actions.steal && local == t.pilot1()) updateTargets(local,lobby.roster(),lobby.colonyDraft()->players());
    else targets_.clear();
    for (int i = 0; i < 3; ++i) upgrades_[i].setVisible(view_ == View::Build && canBuy(lobby, static_cast<ShipUpgrade>(i)));
    shipsButton_.setVisible(actions.tradeAndBuild && view_==View::Build);
    portsButton_.setVisible(actions.tradeAndBuild && view_==View::Build);
    for (int i = 0; i < 2; ++i)
    {
        shipTypes_[i].setSelected(i == static_cast<int>(shipType_));
        shipTypes_[i].setVisible(actions.tradeAndBuild && view_ == View::Ships);
    }
    buildPort_.setVisible(selectingSpaceports(lobby) && portRejection(lobby).empty());
    build_.setVisible(view_ == View::Ships && buildRejection(lobby).empty());
    build_.setText(lobby.placementPending() ? "Waiting for host..." : "Confirm Build Ship");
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
                feedback_ = "Supply trade completed.";
                draftTerms_={}; trade_.setVisible(false); sendOffer_.setVisible(false);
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
    if (view_ == View::Report)
        reportScroll_ = std::clamp(reportScroll_,0,std::max(0,int(reportLines(lobby).size())-10));
    else reportScroll_ = 0;
    updateFriendship(lobby);
    updateEncounter(lobby);
    // A concrete confirmation takes visual precedence over ending the phase.
    action_.setPrimary(!trade_.isVisible() && !build_.isVisible() && !buildPort_.isVisible()
        && !confirmMove_.isVisible() && !found_.isVisible() && !sendOffer_.isVisible() && !showingResponses(lobby));
}
void TurnPanel::handleEvent(const SDL_Event& event, LanLobby& lobby)
{
    if (!lobby.turn()) return;
    update(lobby);
    if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE || event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_RESIZED
        || event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) cancelPresses();
    if (view_ == View::Report && !cardsView_)
    {
        if (event.type == SDL_EVENT_MOUSE_WHEEL)
        {
            reportScroll_ -= ui::wheelSteps(event)*2;
            update(lobby);
        }
        return;
    }
    if (handleFriendship(event,lobby)) return;
    if (handleEncounter(event,lobby)) return;
    const auto& t = *lobby.turn(); const int local = lobby.localPlayerId();
    if (t.phase() == TurnPhase::TradeAndBuild)
    {
        if ((view_ == View::Trade) && handlePlayerTrade(event, lobby)) return;
        if (view_ == View::Build)
        {
            const bool ships=shipsButton_.handleEvent(event);
            if (ships || portsButton_.handleEvent(event))
            {
                view_ = ships ? View::Ships : View::Spaceports;
                cancelPresses();
                update(lobby);
                return;
            }
        }
        if (view_ == View::Build)
            for (int i = 0; i < 3; ++i)
                if (upgrades_[i].handleEvent(event) && canBuy(lobby,static_cast<ShipUpgrade>(i)))
                { TurnRequest request{TurnAction::BuyMothershipUpgrade}; request.upgrade = static_cast<ShipUpgrade>(i); submit(request,lobby); return; }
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
    for (auto& target : targets_)
        if (target.action.handleEvent(event))
        {
            const int id = target.player.id;
            cancelPresses();
            lobby.requestTurnAction(TurnAction::Steal,id);
            update(lobby);
            return;
        }
    if (t.pendingDiscards().contains(local) && action_.handleEvent(event) && enabled_)
        lobby.requestTurnAction(TurnAction::Discard,0,discard_);
    update(lobby);
}
std::vector<std::string> TurnPanel::reportLines(const LanLobby& lobby) const
{
    const auto& t = *lobby.turn(); const auto& report = t.report();
    std::vector<std::string> lines;
    if (!t.total()) { lines.push_back("Awaiting the production roll."); return lines; }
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
    if (actions.tradeAndBuild && view_ == View::Ships) return shipConstructionCost(shipType_);
    if (actions.tradeAndBuild && view_ == View::Spaceports) return spaceportCost;
    if (drafting())
        return lobby.turn()->pendingTrade() && lobby.turn()->pendingTrade()->active != lobby.localPlayerId()
            ? draftTerms_.requestedFromPartner : draftTerms_.offeredByActive;
    return result;
}

void TurnPanel::render(SDL_Renderer* r, const LanLobby& lobby) const
{
    if (!lobby.turn()) return;
    const auto& t = *lobby.turn();
    const int local = lobby.localPlayerId();
    using namespace ui;
    using std::to_string;
    if (!targets_.empty())
    {
        text(r,{0,0,540,30},"You rolled a 7. Take one random resource from an opponent.",bodySize,muted);
        for (const auto& target : targets_)
        {
            const auto& p = target.player;
            const float y = target.action.rect().y-11;
            box(r,{0,y,540,64});
            ui::identity(r,{16,y,275,64},p.name,{p.color.r,p.color.g,p.color.b,255});
            text(r,{298,y,102,64},to_string(target.cards)+(target.cards==1 ? " card" : " cards"),18,muted,Align::Right);
            target.action.render(r);
        }
        return;
    }
    if (t.pendingDiscards().contains(local))
    {
        const auto& hand = *lobby.colonyDraft()->privateHand(local);
        text(r,{0,0,510,30},"Select "+to_string(t.pendingDiscards().at(local))+" cards to return to the supply.",20,muted);
        for (int i=0;i<5;++i)
        {
            const float y = minus_[i].rect().y-6;
            box(r,{0,y,512,52});
            art::resource(r,i,{10,y+4,44,44});
            text(r,{70,y,120,52},resources[i],20);
            text(r,{180,y,130,52},to_string(hand[i])+" in hand",18,muted);
            text(r,{380,y,66,52},to_string(discard_[i]),22,cyan,Align::Center);
            minus_[i].render(r);
            plus_[i].render(r);
        }
        action_.render(r);
        return;
    }
    if (friendshipPanel(lobby) && view_ != View::Report) { renderFriendship(r,lobby); return; }
    if (t.encounter().active() && view_ != View::Report) { renderEncounter(r,lobby); return; }
    if (t.phase() == TurnPhase::TradeAndBuild && view_ != View::Report)
    {
        renderTradeAndBuild(r,lobby);
        return;
    }
    box(r,{0,0,600,64});
    text(r,{16,0,370,64},"Turn "+to_string(t.turnNumber())+"   /   "+name(lobby,t.pilot1()),headingSize,cyan);
    if (t.total())
    {
        for (int i=0;i<2;++i)
        {
            const SDL_FRect die{410.f+i*48,12,40,40};
            fill(r,die,ink);
            text(r,die,to_string(i?t.die2():t.die1()),22,navy,Align::Center);
        }
        text(r,{512,0,72,64},"= "+to_string(t.total()),28,gold);
    }
    const auto lines = reportLines(lobby);
    for (int i=0;i<10 && i+reportScroll_<int(lines.size());++i)
    {
        const float y=76.f+i*36;
        if (i%2==0) fill(r,{0,y,586,36},panel);
        text(r,{14,y,560,36},lines[i+reportScroll_],18);
    }
    scrollbar(r,{0,76,600,360},reportScroll_,10,int(lines.size()));
}

void TurnPanel::cancelPresses()
{
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    for (auto* buttons : {&encounterOptions_, &encounterMinus_, &encounterPlus_}) for (auto& b : *buttons) b.handleEvent(lost);
    encounterPress_.reset();
    for (auto& [id,button] : stackedShips_) button.handleEvent(lost);
    confirmEncounter_.handleEvent(lost);
    for (auto* button : {&clearTrade_, &shipsButton_, &portsButton_, &sendOffer_, &editOffer_, &closeOffer_}) button->handleEvent(lost);
    for (auto& button : responses_) button.handleEvent(lost);
    action_.handleEvent(lost); trade_.handleEvent(lost);
    build_.handleEvent(lost); buildPort_.handleEvent(lost);
    confirmMove_.handleEvent(lost);
    found_.handleEvent(lost); stop_.handleEvent(lost);
    reportButton_.handleEvent(lost);
    for(auto* button : {&cardsButton_, &ownedButton_, &collectionButton_, &confirmCard_, &confirmRelief_, &declineRelief_, &buyFame_, &confirmHelping_}) button->handleEvent(lost);
    for(auto* buttons : {&cardOptions_, &reliefOptions_, &helpingOptions_}) for(auto& button:*buttons) button.handleEvent(lost);
    shipPicker_.clearHover(); portPicker_.clearHover();
    pressedFlightNode_.reset();
    for (auto& row : targets_) row.action.handleEvent(lost);
    for (auto* buttons : {&minus_, &plus_, &offers_, &requests_, &upgrades_, &shipTypes_})
        for (auto& button : *buttons) button.handleEvent(lost);
}
bool TurnPanel::canTransact(const LanLobby& lobby) const
{
    return context(lobby).tradeAndBuild;
}
bool TurnPanel::canTrade(const LanLobby& lobby) const
{
    const int id=lobby.localPlayerId();
    return canTransact(lobby) && drafting() && quoteSupply({draftTerms_.offeredByActive,draftTerms_.requestedFromPartner},
        *lobby.colonyDraft()->privateHand(id),lobby.turn()->supply(),lobby.colonyDraft()->boardState(),id,
        lobby.turn()->used(id,FriendshipUse::Goods)).error.empty();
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

    if (view_ == View::Trade) { renderPlayerTrade(r,lobby); return; }
    if (view_ != View::Build) return;

    using namespace ui;
    using std::to_string;
    const auto& state = *lobby.colonyDraft();
    const int local = lobby.localPlayerId();
    const auto& player = state.players().at(local);
    for (const auto* button : {&shipsButton_,&portsButton_})
    {
        if (!button->isVisible()) continue;
        button->render(r);
        const auto b = button->rect();
        art::icon(r,button==&shipsButton_ ? art::Icon::Ship : art::Icon::Port,{b.x+16,b.y+12,56,56});
    }
    text(r,{0,92,600,36},"Mothership upgrades",headingSize,cyan);
    for (int i=0;i<3;++i)
    {
        const auto upgrade = static_cast<ShipUpgrade>(i);
        const auto cost = upgradeCost(upgrade);
        const int resource = int(cost.resource), count = player.equipment[i], cap = equipmentCaps[i];
        const float y = upgrades_[i].rect().y-22;
        box(r,{0,y,600,86});
        art::icon(r,static_cast<art::Icon>(i),{14,y+13,60,60});
        text(r,{88,y+10,170,30},upgradeName(upgrade),22);
        progress(r,{88,y+54,112,8},count,cap);
        text(r,{210,y+42,66,28},to_string(count)+" / "+to_string(cap),18,muted);
        art::resource(r,resource,{284,y+19,48,48});
        text(r,{340,y+14,84,30},"x "+to_string(cost.count),22);
        text(r,{340,y+44,84,24},resourceName(cost.resource),16,muted);
        if (upgrades_[i].isVisible()) upgrades_[i].render(r);
        else if (const auto* hand = state.privateHand(local))
        {
            const int missing = cost.count-(*hand)[resource];
            const auto reason = count>=cap ? std::string("At capacity") : missing>0 ?
                "Need "+to_string(missing)+" more "+resourceName(cost.resource) : "Waiting for host";
            text(r,{420,y,170,86},reason,18,gold,Align::Center);
        }
    }
}

bool TurnPanel::selectingSpaceports(const LanLobby& lobby) const
{
    return view_ == View::Spaceports && !cardsView_ && context(lobby).tradeAndBuild;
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
    return !cardsView_ && context(lobby).tradeAndBuild && view_ == View::Ships;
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
    if (choosingShip(lobby)) { highlightShips(renderer,lobby,camera,viewport); return; }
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
