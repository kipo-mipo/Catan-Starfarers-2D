#include "MatchTurnController.hpp"
#include <algorithm>
#include <istream>
#include <ostream>
#include <stdexcept>

namespace
{
constexpr std::size_t historyLimit = 12;

void require(bool ok, const char* error)
{
    if (!ok) throw std::runtime_error(error);
}

void add(ResourceHand& total, const ResourceHand& cards, int sign = 1)
{
    for (int i = 0; i < 5; ++i) total[i] += sign * cards[i];
}
}

bool MatchTurnController::mayRespond(int sender, TurnAction action) const
{
    if (phase_ != TurnPhase::TradeAndBuild || tradingPermission() != TradingPermission::SupplyAndPlayers
        || !pendingTrade_ || pendingTrade_->active != decisionPlayer() || !pendingTrade_->responses.contains(sender)) return false;
    const auto& row = pendingTrade_->responses.at(sender);
    if (action == TurnAction::WithdrawPlayerTrade) return row.agreed();
    if (action == TurnAction::CounterPlayerTrade) return row.status != PlayerTradeStatus::Accepted;
    return !row.agreed() && (action == TurnAction::AcceptPlayerTrade
        || (action == TurnAction::RejectPlayerTrade && row.status != PlayerTradeStatus::Declined));
}

void MatchTurnController::applyPlayerTrade(const TurnRequest& request, int sender, StartingColonyDraft& state)
{
    require(phase_ == TurnPhase::TradeAndBuild && tradingPermission() == TradingPermission::SupplyAndPlayers,
        "Player trading is unavailable in this phase.");
    const auto& intent = *request.playerTrade;
    const auto action = request.action;
    const auto revision = state.revision() + 1;
    const int active = decisionPlayer();
    const bool opening = action == TurnAction::ProposePlayerTrade;
    const bool revising = action == TurnAction::RevisePlayerTrade;
    const bool counter = action == TurnAction::CounterPlayerTrade;
    const bool finalize = action == TurnAction::FinalizePlayerTrade;
    if (opening)
        require(!pendingTrade_ && sender == active, "A trade is already open.");
    else
    {
        require(pendingTrade_ && pendingTrade_->tradeId == intent.tradeId && pendingTrade_->version == intent.version,
            "Trade changed. Review the latest offer.");
        if (finalize || revising || action == TurnAction::CancelPlayerTrade)
            require(sender == active, "Only the initiating player can do that.");
        else
            require(sender == intent.responder && mayRespond(sender, action), "Not your trade decision.");
        if (intent.responder)
            require(pendingTrade_->responses.contains(intent.responder)
                && pendingTrade_->responses.at(intent.responder).version == intent.responseVersion,
                "Response changed. Review the latest offer.");
    }

    if (opening || revising || counter)
    {
        require(PlayerTradeRules::valid(intent.terms, order_.size()), "Invalid trade quantities.");
        require(opening || intent.terms != pendingTrade_->terms, "Change the terms first.");
        const auto& cost = counter ? intent.terms.requestedFromPartner : intent.terms.offeredByActive;
        require(PlayerTradeRules::covers(state.privateHands_.at(sender), cost), "You lack the offered resources.");
    }
    if (opening || revising)
    {
        const auto id = opening ? revision : pendingTrade_->tradeId;
        tradeClosure_.reset();
        pendingTrade_ = PendingPlayerTrade{id, revision, active, intent.terms};
        for (int player : order_)
            if (player != active) pendingTrade_->responses.emplace(player, PlayerTradeResponse{revision});
    }
    else if (action == TurnAction::CancelPlayerTrade)
    {
        tradeClosure_ = action;
        pendingTrade_.reset();
    }
    else if (finalize)
    {
        const auto& offer = *pendingTrade_;
        const auto& row = offer.responses.at(intent.responder);
        require(row.agreed(), "Partner agreement required.");
        const auto& terms = row.counter ? *row.counter : offer.terms;
        auto& mine = state.privateHands_.at(active);
        auto& theirs = state.privateHands_.at(intent.responder);
        const auto& give = terms.offeredByActive;
        const auto& take = terms.requestedFromPartner;
        require(PlayerTradeRules::covers(mine, give), "Trade unavailable: offered resources are no longer in your hand.");
        require(PlayerTradeRules::covers(theirs, take), "Trade terms are no longer available.");

        // All writes are to the same tentative match copy as a purchase.
        PlayerTradeAgreement deal{offer.tradeId, row.version, offer.version, active, intent.responder, terms, row.status};
        recentTrades_.push_back({deal, number_, revision, handSize(mine), handSize(theirs)});
        if (recentTrades_.size() > historyLimit) recentTrades_.erase(recentTrades_.begin());
        mine = PlayerTradeRules::after(mine, give, take);
        theirs = PlayerTradeRules::after(theirs, take, give);
        auto& totals = transfers_[deal.partner];
        ++totals.count;
        add(totals.given, take);
        add(totals.received, give);
        ++completedTrades_;
        pendingTrade_.reset();
    }
    else
    {
        auto& row = pendingTrade_->responses.at(sender);
        if (counter)
        {
            require(row.counter != intent.terms, "Change your counteroffer first.");
            row = {revision, PlayerTradeStatus::Countered, intent.terms};
        }
        else if (action == TurnAction::AcceptPlayerTrade)
        {
            require(PlayerTradeRules::covers(state.privateHands_.at(sender), pendingTrade_->terms.requestedFromPartner),
                "You lack the requested resources.");
            row = {revision, PlayerTradeStatus::Accepted};
        }
        else row = {revision, action == TurnAction::WithdrawPlayerTrade
            ? PlayerTradeStatus::Withdrawn : PlayerTradeStatus::Declined};
    }
    ++tradeActions_;
    ++turnTradeActions_;
}

