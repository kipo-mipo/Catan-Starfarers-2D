#pragma once
#include "MatchPlayerState.hpp"
#include <optional>
#include <random>
#include <vector>

// Created only by the host. Neither RNG state nor remaining deck is serialized.
class HostResourceReserve
{
public:
    explicit HostResourceReserve(int playerCount, std::optional<std::uint32_t> privateSeed = std::nullopt);
    static std::optional<std::uint32_t> seedFromEnvironment();
    ResourceHand drawStartingHand();
    const ResourceHand& supply() const { return supply_; }
    void takeSupply(const ResourceHand& cards);
    void returnSupply(const ResourceHand& cards);
    ResourceHand draw(int count); // Atomic, including replenishment; throws if a full refill is impossible.
    ResourceCard randomCard(const ResourceHand& hand);
    const std::vector<ResourceCard>& remaining() const { return cards_; }
private:
    std::mt19937 random_;
    std::vector<ResourceCard> cards_;
    ResourceHand supply_{};
    int refillCount_ = 8;
    int physicalCount_ = 20;
};
