#include "MatchTurnController.hpp"
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
}
std::string turnRequestRejection(const TurnRequest& request)
{
    if (request.encounterChoice.has_value() != (request.action == TurnAction::ChooseEncounter)) return "Unexpected encounter data.";
    if (request.encounterChoice) {
        const auto& c = *request.encounterChoice;
        if (!c.encounter || c.encounter > 20000000 || c.step > static_cast<std::uint32_t>(maximumEncounterActions(6)) || static_cast<int>(c.kind) < 0 || static_cast<int>(c.kind) > 8
            || c.value < -1 || c.value > 114) return "Invalid encounter intent.";
        for (int n : c.cards) if (n < 0 || n > 28) return "Invalid encounter payment.";
        if (c.kind != EncounterChoiceKind::Resources && c.cards != ResourceHand{}) return "Unexpected encounter payment.";
    }
    const int action = static_cast<int>(request.action);
    if (action < 0 || action > static_cast<int>(TurnAction::ChooseRelief)) return "Invalid turn action.";
    if (request.friendshipCard.has_value() != (request.action == TurnAction::ClaimFriendshipCard)
        || (request.friendshipCard && !FriendshipCardRules::definition(*request.friendshipCard))) return "Invalid card choice.";
    if (request.action == TurnAction::HelpingHand) {
        if (request.helpingTargets.empty() || request.helpingTargets.size() > 2) return "Choose one or two opponents.";
        std::set<int> unique;
        for (int id : request.helpingTargets) if (id < 1 || id > 6 || !unique.insert(id).second) return "Invalid Helping Hand targets.";
    } else if (!request.helpingTargets.empty()) return "Unexpected Helping Hand targets.";
    if (request.reliefResource && (request.action != TurnAction::ChooseRelief || !validResource(*request.reliefResource))) return "Invalid relief choice.";
    if (request.foundingShip.has_value() != (request.action == TurnAction::FoundColony || request.action == TurnAction::StopShip)
        || (request.foundingShip && !*request.foundingShip)) return "Invalid founding ship.";
    if (request.target < 0 || request.target > 6 || (request.action != TurnAction::Steal && request.target)) return "Unexpected steal target.";
    for (int n : request.discard) if (n < 0 || n > 28) return "Invalid discard count.";
    if (request.action != TurnAction::Discard && request.discard != ResourceHand{}) return "Unexpected discard data.";
    if (request.trade.has_value() != (request.action == TurnAction::TradeWithSupply)) return "Unexpected trade data.";
    if (request.upgrade.has_value() != (request.action == TurnAction::BuyMothershipUpgrade)) return "Unexpected upgrade data.";
    if (request.trade && (!validResource(request.trade->offered) || !validResource(request.trade->requested))) return "Invalid resource type.";
    if (request.upgrade && !validUpgrade(*request.upgrade)) return "Invalid upgrade type.";
    if (request.shipBuild.has_value() != (request.action == TurnAction::BuildShip)) return "Unexpected ship construction data.";
    if (request.shipBuild && !validShipType(request.shipBuild->type)) return "Invalid ship type.";
    constexpr int coordinateLimit = 3 * board::MaxHexCoordinate + 2;
    if (request.shipMove.has_value() != (request.action == TurnAction::MoveShip)) return "Unexpected movement data.";
    if (request.shipMove)
    {
        if (!request.shipMove->shipId || request.shipMove->path.empty() || request.shipMove->path.size() > maximumFlightSpeed)
            return "Invalid movement route size or ship ID.";
        for (auto node : request.shipMove->path)
            if (node.x < -coordinateLimit || node.x > coordinateLimit || node.y < -coordinateLimit || node.y > coordinateLimit)
                return "Invalid movement coordinate.";
    }
    if (request.shipMove && request.shipMove->stationDock)
    {
        const auto dock = *request.shipMove->stationDock;
        if (dock.dockIndex < 0 || dock.dockIndex >= stationDockCount
            || dock.outpostCenter != request.shipMove->path.back()) return "Invalid station dock choice.";
    }
    if (request.shipBuild && (request.shipBuild->launchNode.x < -coordinateLimit || request.shipBuild->launchNode.x > coordinateLimit
        || request.shipBuild->launchNode.y < -coordinateLimit || request.shipBuild->launchNode.y > coordinateLimit)) return "Invalid launch coordinate.";
    return {};
}
void writeTurnRequest(std::ostream& out, const TurnRequest& request)
{
    out << static_cast<int>(request.action) << ' ' << request.target;
    for (int n : request.discard) out << ' ' << n;
    out << ' ' << (request.trade ? static_cast<int>(request.trade->offered) : -1)
        << ' ' << (request.trade ? static_cast<int>(request.trade->requested) : -1)
        << ' ' << (request.upgrade ? static_cast<int>(*request.upgrade) : -1)
        << ' ' << (request.shipBuild ? static_cast<int>(request.shipBuild->type) : -1)
        << ' ' << (request.shipBuild ? request.shipBuild->launchNode.x : 0)
        << ' ' << (request.shipBuild ? request.shipBuild->launchNode.y : 0);
    out << ' ' << (request.shipMove ? request.shipMove->shipId : 0)
        << ' ' << (request.shipMove ? request.shipMove->path.size() : 0);
    if (request.shipMove) for (auto node : request.shipMove->path) out << ' ' << node.x << ' ' << node.y;
    out << ' ' << request.foundingShip.value_or(0);
    const auto dock = request.shipMove ? request.shipMove->stationDock : std::nullopt;
    out << ' ' << (dock ? dock->dockIndex : -1); // Center is the route endpoint.
    out << ' ' << (request.friendshipCard ? static_cast<int>(*request.friendshipCard) : -1)
        << ' ' << (request.reliefResource ? static_cast<int>(*request.reliefResource) : -1) << ' ' << request.helpingTargets.size();
    for (int id : request.helpingTargets) out << ' ' << id;
    out << ' ' << bool(request.encounterChoice);
    if (request.encounterChoice) {
        const auto& c = *request.encounterChoice;
        out << ' ' << c.encounter << ' ' << c.step << ' ' << static_cast<int>(c.kind) << ' ' << c.value;
        for (int n : c.cards) out << ' ' << n;
    }
}
TurnRequest readTurnRequest(std::istream& in)
{
    TurnRequest request; int action = -1, offered = -1, requested = -1, upgrade = -1;
    require(static_cast<bool>(in >> action >> request.target), "Invalid action header.");
    request.action = static_cast<TurnAction>(action);
    for (int& n : request.discard) require(static_cast<bool>(in >> n), "Invalid discard data.");
    require(static_cast<bool>(in >> offered >> requested >> upgrade), "Invalid transaction data.");
    if (offered != -1 || requested != -1) request.trade = SupplyTrade{static_cast<ResourceCard>(offered), static_cast<ResourceCard>(requested)};
    if (upgrade != -1) request.upgrade = static_cast<ShipUpgrade>(upgrade);
    int shipType = -1; board::VertexCoord node;
    require(static_cast<bool>(in >> shipType >> node.x >> node.y), "Invalid ship construction data.");
    if (shipType != -1) request.shipBuild = ShipBuildRequest{static_cast<ShipType>(shipType), node};
    else require(node.x == 0 && node.y == 0, "Unexpected launch coordinates.");
    std::int64_t shipId = 0; int steps = -1;
    require(static_cast<bool>(in >> shipId >> steps) && shipId >= 0 && shipId <= UINT32_MAX
        && steps >= 0 && steps <= maximumFlightSpeed, "Invalid movement header.");
    if (shipId || steps)
    {
        request.shipMove = ShipMoveRequest{static_cast<std::uint32_t>(shipId), {}};
        for (int i = 0; i < steps; ++i)
        {
            require(static_cast<bool>(in >> node.x >> node.y), "Missing movement coordinate.");
            request.shipMove->path.push_back(node);
        }
    }
    std::int64_t founding = -1;
    require(static_cast<bool>(in >> founding) && founding >= 0 && founding <= UINT32_MAX, "Invalid founding identity.");
    if (founding) request.foundingShip = static_cast<std::uint32_t>(founding);
    int dockIndex = -2;
    require(static_cast<bool>(in >> dockIndex) && dockIndex >= -1 && dockIndex < stationDockCount, "Invalid station dock index.");
    if (dockIndex >= 0)
    {
        require(request.shipMove && !request.shipMove->path.empty(), "Dock choice requires a movement route.");
        request.shipMove->stationDock = TradeStationDock{request.shipMove->path.back(), dockIndex};
    }
    int card = -1, relief = -1, targets = 0;
    require(bool(in >> card >> relief >> targets) && targets >= 0 && targets <= 2, "Invalid friendship action.");
    if (card != -1) request.friendshipCard = static_cast<FriendshipCardId>(card);
    if (relief != -1) request.reliefResource = static_cast<ResourceCard>(relief);
    for (int i=0;i<targets;++i) { int id; require(bool(in>>id),"Missing target."); request.helpingTargets.push_back(id); }
    int hasEncounter = 0;
    require(bool(in >> hasEncounter) && (hasEncounter == 0 || hasEncounter == 1), "Invalid encounter header.");
    if (hasEncounter) {
        EncounterDecision c; int kind = -1;
        require(bool(in >> c.encounter >> c.step >> kind >> c.value), "Invalid encounter choice.");
        c.kind = static_cast<EncounterChoiceKind>(kind);
        for (int& n : c.cards) require(bool(in >> n), "Missing encounter payment.");
        request.encounterChoice = c;
    }
    const auto error = turnRequestRejection(request);
    if (!error.empty()) throw std::runtime_error(error);
    std::string extra; require(!(in >> extra), "Unexpected action data.");
    return request;
}
int reserveEntitlement(int points)
{
    // Custom Rounds house rule: extend the official 4-7 bracket below four VP.
    return points < 8 ? 2 : points < 10 ? 1 : 0;
}
ProductionReport calculateProduction(const board::BoardTopology& topology, SectorContentsView setup,
    const BoardState& state, int total, int productionTurn)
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
            const auto* liberated = state.liberation(planet.hex);
            const auto& effective = liberated && liberated->turn < productionTurn ? liberated->production : planet.disc;
            const auto* disc = std::get_if<ProductionDisc>(&effective.content);
            if (!disc || std::find(disc->rolls.begin(), disc->rolls.end(), total) == disc->rolls.end()) continue;
            const int resource = static_cast<int>(planet.resource);
            require(resource >= 0 && resource < 5, "Invalid planet resource.");
            for (auto vertex : board::corners(planet.hex))
            {
                const auto* node = topology.findNode(vertex);
                require(node && std::find(node->hexes.begin(), node->hexes.end(), planet.hex) != node->hexes.end(), "Invalid planet topology.");
                const auto found = state.settlements().find(vertex);
                if (found != state.settlements().end()
                    && (!found->second.founding || found->second.founding->turn < productionTurn))
                    ++result.claims[found->second.ownerPlayerId][resource];
            }
        }
    }
    for (const auto& [dock, station] : state.tradeStations()) {
        if (!station.friendshipCard || station.foundedTurn >= productionTurn) continue;
        const auto ability = FriendshipCardRules::definition(*station.friendshipCard)->ability;
        const int resource = static_cast<int>(ability) - static_cast<int>(FriendshipAbility::OreProduction);
        const int id = station.ship.ownerPlayerId;
        if (resource >= 0 && resource < 5 && result.claims.contains(id) && result.claims.at(id)[resource] > 0) {
            ++result.claims[id][resource]; result.friendshipBonuses[id][resource] = 1;
        }
    }
    return result;
}
ProductionReport calculateProduction(const board::BoardTopology& topology, const PublicMatchSetup& view,
    const BoardState& state, int total, int productionTurn)
{
    std::vector<ResolvedSector> productive;
    for (const auto& sector : view.sectors)
    {
        const auto record = view.discovery.records().find(sector.node);
        if (record == view.discovery.records().end() || record->second.turn < productionTurn)
            productive.push_back(sector);
    }
    return calculateProduction(topology, SectorContentsView{std::span<const ResolvedSector>{productive}}, state, total, productionTurn);
}
MatchTurnController::MatchTurnController(const StartingColonyDraft& state, std::uint32_t seed, const ResourceHand& supply, std::optional<std::uint32_t> encounterSeed)
    : order_(state.order()), dice_(seed ^ 0x44494345u), flightRandom_(seed ^ 0x464c5954u), encounterDeck_(encounterSeed.value_or(seed ^ 0x454e4354u)), supply_(supply)
{
    require(state.phase() == MatchSetupPhase::ReadyForFirstTurn, "Finish setup before starting turns.");
}
int MatchTurnController::decisionPlayer() const
{
    if (encounter_.active()) return encounter_.decisionPlayer();
    if (step_ == ProductionStep::Discards || step_ == ProductionStep::ReserveBlocked) return 0;
    return pilotStage_ == 0 ? pilot1() : pilot2();
}
int MatchTurnController::winner(const StartingColonyDraft& state) const
{
    if (encounterWinner_) return encounterWinner_;
    const int pilot = pilotStage_ == 0 ? pilot1() : pilot2();
    return pilot && state.setupVictoryPoints(pilot) >= state.settings_.victoryPointsToWin ? pilot : 0;
}
TradingPermission MatchTurnController::tradingPermission() const
{ return pilotStage_ == 1 ? TradingPermission::SupplyOnly : TradingPermission::SupplyAndPlayers; }

