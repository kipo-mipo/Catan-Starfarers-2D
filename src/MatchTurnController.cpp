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
    if (action < 0 || action > static_cast<int>(TurnAction::FinalizePlayerTrade)) return "Invalid turn action.";
    if (request.playerTrade.has_value() != (request.action >= TurnAction::ProposePlayerTrade)) return "Unexpected player trade data.";
    if (request.playerTrade)
    {
        const auto& p = *request.playerTrade;
        const bool opening = request.action == TurnAction::ProposePlayerTrade;
        const bool editing = opening || request.action == TurnAction::CounterPlayerTrade || request.action == TurnAction::RevisePlayerTrade;
        const bool response = !opening && request.action != TurnAction::RevisePlayerTrade
            && request.action != TurnAction::CancelPlayerTrade;
        if ((opening ? p.tradeId || p.version : !p.tradeId || p.tradeId > p.version || p.version > 20000000)
            || (response ? p.responder < 1 || p.responder > 6 || p.responseVersion < p.version || p.responseVersion > 20000000
                         : p.responder || p.responseVersion))
            return "Invalid player trade identity.";
        if (editing ? !PlayerTradeRules::valid(p.terms, 6) : p.terms != PlayerTradeTerms{})
            return "Invalid player trade terms.";
    }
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
    if (request.trade && request.trade->batch)
        for (const auto& cards : {request.trade->batch->give,request.trade->batch->receive})
            for (int n : cards) if (n<0 || n>28) return "Invalid batch quantity.";
    if (request.upgrade && !validUpgrade(*request.upgrade)) return "Invalid upgrade type.";
    if (request.shipBuild.has_value() != (request.action == TurnAction::BuildShip)) return "Unexpected ship construction data.";
    if (request.shipBuild && !validShipType(request.shipBuild->type)) return "Invalid ship type.";
    constexpr int coordinateLimit = 3 * board::MaxHexCoordinate + 2;
    if (request.spaceportBuild.has_value() != (request.action == TurnAction::BuildSpaceport)) return "Unexpected Spaceport data.";
    if (request.spaceportBuild)
    {
        const auto node = request.spaceportBuild->colonyNode;
        if (node.x < -coordinateLimit || node.x > coordinateLimit || node.y < -coordinateLimit || node.y > coordinateLimit)
            return "Invalid colony coordinate.";
    }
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
    if (request.trade && request.trade->batch)
    {
        out << " -2 -2";
        for (int n : request.trade->batch->give) out << ' ' << n;
        for (int n : request.trade->batch->receive) out << ' ' << n;
    }
    else out << ' ' << (request.trade ? static_cast<int>(request.trade->offered) : -1)
        << ' ' << (request.trade ? static_cast<int>(request.trade->requested) : -1);
    out << ' ' << (request.upgrade ? static_cast<int>(*request.upgrade) : -1)
        << ' ' << (request.shipBuild ? static_cast<int>(request.shipBuild->type) : -1)
        << ' ' << (request.shipBuild ? request.shipBuild->launchNode.x : 0)
        << ' ' << (request.shipBuild ? request.shipBuild->launchNode.y : 0);
    if (request.spaceportBuild) out << ' ' << request.spaceportBuild->colonyNode.x << ' ' << request.spaceportBuild->colonyNode.y;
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
    if (request.playerTrade)
    {
        const auto& p = *request.playerTrade;
        if (request.action != TurnAction::ProposePlayerTrade)
        {
            out << ' ' << p.tradeId << ' ' << p.version;
            if (request.action != TurnAction::RevisePlayerTrade && request.action != TurnAction::CancelPlayerTrade)
                out << ' ' << p.responder << ' ' << p.responseVersion;
        }
        if (request.action == TurnAction::ProposePlayerTrade || request.action == TurnAction::CounterPlayerTrade
            || request.action == TurnAction::RevisePlayerTrade)
        {
            for (int n : p.terms.offeredByActive) out << ' ' << n;
            for (int n : p.terms.requestedFromPartner) out << ' ' << n;
        }
    }
}
TurnRequest readTurnRequest(std::istream& in)
{
    TurnRequest request; int action = -1, offered = -1, requested = -1, upgrade = -1;
    require(static_cast<bool>(in >> action >> request.target), "Invalid action header.");
    request.action = static_cast<TurnAction>(action);
    for (int& n : request.discard) require(static_cast<bool>(in >> n), "Invalid discard data.");
    require(static_cast<bool>(in >> offered >> requested), "Invalid transaction data.");
    if (offered == -2 && requested == -2)
    {
        SupplyBundle cards;
        for (int& n : cards.give) require(bool(in >> n),"Invalid batch payment.");
        for (int& n : cards.receive) require(bool(in >> n),"Invalid batch request.");
        request.trade=SupplyTrade{cards};
    }
    else if (offered != -1 || requested != -1) request.trade = SupplyTrade{static_cast<ResourceCard>(offered), static_cast<ResourceCard>(requested)};
    require(bool(in >> upgrade),"Missing upgrade.");
    if (upgrade != -1) request.upgrade = static_cast<ShipUpgrade>(upgrade);
    int shipType = -1; board::VertexCoord node;
    require(static_cast<bool>(in >> shipType >> node.x >> node.y), "Invalid ship construction data.");
    if (shipType != -1) request.shipBuild = ShipBuildRequest{static_cast<ShipType>(shipType), node};
    else require(node.x == 0 && node.y == 0, "Unexpected launch coordinates.");
    if (request.action == TurnAction::BuildSpaceport)
    {
        require(bool(in >> node.x >> node.y), "Missing Spaceport coordinate.");
        request.spaceportBuild = SpaceportBuildRequest{node};
    }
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
    if (request.action >= TurnAction::ProposePlayerTrade && request.action <= TurnAction::FinalizePlayerTrade)
    {
        auto& p = request.playerTrade.emplace();
        if (request.action != TurnAction::ProposePlayerTrade)
        {
            int id, version;
            require(bool(in >> id >> version) && id > 0 && version >= id, "Invalid trade revision.");
            p.tradeId = id;
            p.version = version;
            if (request.action != TurnAction::RevisePlayerTrade && request.action != TurnAction::CancelPlayerTrade)
            {
                int response;
                require(bool(in >> p.responder >> response) && response >= version, "Invalid trade response.");
                p.responseVersion = response;
            }
        }
        if (request.action == TurnAction::ProposePlayerTrade || request.action == TurnAction::CounterPlayerTrade
            || request.action == TurnAction::RevisePlayerTrade)
        {
            for (int& n : p.terms.offeredByActive) require(bool(in >> n), "Missing trade offer.");
            for (int& n : p.terms.requestedFromPartner) require(bool(in >> n), "Missing trade request.");
        }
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
    if (step_ == ProductionStep::Discards) return 0;
    return pilotStage_ == 0 ? pilot1() : pilot2();
}
std::optional<TurnRequest> MatchTurnController::automaticAction(const StartingColonyDraft& state) const
{
    if (winner(state) || pendingFriendship(state)) return {};
    if (phase_==TurnPhase::AwaitingProductionRoll) return TurnRequest{TurnAction::Roll};
    if (shakeRequired(state)) return TurnRequest{TurnAction::ShakeMothership};
    if (!encounter_.active()) return {};
    const auto choices=encounterChoices(state);
    const auto kind=encounterDecision().kind;
    if (kind!=EncounterChoiceKind::Continue && kind!=EncounterChoiceKind::Combat &&
        !(choices.size()==1 && choices.front().first==-1)) return {};
    TurnRequest request{TurnAction::ChooseEncounter};
    request.encounterChoice=encounterDecision(choices.front().first);
    return request;
}

bool MatchTurnController::requiresPresence(int player, const StartingColonyDraft& state,
    const board::BoardTopology& topology, SectorContentsView visible) const
{
    if (winner(state)) return false;
    if (auto card = pendingFriendship(state)) return card->ownerPlayerId == player;
    if (decisionPlayer() != player) return false;
    if (encounter_.active()) return !automaticAction(state);
    if (phase_ != TurnPhase::Flight || shakeRequired(state)) return false;
    return !finishFlightRejection(state, topology, visible).empty();
}

std::optional<TurnRequest> MatchTurnController::absentAction(int player, const StartingColonyDraft& state,
    HostResourceReserve& staged) const
{
    if (winner(state) || pendingFriendship(state) || encounter_.active()) return {};
    if (const auto pending = discards_.find(player); pending != discards_.end())
    {
        // Draw physical cards without replacement. Never send their types to the host UI.
        auto hand = *state.privateHand(player);
        TurnRequest request{TurnAction::Discard};
        for (int i = 0; i < pending->second; ++i)
        {
            const auto index = static_cast<std::size_t>(staged.randomCard(hand));
            --hand[index];
            ++request.discard[index];
        }
        return request;
    }
    if (step_ == ProductionStep::GalacticRelief && report_.relief.contains(player) && !report_.relief.at(player))
        return TurnRequest{TurnAction::ChooseRelief}; // Decline the optional choice.
    if (pendingTrade_ && pendingTrade_->responses.contains(player))
    {
        const auto& row = pendingTrade_->responses.at(player);
        if (row.agreed() || row.status == PlayerTradeStatus::Waiting)
        {
            TurnRequest request{row.agreed() ? TurnAction::WithdrawPlayerTrade : TurnAction::RejectPlayerTrade};
            request.playerTrade = pendingTrade_->intent(player);
            return request;
        }
    }
    if (decisionPlayer() != player) return {};
    if (step_ == ProductionStep::Steal)
    {
        // First nonempty opponent clockwise. The regular theft action draws the card.
        for (std::size_t i = 1; i < order_.size(); ++i)
        {
            const int other = order_[(number_ - 1 + i) % order_.size()];
            if (state.players().at(other).resourceCount) return TurnRequest{TurnAction::Steal, other};
        }
    }
    if (phase_ == TurnPhase::TradeAndBuild) return TurnRequest{TurnAction::FinishTradeAndBuild};
    if (phase_ == TurnPhase::Flight && !shakeRequired(state)) return TurnRequest{TurnAction::FinishFlight};
    return {};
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
    require(action == TurnAction::Discard || action == TurnAction::ChooseRelief || sender == decisionPlayer()
        || mayRespond(sender, action), "Another player must act.");
    require(!pendingFriendship(state) || action == TurnAction::ClaimFriendshipCard, "Choose your Friendship Card first.");
    require(!encounter_.active() || action == TurnAction::ChooseEncounter, "Resolve the encounter first.");
    if (request.playerTrade) applyPlayerTrade(request, sender, state);
    else if (action == TurnAction::ChooseEncounter) applyEncounter(*request.encounterChoice, sender, state, reserve);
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
                    if (hand[i] && !report_.shortages[i]) { state.privateHands_.at(id)[i] += hand[i]; report_.awarded[id][i] = hand[i]; }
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
    else if (action == TurnAction::TradeWithSupply || action == TurnAction::BuyMothershipUpgrade || action == TurnAction::BuildShip
        || action == TurnAction::BuildSpaceport)
    {
        require(phase_ == TurnPhase::TradeAndBuild, "Trade & Build is not active.");
        // Both SupplyOnly and SupplyAndPlayers permit these actions.
        auto& hand = state.privateHands_.at(sender);
        auto& player = state.players_.at(sender);
        ResourceHand payment{}, received{};
        if (action == TurnAction::TradeWithSupply)
        {
            const auto trade = *request.trade;
            SupplyBundle cards;
            if (trade.batch) cards=*trade.batch;
            else
            {
                cards.give[static_cast<int>(trade.offered)]=tradeRate(state,sender,trade.offered);
                cards.receive[static_cast<int>(trade.requested)]=1;
            }
            const auto quote=quoteSupply(cards,hand,reserve.supply(),state.board_,sender,used(sender,FriendshipUse::Goods));
            if (!quote.error.empty()) throw std::runtime_error(quote.error);
            payment=cards.give;
            received=cards.receive;
            if (quote.specialGoods) recordUse(sender,FriendshipUse::Goods,state.revision()+1);
            supplyReceipts_.push_back({state.revision()+1,sender,cards});
        }
        else if (action == TurnAction::BuildSpaceport)
        {
            const auto node = request.spaceportBuild->colonyNode;
            const auto error = spaceportPurchaseRejection(*request.spaceportBuild, sender, state.board_, hand);
            if (!error.empty()) throw std::runtime_error(error);
            require(state.launchGeometry().contains(node), "Invalid Spaceport geometry.");
            auto& settlement = state.board_.settlements_.at(node);
            settlement.type = SettlementType::Spaceport;
            settlement.upgrade = SpaceportUpgrade{number_, state.revision() + 1};
            payment = spaceportCost;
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
                die1_ = die2_ = 0; report_ = {}; state.reserveDraws_.clear(); turnTransactions_ = 0; supplyReceipts_.clear();
                transfers_.clear(); turnTradeActions_ = 0;
            }
        }
    }
    else throw std::runtime_error("Invalid turn action.");
    if (phase_ != TurnPhase::TradeAndBuild || pilotStage_ || winner(state)) pendingTrade_.reset();
}
void MatchTurnController::afterDiscards(StartingColonyDraft& state, HostResourceReserve& reserve)
{
    step_ = ProductionStep::Steal;
    for (int id : order_) if (id != pilot1() && handSize(state.privateHands_.at(id))) return;
    report_.stealSkipped = true;
    finishProduction(state, reserve);
}
std::vector<int> MatchTurnController::reserveRecipients(int firstCount, int secondCount) const
{
    std::vector<int> recipients;
    if (total() == 7)
        for (std::size_t i = 1; i < order_.size(); ++i)
            recipients.push_back(order_[(number_ - 1 + i) % order_.size()]);
    recipients.insert(recipients.end(), firstCount, pilot1());
    if (pilot2()) recipients.insert(recipients.end(), secondCount, pilot2());
    return recipients;
}

