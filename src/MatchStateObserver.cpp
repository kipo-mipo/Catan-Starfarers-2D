#include "MatchStateObserver.hpp"
#include <algorithm>

namespace
{
// Production receipts persist for the turn. Only call on the exact revision
// that resolves a pending theft. Keep the result in the local history.
bool describeSeven(ResourceUpdate& update, int local, const StartingColonyDraft& state,
                   const MatchTurnController& turn, const ResourceHand& before)
{
    update.cause = "Seven / combined hand changes.";
    const auto draw = state.privateReserveDraw(local);
    const auto& awards = turn.report().reserveCards;
    if (handSize(draw) != (awards.contains(local) ? awards.at(local) : 0)) return false;

    const int transfer = (local==turn.pilot1()) - (local==turn.report().stolenFrom);
    if (!transfer)
    {
        if (draw==update.delta) update.cause = "Seven / reserve draw.";
        return false;
    }

    // Remove the validated draw from the net change. Exactly one unit of
    // one resource must remain, with the correct sign for this recipient.
    std::optional<int> resource;
    for (int i=0; i<5; ++i)
    {
        const int change = update.delta[i] - draw[i];
        if (!change) continue;
        if (resource || change!=transfer || (change<0 && !before[i])) return false;
        resource=i;
    }
    if (!resource) return false;

    update.cause = std::string(transfer<0 ? "Theft -1 " : "Stole +1 ") + resourceName(static_cast<ResourceCard>(*resource));
    if (handSize(draw)) update.cause += "   /   Reserve";
    for (int i=0; i<5; ++i) if (draw[i])
        update.cause += " +" + std::to_string(draw[i]) + " " + resourceName(static_cast<ResourceCard>(i));
    return true;
}
}

void MatchStateObserver::reset() { *this = {}; }
void MatchStateObserver::add(int player, std::string description, int partner)
{
    activity_.push_front({player, std::move(description), partner});
    if (activity_.size() > 64) activity_.pop_back();
    changedPlayers_.insert(player);
}
void MatchStateObserver::observeDisplay(std::uint64_t match, const StartingColonyDraft& state,
    const MatchTurnController* turn, const PublicMatchSetup& view)
{
    if (match != match_ || local_) reset();
    if (match_ == match && state.revision() <= revision_) return;
    match_ = match;
    changedPlayers_.clear();
    const auto& board = state.boardState();
    // Keep this list explicit. The player feed also describes trade replies,
    // encounter outcomes and card choices that don't belong on the TV.
    if (turn && turn->total() && lastRollTurn_ != turn->turnNumber())
    {
        lastRollTurn_ = turn->turnNumber();
        add(turn->pilot1(), "rolled " + std::to_string(turn->total()) + " on turn " + std::to_string(lastRollTurn_) + ".");
    }
    if (turn)
        for (const auto& trade : turn->recentTrades())
            if (trade.revision > revision_) add(trade.agreement.active,"completed a trade with",trade.agreement.partner);
    for (const auto& [node, settlement] : board.settlements())
    {
        const auto old = board_.settlements().find(node);
        if (old == board_.settlements().end() || old->second.type != settlement.type)
            add(settlement.ownerPlayerId,settlement.type == SettlementType::Colony ? "established a colony." : "built a spaceport.");
    }
    for (const auto& ship : board.shipHistory())
    {
        const auto* old = board_.historicalShip(ship.id);
        if (!old) add(ship.ownerPlayerId,"launched a ship.");
        else if (old->position != ship.position) add(ship.ownerPlayerId,"moved a ship.");
    }
    for (const auto& [dock, station] : board.tradeStations())
        if (!board_.tradeStations().contains(dock)) add(station.ship.ownerPlayerId,"built a trade station.");
    for (const auto& [center, record] : view.discovery.records())
        if (discoveries_.insert(center).second) add(record.player,"discovered a sector.");
    if (turn && turn->winner(state)) add(turn->winner(state),"won the game!");
    revision_ = state.revision();
    board_ = board;
}

