#pragma once
#include "MatchPlayerState.hpp"
#include <map>
#include <optional>
#include <vector>

// Terms always use the active pilot's perspective, even on a counteroffer.
struct PlayerTradeTerms
{
    ResourceHand offeredByActive{}, requestedFromPartner{};
    bool operator==(const PlayerTradeTerms&) const = default;
};

struct PlayerTradeRequest
{
    int responder = 0; // A response identifies its author. Only the initiator can select one to finalize.
    std::uint64_t tradeId = 0, version = 0;
    PlayerTradeTerms terms{};
    std::uint64_t responseVersion = 0;
};

enum class PlayerTradeStatus { Waiting, Accepted, Countered, Declined, Withdrawn };
struct PlayerTradeResponse
{
    std::uint64_t version = 0;
    PlayerTradeStatus status = PlayerTradeStatus::Waiting;
    std::optional<PlayerTradeTerms> counter;
    bool agreed() const { return status == PlayerTradeStatus::Accepted || status == PlayerTradeStatus::Countered; }
    bool operator==(const PlayerTradeResponse&) const = default;
};

struct PendingPlayerTrade
{
    std::uint64_t tradeId = 0, version = 0; // Opening and latest original terms revisions.
    int active = 0;
    PlayerTradeTerms terms;
    std::map<int, PlayerTradeResponse> responses;
    bool agreed() const;
    PlayerTradeRequest intent(int responder = 0, PlayerTradeTerms edit = {}) const;
    bool operator==(const PendingPlayerTrade&) const = default;
};

// A receipt retains only the chosen agreement, independent of the live response list.
struct PlayerTradeAgreement
{
    std::uint64_t tradeId, version, termsVersion;
    int active, partner;
    PlayerTradeTerms terms;
    PlayerTradeStatus status;
    bool operator==(const PlayerTradeAgreement&) const = default;
};

struct CompletedPlayerTrade
{
    PlayerTradeAgreement agreement{};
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
