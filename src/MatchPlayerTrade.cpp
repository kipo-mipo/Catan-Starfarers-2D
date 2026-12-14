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
        || !pendingTrade_ || pendingTrade_->active != decisionPlayer() || sender != pendingTrade_->partner) return false;
    if (pendingTrade_->agreed()) return action == TurnAction::WithdrawPlayerTrade;
    return action == TurnAction::AcceptPlayerTrade || action == TurnAction::RejectPlayerTrade
        || action == TurnAction::CounterPlayerTrade;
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
    if (opening)
    {
        require(!pendingTrade_ && active == sender, "A trade is already open.");
        require(PlayerTradeRules::participants(order_, active, intent.partner), "Choose another match player.");
    }
    else
    {
        require(pendingTrade_ && pendingTrade_->tradeId == intent.tradeId && pendingTrade_->version == intent.version,
            "Trade changed. Review the latest offer.");
        const bool activeAction = action == TurnAction::CancelPlayerTrade || action == TurnAction::RevisePlayerTrade
            || action == TurnAction::FinalizePlayerTrade;
        require(activeAction ? sender == active : mayRespond(sender, action), "Not your trade decision.");
    }

    if (opening || action == TurnAction::RevisePlayerTrade || action == TurnAction::CounterPlayerTrade)
    {
        require(PlayerTradeRules::valid(intent.terms, order_.size()), "Invalid trade quantities.");
        require(opening || intent.terms != pendingTrade_->terms, "Change the terms first.");
        const bool counter = action == TurnAction::CounterPlayerTrade;
        const auto& cost = counter ? intent.terms.requestedFromPartner : intent.terms.offeredByActive;
        require(PlayerTradeRules::covers(state.privateHands_.at(sender), cost), "You lack the offered resources.");
        if (opening)
        {
            tradeClosure_.reset();
            pendingTrade_ = PendingPlayerTrade{revision, revision, active, intent.partner};
        }
        pendingTrade_->terms = intent.terms;
        pendingTrade_->version = revision;
        pendingTrade_->status = counter ? PlayerTradeStatus::Countered : PlayerTradeStatus::AwaitingPartner;
    }
    else if (action == TurnAction::AcceptPlayerTrade)
    {
        require(PlayerTradeRules::covers(state.privateHands_.at(sender), pendingTrade_->terms.requestedFromPartner),
            "You lack the requested resources.");
        pendingTrade_->status = PlayerTradeStatus::Accepted;
        pendingTrade_->version = revision;
    }
    else
    {
        if (action == TurnAction::FinalizePlayerTrade)
        {
            const auto& deal = *pendingTrade_;
            require(deal.agreed() && PlayerTradeRules::valid(deal.terms, order_.size()), "Partner agreement required.");
            auto& mine = state.privateHands_.at(active);
            auto& theirs = state.privateHands_.at(deal.partner);
            const auto& give = deal.terms.offeredByActive;
            const auto& take = deal.terms.requestedFromPartner;
            require(PlayerTradeRules::covers(mine, give), "Trade unavailable: offered resources are no longer in your hand.");
            require(PlayerTradeRules::covers(theirs, take), "Trade terms are no longer available.");

            // All writes are to the same tentative match copy as a purchase.
            recentTrades_.push_back({deal, number_, revision, handSize(mine), handSize(theirs)});
            if (recentTrades_.size() > historyLimit) recentTrades_.erase(recentTrades_.begin());
            mine = PlayerTradeRules::after(mine, give, take);
            theirs = PlayerTradeRules::after(theirs, take, give);
            auto& totals = transfers_[deal.partner];
            ++totals.count;
            add(totals.given, take);
            add(totals.received, give);
            ++completedTrades_;
        }
        else tradeClosure_ = action;
        pendingTrade_.reset();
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
    const auto offer = [&](const PendingPlayerTrade& deal) {
        out << ' ' << deal.tradeId << ' ' << deal.version << ' ' << deal.active << ' ' << deal.partner
            << ' ' << static_cast<int>(deal.status);
        bundle(deal.terms.offeredByActive);
        bundle(deal.terms.requestedFromPartner);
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
        offer(entry.agreement);
    }
    out << ' ' << bool(pendingTrade_);
    if (pendingTrade_) offer(*pendingTrade_);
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

    const auto offer = [&](int turn) {
        PendingPlayerTrade deal;
        deal.tradeId = read(1, revision);
        deal.version = read(static_cast<int>(deal.tradeId), revision);
        deal.active = read(1, 6);
        deal.partner = read(1, 6);
        deal.status = static_cast<PlayerTradeStatus>(read(0, 2));
        bundle(deal.terms.offeredByActive, limit);
        bundle(deal.terms.requestedFromPartner, limit);
        require(deal.active == order_[(turn - 1) % order_.size()]
            && PlayerTradeRules::participants(order_, deal.active, deal.partner)
            && PlayerTradeRules::valid(deal.terms, order_.size())
            && (!deal.agreed() || deal.version > deal.tradeId)
            && !occupied.contains(deal.tradeId) && !occupied.contains(deal.version)
            && (turn != number_ || (deal.tradeId > report_.completedRevision && deal.version < end)),
            "Invalid trade agreement.");
        return deal;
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
        entry.agreement = offer(entry.turn);
        const auto& deal = entry.agreement;
        const auto initial = state.plan().totalPlacements + 3 * state.plan().playerCount + 1;
        const auto earliest = initial + (entry.turn - 1) * (pilot2() ? 5 : 3) + 2;
        require(deal.agreed() && deal.tradeId >= earliest && deal.version < entry.revision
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
        pendingTrade_ = offer(number_);
        require(phase_ == TurnPhase::TradeAndBuild && !pilotStage_ && !winner(state)
            && (recentTrades_.empty() || pendingTrade_->tradeId > recentTrades_.back().revision),
            "Invalid pending trade.");
    }
    const int value = read(-1, static_cast<int>(TurnAction::CancelPlayerTrade));
    if (value >= 0)
    {
        const auto closure = static_cast<TurnAction>(value);
        require(!pendingTrade_ && tradeActions_ >= 2 && (closure == TurnAction::CancelPlayerTrade
            || closure == TurnAction::RejectPlayerTrade || closure == TurnAction::WithdrawPlayerTrade),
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
    const int pendingSteps = !pendingTrade_ ? 0 : pendingTrade_->version == pendingTrade_->tradeId ? 1 : 2;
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
    if (old && actions == 1 && tradeClosure_)
    {
        if (*tradeClosure_ == TurnAction::RejectPlayerTrade && old->agreed()) return false;
        if (*tradeClosure_ == TurnAction::WithdrawPlayerTrade && !old->agreed()) return false;
    }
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

    // An agreement from an earlier snapshot can save one or two actions.
    // A later version needs a fresh decision, even if the quantities match.
    const auto follows = [&](const PendingPlayerTrade& next) {
        if (!old || old->tradeId != next.tradeId) return next.tradeId > previousRevision;
        if (next.partner != old->partner || next.active != old->active) return false;
        if (next.version == old->version) return next == *old;
        if (next.version <= previousRevision || next.version <= old->version) return false;
        if (actions == 1 + deals && next.agreed())
        {
            if (old->agreed()) return false;
            return (next.terms == old->terms) == (next.status == PlayerTradeStatus::Accepted);
        }
        return true;
    };
    std::uint64_t needed = 3 * deals;
    for (auto i = std::max(first, previous.completedTrades_); i < completedTrades_; ++i)
    {
        const auto& record = recentTrades_[i - first];
        if (record.revision <= previousRevision || record.turn < previous.number_ || !follows(record.agreement)
            || (record.turn == previous.number_ && previous.phase_ >= TurnPhase::TradeAndBuild && !wasOpen)) return false;
        if (old && record.agreement.tradeId == old->tradeId)
        {
            if (record.turn != previous.number_ || i != previous.completedTrades_) return false;
            needed -= record.agreement == *old ? 2 : 1;
        }
    }
    if (deals > historyLimit && old) needed -= old->agreed() ? 2 : 1;
    if (pendingTrade_)
    {
        if (!follows(*pendingTrade_)) return false;
        if (old && old->tradeId == pendingTrade_->tradeId)
        {
            if (!sameTurn || deals) return false;
            if (*pendingTrade_ == *old) return !actions;
            ++needed;
        }
        else needed += pendingTrade_->version == pendingTrade_->tradeId ? 1 : 2;
    }
    if (old && sameTurn && (!pendingTrade_ || pendingTrade_->tradeId != old->tradeId)
        && !deals && (pendingTrade_ || tradeClosure_)) ++needed;
    return actions >= needed;
}
