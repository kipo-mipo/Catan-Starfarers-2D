/*

*/

#include "Player.hpp"

#include <stdexcept>

Player::Player(string chosenPlayerName, PlayerColor chosenPlayerColor)
    : playerName(chosenPlayerName), playerColor(chosenPlayerColor)
{
}

string Player::getPlayerName()
{
    return playerName;
}

PlayerColor Player::getPlayerColor()
{
    return playerColor;
}

int Player::getBonusVictoryPoints() const
{
    return bonusVictoryPoints;
}

int Player::getColonyCount() const
{
    return colonyCount;
}

int Player::getSpaceportCount() const
{
    return spaceportCount;
}

int Player::getShipUpgrades(ShipUpgrade upgradeType)
{
    switch (upgradeType)
    {
        case ShipUpgrade::Booster:
            return boosters;

        case ShipUpgrade::Freightpod:
            return freightPods;

        case ShipUpgrade::Cannon:
            return cannons;
    }
    throw std::invalid_argument("Unknown ship upgrade");
}

int Player::getResourceCards(ResourceCard resourceCard)
{
    switch (resourceCard)
    {
        case ResourceCard::Ore:
            return ore;

        case ResourceCard::Fuel:
            return fuel;

        case ResourceCard::Carbon:
            return carbon;

        case ResourceCard::Food:
            return food;

        case ResourceCard::Goods:
            return goods;
    }
    throw std::invalid_argument("Unknown resource card");
}

bool Player::getFriendshipCards(TraderSpecies traderSpecies)
{
    switch (traderSpecies)
    {
        case TraderSpecies::Greenfolk:
            return greenfolkFriendship;

        case TraderSpecies::Merchants:
            return merchantsFriendship;

        case TraderSpecies::Diplomats:
            return diplomatsFriendship;

        case TraderSpecies::Scientists:
            return scientistsFriendship;
    }
    throw std::invalid_argument("Unknown trader species");
}

void Player::setShipUpgrades(ShipUpgrade upgradeType, int amount)
{
    if (amount < 0) throw std::invalid_argument("Upgrade count cannot be negative");
    switch (upgradeType)
    {
    case ShipUpgrade::Cannon: cannons = amount; return;
    case ShipUpgrade::Booster: boosters = amount; return;
    case ShipUpgrade::Freightpod: freightPods = amount; return;
    }
    throw std::invalid_argument("Unknown ship upgrade");
}

void Player::setResourceCards(ResourceCard resourceCard, int amount)
{
    if (amount < 0) throw std::invalid_argument("Resource count cannot be negative");
    switch (resourceCard)
    {
    case ResourceCard::Ore: ore = amount; return;
    case ResourceCard::Fuel: fuel = amount; return;
    case ResourceCard::Carbon: carbon = amount; return;
    case ResourceCard::Food: food = amount; return;
    case ResourceCard::Goods: goods = amount; return;
    }
    throw std::invalid_argument("Unknown resource card");
}
