/*

*/

#pragma once

#include "GameTypes.hpp"
#include <string>

class Player
{
public:
    Player(string chosenPlayerName, PlayerColor chosenPlayerColor);

    string getPlayerName();
    void setPlayerName(string name);

    PlayerColor getPlayerColor();
    void setPlayerColor(PlayerColor color);

    int getColonyCount() const;
    int getSpaceportCount() const;
    int getBonusVictoryPoints() const;

    int getShipUpgrades(ShipUpgrade upgradeType);
    void setShipUpgrades(ShipUpgrade upgradeType, int amount);

    int getResourceCards(ResourceCard resourceCard);
    void setResourceCards(ResourceCard resourceCard, int amount);

    bool getFriendshipCards(TraderSpecies traderSpecies);
    void setFriendshipCards(TraderSpecies traderSpecies);

private:
    // Player Identifiers
    string playerName;
    PlayerColor playerColor;

    // Win Conditions
    int bonusVictoryPoints = 0;
    int colonyCount = 0;
    int spaceportCount = 0;

    // Ship Upgrades
    int freightPods = 0;
    int boosters = 0;
    int cannons = 0;

    // Resource Cards
    int fuel = 0;
    int ore = 0;
    int carbon = 0;
    int food = 0;
    int goods = 0;

    // Friendship Cards
    bool scientistsFriendship = false;
    bool diplomatsFriendship = false;
    bool greenfolkFriendship = false;
    bool merchantsFriendship = false;
};
