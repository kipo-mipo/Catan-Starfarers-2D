#pragma once

#include "BoardState.hpp"
#include "StartingPlacement.hpp"
#include "board/BoardTopology.hpp"
#include <cstdint>
#include <iosfwd>
#include <set>

std::vector<int> shuffledDraftOrder(std::vector<int> players, std::uint32_t seed);
int snakeDraftPlayer(const std::vector<int>& order, int completedPlacements);

// Owns occupancy and its rules together; consumers receive only const access.
// Progress/revision and player counts are derived from occupancy, not parallel counters.
class StartingColonyDraft
{
public:
    StartingColonyDraft(const board::BoardDefinition& board, StartingPlacementResult plan,
                        std::vector<int> order);
    const BoardState& boardState() const { return board_; }
    const StartingPlacementResult& plan() const { return plan_; }
    const std::vector<int>& order() const { return order_; }
    int completedPlacements() const { return static_cast<int>(board_.colonies().size()); }
    std::uint64_t revision() const { return board_.colonies().size(); }
    bool complete() const { return completedPlacements() == plan_.totalPlacements; }
    int activePlayer() const { return complete() ? 0 : snakeDraftPlayer(order_, completedPlacements()); }
    int round() const;
    bool isSite(board::VertexCoord node) const { return sites_.contains(node); }
    bool isCenter(board::VertexCoord node) const { return centers_.contains(node); }
    bool closedStartingSite(board::VertexCoord node) const;
    std::string rejection(int playerId, board::VertexCoord node) const;
    bool place(int playerId, board::VertexCoord node, std::string& error);

    // Bounded complete snapshot, excluding geometry/catalog. Throws on invalid data.
    void write(std::ostream& output) const;
    static StartingColonyDraft read(std::istream& input, const board::BoardDefinition& board,
        const StartingPlacementResult& plan, const std::vector<int>& roster);
    bool extends(const StartingColonyDraft& previous) const;
private:
    BoardState board_;
    StartingPlacementResult plan_;
    std::vector<int> order_;
    std::set<board::VertexCoord> nodes_, sites_, centers_;
};