bool MatchTurnController::apply(TurnAction action, int sender, int target, const ResourceHand& discard,
    StartingColonyDraft& state, HostResourceReserve& reserve, const board::BoardTopology& topology,
    SectorContentsView setup, std::string& error)
{
    return apply(TurnRequest{action, target, discard}, sender, state, reserve, topology, setup, error);
}
bool MatchTurnController::apply(const TurnRequest& request, int sender,
    StartingColonyDraft& state, HostResourceReserve& reserve, const board::BoardTopology& topology,
    SectorContentsView setup, std::string& error)
{
    // Transactional scratch state is discarded on validation failure; there remains one committed owner.
    auto next = *this; auto match = state; auto inventory = reserve;
    try
    {
        require(match.revision_ < 20000000, "Match revision limit reached.");
        next.applyChecked(request, sender, match, inventory, topology, setup);
        ++match.revision_; next.supply_ = inventory.supply();
        for (auto& [id, player] : match.players_) player.resourceCount = handSize(match.privateHands_.at(id));
    }
    catch (const std::exception& e) { error = e.what(); return false; }
    *this = std::move(next); state = std::move(match); reserve = std::move(inventory); error.clear(); return true;
}
bool MatchTurnController::applyDiscovery(const TurnRequest& request, int sender, StartingColonyDraft& state,
    HostResourceReserve& reserve, const board::BoardTopology& topology, const ResolvedMatchSetup& full,
    DiscoveryState& discovery, std::string& error)
{
    auto next = *this; auto match = state; auto inventory = reserve; auto knowledge = discovery;
    try
    {
        require(match.revision_ < 20000000, "Match revision limit reached.");
        const auto visible = publicMatchSetup(full, knowledge);
        next.applyChecked(request, sender, match, inventory, topology, visible, &knowledge, &full);
        ++match.revision_; next.supply_ = inventory.supply();
        for (auto& [id, player] : match.players_) player.resourceCount = handSize(match.privateHands_.at(id));
    }
    catch (const std::exception& e) { error = e.what(); return false; }
    *this = std::move(next); state = std::move(match); reserve = std::move(inventory);
    discovery = std::move(knowledge); error.clear(); return true;
}
void MatchTurnController::applyChecked(const TurnRequest& request, int sender,
    StartingColonyDraft& state, HostResourceReserve& reserve, const board::BoardTopology& topology, SectorContentsView setup, DiscoveryState* discovery, const ResolvedMatchSetup* full)
{
    const auto malformed = turnRequestRejection(request);
    if (!malformed.empty()) throw std::runtime_error(malformed);
    require(!winner(state), "The match has ended: the current pilot reached the victory point target.");
    const auto action = request.action; const int target = request.target; const auto& discard = request.discard;
    require(state.players_.contains(sender), "Unknown match player.");
    require(action == TurnAction::Discard || action == TurnAction::ChooseRelief || sender == decisionPlayer(), "Another player must act.");
    require(!pendingFriendship(state) || action == TurnAction::ClaimFriendshipCard, "Choose your Friendship Card first.");
    require(!encounter_.active() || action == TurnAction::ChooseEncounter, "Resolve the encounter first.");
    if (action == TurnAction::ChooseEncounter) applyEncounter(*request.encounterChoice, sender, state, reserve);
    else if (action == TurnAction::ClaimFriendshipCard || action == TurnAction::BuyFame || action == TurnAction::HelpingHand || action == TurnAction::ChooseRelief)
        applyFriendship(request,sender,state,reserve);
    else if (action == TurnAction::Roll)
    {
        require(phase_ == TurnPhase::AwaitingProductionRoll, "Dice already rolled or wrong phase.");
        die1_ = std::uniform_int_distribution<int>(1, 6)(dice_);
        die2_ = std::uniform_int_distribution<int>(1, 6)(dice_);
        phase_ = TurnPhase::ResolvingProduction;
        report_ = calculateProduction(topology, setup, state.boardState(), total(), number_);
        if (total() == 7)
        {
            step_ = ProductionStep::Discards;
            for (int id : order_)
                if (handSize(state.privateHands_.at(id)) > FriendshipCardRules::discardThreshold(state.boardState(),id)) discards_[id] = handSize(state.privateHands_.at(id)) / 2;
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
            for (int id : order_) if (FriendshipCardRules::count(state.boardState(),id,FriendshipAbility::GalacticRelief)
                && (!report_.awarded.contains(id) || handSize(report_.awarded.at(id)) == 0))
                report_.relief[id] = handSize(reserve.supply()) ? 0 : 2;
            if (std::any_of(report_.relief.begin(),report_.relief.end(),[](const auto& e) { return e.second == 0; }))
                step_ = ProductionStep::GalacticRelief;
            else finishProduction(state, reserve);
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
    else if (action == TurnAction::TradeWithSupply || action == TurnAction::BuyMothershipUpgrade || action == TurnAction::BuildShip)
    {
        require(phase_ == TurnPhase::TradeAndBuild, "Trade & Build is not active.");
        // Both SupplyOnly and SupplyAndPlayers permit these actions.
        auto& hand = state.privateHands_.at(sender);
        auto& player = state.players_.at(sender);
        ResourceHand payment{}, received{};
        if (action == TurnAction::TradeWithSupply)
        {
            const auto trade = *request.trade;
            const auto error = supplyTradeRejection(trade, hand, reserve.supply(), tradeRate(state,sender,trade.offered));
            if (!error.empty()) throw std::runtime_error(error);
            payment[static_cast<int>(trade.offered)] = tradeRate(state,sender,trade.offered);
            if (trade.offered == ResourceCard::Goods && payment[4] == 1) recordUse(sender,FriendshipUse::Goods,state.revision()+1);
            received[static_cast<int>(trade.requested)] = 1;
        }
        else if (action == TurnAction::BuildShip)
        {
            const auto error = state.constructionRejection(sender, *request.shipBuild, hand);
            if (!error.empty()) throw std::runtime_error(error);
            payment = shipConstructionCost(request.shipBuild->type);
            state.constructShip(sender, *request.shipBuild, number_, state.revision() + 1);
        }
        else
        {
            const auto upgrade = *request.upgrade;
            const auto error = upgradePurchaseRejection(upgrade, hand, player);
            if (!error.empty()) throw std::runtime_error(error);
            const auto cost = upgradeCost(upgrade);
            payment[static_cast<int>(cost.resource)] = cost.count;
            ++player.equipment[static_cast<int>(upgrade)];
        }
        reserve.returnSupply(payment);
        reserve.takeSupply(received);
        for (int i = 0; i < 5; ++i)
        {
            require(hand[i] >= payment[i] && hand[i] <= (order_.size() <= 4 ? 20 : 28) - received[i], "Invalid resource hand.");
            hand[i] += received[i] - payment[i];
        }
        ++transactions_; ++turnTransactions_;
    }
    else if (action == TurnAction::FoundColony)
    {
        const auto reason = foundingRejection(*request.foundingShip, sender, state, topology, setup);
        if (!reason.empty()) throw std::runtime_error(reason);
        const auto ship = *state.board_.findShip(*request.foundingShip);
        const ColonyFounding record{ship, number_, pendingFounding_.at(ship.id), state.revision() + 1};
        state.board_.settlements_.emplace(ship.position, Settlement{sender, SettlementType::Colony, record});
        state.board_.ships_.erase(ship.id);
        pendingFounding_.erase(ship.id);
    }
    else if (action == TurnAction::ShakeMothership || action == TurnAction::MoveShip || action == TurnAction::StopShip)
        applyFlight(request, sender, state, reserve, topology, setup, discovery, full);
    else if (action == TurnAction::FinishTradeAndBuild || action == TurnAction::FinishFlight)
    {
        require(phase_ == (action == TurnAction::FinishTradeAndBuild ? TurnPhase::TradeAndBuild : TurnPhase::Flight), "Wrong phase.");
        if (action == TurnAction::FinishFlight)
        {
            const auto reason = finishFlightRejection(state, topology, setup);
            if (!reason.empty()) throw std::runtime_error(reason);
        }
        if (pilot2() && pilotStage_ == 0) pilotStage_ = 1;
        else
        {
            pilotStage_ = 0;
            if (phase_ == TurnPhase::TradeAndBuild)
            { phase_ = TurnPhase::Flight; flight_ = {}; flight_.turn = number_; encounter_ = {}; }
            else
            {
                require(number_ < 1000000, "Turn limit reached.");
                ++number_; phase_ = TurnPhase::AwaitingProductionRoll; step_ = ProductionStep::None;
                die1_ = die2_ = 0; report_ = {}; explanation_.clear(); turnTransactions_ = 0;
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
    out << ' ' << std::quoted(explanation_) << ' ' << transactions_ << ' ' << turnTransactions_;
    writeEncounter(out);
    writeFlight(out);
    writeFriendship(out);
}
MatchTurnController MatchTurnController::read(std::istream& in, const StartingColonyDraft& state)
{
    MatchTurnController result(state, 0, {});
    const auto read = [&](int low, int high) {
        int n = -1; require(static_cast<bool>(in >> n) && n >= low && n <= high, "Invalid turn snapshot field."); return n;
    };
    result.number_ = read(1, 1000000); result.phase_ = static_cast<TurnPhase>(read(0, 3));
    result.step_ = static_cast<ProductionStep>(read(0, 6)); result.pilotStage_ = read(0, result.pilot2() ? 1 : 0);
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
        if (pending) require(state.players().at(id).resourceCount > FriendshipCardRules::discardThreshold(state.boardState(),id) && pending == state.players().at(id).resourceCount / 2,
            "Invalid pending discard.");
    }
    require(static_cast<bool>(in >> std::quoted(result.explanation_)) && result.explanation_.size() <= 128, "Invalid production explanation.");
    result.transactions_ = read(0, 20000000);
    result.turnTransactions_ = read(0, 20000000);
    result.readEncounter(in, state);
    result.readFlight(in, state);
    result.readFriendship(in, state);
    std::string extra; require(!(in >> extra), "Unexpected turn data.");
    const bool waiting = result.phase_ == TurnPhase::AwaitingProductionRoll;
    require(waiting ? result.total() == 0 && result.step_ == ProductionStep::None && result.pilotStage_ == 0
        : result.die1_ > 0 && result.die2_ > 0, "Invalid dice/phase combination.");
    if (!waiting)
    {
        if (result.phase_ == TurnPhase::ResolvingProduction)
            require(result.pilotStage_ == 0 && (result.step_ == ProductionStep::Discards
                || result.step_ == ProductionStep::Steal || result.step_ == ProductionStep::ReserveBlocked || result.step_ == ProductionStep::GalacticRelief), "Invalid production step.");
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
    // Transactions are explicit progression, not a guessed maximum actions/turn.
    // Each consumes at least one card. No cards enter a hand during Trade & Build,
    // so the total physical inventory bounds transactions in each opportunity.
    const std::uint64_t cards = (result.order_.size() <= 4 ? 20u : 28u) * 5;
    int publicCards = handSize(result.supply_);
    for (const auto& [id, player] : state.players()) publicCards += player.resourceCount;
    require(static_cast<std::uint64_t>(publicCards) <= cards, "Public cards exceed physical inventory.");
    const std::uint64_t pilots = result.pilot2() ? 2 : 1;
    const std::uint64_t opportunities = result.phase_ < TurnPhase::TradeAndBuild ? 0
        : result.phase_ == TurnPhase::TradeAndBuild ? result.pilotStage_ + 1 : pilots;
    require(result.transactions_ >= result.turnTransactions_
        && result.turnTransactions_ <= cards * opportunities
        && result.transactions_ - result.turnTransactions_ <= cards * pilots * (result.number_ - 1), "Invalid transaction progression.");
    require(state.paidUpgradeCount() >= 0 && static_cast<std::uint64_t>(state.paidUpgradeCount() + state.builtShipCount()) <= result.transactions_,
        "Equipment exceeds accepted purchases.");
    std::uint64_t buildsThisTurn = 0;
    int lastBuildTurn = 0, lastPilotStage = 0;
    for (const auto& ship : state.boardState().shipHistory())
    {
        if (!ship.builtTurn) continue;
        require(ship.builtTurn <= result.number_, "Ship built in a future turn.");
        const int first = result.order_[(ship.builtTurn - 1) % result.order_.size()];
        const int second = result.pilot2() ? result.order_[(ship.builtTurn + 2) % result.order_.size()] : 0;
        require(ship.ownerPlayerId == first || ship.ownerPlayerId == second, "Construction by an inactive pilot.");
        const int stage = ship.ownerPlayerId == first ? 0 : 1;
        require(ship.builtTurn != lastBuildTurn || stage >= lastPilotStage, "Construction reverses pilot order.");
        lastBuildTurn = ship.builtTurn; lastPilotStage = stage;
        const auto earliest = initial + static_cast<std::uint64_t>(ship.builtTurn - 1) * (result.pilot2() ? 5 : 3) + 2;
        require(ship.builtRevision >= earliest, "Construction revision precedes its turn.");
        if (ship.builtTurn == result.number_)
        {
            ++buildsThisTurn;
            require(opportunities && (ship.ownerPlayerId == first || opportunities == 2), "Construction before pilot opportunity.");
        }
    }
    require(buildsThisTurn <= result.turnTransactions_
        && static_cast<std::uint64_t>(state.builtShipCount()) - buildsThisTurn <= result.transactions_ - result.turnTransactions_,
        "Ships exceed construction transactions.");
    require(state.revision() >= minimum + result.transactions_ + result.flightActions_ + state.boardState().foundedCount() + result.cardActionCount(state.boardState())
        && state.revision() <= maximum + result.transactions_ + result.flightActions_ + state.boardState().foundedCount() + result.cardActionCount(state.boardState()),
        "Turn number exceeds accepted action history.");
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
        int productionPoints = state.setupVictoryPoints(id)
            - state.boardState().liberationVictoryPoints(id)
            + state.boardState().liberationVictoryPoints(id, result.number_)
            - state.boardState().friendshipVictoryPoints(id)
            + state.boardState().friendshipVictoryPoints(id, result.number_);
        for (const auto& [node, settlement] : state.boardState().settlements())
            if (settlement.ownerPlayerId == id && settlement.founding && settlement.founding->turn == result.number_) --productionPoints;
        if (result.encounter_.id && result.flight_.turn == result.number_) {
            const int medals = state.players().at(id).fameMedalPieces;
            const int delta = state.players().at(id).encounterFame-result.encounter_.before.at(id).encounterFame;
            productionPoints -= medals/2-(medals-delta)/2;
        }
        if (result.used(id,FriendshipUse::Fame)) {
            const int medals = state.players().at(id).fameMedalPieces
                - (result.encounter_.id && result.flight_.turn == result.number_ ? state.players().at(id).encounterFame - result.encounter_.before.at(id).encounterFame : 0);
            productionPoints -= medals / 2 - (medals - 1) / 2;
        }
        const int entitlement = (id == result.pilot1() || id == result.pilot2() ? reserveEntitlement(productionPoints) : 0)
            + (result.total() == 7 && id != result.pilot1() ? 1 : 0);
        require(count == (result.step_ == ProductionStep::Complete ? entitlement : 0), "Invalid reserve grant report.");
    }
    return result;
}
bool MatchTurnController::extends(const MatchTurnController& previous) const
{
    if (order_ != previous.order_ || number_ < previous.number_ || transactions_ < previous.transactions_
        || flightActions_ < previous.flightActions_ || flight_.turn < previous.flight_.turn) return false;
    if (flight_.turn == previous.flight_.turn)
    {
        if (previous.flight_.result && (flight_.result != previous.flight_.result
            || flight_.shakeRevision != previous.flight_.shakeRevision)) return false;
        if (previous.flight_.acknowledgmentRevision && flight_.acknowledgmentRevision != previous.flight_.acknowledgmentRevision) return false;
        if (flight_.encounter < previous.flight_.encounter || flight_.moves.size() < previous.flight_.moves.size()
            || !std::equal(previous.flight_.moves.begin(), previous.flight_.moves.end(), flight_.moves.begin())) return false;
        for (const auto& [id, revision] : previous.flight_.stopped)
            if (!flight_.stopped.contains(id) || flight_.stopped.at(id) != revision) return false;
        if (flightActions_ - previous.flightActions_ != currentFlightActions() - previous.currentFlightActions()) return false;
    }
    else if (flightActions_ - currentFlightActions() < previous.flightActions_) return false;
    if (number_ > previous.number_)
        return transactions_ - turnTransactions_ >= previous.transactions_; // Never reuse older transactions in a new turn.
    if (phase_ < previous.phase_ || (phase_ == previous.phase_ && pilotStage_ < previous.pilotStage_)) return false;
    if (previous.die1_ && (die1_ != previous.die1_ || die2_ != previous.die2_)) return false;
    const auto rank = [](ProductionStep step) { return step == ProductionStep::GalacticRelief ? 3 : step >= ProductionStep::Reserve ? static_cast<int>(step)+1 : static_cast<int>(step); };
    if (rank(step_) < rank(previous.step_)) return false;
    if (turnTransactions_ < previous.turnTransactions_
        || transactions_ - previous.transactions_ != turnTransactions_ - previous.turnTransactions_) return false;
    if (previous.phase_ == TurnPhase::Flight && transactions_ != previous.transactions_) return false;
    if (previous.step_ == ProductionStep::Complete
        && (report_ != previous.report_ || (transactions_ == previous.transactions_ && friendshipUsage_ == previous.friendshipUsage_ && encounterSupply_ == previous.encounterSupply_ && supply_ != previous.supply_))) return false;
    if (previous.total() && (report_.claims != previous.report_.claims || report_.awarded != previous.report_.awarded
        || report_.shortages != previous.report_.shortages)) return false;
    for (const auto& [id, n] : previous.report_.discarded)
        if (!report_.discarded.contains(id) || report_.discarded.at(id) != n) return false;
    if(previous.total()) {
        if(report_.relief.size()!=previous.report_.relief.size() || report_.friendshipBonuses!=previous.report_.friendshipBonuses) return false;
        for(const auto& [id,status]:previous.report_.relief)
            if(!report_.relief.contains(id) || (status!=0 && report_.relief.at(id)!=status)) return false;
    }
    if (previous.report_.stolenFrom && report_.stolenFrom != previous.report_.stolenFrom) return false;
    if (previous.report_.stealSkipped && !report_.stealSkipped) return false;
    for (const auto& [id, n] : discards_)
        if (previous.step_ == ProductionStep::Discards && (!previous.discards_.contains(id) || previous.discards_.at(id) != n)) return false;
    return true;
}
bool MatchTurnController::extends(const MatchTurnController& previous, const StartingColonyDraft& state,
    const StartingColonyDraft& previousState) const
{
    if (!extends(previous) || !state.extends(previousState) || !extendsEncounter(previous,state,previousState)) return false;
    for (int id : order_) {
        const auto get = [id](const auto& t) { const auto it=t.friendshipUsage_.find(id); return it==t.friendshipUsage_.end()?FriendshipUsage{}:it->second; };
        const auto old=get(previous), now=get(*this);
        if(now.count[2]==old.count[2] && now.helpingTargets!=old.helpingTargets) return false;
        for(int i=0;i<4;++i) {
            if(now.count[i]<old.count[i] || now.turn[i]<old.turn[i]) return false;
            if(now.count[i]==old.count[i] && (now.turn[i]!=old.turn[i] || now.revision[i]!=old.revision[i])) return false;
            if(now.count[i]>old.count[i] && (now.revision[i]<=previousState.revision() || now.turn[i]<previous.number_
                || now.count[i]-old.count[i]>number_-previous.number_+(old.turn[i]!=previous.number_?1:0))) return false;
        }
    }
    const auto cardActions = cardActionCount(state.boardState()) - previous.cardActionCount(previousState.boardState());
    if (flight_.turn == previous.flight_.turn && previous.flight_.result) {
        for (const auto& [id,speed] : previous.flight_.speeds) {
            int increase=0;
            for (const auto& [dock,station] : state.boardState().tradeStations())
                if(station.ship.ownerPlayerId==id && station.friendshipCard && station.claimRevision>previousState.revision() && station.foundedTurn==flight_.turn) {
                    const auto ability=FriendshipCardRules::definition(*station.friendshipCard)->ability;
                    increase += ability==FriendshipAbility::ScientistBoosters ? 2 : ability==FriendshipAbility::ScientistCombined ? 1 : 0;
                }
            if(!flight_.speeds.contains(id) || flight_.speeds.at(id)!=speed+increase+state.players().at(id).encounterEquipment[0]-previousState.players().at(id).encounterEquipment[0]) return false;
        }
    }
    if (flight_.turn == previous.flight_.turn)
    {
        if (!previous.flight_.result && flight_.result && flight_.shakeRevision <= previousState.revision()) return false;
        if (!previous.flight_.acknowledgmentRevision && flight_.acknowledgmentRevision
            && flight_.acknowledgmentRevision <= previousState.revision()) return false;
        for (std::size_t i = previous.flight_.moves.size(); i < flight_.moves.size(); ++i)
            if (flight_.moves[i].revision <= previousState.revision()) return false;
        for (const auto& [id, revision] : flight_.stopped)
            if (!previous.flight_.stopped.contains(id))
            {
                const auto* ship = state.boardState().historicalShip(id);
                if (!ship || revision <= previousState.revision()
                    || (previous.phase_ == TurnPhase::Flight && previous.pilotStage_ == 1 && ship->ownerPlayerId == previous.pilot1())) return false;
            }
    }
    // Within the retained Flight, every position change needs exactly one new
    // authorized record. Across omitted whole Flights only immutable identity
    // can be proven without retaining an unbounded event log.
    const bool covered = number_ == previous.number_ || flight_.turn == previous.number_;
    if (covered)
    {
        for (const auto& ship : state.boardState().shipHistory())
        {
            const auto id = ship.id;
            if (previousState.boardState().founding(id) || previousState.boardState().tradeStationFounding(id)) continue;
            const auto* old = previousState.boardState().findShip(id);
            const auto origin = old ? old->position : ship.launchPosition;
            auto position = origin;
            bool moved = false;
            for (const auto& move : flight_.moves)
                if (move.shipId == id && move.revision > previousState.revision())
                {
                    if (move.start != position || move.turn != previous.number_
                        || (previous.phase_ == TurnPhase::Flight && previous.pilotStage_ == 1 && move.pilot == previous.pilot1())) return false;
                    if (!moved && previous.pendingFounding_.contains(id) && previous.pendingFounding_.at(id) < move.turn
                        && move.destination() == origin) return false;
                    position = move.destination(); moved = true;
                }
            if (position != ship.position) return false;
        }
        for (const auto& [id, arrived] : previous.pendingFounding_)
        {
            const bool moved = std::any_of(flight_.moves.begin(), flight_.moves.end(), [&](const auto& m) {
                return m.shipId == id && m.revision > previousState.revision();
            });
            const auto* founded = state.boardState().founding(id);
            if (!moved && !founded && (!pendingFounding_.contains(id) || pendingFounding_.at(id) != arrived)) return false;
            if (!moved && founded && founded->arrivalTurn != arrived) return false;
        }
        for (const auto& [id, arrived] : pendingFounding_)
            if (!previous.pendingFounding_.contains(id) || previous.pendingFounding_.at(id) != arrived)
                if (!std::any_of(flight_.moves.begin(), flight_.moves.end(), [&](const auto& m) {
                    return m.shipId == id && m.revision > previousState.revision() && arrived == m.turn;
                })) return false;
    }
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.founding && !previousState.boardState().founding(settlement.founding->ship.id))
        {
            const auto& f = *settlement.founding;
            if (f.revision <= previousState.revision() || f.turn < previous.number_) return false;
            if (f.turn == previous.number_ && previous.phase_ == TurnPhase::Flight
                && previous.pilotStage_ == 1 && f.ship.ownerPlayerId == previous.pilot1()) return false;
        }
    for (const auto& [dock, station] : state.boardState().tradeStations())
        if (!previousState.boardState().tradeStationFounding(station.ship.id))
        {
            if (station.foundingRevision <= previousState.revision() || station.foundedTurn < previous.number_) return false;
            if (station.foundedTurn == previous.number_ && previous.phase_ == TurnPhase::Flight
                && previous.pilotStage_ == 1 && station.ship.ownerPlayerId == previous.pilot1()) return false;
        }
    const auto transactions = transactions_ - previous.transactions_;
    const int purchases = state.paidUpgradeCount() - previousState.paidUpgradeCount();
    const int builds = state.builtShipCount() - previousState.builtShipCount();
    if (transactions > state.revision() - previousState.revision() || purchases < 0
        || builds < 0 || static_cast<std::uint64_t>(purchases + builds) > transactions) return false;
    for (const auto& ship : state.boardState().shipHistory())
        if (!previousState.boardState().historicalShip(ship.id)
            && (ship.builtTurn < previous.number_ || (ship.builtTurn == previous.number_
                && (previous.phase_ == TurnPhase::Flight || (previous.phase_ == TurnPhase::TradeAndBuild
                    && previous.pilotStage_ == 1 && ship.ownerPlayerId == previous.pilot1()))))) return false;
    if (number_ != previous.number_) return true;
    const bool pilot1MayBuy = previous.phase_ < TurnPhase::TradeAndBuild
        || (previous.phase_ == TurnPhase::TradeAndBuild && previous.decisionPlayer() == pilot1());
    const bool pilot2MayBuy = previous.phase_ <= TurnPhase::TradeAndBuild
        && (phase_ > TurnPhase::TradeAndBuild || (phase_ == TurnPhase::TradeAndBuild && decisionPlayer() == pilot2()));
    int oldHandCount = 0, newHandCount = 0, famePurchases = 0, goodsTrades = 0;
    const auto normalized = [&](int id) {
        auto p = state.players().at(id); const auto& old = previousState.players().at(id);
        for (int i=0;i<3;++i) p.equipment[i] -= p.encounterEquipment[i]-old.encounterEquipment[i];
        p.fameMedalPieces -= p.encounterFame-old.encounterFame;
        p.resourceCount -= p.encounterResources-old.encounterResources;
        return p;
    };
    ResourceHand normalizedSupply = supply_;
    for (int i=0;i<5;++i) normalizedSupply[i] -= encounterSupply_[i]-previous.encounterSupply_[i];
    std::map<int,int> theftDelta;
    for (int id : order_) {
        const auto get=[id](const auto& t) { const auto it=t.friendshipUsage_.find(id); return it==t.friendshipUsage_.end()?FriendshipUsage{}:it->second; };
        const auto now=get(*this), old=get(previous);
        famePurchases += now.count[1]-old.count[1]; goodsTrades += now.count[0]-old.count[0];
        if(now.count[2]>old.count[2]) for(int target:now.helpingTargets) { ++theftDelta[id]; --theftDelta[target]; }
        if (previous.step_ == ProductionStep::Complete && now.count[3] != old.count[3]) return false;
        for (int i=0;i<3;++i) if(now.count[i]>old.count[i]
            && ((id!=pilot1() || !pilot1MayBuy) && (id!=pilot2() || !pilot2MayBuy))) return false;
    }
    for (const auto& [id, actual] : state.players())
    {
        const auto player = normalized(id);
        const auto& old = previousState.players().at(id);
        const int newBuilds = state.boardState().shipCount(id) + state.boardState().foundedCount(id) + state.boardState().tradeStationCount(id)
            - previousState.boardState().shipCount(id) - previousState.boardState().foundedCount(id) - previousState.boardState().tradeStationCount(id);
        if ((player.equipment != old.equipment || newBuilds != 0)
            && ((id != pilot1() || !pilot1MayBuy) && (id != pilot2() || !pilot2MayBuy))) return false;
        oldHandCount += old.resourceCount; newHandCount += player.resourceCount;
        if (previous.step_ == ProductionStep::Complete && player.resourceCount - theftDelta[id] != old.resourceCount
            && ((id != pilot1() || !pilot1MayBuy) && (id != pilot2() || !pilot2MayBuy))) return false;
        if (previous.step_ == ProductionStep::Complete)
        {
            // No cards can enter a hand in this phase. Each pilot must pay for
            // their own visible purchases, even when a snapshot skips both pilots.
            int minimumPayment = 4 * newBuilds + player.fameMedalPieces - old.fameMedalPieces;
            for (int i = 0; i < 3; ++i) minimumPayment += 2 * (player.equipment[i] - old.equipment[i]);
            if (old.resourceCount - player.resourceCount + theftDelta[id] < minimumPayment) return false;
        }
    }
    if (previous.step_ == ProductionStep::Complete)
    {
        const auto phasePosition = [](const MatchTurnController& t) {
            return (t.phase_ == TurnPhase::Flight ? (t.pilot2() ? 2 : 1) : 0) + t.pilotStage_;
        };
        if (state.revision() - previousState.revision() != transactions + phasePosition(*this) - phasePosition(previous)
            + flightActions_ - previous.flightActions_
            + state.boardState().foundedCount() - previousState.boardState().foundedCount() + cardActions) return false;
        // Known builds cost four, equipment costs two, exchanges lose one or
        // two cards. Preserve those exact bounds instead of allowing any loss.
        const int spent = oldHandCount - newHandCount;
        if (spent < 0 || static_cast<std::uint64_t>(spent + goodsTrades) < transactions + 3 * builds + purchases + famePurchases
            || static_cast<std::uint64_t>(spent) > 2 * transactions + 2 * builds + famePurchases
            || handSize(normalizedSupply) - handSize(previous.supply_) != spent) return false;
        ResourceHand knownPayment{}; knownPayment[4] = famePurchases;
        for (const auto& ship : state.boardState().shipHistory())
            if (!previousState.boardState().historicalShip(ship.id))
            {
                const auto cost = shipConstructionCost(ship.type);
                for (int i = 0; i < 5; ++i) knownPayment[i] += cost[i];
            }
        for (const auto& [id, player] : state.players())
            for (int i = 0; i < 3; ++i)
            {
                const auto cost = upgradeCost(static_cast<ShipUpgrade>(i));
                knownPayment[static_cast<int>(cost.resource)] += cost.count *
                    (normalized(id).equipment[i] - previousState.players().at(id).equipment[i]);
            }
        const auto exchanges = static_cast<int>(transactions) - builds - purchases;
        for (int i = 0; i < 5; ++i)
        {
            const int delta = normalizedSupply[i] - previous.supply_[i] - knownPayment[i];
            if (delta < -exchanges || delta > supplyTradeRate(static_cast<ResourceCard>(i)) * exchanges) return false;
        }
    }
    return true;
}
