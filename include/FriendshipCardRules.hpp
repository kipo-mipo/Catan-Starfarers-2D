#pragma once
#include "MatchPlayerState.hpp"
#include <limits>
#include <string_view>
#include <vector>

enum class FriendshipCardId {
    ReducedTribute, FameForSale1, FameForSale2, HelpingHand, GalacticRelief,
    OreExchange, FuelExchange, CarbonExchange, FoodExchange, GoodsExchange,
    OreProduction, FuelProduction, CarbonProduction, FoodProduction, GoodsProduction,
    ScientistCannons, ScientistBoosters, ScientistCombined1, ScientistCombined2, ScientistCombined3
};
enum class FriendshipAbility {
    ReducedTribute, FameForSale, HelpingHand, GalacticRelief,
    OreExchange, FuelExchange, CarbonExchange, FoodExchange, GoodsExchange,
    OreProduction, FuelProduction, CarbonProduction, FoodProduction, GoodsProduction,
    ScientistCannons, ScientistBoosters, ScientistCombined
};
struct FriendshipCardDefinition {
    FriendshipCardId id;
    FriendshipAbility ability;
    std::string_view civilization, name, description;
};
class BoardState;
namespace FriendshipCardRules {
inline constexpr auto allRevisions = std::numeric_limits<std::uint64_t>::max();
const std::array<FriendshipCardDefinition, 20>& inventory();
const FriendshipCardDefinition* definition(FriendshipCardId);
std::vector<FriendshipCardId> available(const BoardState&, std::string_view civilization);
int count(const BoardState&, int player, FriendshipAbility, std::uint64_t revision = allRevisions);
int speedBonus(const BoardState&, int player, std::uint64_t revision = allRevisions);
int cannonBonus(const BoardState&, int player, std::uint64_t revision = allRevisions);
int effectiveCannons(const BoardState&, const MatchPlayerState&);
int discardThreshold(const BoardState&, int player);
int claimCount(const BoardState&);
}
