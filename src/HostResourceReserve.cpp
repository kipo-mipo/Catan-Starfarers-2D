#include "HostResourceReserve.hpp"
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string>

HostResourceReserve::HostResourceReserve(int playerCount, std::optional<std::uint32_t> seed)
{
    if (playerCount < 2 || playerCount > 6) throw std::invalid_argument("Invalid reserve player count.");
    physicalCount_ = playerCount <= 4 ? 20 : 28;
    refillCount_ = playerCount <= 4 ? 8 : 10;
    supply_.fill(physicalCount_ - (playerCount <= 4 ? 8 : 12));
    if (seed) random_.seed(*seed);
    else
    {
        std::random_device entropy;
        std::seed_seq seeds{entropy(), entropy(), entropy(), entropy(), entropy(), entropy(), entropy(), entropy()};
        random_.seed(seeds);
    }
    for (int type = 0; type < 5; ++type)
        cards_.insert(cards_.end(), playerCount <= 4 ? 8 : 12, static_cast<ResourceCard>(type));
    std::shuffle(cards_.begin(), cards_.end(), random_);
}
std::optional<std::uint32_t> HostResourceReserve::seedFromEnvironment()
{
    std::string value;
#ifdef _WIN32
    char* raw = nullptr; std::size_t length = 0;
    if (_dupenv_s(&raw, &length, "STARFARERS_PRIVATE_SEED") != 0)
        throw std::runtime_error("Cannot read STARFARERS_PRIVATE_SEED.");
    if (raw) { value = raw; std::free(raw); }
#else
    if (const char* raw = std::getenv("STARFARERS_PRIVATE_SEED")) value = raw;
#endif
    if (value.empty()) return std::nullopt;
    std::uint32_t seed = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), seed);
    if (error != std::errc{} || end != value.data() + value.size())
        throw std::runtime_error("STARFARERS_PRIVATE_SEED must be an integer from 0 to 4294967295.");
    return seed;
}
ResourceHand HostResourceReserve::drawStartingHand()
{
    if (cards_.size() < 3) throw std::runtime_error("Starting reserve is exhausted.");
    ResourceHand hand{};
    for (int i = 0; i < 3; ++i)
    {
        ++hand[static_cast<std::size_t>(cards_.back())];
        cards_.pop_back();
    }
    return hand;
}

void HostResourceReserve::takeSupply(const ResourceHand& cards)
{
    for (int i = 0; i < 5; ++i)
        if (cards[i] < 0 || cards[i] > supply_[i])
            throw std::runtime_error("Insufficient supply. Reduce configured starting resources.");
    for (int i = 0; i < 5; ++i) supply_[i] -= cards[i];
}
void HostResourceReserve::returnSupply(const ResourceHand& cards)
{
    for (int i = 0; i < 5; ++i)
        if (cards[i] < 0 || cards[i] > physicalCount_ - supply_[i])
            throw std::runtime_error("Invalid supply return.");
    for (int i = 0; i < 5; ++i) supply_[i] += cards[i];
}
ResourceHand HostResourceReserve::draw(int count)
{
    if (count < 0 || count > 3) throw std::invalid_argument("Invalid reserve draw.");
    auto next = *this;
    ResourceHand result{};
    for (int n = 0; n < count; ++n)
    {
        if (next.cards_.empty())
        {
            ResourceHand refill; refill.fill(refillCount_);
            for (int i = 0; i < 5; ++i)
                if (next.supply_[i] < refill[i])
                    throw std::runtime_error("Reserve blocked: full refill unavailable. Partial-refill rule needs clarification.");
            next.takeSupply(refill);
            for (int i = 0; i < 5; ++i)
                next.cards_.insert(next.cards_.end(), refillCount_, static_cast<ResourceCard>(i));
            std::shuffle(next.cards_.begin(), next.cards_.end(), next.random_);
        }
        ++result[static_cast<int>(next.cards_.back())]; next.cards_.pop_back();
    }
    *this = std::move(next);
    return result;
}
ResourceCard HostResourceReserve::randomCard(const ResourceHand& hand)
{
    for (int n : hand) if (n < 0 || n > physicalCount_) throw std::invalid_argument("Invalid theft hand.");
    if (!handSize(hand)) throw std::invalid_argument("Cannot steal from an empty hand.");
    int index = std::uniform_int_distribution<int>(0, handSize(hand) - 1)(random_);
    for (int i = 0; i < 5; ++i) { if (index < hand[i]) return static_cast<ResourceCard>(i); index -= hand[i]; }
    throw std::logic_error("Invalid card index.");
}
