#include "MatchTurnController.hpp"
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
}
int reserveEntitlement(int points)
{
    // Custom Rounds house rule: extend the official 4-7 bracket below four VP.
    return points < 8 ? 2 : points < 10 ? 1 : 0;
}
ProductionReport calculateProduction(const board::BoardTopology& topology, const ResolvedMatchSetup& setup,
    const BoardState& state, int total)
{
    require(total >= 2 && total <= 12, "Invalid production total.");
    ProductionReport result;
    if (total == 7) return result;
    std::set<board::HexCoord> visited;
    for (const auto& sector : setup.sectors)
    {
        if (sector.type != SectorContentType::StartingSystem && sector.type != SectorContentType::PlanetarySystem) continue;
        const auto slots = physicalPlanetSlots(topology, sector.node);
        for (const auto& planet : sector.planets)
        {
            require(std::find(slots.begin(), slots.end(), planet.hex) != slots.end(), "Planet is outside its system.");
            require(visited.insert(planet.hex).second, "Duplicate physical planet.");
            const auto* disc = std::get_if<ProductionDisc>(&planet.disc.content);
            if (!disc || std::find(disc->rolls.begin(), disc->rolls.end(), total) == disc->rolls.end()) continue;
            const int resource = static_cast<int>(planet.resource);
            require(resource >= 0 && resource < 5, "Invalid planet resource.");
            for (auto vertex : board::corners(planet.hex))
            {
                const auto* node = topology.findNode(vertex);
                require(node && std::find(node->hexes.begin(), node->hexes.end(), planet.hex) != node->hexes.end(), "Invalid planet topology.");
                const auto found = state.settlements().find(vertex);
                if (found != state.settlements().end()) ++result.claims[found->second.ownerPlayerId][resource];
            }
        }
    }
    return result;
}
MatchTurnController::MatchTurnController(const StartingColonyDraft& state, std::uint32_t seed, const ResourceHand& supply)
    : order_(state.order()), dice_(seed ^ 0x44494345u), supply_(supply)
{
    require(state.phase() == MatchSetupPhase::ReadyForFirstTurn, "Finish setup before starting turns.");
}
int MatchTurnController::decisionPlayer() const
{
    if (step_ == ProductionStep::Discards || step_ == ProductionStep::ReserveBlocked) return 0;
    return pilotStage_ == 0 ? pilot1() : pilot2();
}
TradingPermission MatchTurnController::tradingPermission() const
{ return pilotStage_ == 1 ? TradingPermission::SupplyOnly : TradingPermission::SupplyAndPlayers; }