ResourceHand MatchTurnController::tradeDelta(int player) const
{
    ResourceHand change{};
    for (const auto& [partner, totals] : transfers_)
    {
        if (player != partner && player != pilot1()) continue;
        const int sign = player == partner ? 1 : -1;
        add(change, totals.received, sign);
        add(change, totals.given, -sign);
    }
    return change;
}

bool MatchTurnController::validTradeHand(const MatchTurnController& previous, int id,
    const ResourceHand& oldHand, const ResourceHand& hand, std::uint64_t elapsed) const
{
    if (number_ != previous.number_) return true;
    if (elapsed==1 && supplyReceipts_.size()==previous.supplyReceipts_.size()+1)
    {
        const auto& receipt=supplyReceipts_.back();
        if (id!=receipt.player) return oldHand==hand;
        return PlayerTradeRules::covers(oldHand,receipt.cards.give)
            && PlayerTradeRules::after(oldHand,receipt.cards.give,receipt.cards.receive)==hand;
    }
    if (tradeActions_ - previous.tradeActions_ != elapsed)
    {
        // During Pilot 1's opportunity only that pilot can change the supply.
        // Helping Hand is a private draw, so its contents cannot be reconstructed.
        if (phase_ != TurnPhase::TradeAndBuild || pilotStage_ || previous.phase_ != phase_
            || used(pilot1(), FriendshipUse::Helping) != previous.used(pilot1(), FriendshipUse::Helping)) return true;
        ResourceHand expected = oldHand;
        add(expected, tradeDelta(id));
        add(expected, previous.tradeDelta(id), -1);
        if (id == pilot1())
        {
            add(expected, previous.supply_);
            add(expected, supply_, -1);
        }
        return hand == expected;
    }
    // Even across skipped offers the net change is public. Replay the exact
    // payments too when every new deal still fits in the history window.
    ResourceHand expected = oldHand;
    const auto count = completedTrades_ - previous.completedTrades_;
    if (count <= recentTrades_.size())
    {
        for (auto i = recentTrades_.size() - count; i < recentTrades_.size(); ++i)
        {
            const auto& deal = recentTrades_[i].agreement;
            if (id != deal.active && id != deal.partner) continue;
            const auto& give = id == deal.active ? deal.terms.offeredByActive : deal.terms.requestedFromPartner;
            const auto& take = id == deal.active ? deal.terms.requestedFromPartner : deal.terms.offeredByActive;
            if (!PlayerTradeRules::covers(expected, give)) return false;
            expected = PlayerTradeRules::after(expected, give, take);
        }
    }
    else
    {
        add(expected, tradeDelta(id));
        add(expected, previous.tradeDelta(id), -1);
    }
    return hand == expected;
}

