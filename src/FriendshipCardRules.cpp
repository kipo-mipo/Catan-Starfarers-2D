#include "FriendshipCardRules.hpp"
#include "BoardState.hpp"
#include <algorithm>

namespace FriendshipCardRules {
const std::array<FriendshipCardDefinition, 20>& inventory()
{
    using I = FriendshipCardId; using A = FriendshipAbility;
    static constexpr std::array<FriendshipCardDefinition,20> cards{{
        {I::ReducedTribute,A::ReducedTribute,"Diplomats","Reduced Tribute","On seven, discard half only above 12 cards."},
        {I::FameForSale1,A::FameForSale,"Diplomats","Fame for Sale (1)","Once per turn: 1 Goods buys 1 fame piece."},
        {I::FameForSale2,A::FameForSale,"Diplomats","Fame for Sale (2)","Once per turn: 1 Goods buys 1 fame piece."},
        {I::HelpingHand,A::HelpingHand,"Diplomats","A Helping Hand","Behind 2 opponents: draw from up to 2, once."},
        {I::GalacticRelief,A::GalacticRelief,"Diplomats","Galactic Relief Fund","No production: choose 1 supply card, except 7."},
        {I::OreExchange,A::OreExchange,"Merchants","Ore Exchange 2:1","Trade 2 Ore for 1 other resource, repeatedly."},
        {I::FuelExchange,A::FuelExchange,"Merchants","Fuel Exchange 2:1","Trade 2 Fuel for 1 other resource, repeatedly."},
        {I::CarbonExchange,A::CarbonExchange,"Merchants","Carbon Exchange 2:1","Trade 2 Carbon for 1 other resource, repeatedly."},
        {I::FoodExchange,A::FoodExchange,"Merchants","Food Exchange 2:1","Trade 2 Food for 1 other resource, repeatedly."},
        {I::GoodsExchange,A::GoodsExchange,"Merchants","Goods Exchange 1:1","Once per turn: 1 Goods for 1 other resource."},
        {I::OreProduction,A::OreProduction,"Green Folk","Production Increase: Ore","Producing Ore grants 1 extra Ore per roll."},
        {I::FuelProduction,A::FuelProduction,"Green Folk","Production Increase: Fuel","Producing Fuel grants 1 extra Fuel per roll."},
        {I::CarbonProduction,A::CarbonProduction,"Green Folk","Production Increase: Carbon","Producing Carbon grants 1 extra per roll."},
        {I::FoodProduction,A::FoodProduction,"Green Folk","Production Increase: Food","Producing Food grants 1 extra Food per roll."},
        {I::GoodsProduction,A::GoodsProduction,"Green Folk","Production Increase: Goods","Producing Goods grants 1 extra Goods per roll."},
        {I::ScientistCannons,A::ScientistCannons,"Scientists","Improved Cannons +2","All ships gain +2 combat; no physical upgrade."},
        {I::ScientistBoosters,A::ScientistBoosters,"Scientists","Improved Boosters +2","All ships gain +2 speed; no physical upgrade."},
        {I::ScientistCombined1,A::ScientistCombined,"Scientists","Booster & Cannon +1 (1)","All ships gain +1 speed and +1 combat."},
        {I::ScientistCombined2,A::ScientistCombined,"Scientists","Booster & Cannon +1 (2)","All ships gain +1 speed and +1 combat."},
        {I::ScientistCombined3,A::ScientistCombined,"Scientists","Booster & Cannon +1 (3)","All ships gain +1 speed and +1 combat."}
    }};
    return cards;
}
const FriendshipCardDefinition* definition(FriendshipCardId id)
{
    const int index = static_cast<int>(id);
    return index >= 0 && index < 20 ? &inventory()[index] : nullptr;
}
std::vector<FriendshipCardId> available(const BoardState& board, std::string_view civilization)
{
    std::vector<FriendshipCardId> result;
    for (const auto& card : inventory()) if (card.civilization == civilization
        && std::none_of(board.tradeStations().begin(), board.tradeStations().end(), [&](const auto& entry) {
            return entry.second.friendshipCard == card.id;
        })) result.push_back(card.id);
    return result;
}
int count(const BoardState& board, int player, FriendshipAbility ability, std::uint64_t revision)
{
    int result = 0;
    for (const auto& [dock, station] : board.tradeStations())
        if (station.ship.ownerPlayerId == player && station.friendshipCard && station.claimRevision <= revision
            && definition(*station.friendshipCard)->ability == ability) ++result;
    return result;
}
int speedBonus(const BoardState& b, int p, std::uint64_t r)
{ return 2 * count(b,p,FriendshipAbility::ScientistBoosters,r) + count(b,p,FriendshipAbility::ScientistCombined,r); }
int cannonBonus(const BoardState& b, int p, std::uint64_t r)
{ return 2 * count(b,p,FriendshipAbility::ScientistCannons,r) + count(b,p,FriendshipAbility::ScientistCombined,r); }
int effectiveCannons(const BoardState& b, const MatchPlayerState& p)
{ return p.equipment[static_cast<int>(ShipUpgrade::Cannon)] + cannonBonus(b,p.playerId); }
int discardThreshold(const BoardState& b, int p)
{ return count(b,p,FriendshipAbility::ReducedTribute) ? 12 : 7; }
int claimCount(const BoardState& board)
{
    return static_cast<int>(std::count_if(board.tradeStations().begin(),board.tradeStations().end(),
        [](const auto& entry) { return entry.second.friendshipCard.has_value(); }));
}
}