bool MatchTurnController::apply(TurnAction action, int sender, int target, const ResourceHand& discard,
    StartingColonyDraft& state, HostResourceReserve& reserve, const board::BoardTopology& topology,
    const ResolvedMatchSetup& setup, std::string& error)
{
    // Transactional scratch state is discarded on validation failure; there remains one committed owner.
    auto next = *this; auto match = state; auto inventory = reserve;
    try
    {
        next.applyChecked(action, sender, target, discard, match, inventory, topology, setup);
        ++match.revision_; next.supply_ = inventory.supply();
        for (auto& [id, player] : match.players_) player.resourceCount = handSize(match.privateHands_.at(id));
    }
    catch (const std::exception& e) { error = e.what(); return false; }
    *this = std::move(next); state = std::move(match); reserve = std::move(inventory); error.clear(); return true;
}
void MatchTurnController::applyChecked(TurnAction action, int sender, int target, const ResourceHand& discard,
    StartingColonyDraft& state, HostResourceReserve& reserve, const board::BoardTopology& topology, const ResolvedMatchSetup& setup)
{
    require(state.players_.contains(sender), "Unknown match player.");
    require(action == TurnAction::Discard || sender == decisionPlayer(), "Another player must act.");
    require(action == TurnAction::Steal || target == 0, "Unexpected steal target.");
    require(action == TurnAction::Discard || discard == ResourceHand{}, "Unexpected discard data.");
    if (action == TurnAction::Roll)
    {
        require(phase_ == TurnPhase::AwaitingProductionRoll, "Dice already rolled or wrong phase.");
        die1_ = std::uniform_int_distribution<int>(1, 6)(dice_);
        die2_ = std::uniform_int_distribution<int>(1, 6)(dice_);
        phase_ = TurnPhase::ResolvingProduction;
        report_ = calculateProduction(topology, setup, state.boardState(), total());
        if (total() == 7)
        {
            step_ = ProductionStep::Discards;
            for (int id : order_)
                if (handSize(state.privateHands_.at(id)) > 7) discards_[id] = handSize(state.privateHands_.at(id)) / 2;
            if (discards_.empty()) afterDiscards(state, reserve);
        }
        else
        {
            ResourceHand claims{};
            for (const auto& [id, hand] : report_.claims)
            {
                require(state.players_.contains(id), "Production owner is not in the match.");
                for (int i = 0; i < 5; ++i) claims[i] += hand[i];
            }
            for (int i = 0; i < 5; ++i)
                if (claims[i] > reserve.supply()[i]) { report_.shortages[i] = claims[i]; claims[i] = 0; }
            reserve.takeSupply(claims);
            for (const auto& [id, hand] : report_.claims)
                for (int i = 0; i < 5; ++i)
                    if (!report_.shortages[i]) { state.privateHands_.at(id)[i] += hand[i]; report_.awarded[id][i] = hand[i]; }
            finishProduction(state, reserve);
        }
    }
    else if (action == TurnAction::Discard)
    {
        require(step_ == ProductionStep::Discards && discards_.contains(sender), "No pending discard for this player.");
        auto& hand = state.privateHands_.at(sender);
        for (int i = 0; i < 5; ++i) require(discard[i] >= 0 && discard[i] <= hand[i], "Discard exceeds your hand.");
        require(handSize(discard) == discards_.at(sender), "Select exactly the required discard count.");
        reserve.returnSupply(discard);
        for (int i = 0; i < 5; ++i) hand[i] -= discard[i];
        report_.discarded[sender] = handSize(discard); discards_.erase(sender);
        if (discards_.empty()) afterDiscards(state, reserve);
    }
    else if (action == TurnAction::Steal)
    {
        require(step_ == ProductionStep::Steal && target != sender && state.players_.contains(target), "Invalid steal target or phase.");
        auto& victim = state.privateHands_.at(target);
        const int type = static_cast<int>(reserve.randomCard(victim));
        --victim[type]; ++state.privateHands_.at(sender)[type]; report_.stolenFrom = target;
        finishProduction(state, reserve);
    }
    else if (action == TurnAction::FinishTradeAndBuild || action == TurnAction::SkipFlight)
    {
        require(phase_ == (action == TurnAction::FinishTradeAndBuild ? TurnPhase::TradeAndBuild : TurnPhase::Flight), "Wrong phase.");
        if (pilot2() && pilotStage_ == 0) pilotStage_ = 1;
        else
        {
            pilotStage_ = 0;
            if (phase_ == TurnPhase::TradeAndBuild) phase_ = TurnPhase::Flight;
            else
            {
                require(number_ < 1000000, "Turn limit reached.");
                ++number_; phase_ = TurnPhase::AwaitingProductionRoll; step_ = ProductionStep::None;
                die1_ = die2_ = 0; report_ = {}; explanation_.clear();
            }
        }
    }
    else throw std::runtime_error("Invalid turn action.");
}
void MatchTurnController::afterDiscards(StartingColonyDraft& state, HostResourceReserve& reserve)
{
    step_ = ProductionStep::Steal;
    for (int id : order_) if (id != pilot1() && handSize(state.privateHands_.at(id))) return;
    report_.stealSkipped = true;
    finishProduction(state, reserve);
}
void MatchTurnController::finishProduction(StartingColonyDraft& state, HostResourceReserve& reserve)
{
    step_ = ProductionStep::Reserve;
    std::vector<std::pair<int, int>> draws;
    const auto first = std::find(order_.begin(), order_.end(), pilot1()) - order_.begin();
    if (total() == 7)
        for (std::size_t i = 1; i < order_.size(); ++i) draws.emplace_back(order_[(first + i) % order_.size()], 1);
    draws.emplace_back(pilot1(), reserveEntitlement(state.setupVictoryPoints(pilot1())));
    if (pilot2()) draws.emplace_back(pilot2(), reserveEntitlement(state.setupVictoryPoints(pilot2())));
    // All reserve effects commit together, so an unavailable refill cannot partially deal this sequence.
    auto inventory = reserve; auto hands = state.privateHands_; auto counts = report_.reserveCards;
    try
    {
        for (const auto& [id, count] : draws)
        {
            const auto hand = inventory.draw(count);
            for (int i = 0; i < 5; ++i) hands.at(id)[i] += hand[i];
            counts[id] += count;
        }
    }
    catch (const std::runtime_error& e)
    {
        step_ = ProductionStep::ReserveBlocked; explanation_ = e.what(); return;
    }
    reserve = std::move(inventory); state.privateHands_ = std::move(hands); report_.reserveCards = std::move(counts);
    step_ = ProductionStep::Complete; phase_ = TurnPhase::TradeAndBuild;
}

