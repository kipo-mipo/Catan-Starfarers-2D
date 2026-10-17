#include "StartingColonyDraft.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>

namespace
{
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
std::string snapshot(const StartingColonyDraft& draft) { std::ostringstream out; draft.write(out); return out.str(); }
StartingColonyDraft toShips(const board::BoardDefinition& board, GameSettings settings, int count)
{
    const auto plan = calculateStartingPlacementPlan(board, settings, count);
    std::vector<int> ids(count); std::iota(ids.begin(), ids.end(), 1);
    StartingColonyDraft draft(board, plan, shuffledDraftOrder(ids, 42), settings);
    std::string error;
    for (int i = 0; i < plan.totalPlacements; ++i)
        check(draft.place(draft.activePlayer(), plan.sites[i], error), "Place setup colony");
    for (int id : draft.order())
    {
        auto settlements = draft.boardState().settlements();
        bool chosen = false;
        for (const auto& [node, piece] : settlements)
            if (piece.ownerPlayerId == id && draft.upgradeStartingSpaceport(id, node, error)) { chosen = true; break; }
        check(chosen, "Find feasible starting spaceport");
    }
    return draft;
}
void deployAll(StartingColonyDraft& draft)
{
    std::string error;
    for (int id : draft.order())
    {
        const auto sites = draft.legalLaunchSites(id);
        check(!sites.empty(), "Every port has a feasible launch");
        const auto before = snapshot(draft);
        check(!draft.deployStartingShip(999, ShipType::Colony, sites.front(), error), "Unknown ship owner");
        check(!draft.deployStartingShip(id == 1 ? 2 : 1, ShipType::Colony, sites.front(), error), "Wrong ship turn");
        check(!draft.deployStartingShip(id, static_cast<ShipType>(99), sites.front(), error), "Invalid ship enum");
        check(!draft.deployStartingShip(id, ShipType::Trade, {2147483647, 0}, error), "Nonexistent ship node");
        for (const auto& [node, piece] : draft.boardState().settlements())
            check(!draft.deployStartingShip(id, ShipType::Colony, node, error), "No ships on settlements");
        for (const auto& [shipId, ship] : draft.boardState().ships())
            check(!draft.deployStartingShip(id, ShipType::Colony, ship.position, error), "No shared ship occupancy");
        check(snapshot(draft) == before, "Invalid ships preserve state");
        check(draft.deployStartingShip(id, id % 2 ? ShipType::Colony : ShipType::Trade, sites.front(), error), "Deploy either ship type");
        const auto* ship = draft.boardState().shipAt(sites.front());
        check(ship && draft.boardState().findShip(ship->id) == ship && draft.boardState().shipCount(id, ship->type) == 1,
            "ID and position queries identify the same owned ship");
        auto moved = *ship; moved.position = {100, 200};
        check(moved.id == ship->id && moved.position != ship->position, "Ship identity is independent of position");
        check(!draft.deployStartingShip(id, ShipType::Trade, sites.back(), error), "No second starting ship");
    }
    check(draft.phase() == MatchSetupPhase::StartingMothershipUpgrades, "Ships advance to bonuses");
}
void chooseAll(StartingColonyDraft& draft)
{
    std::string error;
    for (int id : draft.order())
    {
        const auto before = snapshot(draft);
        check(!draft.chooseStartingBonus(999, ShipUpgrade::Booster, error), "Unknown bonus player");
        check(!draft.chooseStartingBonus(id, static_cast<ShipUpgrade>(99), error), "Invalid bonus enum");
        check(!draft.chooseStartingBonus(id == 1 ? 2 : 1, ShipUpgrade::Booster, error), "Wrong bonus turn");
        check(snapshot(draft) == before, "Invalid bonus does not consume pool");
        bool chosen = false;
        for (int type = 0; type < 3; ++type)
        {
            const auto upgrade = static_cast<ShipUpgrade>(type);
            if (!draft.bonusRejection(id, upgrade).empty())
            { check(!draft.chooseStartingBonus(id, upgrade, error), "Cap or depleted pool rejects choice"); continue; }
            check(!draft.chooseStartingBonus(id, std::nullopt, error), "Cannot skip legal bonus");
            const int equipment = draft.players().at(id).equipment[type], pool = draft.bonusPool()[type];
            check(draft.chooseStartingBonus(id, upgrade, error), "Choose legal bonus");
            check(draft.players().at(id).equipment[type] == equipment + 1 && draft.bonusPool()[type] == pool - 1,
                "Bonus is additive and consumes one shared piece");
            chosen = true; break;
        }
        if (!chosen) check(draft.chooseStartingBonus(id, std::nullopt, error), "Explicit skip when no bonus fits");
    }
    check(draft.phase() == MatchSetupPhase::DealingStartingResources, "All bonuses resolved before dealing");
}
void geometry(const board::BoardDefinition& classic)
{
    const board::BoardTopology topology(classic);
    const auto plan = calculateStartingPlacementPlan(classic, {}, 2);
    for (auto site : plan.sites)
    {
        const auto launch = startingLaunchSites(classic, topology, site);
        check(launch.size() == 2, "Classic ports have exactly two outward launch sites");
        for (auto node : launch)
        {
            check(topology.findEdge({site, node}) != nullptr, "Launch uses an ordinary edge");
            for (const auto& sector : classic.sectors) check(node != sector.node, "No sector center launch");
        }
        auto wormholes = classic;
        wormholes.connections.push_back({board::ConnectionType::Wormhole, site, topology.nodes().back().coord});
        check(startingLaunchSites(wormholes, board::BoardTopology(wormholes), site) == launch, "Wormhole cannot add a launch");
    }
    // The two vertex orientations are tested on minimal three-hex systems.
    for (auto center : board::corners({0, 0}))
    {
        board::BoardDefinition board;
        for (int q = -1; q <= 1; ++q) for (int r = -1; r <= 1; ++r)
        {
            const auto corners = board::corners({q, r});
            if (std::find(corners.begin(), corners.end(), center) != corners.end()) board.hexes.push_back({{q, r}});
        }
        board.sectors.push_back({center, board::SectorType::StartingPlanet, board::StartingTag::Alpha});
        const board::BoardTopology minimal(board);
        check(minimal.findNode(center)->neighbors.size() == 3, "Minimal system center");
        for (auto id : minimal.findNode(center)->neighbors)
        {
            auto site = minimal.nodes()[id].coord;
            check(startingLaunchSites(board, minimal, site).size() == 2, "Every rotated site has two outward edges");
            auto blocked = board;
            for (auto node : startingLaunchSites(board, minimal, site))
                blocked.sectors.push_back({node, board::SectorType::OneStar, std::nullopt});
            check(startingLaunchSites(blocked, board::BoardTopology(blocked), site).empty(), "Invalid custom launch centers fail closed");
        }
    }
    check(startingLaunchSites(classic, topology, {2147483647, 0}).empty(), "Unknown custom-map port fails safely");
}
}
int main(int argc, char** argv)
{
    try
    {
        check(argc == 2, "Supply classic board");
        const auto board = board::BoardSerializer::load(argv[1]);
        geometry(board);
        {
            // A custom topology can mark every outward neighbor of a chosen colony
            // as unavailable. Preserve placements and explain the failure at port selection.
            const auto plan = calculateStartingPlacementPlan(board, {}, 2);
            auto blocked = board;
            const board::BoardTopology topology(board);
            for (auto node : startingLaunchSites(board, topology, plan.sites.front()))
                blocked.sectors.push_back({node, board::SectorType::OneStar, std::nullopt});
            StartingColonyDraft draft(blocked, plan, {1, 2});
            std::string error;
            for (int i = 0; i < plan.totalPlacements; ++i)
                check(draft.place(draft.activePlayer(), plan.sites[i], error), "Custom-map colonies");
            const auto before = snapshot(draft);
            check(!draft.upgradeStartingSpaceport(1, plan.sites.front(), error) && error.starts_with("Setup error:")
                && snapshot(draft) == before, "No-launch custom choice reports error without relocation");
        }
        for (int count : {2, 4})
        {
            auto draft = toShips(board, {}, count);
            deployAll(draft); chooseAll(draft);
            HostResourceReserve reserve(count, 7);
            std::string error;
            check(draft.dealStartingResources(reserve, error), "Default Classic finishes");
            for (int id : draft.order())
            {
                const auto& player = draft.players().at(id);
                check(draft.boardState().colonyCount(id) == 2 && draft.boardState().spaceportCount(id) == 1
                    && draft.boardState().shipCount(id) == 1 && player.resourceCount == 3 && player.fameMedalPieces == 1
                    && std::accumulate(player.equipment.begin(), player.equipment.end(), 0) == 1
                    && draft.setupVictoryPoints(id) == 4, "Default Classic acceptance totals");
            }
        }
        for (int count = 2; count <= 6; ++count)
        {
            HostResourceReserve reserve(count, 123), repeated(count, 123);
            check(reserve.remaining() == repeated.remaining(), "Private seed reproduces shuffle");
            for (int type = 0; type < 5; ++type)
                check(std::count(reserve.remaining().begin(), reserve.remaining().end(), static_cast<ResourceCard>(type)) == (count <= 4 ? 8 : 12),
                    "Finite reserve has exact per-type counts");
            HostResourceReserve different(count, 456);
            check(different.remaining() != reserve.remaining(), "Private seed changes reserve independently of public seed");
        }
        for (int count = 2; count <= 6; ++count)
        for (int mode = 0; mode < 3; ++mode)
        for (int rounds : {1, 4})
        for (bool capped : {false, true})
        {
            GameSettings settings;
            settings.startingPlacementMode = static_cast<StartingPlacementMode>(mode);
            settings.customStartingPlacementRounds = rounds;
            settings.startingBoosters = capped ? 6 : 2;
            settings.startingCannons = capped ? 6 : 0;
            settings.startingFreightPods = capped ? 5 : 0;
            settings.startingOre = 2; settings.startingFood = 1;
            if (!calculateStartingPlacementPlan(board, settings, count).valid) continue;
            auto draft = toShips(board, settings, count);
            const auto initial = draft;
            check(draft.bonusPool() == (count <= 4 ? std::array<int, 3>{2,1,1} : std::array<int, 3>{2,2,2}), "Correct base/extension pool");
            deployAll(draft); chooseAll(draft);
            auto different = draft, repeat = draft;
            HostResourceReserve reserve(count, 123), reserve2(count, 456), reserve3(count, 123);
            const auto beforeDeck = reserve.remaining();
            std::string error;
            auto damagedReserve = reserve;
            damagedReserve.drawStartingHand();
            const auto beforeGrants = snapshot(draft);
            check(!draft.dealStartingResources(damagedReserve, error) && snapshot(draft) == beforeGrants,
                "Incomplete reserve cannot commit partial setup grants");
            check(draft.dealStartingResources(reserve, error), "Host completes grants");
            check(different.dealStartingResources(reserve2, error) && repeat.dealStartingResources(reserve3, error), "Repeat grants on independent matches");
            check(snapshot(draft) == snapshot(different), "Public wire contains no private draw results");
            check(reserve.remaining().size() == beforeDeck.size() - 3 * count, "Undealt reserve retained");
            const auto after = snapshot(draft);
            const auto remaining = reserve.remaining();
            check(!draft.dealStartingResources(reserve, error) && snapshot(draft) == after && reserve.remaining() == remaining, "No duplicate grants");
            check(draft.phase() == MatchSetupPhase::ReadyForFirstTurn && draft.startingPlayer() == draft.order().front(), "Ready with original first player");
            check(draft.extends(initial), "Complete snapshot can skip intermediate phases");
            std::istringstream input(after);
            auto client = StartingColonyDraft::read(input, board, draft.plan(), draft.order(), settings);
            check(client.boardState() == draft.boardState() && client.players() == draft.players() && client.extends(initial), "Complete public state round trip");
            ResourceHand drawn{};
            bool differentHands = false;
            for (int id : draft.order())
            {
                const auto* hand = draft.privateHand(id);
                check(hand && !client.privateHand(id), "Host owns every hand; public replica has none");
                check(*hand == *repeat.privateHand(id), "Fixed private seed repeats hands");
                differentHands |= *hand != *different.privateHand(id);
                check(handSize(*hand) == 6 && (*hand)[0] >= 2 && (*hand)[3] >= 1, "Configured resources plus exactly three random cards");
                check(draft.players().at(id).fameMedalPieces == (count <= 4 ? 1 : 3), "Correct fame grant");
                check(draft.setupVictoryPoints(id) == draft.plan().roundsPerPlayer + 1 + (count <= 4 ? 0 : 1), "No double-counted settlement/fame points");
                for (int type = 0; type < 5; ++type) drawn[type] += (*hand)[type] - (type == 0 ? 2 : type == 3 ? 1 : 0);
            }
            check(differentHands, "Same public seed with different private seeds produces different hidden hands");
            for (int type = 0; type < 5; ++type)
                check(drawn[type] + std::count(remaining.begin(), remaining.end(), static_cast<ResourceCard>(type)) == (count <= 4 ? 8 : 12),
                    "Resource conservation without replacement");
            const int local = draft.order().front();
            check(client.applyPrivateHand(local, *draft.privateHand(local)), "Apply own valid hand");
            for (int id : draft.order()) if (id != local) check(!client.privateHand(id), "Only recipient hand stored");
            auto invalid = *draft.privateHand(local); ++invalid[0];
            check(!client.applyPrivateHand(local, invalid) && !client.applyPrivateHand(999, invalid), "Reject bad hand and recipient");
        }
        for (int fame = 1; fame <= 4; ++fame)
        { MatchPlayerState player; player.fameMedalPieces = fame; check(player.fameVictoryPoints() == fame / 2, "Two medals per point"); }
        std::cout << "Complete setup, geometry, finite private reserve, bonuses, caps and fame checks passed.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
