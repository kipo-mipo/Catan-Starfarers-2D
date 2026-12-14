#pragma once
#include "MatchPlayerState.hpp"
#include <vector>

// Terms always use the active pilot's perspective, even on a counteroffer.
struct PlayerTradeTerms
{
    ResourceHand offeredByActive{}, requestedFromPartner{};
    bool operator==(const PlayerTradeTerms&) const = default;
};

struct PlayerTradeRequest
{
    int partner = 0; // Only for a new proposal. The host already knows both parties afterward.
    std::uint64_t tradeId = 0, version = 0;
    PlayerTradeTerms terms{};
};

enum class PlayerTradeStatus { AwaitingPartner, Accepted, Countered };
struct PendingPlayerTrade
{
    std::uint64_t tradeId = 0, version = 0; // Opening and latest negotiation revisions.
    int active = 0, partner = 0;
    PlayerTradeTerms terms;
    PlayerTradeStatus status = PlayerTradeStatus::AwaitingPartner;
    bool agreed() const { return status != PlayerTradeStatus::AwaitingPartner; }
    bool operator==(const PendingPlayerTrade&) const = default;
};

struct CompletedPlayerTrade
{
    PendingPlayerTrade agreement;
    int turn = 0;
    std::uint64_t revision = 0;
    int activeBefore = 0, partnerBefore = 0; // Public sizes for the activity feed.
    bool operator==(const CompletedPlayerTrade&) const = default;
};

namespace PlayerTradeRules
{
int limit(std::size_t players);
bool participants(const std::vector<int>& roster, int active, int partner);
bool valid(const PlayerTradeTerms&, std::size_t players);
bool covers(const ResourceHand& hand, const ResourceHand& cost);
ResourceHand after(const ResourceHand& hand, const ResourceHand& give, const ResourceHand& receive);
}
