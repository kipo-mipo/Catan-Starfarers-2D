#include "PlayerTradeRules.hpp"
#include <algorithm>

int PlayerTradeRules::limit(std::size_t players) { return players <= 4 ? 20 : 28; }

bool PlayerTradeRules::participants(const std::vector<int>& roster, int active, int partner)
{
    return active != partner && std::find(roster.begin(), roster.end(), active) != roster.end()
        && std::find(roster.begin(), roster.end(), partner) != roster.end();
}

bool PlayerTradeRules::valid(const PlayerTradeTerms& terms, std::size_t players)
{
    const auto& give = terms.offeredByActive;
    const auto& take = terms.requestedFromPartner;
    // Check before adding. Both bundles must exist simultaneously.
    for (int i = 0; i < 5; ++i)
        if (give[i] < 0 || take[i] < 0 || give[i] > limit(players) - take[i]) return false;
    return give != ResourceHand{} && take != ResourceHand{} && give != take;
}

bool PlayerTradeRules::covers(const ResourceHand& hand, const ResourceHand& cost)
{
    for (int i = 0; i < 5; ++i)
        if (cost[i] < 0 || hand[i] < cost[i]) return false;
    return true;
}

ResourceHand PlayerTradeRules::after(const ResourceHand& hand, const ResourceHand& give, const ResourceHand& receive)
{
    ResourceHand result{};
    for (int i = 0; i < 5; ++i) result[i] = hand[i] - give[i] + receive[i];
    return result;
}

bool PendingPlayerTrade::agreed() const
{
    return std::any_of(responses.begin(), responses.end(), [](const auto& row) { return row.second.agreed(); });
}

PlayerTradeRequest PendingPlayerTrade::intent(int responder, PlayerTradeTerms edit) const
{
    return {responder, tradeId, version, edit, responder ? responses.at(responder).version : 0};
}
