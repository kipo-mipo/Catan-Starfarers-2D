#pragma once
#include "MatchTurnController.hpp"
#include <deque>

struct ResourceUpdate
{
    ResourceHand delta{};
    int before = 0, after = 0;
    std::uint64_t revision = 0;
    std::string cause;
    int sourcePlayer = 0;
};
struct PublicActivity
{
    int player = 0; // Resolve names at presentation time; never cache stale names.
    std::string description;
    int partner = 0;
};

// Feed only committed state (LanLobby publishes DRAFT/TURN/HAND atomically).
// Retains only the local hand, public summaries, and bounded display history.
class MatchStateObserver
{
public:
    void reset();
    void observe(std::uint64_t match, int local, const StartingColonyDraft&, const MatchTurnController*, const PublicMatchSetup* = nullptr);
    // Shared screens only observe committed board changes and public results.
    void observeDisplay(std::uint64_t match, const StartingColonyDraft&, const MatchTurnController*, const PublicMatchSetup&);
    const std::deque<ResourceUpdate>& resources() const { return resources_; }
    const std::deque<PublicActivity>& activity() const { return activity_; }
    const std::set<int>& changedPlayers() const { return changedPlayers_; }
private:
    std::uint64_t match_ = 0, revision_ = 0;
    int local_ = 0;
    int lastRollTurn_ = 0;
    std::optional<ResourceHand> hand_;
    BoardState board_;
    std::map<int, MatchPlayerState> players_;
    std::optional<MatchTurnController> turn_;
    std::deque<ResourceUpdate> resources_;
    std::deque<PublicActivity> activity_;
    std::set<int> changedPlayers_;
    std::set<board::VertexCoord> discoveries_;
    void add(int player, std::string description, int partner = 0);
};
