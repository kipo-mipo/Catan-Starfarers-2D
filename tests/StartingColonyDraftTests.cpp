#include "StartingColonyDraft.hpp"
#include "GameRules.hpp"
#include "board/BoardSerializer.hpp"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

void check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
int main(int argc, char** argv)
{
    try
    {
        check(argc == 2, "Supply classic board path");
        const auto board = board::BoardSerializer::load(argv[1]);
        const board::BoardTopology topology(board);
        check(std::vector<int>({1, 2, 2, 1, 1, 2}) == std::vector<int>({
            snakeDraftPlayer({1, 2}, 0), snakeDraftPlayer({1, 2}, 1), snakeDraftPlayer({1, 2}, 2),
            snakeDraftPlayer({1, 2}, 3), snakeDraftPlayer({1, 2}, 4), snakeDraftPlayer({1, 2}, 5)}), "Two-player snake sequence");
        for (int i = 0; i < 16; ++i)
            check(snakeDraftPlayer({4, 2, 6, 1}, i) == std::vector<int>({4,2,6,1,1,6,2,4,4,2,6,1,1,6,2,4})[i], "Four-player four-round snake");
        bool nonHostFirst = false;
        for (std::uint32_t seed = 0; seed < 32; ++seed)
        {
            const auto order = shuffledDraftOrder({1, 2, 3, 4}, seed);
            check(order == shuffledDraftOrder({1, 2, 3, 4}, seed), "Fixed seed repeats order");
            nonHostFirst |= order.front() != 1;
        }
        check(nonHostFirst, "Host must not automatically go first");
        for (int count = 2; count <= 6; ++count)
        for (int mode = 0; mode < 3; ++mode)
        for (int rounds = 1; rounds <= 4; ++rounds)
        {
            GameSettings settings;
            settings.startingPlacementMode = static_cast<StartingPlacementMode>(mode);
            settings.customStartingPlacementRounds = rounds;
            const auto plan = calculateStartingPlacementPlan(board, settings, count);
            if (!plan.valid) continue; // Existing planner tests cover rejected capacity/divisibility.
            if (mode == 0) check(plan.roundsPerPlayer == (count <= 4 ? 3 : 2), "Classic rounds");
            if (mode == 1) check(plan.totalPlacements == static_cast<int>(plan.sites.size()), "Fill all sites");
            if (mode == 2) check(plan.roundsPerPlayer == rounds, "Custom rounds reused");
            std::vector<int> roster; for (int id = 1; id <= count; ++id) roster.push_back(id);
            StartingColonyDraft draft(board, plan, shuffledDraftOrder(roster, 42));
            std::string error;
            check(draft.phase() == MatchSetupPhase::StartingColonies, "Initial setup phase");
            check(!draft.upgradeStartingSpaceport(draft.activePlayer(), plan.sites[0], error), "No premature spaceport");
            const auto initial = draft;
            check(!draft.place(999, plan.sites[0], error), "Unknown player rejected");
            check(!draft.place(draft.activePlayer(), {2147483647, -2147483647}, error), "Invalid coordinate rejected");
            for (const auto& sector : board.sectors)
                check(!draft.place(draft.activePlayer(), sector.node, error), "No center colonies");
            for (const auto& node : topology.nodes())
                if (!draft.isSite(node.coord)) check(!draft.place(draft.activePlayer(), node.coord, error), "No ordinary node colonies");
            check(draft.revision() == 0, "Invalid actions leave progress alone");
            for (int i = 0; i < plan.totalPlacements; ++i)
            {
                const int active = draft.activePlayer();
                check(!draft.place(active == 1 ? 2 : 1, plan.sites[i], error), "Wrong turn rejected");
                const auto before = draft;
                check(draft.place(active, plan.sites[i], error), "Legal placement accepted");
                check(draft.completedPlacements() == i + 1 && draft.extends(before), "Exactly one turn advances");
                check(!draft.place(draft.activePlayer(), plan.sites[i], error), "Duplicate occupancy rejected");
                std::ostringstream wire; draft.write(wire); std::istringstream input(wire.str());
                const auto received = StartingColonyDraft::read(input, board, plan, roster);
                check(received.boardState() == draft.boardState() && received.activePlayer() == draft.activePlayer(), "Snapshot round trip");
            }
            check(draft.complete() && draft.phase() == MatchSetupPhase::StartingSpaceports
                && draft.activePlayer() == draft.order().front(), "Draft hands control to original first player");
            for (int id : roster) check(draft.boardState().colonyCount(id) == plan.roundsPerPlayer, "Equal placements");
            for (auto node : plan.sites)
                check(draft.closedStartingSite(node) == !draft.boardState().occupied(node), "Unused sites close without deleting nodes");
            check(!draft.place(roster[0], plan.sites.back(), error), "Cannot place after completion");
            for (int id : draft.order())
            {
                check(draft.activePlayer() == id, "Spaceports reuse original order without snake reversal");
                const auto before = draft;
                const auto& settlements = draft.boardState().settlements();
                const auto own = std::find_if(settlements.begin(), settlements.end(), [id](const auto& s) {
                    return s.second.ownerPlayerId == id && s.second.type == SettlementType::Colony;
                });
                const auto other = std::find_if(settlements.begin(), settlements.end(), [id](const auto& s) {
                    return s.second.ownerPlayerId != id;
                });
                check(!draft.upgradeStartingSpaceport(999, own->first, error), "Unknown upgrading player");
                check(!draft.upgradeStartingSpaceport(other->second.ownerPlayerId, other->first, error), "Out of turn upgrade");
                check(!draft.upgradeStartingSpaceport(id, other->first, error), "Cannot upgrade another owner's settlement");
                check(!draft.upgradeStartingSpaceport(id, {2147483647, 0}, error), "Invalid upgrade coordinate");
                for (const auto& sector : board.sectors)
                    check(!draft.upgradeStartingSpaceport(id, sector.node, error), "Center cannot be upgraded");
                for (const auto& node : topology.nodes())
                    if (!draft.boardState().occupied(node.coord))
                        check(!draft.upgradeStartingSpaceport(id, node.coord, error), "Empty node cannot be upgraded");
                check(draft.revision() == before.revision() && draft.activePlayer() == id
                    && draft.boardState() == before.boardState(), "Rejected upgrades preserve state and turn");
                const auto node = own->first;
                check(draft.upgradeStartingSpaceport(id, node, error), "Upgrade owned colony");
                check(draft.boardState().settlements().at(node) == Settlement{id, SettlementType::Spaceport},
                    "Upgrade preserves exact node and owner");
                check(draft.boardState().settlementCount(id) == plan.roundsPerPlayer
                    && draft.boardState().colonyCount(id) == plan.roundsPerPlayer - 1
                    && draft.boardState().spaceportCount(id) == 1, "Separate piece counts; one-round mode leaves zero colonies");
                check(GameRules::settlementVictoryPoints(draft.boardState(), id) == plan.roundsPerPlayer + 1,
                    "Actual board determines starting score");
                check(draft.complete() && draft.completedPlacements() == plan.totalPlacements
                    && draft.revision() == before.revision() + 1, "Upgrade advances revision without changing occupancy");
                check(draft.extends(before) && draft.extends(initial) && !before.extends(draft), "Monotonic snapshots, including skipped states");
                check(!draft.upgradeStartingSpaceport(id, node, error), "Duplicate upgrade rejected");
                std::ostringstream wire; draft.write(wire); std::istringstream input(wire.str());
                const auto received = StartingColonyDraft::read(input, board, plan, roster);
                check(received.boardState() == draft.boardState() && received.phase() == draft.phase()
                    && received.revision() == draft.revision() && received.activePlayer() == draft.activePlayer(), "Typed setup snapshot round trip");
            }
            check(draft.phase() == MatchSetupPhase::StartingShips && draft.activePlayer() == draft.order().front(),
                "Ship phase starts with original player");
            check(!draft.upgradeStartingSpaceport(roster[0], plan.sites.front(), error), "No upgrades after setup");
        }
        std::cout << "Draft modes, order, validation, snapshots and closed sites passed.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
