#pragma once
#include "MatchTurnController.hpp"

// A disposable query result, never synchronized or mutated as game state.
// Detailed selections (trade, route, node) still use the corresponding rule query.
struct LocalActionContext
{
    int decisionPlayer = 0;
    bool pending = false;
    bool setupPlacement = false, setupShips = false, setupBonus = false;
    bool friendshipChoice = false, relief = false;
    bool roll = false, discard = false, steal = false, tradeAndBuild = false;
    bool offerTrade = false, respondTrade = false, withdrawTrade = false;
    bool manageTrade = false, finalizeTrade = false;
    bool shake = false, encounter = false, movement = false, finishFlight = false;
    std::string activity;
    bool discardComplete = false;
    std::string message(const std::string& playerName, int localPlayer) const;

    static LocalActionContext query(const StartingColonyDraft&, const MatchTurnController*,
        int localPlayer, bool pending, const board::BoardTopology* = nullptr, std::optional<SectorContentsView> = std::nullopt);
};
