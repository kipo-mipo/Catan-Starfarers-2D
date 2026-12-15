#include "GameRules.hpp"
#include "StartingColonyDraft.hpp"

#include <stdexcept>

GameRules::GameRules(const GameSettings& settings) : matchSettings(settings)
{
    if (!validGameSettings(settings))
        throw std::invalid_argument("Game settings exceed the hard caps");
}

const GameSettings& GameRules::settings() const { return matchSettings; }

void GameRules::setupPlayer(Player& player) const { setupPlayer(player, matchSettings); }

void GameRules::setupPlayer(Player& player, const GameSettings& settings)
{
    if (!validGameSettings(settings))
        throw std::invalid_argument("Game settings exceed the hard caps");
    player.setShipUpgrades(ShipUpgrade::Cannon, settings.startingCannons);
    player.setShipUpgrades(ShipUpgrade::Booster, settings.startingBoosters);
    player.setShipUpgrades(ShipUpgrade::Freightpod, settings.startingFreightPods);
    player.setResourceCards(ResourceCard::Ore, settings.startingOre);
    player.setResourceCards(ResourceCard::Fuel, settings.startingFuel);
    player.setResourceCards(ResourceCard::Carbon, settings.startingCarbon);
    player.setResourceCards(ResourceCard::Food, settings.startingFood);
    player.setResourceCards(ResourceCard::Goods, settings.startingGoods);
}

int GameRules::calculateVictoryPoints
(
    const Player& player
)
{
    constexpr int colonyPoints = 1;
    constexpr int spaceportPoints = 2;

    int points = 0;

    points += player.getColonyCount() * colonyPoints;
    points += player.getSpaceportCount() * spaceportPoints;
    points += player.getBonusVictoryPoints();

    return points;
}

bool GameRules::hasWon(const Player& player) const
{
    return calculateVictoryPoints(player) >= matchSettings.victoryPointsToWin;
}

int GameRules::settlementVictoryPoints(const BoardState& board, int playerId)
{
    return board.colonyCount(playerId) + 2 * board.spaceportCount(playerId);
}

int GameRules::boardVictoryPoints(const BoardState& board, int playerId)
{
    return settlementVictoryPoints(board, playerId) + board.friendshipVictoryPoints(playerId)
        + board.liberationVictoryPoints(playerId);
}

VictoryBreakdown GameRules::breakdown(const StartingColonyDraft& state, int id)
{
    const auto& board = state.boardState();
    return {board.colonyCount(id), 2 * board.spaceportCount(id), board.friendshipVictoryPoints(id),
        board.liberationVictoryPoints(id), state.players().at(id).fameVictoryPoints()};
}