void MatchTurnController::writeTrades(std::ostream& out) const
{
    const auto bundle = [&](const ResourceHand& cards) { for (int n : cards) out << ' ' << n; };
    const auto terms = [&](const PlayerTradeTerms& value) {
        bundle(value.offeredByActive);
        bundle(value.requestedFromPartner);
    };
    out << " TRADES " << tradeActions_ << ' ' << turnTradeActions_ << ' ' << completedTrades_
        << ' ' << transfers_.size();
    for (const auto& [partner, totals] : transfers_)
    {
        out << ' ' << partner << ' ' << totals.count;
        bundle(totals.given);
        bundle(totals.received);
    }
    out << ' ' << recentTrades_.size();
    for (const auto& entry : recentTrades_)
    {
        out << ' ' << entry.turn << ' ' << entry.revision << ' ' << entry.activeBefore << ' ' << entry.partnerBefore;
        const auto& deal = entry.agreement;
        out << ' ' << deal.tradeId << ' ' << deal.version << ' ' << deal.active << ' ' << deal.partner
            << ' ' << static_cast<int>(deal.status);
        terms(deal.terms);
        out << ' ' << deal.termsVersion;
    }
    out << ' ' << bool(pendingTrade_);
    if (pendingTrade_)
    {
        const auto& offer = *pendingTrade_;
        out << ' ' << offer.tradeId << ' ' << offer.version << ' ' << offer.active;
        terms(offer.terms);
        out << ' ' << offer.responses.size();
        for (const auto& [id, row] : offer.responses)
        {
            out << ' ' << id << ' ' << row.version << ' ' << static_cast<int>(row.status);
            if (row.counter) terms(*row.counter);
        }
    }
    out << ' ' << (tradeClosure_ ? static_cast<int>(*tradeClosure_) : -1);
}

