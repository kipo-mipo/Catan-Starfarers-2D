#include "GameRules.hpp"
#include "SettingsPanel.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

void check(bool condition, const char* message)
{
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

SDL_Event mouse(Uint32 type, float x, float y, Uint8 button = SDL_BUTTON_LEFT)
{
    SDL_Event event{};
    event.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) { event.motion.x = x; event.motion.y = y; }
    else { event.button.x = x; event.button.y = y; event.button.button = button; }
    return event;
}

int main(int argc, char** argv)
{
    Slider slider({20, 30, 216, 24}, 5, 25, 2);
    check(slider.value() == 5, "Slider should start at its minimum");
    slider.setValue(100);
    check(slider.value() == 25, "Set value should clamp at maximum");
    slider.setValue(-10);
    check(slider.value() == 5, "Set value should clamp at minimum");
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 128, 40));
    check(slider.value() == 15, "Track click should choose the nearest increment");
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 1000, 40));
    check(slider.value() == 25, "Dragging past right edge should clamp");
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_UP, -100, 40));
    check(slider.value() == 5, "Release past left edge should clamp and end drag");
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 128, 40));
    check(slider.value() == 5, "Motion without a drag must not change value");
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 128, 40, SDL_BUTTON_RIGHT));
    check(slider.value() == 5, "Right click must not change value");
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 0, 0));
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 128, 40));
    check(slider.value() == 5, "Dragging must begin inside the slider");
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 128, 40));
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    slider.handleEvent(lost);
    slider.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 1000, 40));
    check(slider.value() == 15 && !slider.isHovered(), "Focus loss must cancel dragging");
    slider.setSize(0, 24);
    check(!slider.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 20, 40)), "Zero width must not interact");
    Slider fixed({0, 0, 100, 20}, 7, 7);
    fixed.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 50, 10));
    check(fixed.value() == 7, "Fixed range must remain stable");
    Slider uneven({0, 0, 100, 20}, 0, 5, 2);
    uneven.setValue(3);
    check(uneven.value() == 4, "Values should snap to increment");
    uneven.setValue(5);
    check(uneven.value() == 5, "Uneven range must still reach maximum");
    bool threw = false;
    try { Slider invalid({0, 0, 100, 20}, 0, 10, 0); }
    catch (const std::invalid_argument&) { threw = true; }
    check(threw, "Zero increment must be rejected");
    threw = false;
    try { Slider invalid({0, 0, 100, 20}, 10, 0); }
    catch (const std::invalid_argument&) { threw = true; }
    check(threw, "Reversed range must be rejected");

    SettingsPanel panel;
    check(panel.settings() == GameSettings{}, "Panel must show standard defaults");
    for (std::size_t i = 0; i < gameSettingSpecs.size(); ++i)
    {
        const auto& spec = gameSettingSpecs[i];
        const float y = 303 + static_cast<float>(i) * 42;
        panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 1141, y));
        panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_UP, 1141, y));
        check(panel.settings().*(spec.value) == spec.maximum, "Each row must edit the correct setting to its cap");
        panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 873, y));
        panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_UP, 873, y));
        check(panel.settings().*(spec.value) == spec.minimum, "Each row must reach its minimum");
    }
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 1000, 303));
    panel.cancelInteraction();
    const auto canceled = panel.settings();
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 1141, 303));
    check(panel.settings() == canceled, "Hiding the panel must cancel a drag");

    GameSettings chosen;
    chosen.victoryPointsToWin = 20;
    chosen.startingCannons = 6;
    chosen.startingBoosters = 4;
    chosen.startingFreightPods = 5;
    chosen.startingOre = 10;
    chosen.startingFuel = 9;
    chosen.startingCarbon = 8;
    chosen.startingFood = 7;
    chosen.startingGoods = 6;
    GameRules rules(chosen);
    chosen.victoryPointsToWin = 10;
    check(rules.settings().victoryPointsToWin == 20, "Rules must retain a finalized settings copy");
    Player player("Test", {1, 2, 3});
    rules.setupPlayer(player);
    check(player.getShipUpgrades(ShipUpgrade::Cannon) == 6
        && player.getShipUpgrades(ShipUpgrade::Booster) == 4
        && player.getShipUpgrades(ShipUpgrade::Freightpod) == 5, "Apply all starting upgrades");
    check(player.getResourceCards(ResourceCard::Ore) == 10
        && player.getResourceCards(ResourceCard::Fuel) == 9
        && player.getResourceCards(ResourceCard::Carbon) == 8
        && player.getResourceCards(ResourceCard::Food) == 7
        && player.getResourceCards(ResourceCard::Goods) == 6, "Apply all starting resources");
    rules.setupPlayer(player);
    check(player.getResourceCards(ResourceCard::Ore) == 10, "Setup must not duplicate inventory");
    check(player.getBonusVictoryPoints() == 0 && !rules.hasWon(player), "Fresh players must have initialized scores");
    for (const auto& spec : gameSettingSpecs)
    {
        auto invalid = chosen;
        invalid.*(spec.value) = spec.maximum + 1;
        threw = false;
        try { GameRules badRules(invalid); }
        catch (const std::invalid_argument&) { threw = true; }
        check(threw, "Rules must reject settings outside hard caps");
        invalid.*(spec.value) = spec.minimum - 1;
        check(!validGameSettings(invalid), "Every lower hard cap must be validated");
    }
    GameRules defaults;
    defaults.setupPlayer(player);
    check(player.getResourceCards(ResourceCard::Ore) == 0
        && player.getShipUpgrades(ShipUpgrade::Cannon) == 0, "New match defaults must replace old inventories");

    SDL_Surface* surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    check(surface != nullptr, "Create panel render surface");
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    check(renderer != nullptr, "Create panel renderer");
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    SDL_RenderClear(renderer);
    panel.setSettings(GameSettings{});
    panel.render(renderer);
    Uint8 r, g, b, a;
    SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
    check(r == 30 && g == 30 && b == 40, "Panel must preserve renderer draw color");
    slider.setBounds({20, 30, 216, 24});
    slider.setValue(5);
    slider.setColors({{10, 20, 30, 255}, {40, 50, 60, 255}, {70, 80, 90, 255}, {100, 110, 120, 255}});
    slider.render(renderer);
    SDL_RenderPresent(renderer);
    SDL_ReadSurfacePixel(surface, 100, 42, &r, &g, &b, &a);
    check(r == 10 && g == 20 && b == 30, "Slider track must use configured color");
    SDL_ReadSurfacePixel(surface, 22, 32, &r, &g, &b, &a);
    check(r == 70 && g == 80 && b == 90, "Slider thumb must use configured color");
    if (argc > 1) check(SDL_SaveBMP(surface, argv[1]), "Save settings panel preview");
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
    std::cout << "Settings, slider, and game rules checks passed\n";
}