void MatchStateObserver::observe(std::uint64_t match, int local, const StartingColonyDraft& state, const MatchTurnController* turn, const PublicMatchSetup* view)
{
    if (match_ != match || local_ != local || (!players_.empty() && players_.size() != state.players().size()))
        reset();
    const auto* hand = state.privateHand(local);
    if (!hand && state.phase() == MatchSetupPhase::ReadyForFirstTurn) return;
    if (!players_.empty() && state.revision() <= revision_) return;
    const auto& board = state.boardState();
    if (!players_.empty())
    {
        changedPlayers_.clear();
        const bool consecutive = state.revision() == revision_ + 1;
        const bool exchanged = turn && turn_ && turn->playerTradeCount() > turn_->playerTradeCount();
        const bool tradeReceipts = exchanged && turn->playerTradeActions() - turn_->playerTradeActions() == state.revision() - revision_;
        if (hand_ && hand && !tradeReceipts)
        {
            ResourceUpdate update;
            update.before = handSize(*hand_); update.after = handSize(*hand); update.revision = state.revision();
            for (int i = 0; i < 5; ++i) update.delta[i] = (*hand)[i] - (*hand_)[i];
            update.cause = consecutive ? "Your hand changed." : "Combined observed hand changes.";
            bool theftReceipt = false;
            if (consecutive && turn && turn_)
            {
                if (turn_->phase() == TurnPhase::AwaitingProductionRoll && turn->total())
                {
                    const auto award = turn->report().awarded.find(local);
                    const auto draw = turn->report().reserveCards.find(local);
                    const int reserve = draw == turn->report().reserveCards.end() ? 0 : draw->second;
                    if (award != turn->report().awarded.end() && award->second == update.delta && reserve == 0)
                    {
                        update.sourcePlayer = turn->pilot1();
                        update.cause = "rolled " + std::to_string(turn->total()) + ". Planet production.";
                    }
                    else if (reserve) update.cause = "Production / private reserve draw.";
                }
                else if (turn_->pendingDiscards().contains(local) && !turn->pendingDiscards().contains(local))
                    update.cause = turn->report().reserveCards.contains(local) ? "Discard / private reserve resolution." : "Required discard completed.";
                else if (turn_->step() == ProductionStep::Steal && turn->report().stolenFrom
                    && turn->turnNumber() == turn_->turnNumber() && turn->report().completedRevision == state.revision())
                    theftReceipt = describeSeven(update,local,state,*turn,*hand_);
                else if (turn_->phase() == TurnPhase::TradeAndBuild && turn->transactionCount() == turn_->transactionCount() + 1)
                {
                    if (board.spaceportCount(local) > board_.spaceportCount(local)) update.cause = "Spaceport construction.";
                    else if (board.shipHistory().size() > board_.shipHistory().size()) update.cause = "Ship construction.";
                    else if (state.players().at(local).equipment != players_.at(local).equipment) update.cause = "Mothership upgrade purchased.";
                    else update.cause = "Supply trade completed.";
                }
            }
            if (theftReceipt || update.delta != ResourceHand{})
            {
                resources_.push_front(std::move(update));
                if (resources_.size() > 8) resources_.pop_back();
                changedPlayers_.insert(local);
            }
        }
        if (turn && turn->total() && (!turn_ || turn_->turnNumber() != turn->turnNumber() || !turn_->total()))
            add(turn->pilot1(), "rolled " + std::to_string(turn->total()) + ".");
        for (const auto& [id, player] : state.players())
        {
            const auto old = players_.find(id);
            if (old == players_.end()) continue;
            const int delta = player.resourceCount - old->second.resourceCount;
            if (delta && id != local) add(id, std::string(delta > 0 ? "gained " : "lost ") + std::to_string(std::abs(delta)) + " cards.");
            if (player.equipment != old->second.equipment) add(id, "mothership equipment changed.");
            if (player.fameMedalPieces != old->second.fameMedalPieces) add(id, "fame medals changed.");
        }
        for (const auto& ship : board.shipHistory())
        {
            const auto* old = board_.historicalShip(ship.id);
            if (!old) add(ship.ownerPlayerId, std::string("built ") + shipName(ship.type) + " #" + std::to_string(ship.id) + ".");
            else if (old->position != ship.position) add(ship.ownerPlayerId, "moved ship #" + std::to_string(ship.id) + ".");
        }
        std::set<board::VertexCoord> newlyFull;
        for (const auto& [dock, station] : board.tradeStations())
            if (!board_.tradeStations().contains(dock))
            {
                add(station.ship.ownerPlayerId, "transport returned; card entitlement saved.");
                if (board.outpostStationCount(dock.outpostCenter) == stationDockCount
                    && newlyFull.insert(dock.outpostCenter).second)
                    add(station.ship.ownerPlayerId, station.civilization + " outpost is full (5/5).");
                add(station.ship.ownerPlayerId, "established " + station.civilization + " station.");
            }
        for (const auto& [dock, station] : board.tradeStations()) if (station.friendshipCard) {
            const auto old=board_.tradeStations().find(dock);
            if(old==board_.tradeStations().end() || !old->second.friendshipCard)
                add(station.ship.ownerPlayerId,"claimed " + std::string(FriendshipCardRules::definition(*station.friendshipCard)->name) + ".");
        }
        for (const auto& [id,player] : state.players()) {
            const int bonus=FriendshipCardRules::speedBonus(board,id);
            if(bonus>FriendshipCardRules::speedBonus(board_,id)) add(id,"Scientist speed bonus is now +"+std::to_string(bonus)+".");
            if(turn && turn_) {
                const auto get=[id](const auto& t) { const auto it=t.friendshipUsage().find(id); return it==t.friendshipUsage().end()?FriendshipUsage{}:it->second; };
                const auto now=get(*turn), old=get(*turn_);
                if(now.count[0]>old.count[0]) add(id,"completed Merchant Goods 1:1 exchange.");
                if(now.count[1]>old.count[1]) add(id,"purchased a fame medal piece.");
                if(now.count[2]>old.count[2]) add(id,"used A Helping Hand.");
                if(now.count[3]>old.count[3]) add(id,"resolved Galactic Relief.");
            }
        }
        if(turn && turn->total() && (!turn_ || turn_->turnNumber()!=turn->turnNumber() || !turn_->total()))
            for(const auto& [id,bonuses]:turn->report().friendshipBonuses) for(int i=0;i<5;++i)
                if(bonuses[i] && !turn->report().shortages[i]) add(id,"received +1 " + std::string(resourceName(static_cast<ResourceCard>(i))) + " from Green Folk.");
        if(consecutive && !exchanged && turn && turn_ && turn->transactionCount()>turn_->transactionCount()) {
            const int actor=turn_->decisionPlayer();
            if(actor && board.paidSpaceportCount()==board_.paidSpaceportCount() && state.players().at(actor).equipment==players_.at(actor).equipment && board.shipHistory().size()==board_.shipHistory().size()) {
                bool merchantRate=false;
                for (const auto& receipt : turn->supplyReceipts())
                    if (receipt.revision==state.revision())
                        for (int i=0;i<5;++i)
                        {
                            auto type=static_cast<ResourceCard>(i);
                            if (receipt.cards.give[i] && turn_->tradeRate(state,actor,type)<supplyTradeRate(type))
                                merchantRate=true;
                        }
                add(actor,merchantRate ? "completed a Merchant improved-rate exchange." : "completed a supply exchange.");
            }
        }
        const auto oldMarkers = board_.friendshipMarkers();
        for (const auto& [civilization, owner] : board.friendshipMarkers())
        {
            const auto old = oldMarkers.find(civilization);
            if (old != oldMarkers.end() && old->second == owner) continue;
            if (old != oldMarkers.end()) add(old->second, "lost " + civilization + " marker (-2 VP).");
            add(owner, "gained " + civilization + " marker (+2 VP).");
        }
        for (const auto& [node, settlement] : board.settlements())
        {
            const auto old = board_.settlements().find(node);
            if (old == board_.settlements().end()) add(settlement.ownerPlayerId, settlement.founding ? "established a colony (+1 VP)." : "placed a starting colony.");
            if (settlement.upgrade && settlement.upgrade->revision > revision_)
            {
                add(settlement.ownerPlayerId, "built a Spaceport (+1 VP).");
                for (auto site : state.launchGeometry().at(node))
                    if (const auto* ship = board.shipAt(site); ship && ship->ownerPlayerId != settlement.ownerPlayerId)
                        add(ship->ownerPlayerId, "must vacate with ship #" + std::to_string(ship->id) + " next Flight if able.");
            }
            else if (old != board_.settlements().end() && old->second.type != settlement.type)
                add(settlement.ownerPlayerId, "chose a spaceport.");
        }
    }
    if (view) for (const auto& [center, record] : view->discovery.records())
        if (discoveries_.insert(center).second)
        {
            const auto sector = std::find_if(view->sectors.begin(), view->sectors.end(), [&](const auto& s) { return s.node == center; });
            if (sector == view->sectors.end()) continue;
            std::string description = "discovered ";
            description += sector->type == SectorContentType::AlienOutpost ? sector->civilization + " outpost"
                : sector->type == SectorContentType::Empty ? "empty space" : "a planetary system";
            constexpr const char* names[]{"Ore", "Fuel", "Carbon", "Food", "Goods"};
            for (const auto& planet : sector->planets)
            {
                std::string disc;
                if (const auto* production = std::get_if<ProductionDisc>(&planet.disc.content))
                    for (int roll : production->rolls) disc += (disc.empty() ? "" : "/") + std::to_string(roll);
                else if (const auto* pirate = std::get_if<PirateBaseDisc>(&planet.disc.content)) disc = "Pirate base " + std::to_string(pirate->cannonStrength);
                else if (const auto* ice = std::get_if<IcePlanetDisc>(&planet.disc.content)) disc = "Ice planet " + std::to_string(ice->requirement);
                add(record.player, std::string("revealed ") + names[static_cast<int>(planet.resource)] + " planet  " + disc);
            }
            // Keep the discovery summary visible at the top of the compact feed.
            add(record.player, description + " (ship #" + std::to_string(record.ship) + ").");
        }
    if (turn && turn->encounter().id) {
        const auto& encounter = turn->encounter();
        if (!turn_ || turn_->encounter().id != encounter.id)
            add(encounter.pilots.front(), std::string(encounterDefinition(encounter.card).global ? "began global encounter: " : "began prototype encounter: ") + encounterDefinition(encounter.card).title + ".");
        if (encounter.complete && encounter.history.empty() && encounter.id > revision_)
            add(encounter.pilots.front(), "global encounter complete: no mothership needed a response.");
        for (const auto& record : encounter.history) if (record.revision > revision_) {
            add(record.actor, record.kind == EncounterChoiceKind::Option ? "committed an encounter choice." : "resolved an encounter decision.");
            if (!record.outcome.empty()) add(record.actor,record.outcome);
            if (record.combat) {
                add(record.combat->pilot, "began encounter combat.");
                const auto& c = *record.combat;
                add(c.pilot, "combat " + std::to_string(c.active.strength()) + " vs " + std::to_string(c.opposing.strength()) + (c.won() ? ": victory." : ": defeat."));
            }
            for (const auto& effect : record.effects) {
                if (effect.resources) add(effect.player,std::to_string(effect.resources)+" resource cards.");
                if (effect.fame) add(effect.player, "fame pieces " + std::string(effect.fame > 0 ? "+" : "") + std::to_string(effect.fame) + ".");
                for (int i=0;i<3;++i) if (effect.equipment[i]) add(effect.player, std::string(effect.equipment[i]>0?"gained ":"lost ")+upgradeName(static_cast<ShipUpgrade>(i))+".");
                if (const auto* ship = board.findShip(effect.restrictedShip))
                    add(effect.player, "ship #" + std::to_string(ship->id) + (FlightRules::blockingSpaceport(state, *ship)
                        ? " must still leave the Spaceport." : " cannot move this Flight."));
            }
            if (encounter.complete && record.revision == encounter.history.back().revision) add(record.actor, "completed the encounter.");
        }
    }
    // After discovery messages so the completed transition stays visible at the top.
    if (view) for (const auto& sector : view->sectors) for (const auto& planet : sector.planets)
        if (const auto* record = board.liberation(planet.hex); record && !board_.liberation(planet.hex))
            add(record->player, std::holds_alternative<IcePlanetDisc>(planet.disc.content)
                ? "terraformed ice (+1 permanent VP)." : "defeated pirates (+1 permanent VP).");
    if (turn && turn->report().completedRevision > revision_)
        for (const auto& [id, requested] : turn->report().reserveRequested)
        {
            const int actual = turn->report().reserveCards.at(id);
            if (actual < requested)
                add(id, "received " + std::to_string(actual) + "/" + std::to_string(requested) + " reserve cards. Supply low.");
        }
    if (turn)
    {
        for (const auto& record : turn->recentTrades())
        {
            if (record.revision <= revision_) continue;
            const auto& deal = record.agreement;
            add(deal.active, "finalized a trade with", deal.partner);
            changedPlayers_.insert(deal.partner);
            if (local != deal.active && local != deal.partner) continue;
            ResourceUpdate receipt;
            receipt.revision = record.revision;
            receipt.cause = "Player trade completed.";
            receipt.before = local == deal.active ? record.activeBefore : record.partnerBefore;
            for (int i = 0; i < 5; ++i)
                receipt.delta[i] = (local == deal.active ? 1 : -1)
                    * (deal.terms.requestedFromPartner[i] - deal.terms.offeredByActive[i]);
            receipt.after = receipt.before + handSize(receipt.delta);
            resources_.push_front(receipt);
            if (resources_.size() > 8) resources_.pop_back();
        }
        const auto& open = turn->pendingTrade();
        if (open)
        {
            if (open->version > revision_)
                add(open->active, open->version == open->tradeId ? "offered a trade to everyone" : "revised the trade offer");
            for (const auto& [id, row] : open->responses)
            {
                if (row.version <= revision_ || row.status == PlayerTradeStatus::Waiting) continue;
                add(id, row.status == PlayerTradeStatus::Accepted ? "accepted an offer from"
                    : row.status == PlayerTradeStatus::Countered ? "countered an offer from"
                    : row.status == PlayerTradeStatus::Declined ? "declined an offer from"
                    : "withdrew agreement with", open->active);
            }
        }
        if (turn_ && turn_->pendingTrade() && !open && turn_->playerTradeCount() == turn->playerTradeCount())
            add(turn_->pendingTrade()->active, turn->tradeClosure() ? "canceled the trade offer" : "ended trading");
    }
    if (turn && turn->winner(state))
        add(turn->winner(state), "won the game!");
    match_ = match; local_ = local; revision_ = state.revision();
    hand_ = hand ? std::optional{*hand} : std::nullopt;
    board_ = board; players_ = state.players();
    turn_ = turn ? std::optional{*turn} : std::nullopt;
}
