#include "LocalActionContext.hpp"
#include "MatchTurnController.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <climits>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>

namespace
{
void check(bool b, const char* message) { if (!b) throw std::runtime_error(message); }
template<class T> std::string wire(const T& t) { std::ostringstream out; t.write(out); return out.str(); }
StartingColonyDraft ready(const board::BoardDefinition& board, int count, HostResourceReserve& reserve, GameSettings settings = {}, int rounds = 1)
{
    settings.startingPlacementMode = StartingPlacementMode::CustomRounds;
    settings.customStartingPlacementRounds = rounds;
    std::vector<int> order(count); std::iota(order.begin(), order.end(), 1);
    std::rotate(order.begin(), order.begin() + 1, order.end());
    const auto plan = calculateStartingPlacementPlan(board, settings, count);
    StartingColonyDraft state(board, plan, order, settings); std::string error;
    for (int i = 0; i < plan.totalPlacements; ++i) check(state.place(state.activePlayer(), plan.sites[i], error), "Setup colonies");
    for (int id : order)
    {
        bool done = false;
        for (const auto& [node, s] : state.boardState().settlements())
            if (s.ownerPlayerId == id && state.upgradeStartingSpaceport(id, node, error)) { done = true; break; }
        check(done, "Setup spaceports");
    }
    for (int id : order) check(state.deployStartingShip(id, ShipType::Trade, state.legalLaunchSites(id).front(), error), "Setup ship");
    for (int id : order)
    {
        bool done = false;
        for (int t = 0; t < 3; ++t) if (state.chooseStartingBonus(id, static_cast<ShipUpgrade>(t), error)) { done = true; break; }
        if (!done) check(state.chooseStartingBonus(id, {}, error), "Setup skip");
    }
    check(state.dealStartingResources(reserve, error), "Starting deal"); return state;
}
void conserved(const StartingColonyDraft& state, const HostResourceReserve& reserve)
{
    ResourceHand total = reserve.supply();
    for (auto card : reserve.remaining()) ++total[static_cast<int>(card)];
    for (int id : state.order())
    {
        check(handSize(*state.privateHand(id)) == state.players().at(id).resourceCount, "Public hand count");
        for (int i = 0; i < 5; ++i) total[i] += state.privateHand(id)->at(i);
    }
    for (int n : total) check(n == (state.order().size() <= 4 ? 20 : 28), "Physical inventory conservation");
}
std::uint32_t seedFor(int total)
{
    for (std::uint32_t seed = 0; ; ++seed)
    {
        std::mt19937 rng(seed ^ 0x44494345u); std::uniform_int_distribution<int> die(1,6);
        const int first = die(rng), second = die(rng);
        if (first + second == total) return seed;
    }
}

TurnRequest propose(PlayerTradeTerms terms, int forged = 0)
{
    TurnRequest request{TurnAction::ProposePlayerTrade};
    request.playerTrade = PlayerTradeRequest{forged, 0, 0, terms};
    return request;
}

void exercise(const board::BoardDefinition& board, const ResolvedMatchSetup& setup, int count)
{
    HostResourceReserve reserve(count, 42);
    GameSettings settings;
    settings.startingOre = settings.startingFuel = settings.startingGoods = 2;
    settings.startingCarbon = settings.startingFood = 2;
    auto state = ready(board, count, reserve, settings);
    const board::BoardTopology topology(board);
    MatchTurnController turn(state, seedFor(6), reserve.supply());
    const int active = turn.pilot1(), partner = turn.pilot2() ? turn.pilot2() : 1;
    const PlayerTradeTerms original{{2}, {0,1}}, alternative{{1,0,1,0,1}, {0,1,0,1}};
    const auto offer = propose(original);
    const auto reply = [&](TurnAction action, PlayerTradeTerms terms = {}, int id = 0) {
        const auto& open = turn.pendingTrade().value();
        TurnRequest request{action};
        request.playerTrade = open.intent(action == TurnAction::RevisePlayerTrade || action == TurnAction::CancelPlayerTrade
            ? 0 : id ? id : partner, terms);
        return request;
    };
    const auto act = [&](int sender, const TurnRequest& request, bool ok = true) {
        const auto old = turn;
        const auto before = state;
        const auto supply = reserve.supply();
        const auto deck = reserve.remaining();
        std::string error;
        if (turn.apply(request, sender, state, reserve, topology, setup, error) != ok)
            throw std::runtime_error("Unexpected action " + std::to_string(static_cast<int>(request.action)) + " " + error);
        if (!ok)
            check(wire(turn) == wire(old) && wire(before) == wire(state) && !error.empty(), "Atomic rejection");
        else
        {
            std::ostringstream out;
            writeTurnRequest(out, request);
            std::istringstream input(out.str());
            std::ostringstream roundTrip;
            writeTurnRequest(roundTrip, readTurnRequest(input));
            check(out.str() == roundTrip.str(), "Typed request round trip");
            check(state.revision() == before.revision() + 1, "Exactly one revision");
            std::istringstream snapshot(wire(turn));
            const auto replica = MatchTurnController::read(snapshot, state);
            check(wire(replica) == wire(turn) && replica.extends(old, state, before), "Valid snapshot progress");
        }
        if (request.playerTrade)
        {
            const bool completed = ok && request.action == TurnAction::FinalizePlayerTrade;
            check(turn.transactionCount() == old.transactionCount() + completed, "Only finalized trades count");
            check(supply == reserve.supply() && deck == reserve.remaining(), "Direct trade never touches supply or deck");
            for (int id : state.order())
            {
                if (!completed) check(*before.privateHand(id) == *state.privateHand(id), "No escrow or partial exchange");
                if (ok) check(turn.validTradeHand(old, id, *before.privateHand(id), *state.privateHand(id), 1), "Verify private transfer");
            }
        }
        conserved(state, reserve);
    };
    act(active, offer, false);
    std::ostringstream packet;
    writeTurnRequest(packet, offer);
    for (const auto& bad : {packet.str() + " 1", packet.str().substr(0, packet.str().size() - 2),
                            packet.str().substr(0, packet.str().size() - 1) + "9999999999999999999999999"})
    {
        std::istringstream input(bad);
        bool rejected = false;
        try { readTurnRequest(input); } catch (const std::exception&) { rejected = true; }
        check(rejected, "Reject extra, truncated and overflowed player trade payloads");
    }
    act(active, {TurnAction::Roll});
    const auto start = turn;
    const auto initial = state;
    act(active, propose(original, active), false);
    act(active, propose(original, 7), false);
    if (count < 6) act(active, propose(original, 6), false);
    act(partner, offer, false);
    for (int n : {0, -1, 21, 29, INT_MAX})
        act(active, propose({{n}, {0,1}}), false);
    act(active, propose({{1}, {}}), false);
    act(active, propose({{1}, {1}}), false);
    act(active, propose({{1}, {0,20}}));
    act(partner, reply(TurnAction::AcceptPlayerTrade), false);
    act(partner, reply(TurnAction::CounterPlayerTrade, {{2}, {0,20}}), false);
    act(partner, reply(TurnAction::CounterPlayerTrade, alternative));
    act(partner, reply(TurnAction::WithdrawPlayerTrade));
    act(partner, reply(TurnAction::RejectPlayerTrade));
    check(turn.pendingTrade()->responses.at(partner).status == PlayerTradeStatus::Declined, "Decline only affects this row");
    act(active, reply(TurnAction::CancelPlayerTrade));
    act(active, offer);
    act(active, offer, false);
    check(turn.pendingTrade()->responses.size() == count - 1, "One row per opponent");
    if (count == 4)
    {
        // The waiting rows on the wire are (roster ID, terms revision, Waiting).
        const auto v = std::to_string(turn.pendingTrade()->version);
        const auto rows = " 3 1 " + v + " 0 3 " + v + " 0 4 " + v + " 0";
        const auto malformed = [&](const std::string& replacement) {
            auto data = wire(turn);
            const auto at = data.find(rows,data.find(" TRADES "));
            check(at != std::string::npos,"Locate waiting rows");
            data.replace(at,rows.size(),replacement);
            std::istringstream packet(data);
            try { MatchTurnController::read(packet,state); }
            catch (const std::exception&) { return true; }
            return false;
        };
        for (int id : {0,2,3,5,7})
            check(malformed(" 3 " + std::to_string(id) + rows.substr(4)), "Reject missing, self, duplicate or absent responder");
        check(malformed(" 9999999" + rows.substr(2)), "Bound response count");
        check(malformed(rows.substr(0,rows.size()-1) + "9"), "Unknown response status");
        check(malformed(rows.substr(0,rows.size()-1) + "1"), "Acceptance cannot precede a response revision");
        check(malformed(rows.substr(0,rows.size()-1) + "2"), "Missing counteroffer payload");
    }
    const auto stale = reply(TurnAction::AcceptPlayerTrade);
    act(active, stale, false);
    act(active, reply(TurnAction::FinalizePlayerTrade), false);
    if (count >= 3)
    {
        act(3, stale, false);
        act(3, reply(TurnAction::CounterPlayerTrade, alternative), false);
        act(3, reply(TurnAction::FinalizePlayerTrade), false);
        check(LocalActionContext::query(state, &turn, 3, false).respondTrade, "Third player has independent controls");
        act(3, reply(TurnAction::CounterPlayerTrade, alternative, 3));
        const auto staleCounter = reply(TurnAction::FinalizePlayerTrade, {}, 3);
        act(3, reply(TurnAction::CounterPlayerTrade, {{1},{0,0,1}}, 3));
        act(active, staleCounter, false);
        if (count >= 4)
        {
            const int other = partner == 4 ? 1 : 4;
            act(other, reply(TurnAction::CounterPlayerTrade, {{1},{0,0,0,1}}, other));
            check(turn.pendingTrade()->responses.at(3).counter->requestedFromPartner[2] == 1, "Independent counters");
        }
    }
    check(LocalActionContext::query(state, &turn, partner, false).respondTrade, "Off-turn control");
    check(!LocalActionContext::query(state, &turn, partner, true).respondTrade, "No duplicate submission");
    act(partner, stale);
    const auto oldFinalize = reply(TurnAction::FinalizePlayerTrade);
    act(partner, oldFinalize, false);
    act(active, reply(TurnAction::RevisePlayerTrade, alternative));
    for (const auto& [id, row] : turn.pendingTrade()->responses)
        check(!row.counter && row.status == PlayerTradeStatus::Waiting, "Revision resets every response");
    act(active, oldFinalize, false);
    act(partner, stale, false);
    act(active, reply(TurnAction::FinalizePlayerTrade), false);
    act(partner, reply(TurnAction::AcceptPlayerTrade));
    const auto revoked = reply(TurnAction::FinalizePlayerTrade);
    act(partner, reply(TurnAction::WithdrawPlayerTrade));
    act(active, revoked, false);
    act(active, reply(TurnAction::CancelPlayerTrade));
    act(active, offer);
    act(partner, stale, false);
    act(partner, reply(TurnAction::CounterPlayerTrade, alternative));
    const auto finalize = reply(TurnAction::FinalizePlayerTrade);
    const auto withdraw = reply(TurnAction::WithdrawPlayerTrade);
    act(active, finalize);
    check(turn.extends(start, state, initial), "Recover after response and finalization were skipped");
    const auto committed = turn;
    const auto committedState = state;
    act(active, finalize, false);
    act(partner, withdraw, false);
    act(active, propose({alternative.requestedFromPartner, alternative.offeredByActive}));
    if (count == 2)
    {
        // Mutate a retained entry without changing the net transfers or hand sizes.
        const auto& record = turn.recentTrades().front();
        const auto& agreement = record.agreement;
        const auto identity = " " + std::to_string(agreement.tradeId) + " " + std::to_string(agreement.version)
            + " " + std::to_string(active) + " " + std::to_string(partner) + " ";
        const auto tamper = [&](const std::string& replacement) {
            auto data = wire(turn);
            const auto at = data.find(identity, data.find(" TRADES "));
            check(at != std::string::npos, "Locate retained agreement");
            data.replace(at, identity.size()+3, replacement);
            return data;
        };
        std::istringstream input(tamper(identity + "1 1")); // Accepted instead of countered
        check(!MatchTurnController::read(input, state).extends(committed, state, committedState), "Cannot rewrite committed history");
        const auto invalid = [&](const std::string& forged) {
            std::istringstream packet(forged);
            try { MatchTurnController::read(packet, state); }
            catch (const std::exception&) { return true; }
            return false;
        };
        check(invalid(tamper(identity + "2 2")), "History and transfer totals must match");
        check(invalid(tamper(identity.substr(0, identity.size()-2) + "2 2 1")), "Self-trade cannot appear in history");
    }
    act(partner, reply(TurnAction::AcceptPlayerTrade));
    act(active, reply(TurnAction::FinalizePlayerTrade));
    act(active, offer);
    const auto canceled = reply(TurnAction::FinalizePlayerTrade);
    const auto lateReply = reply(TurnAction::AcceptPlayerTrade);
    act(active, reply(TurnAction::CancelPlayerTrade));
    act(active, canceled, false);
    act(partner, lateReply, false);
    // Repeated even swaps exceed both the recent history and old inventory bound.
    const int repeats = count == 2 ? 104 : 2;
    for (int i = 0; i < repeats; ++i)
    {
        PlayerTradeTerms terms{{1}, {0,0,0,0,1}};
        if (i % 2) std::swap(terms.offeredByActive, terms.requestedFromPartner);
        act(active, propose(terms));
        const auto beforeResponses = turn;
        const auto beforePayment = state;
        const auto accept = reply(TurnAction::AcceptPlayerTrade);
        const auto seats = state.order();
        for (int id : seats)
            if (id != active && id != partner)
                act(id, reply(id == 3 ? TurnAction::AcceptPlayerTrade : TurnAction::RejectPlayerTrade, {}, id));
        act(partner, accept); // Created before unrelated decisions.
        check(turn.extends(beforeResponses, state, beforePayment), "Recover multiple skipped responses");
        const auto confirm = reply(TurnAction::FinalizePlayerTrade);
        act(active, confirm);
        act(active, confirm, false);
        check(turn.recentTrades().back().agreement.partner == partner, "Selected acceptance wins");
        for (int id : state.order())
            if (id != active && id != partner) check(*state.privateHand(id) == *beforePayment.privateHand(id), "Unselected player unchanged");
    }
    check(turn.extends(start, state, initial) && turn.playerTradeCount() == repeats + 2
        && turn.recentTrades().size() <= 12, "Recover bounded history after skipped trades");
    auto forged = *state.privateHand(active);
    --forged[0]; ++forged[1];
    check(!turn.validTradeHand(start, active, *initial.privateHand(active), forged, state.revision() - initial.revision()),
        "Reject rewritten same-size private hand");

    const int ore = state.privateHand(active)->at(0);
    act(active, propose({{ore}, {0,1}}));
    act(partner, reply(TurnAction::AcceptPlayerTrade));
    TurnRequest purchase{TurnAction::BuyMothershipUpgrade};
    purchase.upgrade = ShipUpgrade::Freightpod;
    act(active, purchase);
    act(active, reply(TurnAction::FinalizePlayerTrade), false);
    act(active, reply(TurnAction::CancelPlayerTrade));
    act(active, propose({{0,1}, {1}}));
    act(partner, reply(TurnAction::AcceptPlayerTrade));
    act(active, reply(TurnAction::FinalizePlayerTrade));
    act(active, propose({{0,1}, {1}}));
    act(active, {TurnAction::FinishTradeAndBuild});
    check(!turn.pendingTrade(), "Finish cancels ignored offer");
    if (count >= 5)
    {
        check(turn.decisionPlayer() == partner && !LocalActionContext::query(state, &turn, partner, false).offerTrade, "Pilot 2 supply only");
        act(partner, offer, false);
        act(partner, finalize, false);
        TurnRequest supply{TurnAction::TradeWithSupply};
        supply.trade = SupplyTrade{ResourceCard::Goods, ResourceCard::Ore};
        act(partner, supply);
        act(partner, {TurnAction::FinishTradeAndBuild});
    }
    check(turn.phase() == TurnPhase::Flight && turn.extends(start, state, initial), "Purchases and Flight still validate");
}

void victory(const board::BoardDefinition& board, const ResolvedMatchSetup& setup)
{
    GameSettings settings;
    settings.victoryPointsToWin = 5;
    settings.startingCarbon = 3;
    settings.startingFood = 2;
    settings.startingOre = 1;
    HostResourceReserve reserve(2, 31);
    auto state = ready(board, 2, reserve, settings, 3);
    MatchTurnController turn(state, seedFor(6), reserve.supply());
    const board::BoardTopology topology(board);
    const auto act = [&](const TurnRequest& request) {
        std::string error;
        return turn.apply(request, turn.pilot1(), state, reserve, topology, setup, error);
    };
    const auto offer = propose({{1}, {0,1}});
    check(act({TurnAction::Roll}), "Production before winning purchase");
    const auto rolled = turn;
    const auto afterRoll = state;
    check(act(offer), "Open negotiation before victory");
    const auto before = state;
    const auto previous = turn;
    TurnRequest build{TurnAction::BuildSpaceport};
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.ownerPlayerId == turn.pilot1() && settlement.type == SettlementType::Colony)
            build.spaceportBuild = SpaceportBuildRequest{node};
    check(act(build) && turn.winner(state) == turn.pilot1() && !turn.pendingTrade(), "Winning purchase cancels trade");
    check(!act(offer) && turn.extends(previous, state, before) && turn.extends(rolled, state, afterRoll),
        "Finished game rejects new negotiations and allows recovery after a missed offer");
}
}

int main(int argc, char** argv)
{
    try
    {
        check(argc == 3, "Board and catalog required");
        const auto board = board::BoardSerializer::load(argv[1]);
        const auto setup = generateMatchSetup(board, SectorCatalogLoader::load(argv[2]), 42);
        for (int n = 2; n <= 6; ++n) exercise(board, setup, n);
        victory(board, setup);
        std::cout << "Player trading passed for 2-6 players.\n";
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
