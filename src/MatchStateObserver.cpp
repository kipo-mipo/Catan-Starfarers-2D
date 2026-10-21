#include "MatchStateObserver.hpp"
#include <algorithm>

void MatchStateObserver::reset() { *this = {}; }
void MatchStateObserver::add(int player, std::string description)
{
    activity_.push_front({player, std::move(description)});
    if (activity_.size() > 12) activity_.pop_back();
    changedPlayers_.insert(player);
}
void MatchStateObserver::observe(std::uint64_t match, int local, const StartingColonyDraft& state, const MatchTurnController* turn)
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
        if (hand_ && hand)
        {
            ResourceUpdate update;
            update.before = handSize(*hand_); update.after = handSize(*hand); update.revision = state.revision();
            for (int i = 0; i < 5; ++i) update.delta[i] = (*hand)[i] - (*hand_)[i];
            update.cause = consecutive ? "Your hand changed." : "Combined observed hand changes.";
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
                else if (!turn_->report().stolenFrom && turn->report().stolenFrom == local)
                    update.cause = "Random theft / private reserve resolution.";
                else if (turn_->phase() == TurnPhase::TradeAndBuild && turn->transactionCount() == turn_->transactionCount() + 1)
                {
                    if (board.shipHistory().size() > board_.shipHistory().size()) update.cause = "Ship construction.";
                    else if (state.players().at(local).equipment != players_.at(local).equipment) update.cause = "Mothership upgrade purchased.";
                    else update.cause = "Supply trade completed.";
                }
            }
            if (update.delta != ResourceHand{})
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
            if (player.equipment != old->second.equipment) add(id, "upgraded mothership equipment.");
            if (player.fameMedalPieces != old->second.fameMedalPieces) add(id, "fame medals changed.");
        }
        for (const auto& ship : board.shipHistory())
        {
            const auto* old = board_.historicalShip(ship.id);
            if (!old) add(ship.ownerPlayerId, std::string("built ") + shipName(ship.type) + " #" + std::to_string(ship.id) + ".");
            else if (old->position != ship.position) add(ship.ownerPlayerId, "moved ship #" + std::to_string(ship.id) + ".");
        }
        for (const auto& [node, settlement] : board.settlements())
        {
            const auto old = board_.settlements().find(node);
            if (old == board_.settlements().end()) add(settlement.ownerPlayerId, settlement.founding ? "established a colony (+1 VP)." : "placed a starting colony.");
            else if (old->second.type != settlement.type) add(settlement.ownerPlayerId, "chose a spaceport.");
        }
    }
    match_ = match; local_ = local; revision_ = state.revision();
    hand_ = hand ? std::optional{*hand} : std::nullopt;
    board_ = board; players_ = state.players();
    turn_ = turn ? std::optional{*turn} : std::nullopt;
}
