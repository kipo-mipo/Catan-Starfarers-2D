#pragma once
#include "EncounterTestSupport.hpp"
#include "GameRules.hpp"
#include "TradeStationRules.hpp"
#include "board/BoardSerializer.hpp"
#include <chrono>
#include <deque>
#include <iostream>
#include <numeric>
#include <queue>
#include <sstream>

namespace fullmatch
{
using Node = board::VertexCoord;
using Action = TurnAction;
using Clock = std::chrono::steady_clock;

inline void check(bool ok, const std::string& message)
{
    if (!ok) throw std::runtime_error(message);
}
inline std::string wire(const auto& object)
{
    std::ostringstream out;
    object.write(out);
    return out.str();
}
struct Config
{
    std::string scenario;
    int players;
    std::uint32_t seed, privateSeed = 734, discoverySeed = 42;
    int target = 25, turns = 6, budget = 512;
    std::optional<std::uint32_t> deckSeed;
    std::uint32_t encounterSeed() const { return deckSeed.value_or(seed ^ 0x454e4354u); }
    GameSettings settings() const
    {
        GameSettings s;
        s.victoryPointsToWin = target;
        s.startingOre = s.startingFuel = s.startingGoods = s.startingFood = 2;
        s.startingCarbon = players == 6 ? 2 : 3;
        s.startingBoosters = 4;
        s.startingCannons = 4;
        s.startingFreightPods = scenario == "Rotation" && seed == 73 ? 1 : 3;
        return s;
    }
};

struct Trace
{
    Config config;
    Clock::time_point start = Clock::now();
    int accepted = 0;
    std::deque<std::string> recent;
    std::string last = "none", rejected = "none", attempt = "setup";
    void begin(const TurnRequest& request, int sender)
    {
        std::ostringstream out;
        out << "P" << sender << " ";
        writeTurnRequest(out, request);
        attempt = out.str();
        check(accepted < config.budget, "Action budget exhausted at " + std::to_string(accepted));
        check(Clock::now() - start < std::chrono::seconds(90), "Scenario exceeded 90 s");
    }
    void commit(std::uint64_t revision)
    {
        ++accepted;
        last = std::to_string(revision) + " " + attempt;
        recent.push_back(last);
        if (recent.size() > 14) recent.pop_front();
    }
    void report(const StartingColonyDraft& state, const MatchTurnController* t) const
    {
        std::cerr << config.scenario << " players=" << config.players << " public=" << config.seed
            << " private=" << config.privateSeed << " encounter=" << config.encounterSeed()
            << " discovery=" << config.discoverySeed << " revision=" << state.revision()
            << " target=" << config.target << " accepted=" << accepted << "/" << config.budget;
        if (t) std::cerr << " turn=" << t->turnNumber() << " phase=" << int(t->phase())
            << " step=" << int(t->step()) << " pilot1=" << t->pilot1() << " pilot2=" << t->pilot2()
            << " decision=" << t->decisionPlayer() << " encounter=" << t->encounter().card
            << "/" << t->encounter().node << " discards=" << t->pendingDiscards().size();
        else std::cerr << " setup phase=" << int(state.phase()) << " active=" << state.activePlayer();
        if (t)
        {
            std::cerr << " expected pilot1=" << state.order()[(t->turnNumber()-1)%state.order().size()]
                << " winner=" << t->winner(state) << " scores";
            for (int id : state.order())
            {
                const auto points = GameRules::breakdown(state,id);
                std::cerr << " P" << id << "=" << state.setupVictoryPoints(id) << " (rows=" << points.total()
                    << ", hand size=" << state.players().at(id).resourceCount << ")";
            }
            for (const auto& [id,count] : t->pendingDiscards()) std::cerr << " discard P" << id << "=" << count;
            for (const auto& [id,status] : t->report().relief) if (!status) std::cerr << " relief P" << id;
            if (auto f = t->pendingFriendship(state)) std::cerr << " card P" << f->ownerPlayerId << " " << f->civilization;
            if (auto p = t->pendingTrade()) std::cerr << " trade v" << p->version << " responders=" << p->responses.size();
            if (t->encounter().active())
                for (const auto& [value,option] : t->encounterChoices(state)) std::cerr << " option " << value << "=" << option;
        }
        std::cerr << "\nAttempt: " << attempt << "\nLast accepted: " << last
                  << "\nLast rejected: " << rejected << "\nRecent requests (revision sender wire):\n";
        for (const auto& line : recent) std::cerr << line << '\n';
    }
};

inline Node setupSite(const StartingColonyDraft& s)
{
    const int id = s.activePlayer();
    if (s.phase() == MatchSetupPhase::StartingShips)
    {
        const auto sites = s.legalLaunchSites(id);
        if (!sites.empty()) return sites.front();
    }
    for (auto node : s.plan().sites)
        if (s.phase() == MatchSetupPhase::StartingColonies ? s.rejection(id,node).empty()
            : s.spaceportRejection(id,node).empty()) return node;
    throw std::runtime_error("No legal setup site for player " + std::to_string(id));
}
inline std::optional<ShipUpgrade> bonus(const StartingColonyDraft& s)
{
    for (auto u : {ShipUpgrade::Booster, ShipUpgrade::Freightpod, ShipUpgrade::Cannon})
        if (s.bonusRejection(s.activePlayer(),u).empty()) return u;
    return {};
}
inline ShipType startingShip(const StartingColonyDraft& s)
{
    return s.activePlayer() == s.order().front() ? ShipType::Trade : ShipType::Colony;
}

inline void setupStep(StartingColonyDraft& s, HostResourceReserve& bank)
{
    const int id = s.activePlayer();
    std::string error;
    bool ok = false;
    switch (s.phase())
    {
    case MatchSetupPhase::StartingColonies: ok = s.place(id,setupSite(s),error); break;
    case MatchSetupPhase::StartingSpaceports: ok = s.upgradeStartingSpaceport(id,setupSite(s),error); break;
    case MatchSetupPhase::StartingShips: ok = s.deployStartingShip(id,startingShip(s),setupSite(s),error); break;
    case MatchSetupPhase::StartingMothershipUpgrades: ok = s.chooseStartingBonus(id,bonus(s),error); break;
    case MatchSetupPhase::DealingStartingResources: ok = s.dealStartingResources(bank,error); break;
    default: break;
    }
    check(ok,"Setup request failed: " + error);
}

// Choose the responder before looking up their local replica or private hand.
inline int actor(const MatchTurnController& t, const StartingColonyDraft& s)
{
    if (t.step() == ProductionStep::Discards && !t.pendingDiscards().empty()) return t.pendingDiscards().begin()->first;
    if (t.step() == ProductionStep::GalacticRelief)
        for (auto [id,status] : t.report().relief) if (!status) return id;
    if (auto card = t.pendingFriendship(s)) return card->ownerPlayerId;
    if (auto& trade = t.pendingTrade(); trade && !trade->agreed())
    {
        const int other = t.pilot2() ? t.pilot2() : s.order()[t.turnNumber() % s.order().size()];
        if (trade->responses.at(other).status == PlayerTradeStatus::Waiting) return other;
    }
    return t.decisionPlayer();
}

inline ResourceHand payment(ResourceHand hand, int amount)
{
    ResourceHand result{};
    while (amount-- > 0)
    {
        auto largest = std::max_element(hand.begin(),hand.end());
        check(*largest > 0, "Mandatory payment exceeds hand");
        --*largest;
        ++result[largest - hand.begin()];
    }
    return result;
}

inline TurnRequest build(const MatchTurnController& t, const StartingColonyDraft& s, int id)
{
    const auto& b = s.boardState();
    const auto& hand = *s.privateHand(id);
    const auto& player = s.players().at(id);
    if (const auto& offer = t.pendingTrade())
    {
        TurnRequest request{Action::FinalizePlayerTrade};
        if (id == offer->active)
        {
            for (const auto& [other, row] : offer->responses)
                if (row.agreed()) { request.playerTrade = offer->intent(other); return request; }
            request.action = Action::CancelPlayerTrade;
            request.playerTrade = offer->intent();
        }
        else
        {
            request.playerTrade = offer->intent(id);
            request.action = Action::AcceptPlayerTrade;
            if (!PlayerTradeRules::covers(hand,offer->terms.requestedFromPartner) || t.turnNumber() == 2)
            {
                request.action = Action::RejectPlayerTrade;
                for (int i = 4; i >= 0; --i)
                    if (hand[i] && !offer->terms.requestedFromPartner[i] && !offer->terms.offeredByActive[i])
                    {
                        request.action = Action::CounterPlayerTrade;
                        request.playerTrade->terms.offeredByActive = offer->terms.offeredByActive;
                        request.playerTrade->terms.requestedFromPartner[i] = 1;
                        break;
                    }
            }
        }
        return request;
    }
    if (t.tradingPermission() == TradingPermission::SupplyAndPlayers && t.turnNumber() <= 2
        && t.playerTradeCount() < static_cast<unsigned>(t.turnNumber()) && !t.tradeClosure() && handSize(hand))
    {
        TurnRequest request{Action::ProposePlayerTrade};
        const int give = static_cast<int>(std::max_element(hand.begin(),hand.end()) - hand.begin());
        request.playerTrade = PlayerTradeRequest{};
        request.playerTrade->terms.offeredByActive[give] = 1;
        request.playerTrade->terms.requestedFromPartner[(give+1)%5] = 1;
        return request;
    }
    if (t.fameRejection(s,id).empty()) return {Action::BuyFame};
    for (const auto& [node,piece] : b.settlements())
        if (spaceportPurchaseRejection({node},id,b,hand).empty())
        {
            TurnRequest request{Action::BuildSpaceport};
            request.spaceportBuild = SpaceportBuildRequest{node};
            return request;
        }
    const auto sites = s.constructionSites(id);
    const auto type = b.shipCount(id,ShipType::Trade) || b.tradeStationCount(id) >= 2 ? ShipType::Colony : ShipType::Trade;
    if (!sites.empty() && shipStockRejection(type,b,id).empty())
    {
        ShipBuildRequest ship{type,sites.front()};
        if (s.constructionRejection(id,ship,hand).empty())
        {
            TurnRequest request{Action::BuildShip};
            request.shipBuild = ship;
            return request;
        }
        const auto cost = shipConstructionCost(type);
        for (int i=0; i<5; ++i) if (hand[i] < cost[i] && t.supply()[i])
            for (int j=0; j<5; ++j)
            {
                SupplyTrade trade{static_cast<ResourceCard>(j),static_cast<ResourceCard>(i)};
                const int rate = t.tradeRate(s,id,trade.offered);
                if (hand[j] >= cost[j]+rate && supplyTradeRejection(trade,hand,t.supply(),rate).empty())
                {
                    TurnRequest request{Action::TradeWithSupply};
                    request.trade = trade;
                    return request;
                }
            }
    }
    for (auto u : {ShipUpgrade::Booster,ShipUpgrade::Freightpod,ShipUpgrade::Cannon})
        if (upgradePurchaseRejection(u,hand,player).empty())
        {
            TurnRequest request{Action::BuyMothershipUpgrade};
            request.upgrade = u;
            return request;
        }
    return {Action::FinishTradeAndBuild};
}

// Breadth-first search on public edges. Aim for a reachable site, a frontier
// of an unknown sector or a step toward a more distant public objective.
inline std::optional<ShipMoveRequest> route(const MatchTurnController& t, const StartingColonyDraft& s,
    const board::BoardTopology& topology, const PublicMatchSetup& view, const Ship& ship, bool explore)
{
    const int id = ship.ownerPlayerId;
    const int speed = t.remainingSpeed(ship.id,id);
    if (speed <= 0 || t.flight().moved(ship.id)) return {};
    FlightRules rules(topology,view);
    std::map<Node,Node> parent{{ship.position,ship.position}};
    std::queue<Node> queue;
    queue.push(ship.position);
    std::optional<Node> frontier, fallback, goal;
    std::optional<TradeStationDock> dock;
    while (!queue.empty())
    {
        const auto node = queue.front();
        queue.pop();
        if (node != ship.position)
        {
            if (ship.type == ShipType::Trade && visibleOutpost(view,node)
                && (!explore || !s.boardState().outpostStationCount(node)))
                for (int i=0; i<stationDockCount; ++i)
                {
                    TradeStationDock candidate{node,i};
                    if (rules.destinationRejection(ship,node,s,candidate).empty())
                    { goal = node; dock = candidate; break; }
                }
            if (goal) break;
            if (rules.destinationRejection(ship,node,s).empty())
            {
                if (!fallback) fallback = node;
                if (ship.type == ShipType::Colony && rules.colonySite(node))
                {
                    auto arrived = ship;
                    arrived.position = node;
                    if (rules.foundingRejection(arrived,s).empty()) { goal = node; break; }
                }
                if (!frontier && !view.discovery.adjacentHidden(topology,node).empty()) frontier = node;
            }
        }
        for (auto next : rules.nextSteps(node))
        {
            if (view.discovery.slots().contains(next) && !view.discovery.discovered(next)) continue;
            if (parent.emplace(next,node).second) queue.push(next);
        }
    }
    for (auto target : {goal,frontier,fallback}) if (target)
    {
        ShipMoveRequest move{ship.id};
        for (auto p = *target; p != ship.position; p = parent.at(p)) move.path.push_back(p);
        std::reverse(move.path.begin(),move.path.end());
        if (move.path.size() > static_cast<unsigned>(speed)) move.path.resize(speed);
        while (!move.path.empty())
        {
            if (dock && move.path.back() == dock->outpostCenter) move.stationDock = dock;
            if (t.moveRejection(move,id,s,topology,view).empty()) return move;
            move.stationDock.reset();
            move.path.pop_back();
        }
    }
    return {};
}
inline TurnRequest decide(const MatchTurnController& t, const StartingColonyDraft& s,
    const board::BoardTopology& topology, const PublicMatchSetup& view, bool explore = false)
{
    const int id = actor(t,s);
    check(s.players().contains(id) && s.privateHand(id), "Missing decision owner or hand P" + std::to_string(id));
    if (t.encounter().active()) return encounterTestRequest(t,s);
    if (auto card = t.pendingFriendship(s))
    {
        auto available = FriendshipCardRules::available(s.boardState(),card->civilization);
        check(!available.empty(), "No available mandatory card for " + card->civilization);
        TurnRequest request{Action::ClaimFriendshipCard};
        request.friendshipCard = available.front();
        for (auto choice : {FriendshipCardId::GalacticRelief,FriendshipCardId::ScientistBoosters})
            if (std::find(available.begin(),available.end(),choice) != available.end()) request.friendshipCard = choice;
        return request;
    }
    if (t.phase() == TurnPhase::AwaitingProductionRoll) return {Action::Roll};
    if (t.phase() == TurnPhase::ResolvingProduction)
    {
        if (t.step() == ProductionStep::Discards)
            return {Action::Discard,0,payment(*s.privateHand(id),t.pendingDiscards().at(id))};
        if (t.step() == ProductionStep::Steal)
            for (const auto& [other,p] : s.players())
                if (id != other && p.resourceCount) return {Action::Steal,other};
        if (t.step() == ProductionStep::GalacticRelief)
        {
            TurnRequest request{Action::ChooseRelief};
            for (int i=0; i<5; ++i) if (t.supply()[i]) { request.reliefResource = static_cast<ResourceCard>(i); break; }
            return request;
        }
        throw std::runtime_error("No pending discard, theft target or relief choice in Production");
    }
    if (t.phase() == TurnPhase::TradeAndBuild) return build(t,s,id);
    if (t.shakeRequired(s)) return {Action::ShakeMothership};
    for (const auto& [key,ship] : s.boardState().ships()) if (ship.ownerPlayerId == id)
    {
        if (t.foundingRejection(key,id,s,topology,view).empty())
        {
            TurnRequest request{Action::FoundColony};
            request.foundingShip = key;
            return request;
        }
        if (auto next = route(t,s,topology,view,ship,explore))
        {
            TurnRequest request{Action::MoveShip};
            request.shipMove = next;
            return request;
        }
    }
    const auto reason = t.finishFlightRejection(s,topology,view);
    if (!reason.empty())
    {
        std::ostringstream detail;
        FlightRules rules(topology,view);
        detail << reason;
        for (const auto& [key,ship] : s.boardState().ships()) if (ship.ownerPlayerId == id)
        {
            const int speed = t.remainingSpeed(key,id);
            detail << " ship=" << key << " speed=" << speed << " moved=" << t.flight().moved(key)
                << " canVacate=" << rules.canVacate(ship,speed,s) << " found=" << t.foundingRejection(key,id,s,topology,view);
        }
        throw std::runtime_error("No selected Flight continuation: " + detail.str());
    }
    return {Action::FinishFlight};
}
}
