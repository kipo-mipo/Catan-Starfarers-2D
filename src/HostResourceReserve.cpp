#include "HostResourceReserve.hpp"
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string>

HostResourceReserve::HostResourceReserve(int playerCount, std::optional<std::uint32_t> seed)
{
    if (playerCount < 2 || playerCount > 6) throw std::invalid_argument("Invalid reserve player count.");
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