void MatchTurnController::finishProduction(StartingColonyDraft& state, HostResourceReserve& reserve)
{
    // apply() already stages the whole action, including the private RNG.
    report_.completedRevision = state.revision() + 1;
    report_.supplyBeforeReserve = reserve.supply();
    const auto recipients = reserveRecipients(reserveEntitlement(state.setupVictoryPoints(pilot1())),
        pilot2() ? reserveEntitlement(state.setupVictoryPoints(pilot2())) : 0);
    for (int id : recipients)
    {
        const auto cards = reserve.draw(1);
        ++report_.reserveRequested[id];
        report_.reserveCards[id] += handSize(cards);
        for (int i = 0; i < 5; ++i)
        {
            state.privateHands_.at(id)[i] += cards[i];
            state.reserveDraws_[id][i] += cards[i];
        }
    }
    for (int id : order_) report_.handsAfterProduction[id] = handSize(state.privateHands_.at(id));
    step_ = ProductionStep::Complete;
    phase_ = TurnPhase::TradeAndBuild;
}

// Reconstruct the deck size, never its composition. No later trade, purchase
// or encounter touches the reserve, so its remaining size must still match.
ResourceHand MatchTurnController::supplyAfterProduction() const
{
    auto supply = report_.supplyBeforeReserve;
    int remaining = (order_.size() <= 4 ? 100 : 140) - handSize(supply);
    int drawn = 0, requested = 0;
    for (const auto& [id, size] : report_.handsAfterProduction) remaining -= size;
    for (const auto& [id, n] : report_.reserveCards) drawn += n;
    for (const auto& [id, n] : report_.reserveRequested) requested += n;
    remaining += drawn;
    require(remaining >= 0 && remaining <= (order_.size() <= 4 ? 40 : 60), "Impossible reserve size.");
    for (int i = 0; i < requested; ++i)
    {
        if (!remaining)
        {
            const auto refill = HostResourceReserve::refillFrom(supply, static_cast<int>(order_.size()));
            remaining = handSize(refill);
            if (!remaining) break;
            for (int j = 0; j < 5; ++j) supply[j] -= refill[j];
        }
        --remaining;
        --drawn;
    }
    require(!drawn, "Reserve award disagrees with available cards.");
    return supply;
}

