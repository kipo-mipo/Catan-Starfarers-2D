/*
Contains the logic behind the boardgame rules
GameSettings.hpp changes rule parameters
*/

#pragma once

#include "GameTypes.hpp"
#include "GameSettings.hpp"
#include "Player.hpp"
#include "BoardState.hpp"

class StartingColonyDraft;
struct VictoryBreakdown
{
    int colonies, spaceports, friendship, liberation, fame;
    int total() const { return colonies + spaceports + friendship + liberation + fame; }
    bool operator==(const VictoryBreakdown&) const = default;
};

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
    static int settlementVictoryPoints(const BoardState& board, int playerId);
    static int boardVictoryPoints(const BoardState& board, int playerId);
    static VictoryBreakdown breakdown(const StartingColonyDraft&, int playerId);

private:
    GameSettings matchSettings;
};