void MatchTurnController::readTrades(std::istream& in, const StartingColonyDraft& state)
{
    const auto read = [&](int low, int high) {
        int n;
        require(bool(in >> n) && n >= low && n <= high, "Invalid player trade field.");
        return n;
    };
    const int revision = static_cast<int>(state.revision());
    const int limit = PlayerTradeRules::limit(order_.size());
    const auto bundle = [&](ResourceHand& hand, int maximum) {
        for (int& n : hand) n = read(0, maximum);
    };
    std::string marker;
    require(bool(in >> marker) && marker == "TRADES", "Missing player trades.");
    tradeActions_ = read(0, revision);
    turnTradeActions_ = read(0, static_cast<int>(tradeActions_));
    completedTrades_ = read(0, static_cast<int>(tradeActions_ / 3));
    require((number_ > 1 || tradeActions_ == turnTradeActions_)
        && (phase_ >= TurnPhase::TradeAndBuild || !turnTradeActions_), "Trades outside Trade & Build.");

    const int partners = read(0, 5);
    int remaining = static_cast<int>(turnTradeActions_ / 3);
    for (int i = 0; i < partners; ++i)
    {
        const int partner = read(1, 6);
        require(PlayerTradeRules::participants(order_, pilot1(), partner) && !transfers_.contains(partner),
            "Invalid trade partner.");
        auto& totals = transfers_[partner];
        totals.count = read(1, remaining);
        remaining -= totals.count;
        bundle(totals.given, limit * totals.count);
        bundle(totals.received, limit * totals.count);
    }

    // Pilot 1 must have acted before any Pilot 2 construction or Flight.
    std::uint64_t end = state.revision() + 1;
    if (phase_ == TurnPhase::Flight) end -= currentFlightActions() + (pilot2() ? 2 : 1) + pilotStage_;
    else if (pilotStage_) --end;
    if (flight_.turn == number_ && flight_.shakeRevision)
        end = std::min(end, flight_.shakeRevision - (pilot2() ? 2 : 1));
    std::set<std::uint64_t> occupied;
    for (const auto& move : flight_.moves) occupied.insert(move.revision);
    for (const auto& entry : encounter_.history) occupied.insert(entry.revision);
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.founding) occupied.insert(settlement.founding->revision);
    for (const auto& [dock, station] : state.boardState().tradeStations())
    {
        occupied.insert(station.foundingRevision);
        occupied.insert(station.claimRevision);
    }
    const auto purchase = [&](int player, int turn, std::uint64_t when) {
        occupied.insert(when);
        if (turn == number_ && player == pilot2() && when) end = std::min(end, when - 1);
    };
    for (const auto& ship : state.boardState().shipHistory())
        if (ship.builtTurn) purchase(ship.ownerPlayerId, ship.builtTurn, ship.builtRevision);
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.upgrade) purchase(settlement.ownerPlayerId, settlement.upgrade->turn, settlement.upgrade->revision);
    for (const auto& [id, usage] : friendshipUsage_)
        for (int i = 0; i < 3; ++i) if (usage.count[i]) purchase(id, usage.turn[i], usage.revision[i]);

    const auto terms = [&] {
        PlayerTradeTerms result;
        bundle(result.offeredByActive, limit);
        bundle(result.requestedFromPartner, limit);
        require(PlayerTradeRules::valid(result, order_.size()), "Invalid trade terms.");
        return result;
    };
    const auto validateOffer = [&](int turn, int active, std::uint64_t id, std::uint64_t version) {
        require(active == order_[(turn - 1) % order_.size()]
            && !occupied.contains(id) && !occupied.contains(version)
            && (turn != number_ || (id > report_.completedRevision && version < end)),
            "Invalid trade offer.");
    };

    const auto size = static_cast<std::size_t>(read(0, static_cast<int>(historyLimit)));
    require(size == std::min<std::uint64_t>(completedTrades_, historyLimit), "Incomplete trade history.");
    for (std::size_t i = 0; i < size; ++i)
    {
        CompletedPlayerTrade entry;
        entry.turn = read(i ? recentTrades_.back().turn : 1, number_);
        entry.revision = read(1, revision);
        entry.activeBefore = read(1, limit * 5);
        entry.partnerBefore = read(1, limit * 5 - entry.activeBefore);
        auto& deal = entry.agreement;
        deal.tradeId = read(1, revision);
        deal.version = read(static_cast<int>(deal.tradeId) + 1, revision);
        deal.active = read(1, 6);
        deal.partner = read(1, 6);
        deal.status = static_cast<PlayerTradeStatus>(read(1, 2));
        deal.terms = terms();
        deal.termsVersion = read(static_cast<int>(deal.tradeId), static_cast<int>(deal.version) - 1);
        validateOffer(entry.turn, deal.active, deal.tradeId, deal.termsVersion);
        const auto initial = state.plan().totalPlacements + 3 * state.plan().playerCount + 1;
        const auto earliest = initial + (entry.turn - 1) * (pilot2() ? 5 : 3) + 2;
        require(PlayerTradeRules::participants(order_, deal.active, deal.partner)
            && !occupied.contains(deal.version) && deal.tradeId >= earliest && deal.version < entry.revision
            && (!i || deal.tradeId > recentTrades_.back().revision)
            && !occupied.contains(entry.revision)
            && (flight_.turn != entry.turn || !flight_.shakeRevision
                || entry.revision + (pilot2() ? 2 : 1) < flight_.shakeRevision)
            && (entry.turn == number_ ? entry.revision < end : entry.revision + (pilot2() ? 4 : 2)
                <= (report_.completedRevision ? report_.completedRevision - 1 : state.revision()))
            && entry.activeBefore >= handSize(deal.terms.offeredByActive)
            && entry.partnerBefore >= handSize(deal.terms.requestedFromPartner), "Invalid trade history.");
        recentTrades_.push_back(entry);
    }
    if (read(0, 1))
    {
        auto& offer = pendingTrade_.emplace();
        offer.tradeId = read(1, revision);
        offer.version = read(static_cast<int>(offer.tradeId), revision);
        offer.active = read(1, 6);
        validateOffer(number_, offer.active, offer.tradeId, offer.version);
        offer.terms = terms();
        const int count = read(1, 5);
        require(count + 1 == order_.size(), "Incomplete broadcast roster.");
        for (int i = 0; i < count; ++i)
        {
            const int id = read(1, 6);
            require(PlayerTradeRules::participants(order_, offer.active, id) && !offer.responses.contains(id),
                "Invalid trade responder.");
            PlayerTradeResponse row;
            row.version = read(static_cast<int>(offer.version), revision);
            row.status = static_cast<PlayerTradeStatus>(read(0, 4));
            if (row.status == PlayerTradeStatus::Waiting)
                require(row.version == offer.version, "Invalid waiting version.");
            else
                require(row.version > offer.version && row.version < end && occupied.insert(row.version).second
                    && (row.status != PlayerTradeStatus::Withdrawn || row.version > offer.version + 1),
                    "Invalid response revision.");
            if (row.status == PlayerTradeStatus::Countered)
            {
                row.counter = terms();
                require(row.counter != offer.terms, "Counteroffer repeats original terms.");
            }
            offer.responses.emplace(id, row);
        }
        require(phase_ == TurnPhase::TradeAndBuild && !pilotStage_ && !winner(state)
            && (recentTrades_.empty() || pendingTrade_->tradeId > recentTrades_.back().revision),
            "Invalid pending trade.");
    }
    const int value = read(-1, static_cast<int>(TurnAction::CancelPlayerTrade));
    if (value >= 0)
    {
        const auto closure = static_cast<TurnAction>(value);
        require(!pendingTrade_ && tradeActions_ >= 2 && closure == TurnAction::CancelPlayerTrade,
            "Invalid trade closure.");
        tradeClosure_ = closure;
    }
    require(validTransfers(nullptr), "Invalid cumulative player transfers.");
}