// A complete snapshot may be the first packet seen after several purchases.
// Check visible construction against the roll even without an earlier packet.
void MatchTurnController::validateProductionPayments(const StartingColonyDraft& state, const ResourceHand& supplyAfterRoll) const
{
    auto hands = report_.handsAfterProduction;
    for (int id : order_) hands.at(id) += handSize(tradeDelta(id));
    auto supply = supplyAfterRoll;
    int otherTransactions = static_cast<int>(turnTransactions_);
    const auto pay = [&](int id, const ResourceHand& cost) {
        hands.at(id) -= handSize(cost);
        for (int i = 0; i < 5; ++i) supply[i] += cost[i];
        --otherTransactions;
    };
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.upgrade && settlement.upgrade->turn == number_)
            pay(settlement.ownerPlayerId, spaceportCost);
    for (const auto& ship : state.boardState().shipHistory())
        if (ship.builtTurn == number_) pay(ship.ownerPlayerId, shipConstructionCost(ship.type));

    std::set<int> discounted;
    std::uint64_t last=report_.completedRevision;
    bool second=false;
    const int limit=pilot2()?28:20;
    ResourceHand inventory;
    inventory.fill(limit);
    for (const auto& entry : supplyReceipts_)
    {
        const int id=entry.player;
        second=second || id==pilot2();
        require(entry.revision>last && id==(second ? pilot2() : pilot1())
            && (!second || pilotStage_ || phase_==TurnPhase::Flight), "Invalid supply receipt order.");
        last=entry.revision;
        const auto quote=quoteSupply(entry.cards,inventory,inventory,state.boardState(),id,discounted.contains(id),last-1);
        require(quote.error.empty(),"Invalid supply exchange groups.");
        if (quote.specialGoods)
        {
            require(used(id,FriendshipUse::Goods) && friendshipUsage_.at(id).revision[0]==last,"Invalid Goods usage.");
            discounted.insert(id);
        }
        pay(id,entry.cards.give);
        hands.at(id)+=handSize(entry.cards.receive);
        for (int i=0;i<5;++i) supply[i]-=entry.cards.receive[i];
    }
    for (int id : order_)
    {
        require(used(id,FriendshipUse::Goods)==discounted.contains(id),"Missing Goods receipt.");
        if (used(id, FriendshipUse::Fame)) { --hands.at(id); ++supply[4]; }
        if (used(id, FriendshipUse::Helping))
            for (int target : friendshipUsage_.at(id).helpingTargets) { ++hands.at(id); --hands.at(target); }
    }
    const bool encounter = encounter_.id && flight_.turn == number_;
    const auto& players = encounter ? encounter_.before : state.players();
    int spent = 0;
    for (const auto& [id, size] : hands)
    {
        const int difference = size - players.at(id).resourceCount;
        require(difference >= 0 && (!difference || id == pilot1() || (id == pilot2()
            && (pilotStage_ || phase_ == TurnPhase::Flight))), "Invalid payer for Trade & Build.");
        spent += difference;
    }
    require(otherTransactions>=0 && spent==2*otherTransactions,"Invalid equipment payment total.");
    if (!encounter)
        for (int i = 0; i < 5; ++i)
        {
            const int delta = supply_[i] - supply[i];
            require(delta >= 0 && delta <= 2 * otherTransactions && delta%2==0,
                "Supply disagrees with construction payments.");
        }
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
    out << ' ' << report_.completedRevision;
    if (report_.completedRevision)
    {
        for (int n : report_.supplyBeforeReserve) out << ' ' << n;
        for (int id : order_) out << ' ' << report_.handsAfterProduction.at(id);
    }
    out << " TX " << transactions_ << ' ' << turnTransactions_ << ' ' << supplyReceipts_.size();
    for (const auto& receipt : supplyReceipts_)
    {
        out << ' ' << receipt.revision << ' ' << receipt.player;
        for (int n : receipt.cards.give) out << ' ' << n;
        for (int n : receipt.cards.receive) out << ' ' << n;
    }
    writeEncounter(out);
    writeFlight(out);
    writeFriendship(out);
    writeTrades(out);
}
MatchTurnController MatchTurnController::read(std::istream& in, const StartingColonyDraft& state)
{
    MatchTurnController result(state, 0, {});
    const auto read = [&](int low, int high) {
        int n = -1; require(static_cast<bool>(in >> n) && n >= low && n <= high, "Invalid turn snapshot field."); return n;
    };
    result.number_ = read(1, 1000000); result.phase_ = static_cast<TurnPhase>(read(0, 3));
    result.step_ = static_cast<ProductionStep>(read(0, 4)); result.pilotStage_ = read(0, result.pilot2() ? 1 : 0);
    result.die1_ = read(0, 6); result.die2_ = read(0, 6); result.report_.stolenFrom = read(0, 6);
    result.report_.stealSkipped = read(0, 1) != 0;
    for (int& n : result.supply_) n = read(0, state.order().size() <= 4 ? 20 : 28);
    for (int& n : result.report_.shortages) n = read(0, 60000);
    for (int id : result.order_)
    {
        const int pending = read(0, 70), discarded = read(0, 70), reserve = read(0, 3);
        require(!pending || !discarded, "Discard both pending and complete.");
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
    result.report_.completedRevision = read(0, static_cast<int>(state.revision()));
    if (result.report_.completedRevision)
    {
        for (int& n : result.report_.supplyBeforeReserve) n = read(0, result.pilot2() ? 28 : 20);
        for (int id : result.order_) result.report_.handsAfterProduction[id] = read(0, result.pilot2() ? 140 : 100);
    }
    std::string marker;
    require(bool(in >> marker) && marker == "TX", "Missing transaction counts.");
    result.transactions_ = read(0, 20000000);
    result.turnTransactions_ = read(0, 20000000);
    const int batches=read(0,280);
    for (int i=0;i<batches;++i)
    {
        SupplyReceipt entry{};
        entry.revision=read(1,static_cast<int>(state.revision()));
        entry.player=read(1,6);
        for (int& n : entry.cards.give) n=read(0,28);
        for (int& n : entry.cards.receive) n=read(0,28);
        result.supplyReceipts_.push_back(entry);
    }
    result.readEncounter(in, state);
    result.readFlight(in, state);
    result.readFriendship(in, state);
    result.readTrades(in, state);
    std::string extra; require(!(in >> extra), "Unexpected turn data.");
    const bool waiting = result.phase_ == TurnPhase::AwaitingProductionRoll;
    require(waiting ? result.total() == 0 && result.step_ == ProductionStep::None && result.pilotStage_ == 0
        : result.die1_ > 0 && result.die2_ > 0, "Invalid dice/phase combination.");
    if (!waiting)
    {
        if (result.phase_ == TurnPhase::ResolvingProduction)
            require(result.pilotStage_ == 0 && (result.step_ == ProductionStep::Discards
                || result.step_ == ProductionStep::Steal || result.step_ == ProductionStep::GalacticRelief), "Invalid production step.");
        else require(result.step_ == ProductionStep::Complete, "Unfinished production.");
    }
    require((result.step_ == ProductionStep::Discards) == !result.discards_.empty(), "Invalid discard progress.");
    if (result.step_ == ProductionStep::Discards || result.step_ == ProductionStep::Steal)
        require(result.total() == 7, "Seven decision without seven.");
    if (result.total() == 7) require(result.report_.claims.empty() && result.report_.awarded.empty(), "Planet production on seven.");
    if (result.report_.stolenFrom) require(state.players().contains(result.report_.stolenFrom)
        && result.report_.stolenFrom != result.pilot1() && result.total() == 7 && !result.report_.stealSkipped, "Invalid theft report.");
    require((result.step_ == ProductionStep::Complete) == bool(result.report_.completedRevision), "Invalid Production completion.");
    if (!result.report_.completedRevision)
        require(result.report_.reserveCards.empty() && !result.report_.stolenFrom && !result.report_.stealSkipped,
            "Premature reserve or theft award.");
    const int phaseActions = result.phase_ == TurnPhase::TradeAndBuild ? result.pilotStage_
        : result.phase_ == TurnPhase::Flight ? (result.pilot2() ? 2 : 1) + result.pilotStage_ : 0;
    const std::uint64_t initial = state.plan().totalPlacements + 3 * state.plan().playerCount + 1;
    const std::uint64_t minimum = initial + static_cast<std::uint64_t>(result.number_ - 1) * (result.pilot2() ? 5 : 3)
        + (waiting ? 0 : 1 + phaseActions);
    const std::uint64_t maximum = initial + static_cast<std::uint64_t>(result.number_ - 1) * (result.order_.size() + (result.pilot2() ? 6 : 4))
        + (waiting ? 0 : result.order_.size() + 2 + phaseActions);
    // Transactions are explicit progression, not a guessed maximum actions/turn.
    // Only paid actions use this physical bound. Direct exchanges conserve cards.
    const std::uint64_t cards = (result.order_.size() <= 4 ? 20u : 28u) * 5;
    int publicCards = handSize(result.supply_);
    for (const auto& [id, player] : state.players()) publicCards += player.resourceCount;
    require(publicCards >= (result.pilot2() ? 80 : 60) && static_cast<std::uint64_t>(publicCards) <= cards, "Public cards exceed physical inventory.");
    if (result.number_ == 1 && waiting)
    {
        auto grants = state.configuredHand();
        for (int i=0; i<5; ++i)
            require(result.supply_[i] == (result.pilot2() ? 16 : 12) - state.plan().playerCount * grants[i],
                "Invalid initial supply.");
    }
    const std::uint64_t pilots = result.pilot2() ? 2 : 1;
    const std::uint64_t opportunities = result.phase_ < TurnPhase::TradeAndBuild ? 0
        : result.phase_ == TurnPhase::TradeAndBuild ? result.pilotStage_ + 1 : pilots;
    require(result.supplyReceipts_.size()<=result.turnTransactions_ && result.transactions_ >= result.turnTransactions_
        && result.turnTransactions_ <= cards * opportunities
        && result.transactions_ - result.turnTransactions_ <= cards * pilots * (result.number_ - 1), "Invalid transaction progression.");
    const int constructionCount = state.builtShipCount() + state.boardState().paidSpaceportCount();
    require(state.paidUpgradeCount() >= 0 && state.paidUpgradeCount() + constructionCount <= result.transactions_,
        "Purchases exceed accepted transactions.");
    // A ship and its shipyard use separate actions in the same pilot sequence.
    std::map<std::uint64_t, std::pair<int, int>> construction;
    for (const auto& ship : state.boardState().shipHistory())
        if (ship.builtTurn) construction.emplace(ship.builtRevision, std::pair{ship.builtTurn, ship.ownerPlayerId});
    std::uint64_t afterProduction = result.turnTransactions_ + result.turnTradeActions_ + phaseActions;
    if (result.phase_ == TurnPhase::Flight) afterProduction += result.currentFlightActions();
    for (const auto& [node, settlement] : state.boardState().settlements())
    {
        if (settlement.upgrade)
            construction.emplace(settlement.upgrade->revision, std::pair{settlement.upgrade->turn, settlement.ownerPlayerId});
        if (settlement.founding && settlement.founding->turn == result.number_) ++afterProduction;
    }
    for (const auto& [dock, station] : state.boardState().tradeStations())
        if (station.foundedTurn == result.number_ && station.friendshipCard) ++afterProduction;
    for (int id : result.order_)
    {
        if (result.used(id, FriendshipUse::Fame)) ++afterProduction;
        if (result.used(id, FriendshipUse::Helping)) ++afterProduction;
    }
    if (result.report_.completedRevision)
        require(result.report_.completedRevision + afterProduction == state.revision(), "Incorrect Production boundary.");
    for (const auto& receipt : result.supplyReceipts_)
    {
        const int stage=receipt.player==result.pilot1() ? 0 : 1;
        require(!construction.contains(receipt.revision) && opportunities>stage
            && receipt.revision>result.report_.completedRevision+stage
            && receipt.revision<=state.revision()-(phaseActions-stage)
            && (result.phase_!=TurnPhase::Flight || !result.flight_.shakeRevision
                || receipt.revision+pilots-stage<result.flight_.shakeRevision),"Supply exchange outside Trade & Build.");
    }
    std::uint64_t buildsThisTurn = 0, lastBuild = 0;
    int lastTurn = 0, lastStage = 0;
    for (const auto& [revision, entry] : construction)
    {
        const auto [turn, owner] = entry;
        const int first = result.order_[(turn - 1) % result.order_.size()];
        const int second = result.pilot2() ? result.order_[(turn + 2) % result.order_.size()] : 0;
        require(turn <= result.number_ && (owner == first || owner == second), "Construction by an inactive pilot.");
        const int stage = owner == first ? 0 : 1;
        require(turn > lastTurn || (turn == lastTurn && stage >= lastStage && revision > lastBuild + stage - lastStage),
            "Construction reverses pilot order.");
        lastTurn = turn; lastStage = stage; lastBuild = revision;
        const auto earliest = initial + static_cast<std::uint64_t>(turn - 1) * (result.pilot2() ? 5 : 3) + 2 + stage;
        require(revision >= earliest, "Construction revision precedes its turn.");
        if (turn == result.number_)
        {
            ++buildsThisTurn;
            require(opportunities > stage && revision > result.report_.completedRevision + stage
                && revision <= state.revision() - (phaseActions - stage)
                && (result.phase_ != TurnPhase::Flight || !result.flight_.shakeRevision
                    || revision + pilots - stage < result.flight_.shakeRevision), "Construction outside Trade & Build.");
        }
        else
        {
            const auto following = (result.number_ - turn) * (result.pilot2() ? 5u : 3u) - 1 - stage;
            require(revision + following <= state.revision() - afterProduction - (waiting ? 0 : 1),
                "Construction revision follows its turn.");
            if (turn == result.flight_.turn && result.flight_.shakeRevision)
                require(revision + pilots - stage < result.flight_.shakeRevision, "Construction after Flight began.");
        }
    }
    require(construction.size() == constructionCount && buildsThisTurn <= result.turnTransactions_
        && construction.size() - buildsThisTurn <= result.transactions_ - result.turnTransactions_,
        "Buildings exceed construction transactions.");
    require(state.revision() >= minimum + result.transactions_ + result.tradeActions_ + result.flightActions_ + state.boardState().foundedCount() + result.cardActionCount(state.boardState())
        && state.revision() <= maximum + result.transactions_ + result.tradeActions_ + result.flightActions_ + state.boardState().foundedCount() + result.cardActionCount(state.boardState()),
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
    if (result.total() == 7 && result.step_ == ProductionStep::Complete)
        require(result.report_.stolenFrom != 0 || result.report_.stealSkipped, "Seven missing theft resolution.");
    if (!result.report_.completedRevision) return result;
    const auto entitlement = [&](int id) {
        int productionPoints = state.setupVictoryPoints(id)
            - state.boardState().liberationVictoryPoints(id)
            + state.boardState().liberationVictoryPoints(id, result.number_)
            - state.boardState().friendshipVictoryPoints(id)
            + state.boardState().friendshipVictoryPoints(id, result.number_);
        for (const auto& [node, settlement] : state.boardState().settlements())
            if (settlement.ownerPlayerId == id)
            {
                if (settlement.founding && settlement.founding->turn == result.number_) --productionPoints;
                if (settlement.upgrade && settlement.upgrade->turn == result.number_) --productionPoints;
            }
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
        return reserveEntitlement(productionPoints);
    };
    const auto recipients = result.reserveRecipients(entitlement(result.pilot1()), result.pilot2() ? entitlement(result.pilot2()) : 0);
    int drawn = 0;
    for (const auto& [id, n] : result.report_.reserveCards) drawn += n;
    std::map<int, int> expected;
    for (int id : recipients)
    {
        ++result.report_.reserveRequested[id];
        result.report_.reserveCards.try_emplace(id, 0);
        expected.try_emplace(id, 0);
        if (drawn > 0) { ++expected[id]; --drawn; }
    }
    require(expected == result.report_.reserveCards, "Invalid reserve award or recipient order.");
    const auto supplyAfterRoll = result.supplyAfterProduction();
    int after = handSize(supplyAfterRoll);
    for (const auto& [id, size] : result.report_.handsAfterProduction)
    {
        after += size;
        require(!expected.contains(id) || size >= expected.at(id), "Reserve award exceeds hand.");
    }
    require(after == publicCards, "Supply and hands disagree with Production.");
    require(result.report_.completedRevision >= initial + (result.number_ - 1) * (result.pilot2() ? 5u : 3u) + 1
        + result.report_.discarded.size() + (result.report_.stolenFrom ? 1 : 0), "Invalid Production revision.");
    if (result.number_ == 1)
    {
        int expectedDeck = (result.pilot2() ? 60 : 40) - 3 * static_cast<int>(result.order_.size());
        for (const auto& [id, n] : result.report_.reserveCards) expectedDeck -= n;
        require(cards - publicCards == expectedDeck, "Initial reserve accounting disagrees with Production.");
    }
    result.validateProductionPayments(state, supplyAfterRoll);
    return result;
}
bool MatchTurnController::extends(const MatchTurnController& previous) const
{
    return extendsPublic(previous, 0);
}
bool MatchTurnController::extendsPublic(const MatchTurnController& previous, std::uint64_t previousRevision) const
{
    if (order_ != previous.order_ || number_ < previous.number_ || transactions_ < previous.transactions_
        || flightActions_ < previous.flightActions_ || flight_.turn < previous.flight_.turn) return false;
    if (!extendsTrades(previous, previousRevision)) return false;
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
    if (step_ < previous.step_) return false;
    if (supplyReceipts_.size()<previous.supplyReceipts_.size()
        || !std::equal(previous.supplyReceipts_.begin(),previous.supplyReceipts_.end(),supplyReceipts_.begin())) return false;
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
    for (const auto& [id, n] : previous.discards_)
        if (!discards_.contains(id) && (!report_.discarded.contains(id) || report_.discarded.at(id) != n)) return false;
    for (const auto& [id, n] : discards_)
        if (previous.step_ == ProductionStep::Discards && (!previous.discards_.contains(id) || previous.discards_.at(id) != n)) return false;
    return true;
}
bool MatchTurnController::extends(const MatchTurnController& previous, const StartingColonyDraft& state,
    const StartingColonyDraft& previousState) const
{
    if (previous.winner(previousState) && state.revision() != previousState.revision()) return false;
    if (!extendsPublic(previous, previousState.revision()) || !state.extends(previousState)
        || !extendsEncounter(previous,state,previousState)) return false;
    // A newly observed route cannot borrow losses that were already recorded
    // before it began. Unchanged arrivals are protected by state.extends().
    for (const auto& ship : state.boardState().shipHistory())
    {
        if (!ship.lastFlight || ship.lastFlight->revision <= previousState.revision()) continue;
        const auto& arrival = *ship.lastFlight;
        const int id = ship.ownerPlayerId;
        const auto& owner = state.players().at(id);
        const int losses = owner.encounterEquipmentLost[0] - previousState.players().at(id).encounterEquipmentLost[0];
        if (arrival.speed > 5 + owner.equipment[0] + losses
            + FriendshipCardRules::speedBonus(state.boardState(),id,arrival.revision-1)) return false;
    }
    // End-of-opportunity and victory can dismiss an offer without another
    // trade action. Otherwise a disappearing offer needs an explicit close.
    if (!pendingTrade_ && number_ == previous.number_ && phase_ == TurnPhase::TradeAndBuild && !pilotStage_ && !winner(state))
    {
        if (previous.pendingTrade_ && tradeActions_ == previous.tradeActions_) return false;
        if (tradeActions_ == previous.tradeActions_ + 1 && completedTrades_ == previous.completedTrades_
            && (!previous.pendingTrade_ || !tradeClosure_)) return false;
    }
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
    // If only negotiations were skipped, replay retained receipts against the
    // previous public hand sizes. This also authenticates both "before" counts.
    const auto newTrades = completedTrades_ - previous.completedTrades_;
    if (newTrades && newTrades <= recentTrades_.size()
        && tradeActions_ - previous.tradeActions_ == state.revision() - previousState.revision())
    {
        std::map<int, int> sizes;
        for (const auto& [id, player] : previousState.players()) sizes[id] = player.resourceCount;
        for (auto i = recentTrades_.size() - newTrades; i < recentTrades_.size(); ++i)
        {
            const auto& record = recentTrades_[i];
            const auto& deal = record.agreement;
            if (sizes.at(deal.active) != record.activeBefore || sizes.at(deal.partner) != record.partnerBefore) return false;
            const int change = handSize(deal.terms.requestedFromPartner) - handSize(deal.terms.offeredByActive);
            sizes.at(deal.active) += change;
            sizes.at(deal.partner) -= change;
        }
        for (const auto& [id, player] : state.players()) if (sizes.at(id) != player.resourceCount) return false;
    }
    const auto transactions = transactions_ - previous.transactions_;
    const int purchases = state.paidUpgradeCount() - previousState.paidUpgradeCount();
    int ports = 0;
    for (const auto& [node, settlement] : state.boardState().settlements())
    {
        if (!settlement.upgrade || settlement.upgrade->revision <= previousState.revision()) continue;
        ++ports;
        const auto turn = settlement.upgrade->turn;
        if (turn < previous.number_ || (turn == previous.number_
            && (previous.phase_ == TurnPhase::Flight || (previous.pilotStage_ && settlement.ownerPlayerId == previous.pilot1()))))
            return false;
    }
    if (ports != state.boardState().paidSpaceportCount() - previousState.boardState().paidSpaceportCount()) return false;
    const int builds = state.builtShipCount() - previousState.builtShipCount();
    if (transactions + tradeActions_ - previous.tradeActions_ > state.revision() - previousState.revision() || purchases < 0
        || builds < 0 || static_cast<std::uint64_t>(purchases + builds + ports) > transactions) return false;
    for (const auto& ship : state.boardState().shipHistory())
        if (!previousState.boardState().historicalShip(ship.id)
            && (ship.builtTurn < previous.number_ || (ship.builtTurn == previous.number_
                && (previous.phase_ == TurnPhase::Flight || (previous.phase_ == TurnPhase::TradeAndBuild
                    && previous.pilotStage_ == 1 && ship.ownerPlayerId == previous.pilot1()))))) return false;
    if (number_ != previous.number_)
    {
        if (number_ == previous.number_ + 1 && previous.step_ == ProductionStep::Complete)
        {
            int before = handSize(previous.supply_);
            for (const auto& [id, player] : previousState.players()) before += player.resourceCount;
            int after = handSize(supply_);
            for (const auto& [id, player] : state.players()) after += player.resourceCount;
            if (!report_.completedRevision) return before == after;
            for (const auto& [id, n] : report_.reserveCards) before += n;
            before -= handSize(report_.supplyBeforeReserve) - handSize(supplyAfterProduction());
            if (before != after) return false;
        }
        return true;
    }
    // When a packet skips the last Production decisions, verify the public
    // checkpoint first. Then account for purchases from that exact boundary.
    const bool resolving = previous.step_ != ProductionStep::Complete;
    ResourceHand paymentBase = previous.supply_;
    std::map<int, int> initialHands;
    for (int id : order_) initialHands[id] = previousState.players().at(id).resourceCount;
    if (resolving)
    {
        const auto count = [](const auto& map, int id) { return map.contains(id) ? map.at(id) : 0; };
        int discarded = 0, relief = 0;
        std::uint64_t decisions = !previous.total() && total() ? 1 : 0;
        for (int id : order_)
        {
            if (!previous.total() && report_.awarded.contains(id))
                for (int i = 0; i < 5; ++i)
                {
                    initialHands[id] += report_.awarded.at(id)[i];
                    paymentBase[i] -= report_.awarded.at(id)[i];
                }
            if (total() == 7 && !previous.total())
            {
                const int required = initialHands[id] > FriendshipCardRules::discardThreshold(previousState.boardState(), id)
                    ? initialHands[id] / 2 : 0;
                if (count(report_.discarded,id) + count(discards_,id) != required) return false;
            }
            const int returned = count(report_.discarded,id) - count(previous.report_.discarded,id);
            if (returned) ++decisions;
            discarded += returned;
            initialHands[id] -= returned;
            if (count(report_.relief,id) == 1 && count(previous.report_.relief,id) != 1)
            {
                ++initialHands[id]; ++relief;
            }
            if (used(id, FriendshipUse::Relief) && !previous.used(id, FriendshipUse::Relief)) ++decisions;
        }
        if (report_.stolenFrom)
        {
            if (--initialHands[report_.stolenFrom] < 0) return false;
            ++initialHands[pilot1()]; ++decisions;
        }
        if (report_.stealSkipped)
            for (int id : order_) if (id != pilot1() && initialHands[id]) return false;
        const bool complete = step_ == ProductionStep::Complete;
        const auto& preDraw = complete ? report_.supplyBeforeReserve : supply_;
        if ((complete ? report_.completedRevision : state.revision()) != previousState.revision() + decisions
            || handSize(preDraw) != handSize(paymentBase) + discarded - relief) return false;
        for (int i = 0; i < 5; ++i)
            if (paymentBase[i] < 0 || preDraw[i] < paymentBase[i] - relief || preDraw[i] > paymentBase[i] + discarded
                || (!previous.total() && report_.shortages[i] && previous.supply_[i] >= report_.shortages[i])) return false;
        for (int id : order_)
        {
            initialHands[id] += count(report_.reserveCards,id);
            if (initialHands[id] != (complete ? report_.handsAfterProduction.at(id) : state.players().at(id).resourceCount)) return false;
        }
        if (complete) paymentBase = supplyAfterProduction();
    }
    // Undo the net effect of direct transfers before checking each pilot's payments.
    for (int id : order_) initialHands.at(id) += handSize(tradeDelta(id)) - handSize(previous.tradeDelta(id));
    const bool pilot1MayBuy = previous.phase_ < TurnPhase::TradeAndBuild
        || (previous.phase_ == TurnPhase::TradeAndBuild && previous.decisionPlayer() == pilot1());
    const bool pilot2MayBuy = previous.phase_ <= TurnPhase::TradeAndBuild
        && (phase_ > TurnPhase::TradeAndBuild || (phase_ == TurnPhase::TradeAndBuild && decisionPlayer() == pilot2()));
    int oldHandCount = 0, newHandCount = 0, famePurchases = 0;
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
        famePurchases += now.count[1]-old.count[1];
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
        const int newPorts = state.boardState().spaceportCount(id) - previousState.boardState().spaceportCount(id);
        if ((player.equipment != old.equipment || newBuilds != 0 || newPorts != 0)
            && ((id != pilot1() || !pilot1MayBuy) && (id != pilot2() || !pilot2MayBuy))) return false;
        oldHandCount += initialHands.at(id); newHandCount += player.resourceCount;
        if (player.resourceCount - theftDelta[id] != initialHands.at(id)
            && ((id != pilot1() || !pilot1MayBuy) && (id != pilot2() || !pilot2MayBuy))) return false;
        if (step_ == ProductionStep::Complete)
        {
            // After accounting for transfers, each pilot must pay for
            // their own visible purchases, even when a snapshot skips both pilots.
            int minimumPayment = 5 * newPorts + 4 * newBuilds + player.fameMedalPieces - old.fameMedalPieces;
            for (int i = 0; i < 3; ++i) minimumPayment += 2 * (player.equipment[i] - old.equipment[i]);
            if (initialHands.at(id) - player.resourceCount + theftDelta[id] < minimumPayment) return false;
        }
    }
    if (previous.step_ == ProductionStep::Complete)
    {
        const auto phasePosition = [](const MatchTurnController& t) {
            return (t.phase_ == TurnPhase::Flight ? (t.pilot2() ? 2 : 1) : 0) + t.pilotStage_;
        };
        if (state.revision() - previousState.revision() != transactions + tradeActions_ - previous.tradeActions_ + phasePosition(*this) - phasePosition(previous)
            + flightActions_ - previous.flightActions_
            + state.boardState().foundedCount() - previousState.boardState().foundedCount() + cardActions) return false;
    }
    if (step_ == ProductionStep::Complete)
    {
        const int spent = oldHandCount-newHandCount;
        if (spent<0 || handSize(normalizedSupply)-handSize(paymentBase)!=spent) return false;
        ResourceHand knownPayment{};
        for (int i = 0; i < 5; ++i) knownPayment[i] = ports * spaceportCost[i];
        knownPayment[4] += famePurchases;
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
        const auto exchanges=transactions-builds-purchases-ports;
        if (supplyReceipts_.size()-previous.supplyReceipts_.size()!=exchanges) return false;
        for (auto j=previous.supplyReceipts_.size();j<supplyReceipts_.size();++j)
        {
            const auto& entry=supplyReceipts_[j];
            if (entry.revision<=previousState.revision() || (entry.player==pilot1() ? !pilot1MayBuy : !pilot2MayBuy)) return false;
            for (int i=0;i<5;++i)
            {
                if (state.revision()==previousState.revision()+1 && entry.cards.receive[i]>paymentBase[i]) return false;
                knownPayment[i]+=entry.cards.give[i]-entry.cards.receive[i];
            }
        }
        for (int i=0;i<5;++i)
            if (normalizedSupply[i]-paymentBase[i]!=knownPayment[i]) return false;
    }
    return true;
}
