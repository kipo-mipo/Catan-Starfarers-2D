#pragma once
#include "MatchPlayerState.hpp"
#include "SectorCatalog.hpp"
#include <optional>
#include <random>
#include <vector>

// Created only by the host. Private state is shared only with the designated backup.
class HostResourceReserve
{
public:
    explicit HostResourceReserve(int playerCount, std::optional<std::uint32_t> privateSeed = std::nullopt,
        std::vector<NumberDisc> productionTokens = baseProductionTokens());
    static std::vector<NumberDisc> baseProductionTokens();
    NumberDisc drawProductionToken();
    std::size_t productionTokensRemaining() const { return productionTokens_.size(); }
    static std::optional<std::uint32_t> seedFromEnvironment();
    ResourceHand drawStartingHand();
    const ResourceHand& supply() const { return supply_; }
    void takeSupply(const ResourceHand& cards);
    void returnSupply(const ResourceHand& cards);
    static ResourceHand refillFrom(const ResourceHand& supply, int players);
    ResourceHand draw(int count); // Atomic. handSize(result) can be less than count.
    ResourceCard randomCard(const ResourceHand& hand);
    const std::vector<ResourceCard>& remaining() const { return cards_; }
private:
    friend struct RecoveryCodec;
    std::mt19937 random_;
    std::vector<ResourceCard> cards_;
    std::vector<NumberDisc> productionTokens_;
    ResourceHand supply_{};
    int playerCount_;
    int physicalCount_ = 20;
};
