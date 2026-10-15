/*
Stores game settings for the host to change for game spice
Includes the default values for a standard playthrough
*/

#pragma once

#include <array>

enum class StartingPlacementMode { Classic = 0, FillEvenly = 1, CustomRounds = 2 };

inline const char* startingPlacementModeName(StartingPlacementMode mode)
{
    switch (mode)
    {
    case StartingPlacementMode::Classic: return "Classic";
    case StartingPlacementMode::FillEvenly: return "Fill Evenly";
    case StartingPlacementMode::CustomRounds: return "Custom Rounds";
    }
    return "Unknown";
}

// Transport/input safety bound, not a physical-piece or classic-game limit.
inline constexpr int maxCustomStartingPlacementRounds = 10000;

struct GameSettings
{
    // Defaults
    
    int victoryPointsToWin = 15;

    int startingCannons = 0;
    int startingBoosters = 0;
    int startingFreightPods = 0;

    int startingOre = 0;
    int startingFuel = 0;
    int startingCarbon = 0;
    int startingFood = 0;
    int startingGoods = 0;

    StartingPlacementMode startingPlacementMode = StartingPlacementMode::Classic;
    int customStartingPlacementRounds = 3;

    bool operator==(const GameSettings&) const = default;
};

// Shared by the panel and validation; order also defines the LAN wire format.
struct GameSettingSpec
{
    const char* label;
    int GameSettings::* value;
    int minimum;
    int maximum;
    int recommendedMinimum;
    int recommendedMaximum;
};

inline constexpr std::array<GameSettingSpec, 9> gameSettingSpecs{{
    {"Victory points to win", &GameSettings::victoryPointsToWin, 5, 25, 10, 20},
    {"Starting cannons", &GameSettings::startingCannons, 0, 6, 0, 2},
    {"Starting boosters", &GameSettings::startingBoosters, 0, 6, 0, 2},
    {"Starting freight pods", &GameSettings::startingFreightPods, 0, 5, 0, 2},
    {"Starting ore", &GameSettings::startingOre, 0, 10, 0, 3},
    {"Starting fuel", &GameSettings::startingFuel, 0, 10, 0, 3},
    {"Starting carbon", &GameSettings::startingCarbon, 0, 10, 0, 3},
    {"Starting food", &GameSettings::startingFood, 0, 10, 0, 3},
    {"Starting goods", &GameSettings::startingGoods, 0, 10, 0, 3},
}};

inline bool validGameSettings(const GameSettings& settings)
{
    if (settings.startingPlacementMode != StartingPlacementMode::Classic
        && settings.startingPlacementMode != StartingPlacementMode::FillEvenly
        && settings.startingPlacementMode != StartingPlacementMode::CustomRounds) return false;
    if (settings.customStartingPlacementRounds < 1
        || settings.customStartingPlacementRounds > maxCustomStartingPlacementRounds) return false;
    for (const auto& spec : gameSettingSpecs)
        if (settings.*(spec.value) < spec.minimum || settings.*(spec.value) > spec.maximum)
            return false;
    return true;
}