// Subtract each visible exchange from the aggregate. Only exchanges that
// already fell out of the bounded window may leave a residual.
bool MatchTurnController::validTransfers(const MatchTurnController* previous) const
{
    auto residual = transfers_;
    int total = 0;
    for (const auto& [id, totals] : transfers_) total += totals.count;
    int pendingSteps = 0;
    if (pendingTrade_)
    {
        pendingSteps = pendingTrade_->version == pendingTrade_->tradeId ? 1 : 2;
        for (const auto& [id, row] : pendingTrade_->responses)
            if (row.status != PlayerTradeStatus::Waiting) pendingSteps += row.status == PlayerTradeStatus::Withdrawn ? 2 : 1;
    }
    for (const auto& record : recentTrades_)
        if (record.turn == number_ && record.agreement.termsVersion != record.agreement.tradeId) ++pendingSteps;
    if (total > completedTrades_ || 3 * total + pendingSteps > turnTradeActions_
        || 3 * (completedTrades_ - total) > tradeActions_ - turnTradeActions_) return false;

    std::uint64_t newCount = completedTrades_;
    if (previous)
    {
        newCount -= previous->completedTrades_;
        for (const auto& [id, old] : previous->transfers_)
        {
            auto& rest = residual[id];
            rest.count -= old.count;
            add(rest.given, old.given, -1);
            add(rest.received, old.received, -1);
        }
    }
    std::uint64_t visible = 0;
    for (auto it = recentTrades_.rbegin(); it != recentTrades_.rend() && visible < newCount && it->turn == number_; ++it)
    {
        auto& rest = residual[it->agreement.partner];
        --rest.count;
        add(rest.given, it->agreement.terms.requestedFromPartner, -1);
        add(rest.received, it->agreement.terms.offeredByActive, -1);
        ++visible;
    }
    int omitted = 0;
    for (const auto& [id, rest] : residual)
    {
        if (rest.count < 0 || handSize(rest.given) < rest.count || handSize(rest.received) < rest.count) return false;
        for (int i = 0; i < 5; ++i)
            if (rest.given[i] < 0 || rest.received[i] < 0
                || rest.given[i] + rest.received[i] > rest.count * PlayerTradeRules::limit(order_.size())) return false;
        if (rest.count == 1 && rest.given == rest.received) return false;
        omitted += rest.count;
    }
    if (previous) return visible + omitted == newCount;
    return !omitted || visible == historyLimit;
}

