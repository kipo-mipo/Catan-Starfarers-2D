/*
Contains the logic behind the boardgame rules
GameSettings.hpp changes rule parameters
*/

#pragma once

#include "GameTypes.hpp"
#include "GameSettings.hpp"
#include "Player.hpp"

class GameRules
{
public:
    explicit GameRules(const GameSettings& settings = {});
    const GameSettings& settings() const;
    void setupPlayer(Player& player) const;
    bool hasWon(const Player& player) const;

    static void setupPlayer
    (
        Player& player,
        const GameSettings& settings
    );

    static int calculateVictoryPoints(const Player& player);

private:
    GameSettings matchSettings;
};