void MatchTurnController::write(std::ostream& out) const
{
    out << number_ << ' ' << static_cast<int>(phase_) << ' ' << static_cast<int>(step_) << ' '
        << pilotStage_ << ' ' << die1_ << ' ' << die2_ << ' ' << report_.stolenFrom << ' ' << report_.stealSkipped;
    for (int n : supply_) out << ' ' << n;
    for (int n : report_.shortages) out << ' ' << n;
    for (int id : order_)
    {
        const auto count = [id](const auto& map) { auto it = map.find(id); return it == map.end() ? 0 : it->second; };
        out << ' ' << count(discards_) << ' ' << count(report_.discarded) << ' ' << count(report_.reserveCards);
        for (const auto* map : {&report_.claims, &report_.awarded})
        {
            const auto it = map->find(id); ResourceHand hand = it == map->end() ? ResourceHand{} : it->second;
            for (int n : hand) out << ' ' << n;
        }
    }
    out << ' ' << std::quoted(explanation_);
}
MatchTurnController MatchTurnController::read(std::istream& in, const StartingColonyDraft& state)
{
    MatchTurnController result(state, 0, {});
    const auto read = [&](int low, int high) {
        int n = -1; require(static_cast<bool>(in >> n) && n >= low && n <= high, "Invalid turn snapshot field."); return n;
    };
    result.number_ = read(1, 1000000); result.phase_ = static_cast<TurnPhase>(read(0, 3));
    result.step_ = static_cast<ProductionStep>(read(0, 5)); result.pilotStage_ = read(0, result.pilot2() ? 1 : 0);
    result.die1_ = read(0, 6); result.die2_ = read(0, 6); result.report_.stolenFrom = read(0, 6);
    result.report_.stealSkipped = read(0, 1) != 0;
    for (int& n : result.supply_) n = read(0, state.order().size() <= 4 ? 20 : 28);
    for (int& n : result.report_.shortages) n = read(0, 60000);
    for (int id : result.order_)
    {
        const int pending = read(0, 70), discarded = read(0, 70), reserve = read(0, 3);
        if (pending) result.discards_[id] = pending;
        if (discarded) result.report_.discarded[id] = discarded;
        if (reserve) result.report_.reserveCards[id] = reserve;
        for (auto* map : {&result.report_.claims, &result.report_.awarded})
        {
            ResourceHand hand; for (int& n : hand) n = read(0, 60000);
            if (handSize(hand)) (*map)[id] = hand;
        }
        if (pending) require(state.players().at(id).resourceCount > 7 && pending == state.players().at(id).resourceCount / 2,
            "Invalid pending discard.");
    }
    require(static_cast<bool>(in >> std::quoted(result.explanation_)) && result.explanation_.size() <= 128, "Invalid production explanation.");
    std::string extra; require(!(in >> extra), "Unexpected turn data.");
    const bool waiting = result.phase_ == TurnPhase::AwaitingProductionRoll;
    require(waiting ? result.total() == 0 && result.step_ == ProductionStep::None && result.pilotStage_ == 0
        : result.die1_ > 0 && result.die2_ > 0, "Invalid dice/phase combination.");
    if (!waiting)
    {
        if (result.phase_ == TurnPhase::ResolvingProduction)
            require(result.pilotStage_ == 0 && (result.step_ == ProductionStep::Discards
                || result.step_ == ProductionStep::Steal || result.step_ == ProductionStep::ReserveBlocked), "Invalid production step.");
        else require(result.step_ == ProductionStep::Complete, "Unfinished production.");
    }
    require((result.step_ == ProductionStep::Discards) == !result.discards_.empty(), "Invalid discard progress.");
    if (result.step_ == ProductionStep::Discards || result.step_ == ProductionStep::Steal)
        require(result.total() == 7, "Seven decision without seven.");
    if (result.total() == 7) require(result.report_.claims.empty() && result.report_.awarded.empty(), "Planet production on seven.");
    if (result.report_.stolenFrom) require(state.players().contains(result.report_.stolenFrom)
        && result.report_.stolenFrom != result.pilot1() && result.total() == 7 && !result.report_.stealSkipped, "Invalid theft report.");
    require((result.step_ == ProductionStep::ReserveBlocked) == !result.explanation_.empty(), "Invalid reserve failure.");
    const int phaseActions = result.phase_ == TurnPhase::TradeAndBuild ? result.pilotStage_
        : result.phase_ == TurnPhase::Flight ? (result.pilot2() ? 2 : 1) + result.pilotStage_ : 0;
    const std::uint64_t initial = state.plan().totalPlacements + 3 * state.plan().playerCount + 1;
    const std::uint64_t minimum = initial + static_cast<std::uint64_t>(result.number_ - 1) * (result.pilot2() ? 5 : 3)
        + (waiting ? 0 : 1 + phaseActions);
    const std::uint64_t maximum = initial + static_cast<std::uint64_t>(result.number_ - 1) * (result.order_.size() + (result.pilot2() ? 6 : 4))
        + (waiting ? 0 : result.order_.size() + 2 + phaseActions);
    require(state.revision() >= minimum && state.revision() <= maximum, "Turn number exceeds accepted action history.");
    if (waiting)
        require(result.report_.claims.empty() && result.report_.awarded.empty() && result.report_.reserveCards.empty()
            && result.report_.discarded.empty() && !result.report_.stolenFrom && !result.report_.stealSkipped
            && result.report_.shortages == ResourceHand{}, "Unrolled turn contains production effects.");
    for (int i = 0; i < 5; ++i)
    {
        int claims = 0, awarded = 0;
        for (int id : result.order_)
        {
            const auto claim = result.report_.claims.find(id), award = result.report_.awarded.find(id);
            const int c = claim == result.report_.claims.end() ? 0 : claim->second[i];
            const int a = award == result.report_.awarded.end() ? 0 : award->second[i];
            require(a == (result.report_.shortages[i] ? 0 : c), "Production award disagrees with claims.");
            claims += c; awarded += a;
        }
        require(result.report_.shortages[i] == 0 || result.report_.shortages[i] == claims, "Invalid shortage count.");
        require(awarded <= (result.order_.size() <= 4 ? 20 : 28), "Production exceeds physical inventory.");
    }
    if (result.total() != 7)
        require(result.report_.discarded.empty() && !result.report_.stolenFrom && !result.report_.stealSkipped, "Seven effects without seven.");
    if (result.total() == 7 && (result.step_ == ProductionStep::Complete || result.step_ == ProductionStep::ReserveBlocked))
        require(result.report_.stolenFrom != 0 || result.report_.stealSkipped, "Seven missing theft resolution.");
    for (int id : result.order_)
    {
        const auto draw = result.report_.reserveCards.find(id);
        const int count = draw == result.report_.reserveCards.end() ? 0 : draw->second;
        const int entitlement = (id == result.pilot1() || id == result.pilot2() ? reserveEntitlement(state.setupVictoryPoints(id)) : 0)
            + (result.total() == 7 && id != result.pilot1() ? 1 : 0);
        require(count == (result.step_ == ProductionStep::Complete ? entitlement : 0), "Invalid reserve grant report.");
    }
    return result;
}
bool MatchTurnController::extends(const MatchTurnController& previous) const
{
    if (order_ != previous.order_ || number_ < previous.number_) return false;
    if (number_ > previous.number_) return true; // Complete snapshots may skip entire turns.
    if (phase_ < previous.phase_ || (phase_ == previous.phase_ && pilotStage_ < previous.pilotStage_)) return false;
    if (previous.die1_ && (die1_ != previous.die1_ || die2_ != previous.die2_)) return false;
    if (step_ < previous.step_) return false;
    if (previous.step_ == ProductionStep::Complete
        && (report_ != previous.report_ || supply_ != previous.supply_)) return false;
    if (previous.total() && (report_.claims != previous.report_.claims
        || report_.shortages != previous.report_.shortages)) return false;
    for (const auto& [id, n] : previous.report_.discarded)
        if (!report_.discarded.contains(id) || report_.discarded.at(id) != n) return false;
    if (previous.report_.stolenFrom && report_.stolenFrom != previous.report_.stolenFrom) return false;
    if (previous.report_.stealSkipped && !report_.stealSkipped) return false;
    for (const auto& [id, n] : discards_)
        if (previous.step_ == ProductionStep::Discards && (!previous.discards_.contains(id) || previous.discards_.at(id) != n)) return false;
    return true;
}