bool MatchTurnController::extendsTrades(const MatchTurnController& previous, std::uint64_t previousRevision) const
{
    if (completedTrades_ < previous.completedTrades_ || tradeActions_ < previous.tradeActions_) return false;
    const bool sameTurn = number_ == previous.number_;
    const auto actions = tradeActions_ - previous.tradeActions_;
    const auto deals = completedTrades_ - previous.completedTrades_;
    const auto& old = previous.pendingTrade_;
    const bool wasOpen = previous.phase_ == TurnPhase::TradeAndBuild && !previous.pilotStage_;
    if (!actions && tradeClosure_ != previous.tradeClosure_) return false;
    if (sameTurn)
    {
        if (turnTradeActions_ != previous.turnTradeActions_ + actions || !validTransfers(&previous)) return false;
        if (actions && (previous.phase_ == TurnPhase::Flight || previous.pilotStage_)) return false;
    }
    else if (turnTradeActions_ > actions) return false;

    // Compare overlapping records by their absolute completion number.
    const auto first = completedTrades_ - recentTrades_.size();
    const auto oldFirst = previous.completedTrades_ - previous.recentTrades_.size();
    for (auto i = first; i < previous.completedTrades_; ++i)
        if (recentTrades_[i - first] != previous.recentTrades_[i - oldFirst]) return false;

    // Count the minimum number of decisions needed to reach each observed
    // response. Unchanged rows survive unrelated replies and purchases.
    std::uint64_t needed = 0;
    const auto follows = [&](const PlayerTradeResponse& before, const PlayerTradeResponse& now) {
        if (before == now) return true;
        if (now.version <= std::max(before.version, previousRevision) || now.status == PlayerTradeStatus::Waiting)
            return false;
        int steps = 1;
        if (now.status == PlayerTradeStatus::Withdrawn)
            steps = before.agreed() ? 1 : 2;
        else if (before.agreed())
        {
            if (before.counter && now.counter) steps = before.counter == now.counter ? 2 : 1;
            else steps = 2; // Withdraw before accepting or declining again.
        }
        else if (before.status == now.status) steps = 3; // Decline, agree, withdraw, decline.
        needed += steps;
        return now.version - std::max(before.version, previousRevision) >= steps;
    };
    const bool continuing = old && pendingTrade_ && pendingTrade_->tradeId == old->tradeId;
    bool closedOld = false;
    const auto skipped = deals > historyLimit ? deals - historyLimit : 0;
    needed += 3 * skipped;
    if (skipped && old)
    {
        needed -= old->agreed() ? 2 : 1;
        closedOld = true;
    }
    for (auto i = std::max(first, previous.completedTrades_); i < completedTrades_; ++i)
    {
        const auto& record = recentTrades_[i - first];
        const auto& deal = record.agreement;
        if (record.revision <= previousRevision || record.turn < previous.number_
            || (record.turn == previous.number_ && previous.phase_ >= TurnPhase::TradeAndBuild && !wasOpen)) return false;
        ++needed; // Finalization.
        PlayerTradeResponse before{deal.termsVersion};
        if (old && deal.tradeId == old->tradeId)
        {
            if (record.turn != previous.number_ || i != previous.completedTrades_ || deal.active != old->active) return false;
            closedOld = true;
            if (deal.termsVersion == old->version)
            {
                if ((deal.terms == old->terms) != (deal.status == PlayerTradeStatus::Accepted)) return false;
                before = old->responses.at(deal.partner);
            }
            else
            {
                if (deal.termsVersion <= std::max(previousRevision, old->version)) return false;
                ++needed;
            }
        }
        else
        {
            if (deal.tradeId <= previousRevision) return false;
            needed += deal.termsVersion == deal.tradeId ? 1 : 2;
        }
        PlayerTradeResponse selected{deal.version, deal.status};
        if (deal.status == PlayerTradeStatus::Countered) selected.counter = deal.terms;
        if (!follows(before, selected)) return false;
    }

    if (pendingTrade_)
    {
        const auto& next = *pendingTrade_;
        const bool sameTerms = continuing && next.version == old->version;
        if (continuing)
        {
            if (!sameTurn || deals || next.active != old->active) return false;
            if (sameTerms)
            {
                if (next.terms != old->terms || (actions && next == *old)) return false;
            }
            else
            {
                if (next.version <= std::max(previousRevision, old->version)) return false;
                needed += next.terms == old->terms ? 2 : 1;
            }
        }
        else
        {
            if (next.tradeId <= previousRevision) return false;
            needed += next.tradeId == next.version ? 1 : 2;
        }
        for (const auto& [id, row] : next.responses)
            if (!follows(sameTerms ? old->responses.at(id) : PlayerTradeResponse{next.version}, row)) return false;
    }
    if (old && sameTurn && !continuing && !closedOld && (pendingTrade_ || deals || tradeClosure_)) ++needed;
    if (tradeClosure_ && (deals || (!old && !previous.tradeClosure_))) needed += 2;
    return actions >= needed;
}
