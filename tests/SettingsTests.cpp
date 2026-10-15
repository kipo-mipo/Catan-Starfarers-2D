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
    check(!panel.isOpen(), "Menu starts closed");
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 919, 160));
    check(panel.settings() == GameSettings{}, "Closed menu ignores input");
    panel.open();
    const auto wheel = [&](float amount, float x = 500, float y = 400) {
        SDL_Event event{}; event.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.y = amount; event.wheel.mouse_x = x; event.wheel.mouse_y = y;
        panel.handleEvent(event);
    };
    const auto click = [&](float x, float y) {
        panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
    };
    wheel(-100, 50, 50);
    check(panel.scrollOffset() == 0, "Wheel outside the menu is ignored");
    wheel(-100);
    check(panel.scrollOffset() == 540, "Scroll clamps to content bottom");
    wheel(100);
    check(panel.scrollOffset() == 0, "Scroll clamps to content top");
    click(800, 247);
    check(panel.settings().startingPlacementMode == StartingPlacementMode::CustomRounds, "Select custom mode");
    click(860, 300);
    check(panel.settings().customStartingPlacementRounds == 4, "Increment custom rounds by one");
    click(670, 300);
    check(panel.settings().customStartingPlacementRounds == 3, "Decrement custom rounds by one");
    click(550, 247);
    check(panel.settings().startingPlacementMode == StartingPlacementMode::FillEvenly, "Select fill mode");
    click(860, 300);
    check(panel.settings().customStartingPlacementRounds == 3, "Hidden custom control ignores clicks");
    click(350, 247);
    const std::array<float, 9> offsets{30, 580, 630, 680, 770, 820, 870, 920, 970};
    for (std::size_t i = 0; i < gameSettingSpecs.size(); ++i)
    {
        const auto& spec = gameSettingSpecs[i];
        wheel(100);
        wheel(-offsets[i] / 42);
        const float y = 130 + offsets[i] - panel.scrollOffset();
        click(919, y);
        check(panel.settings().*(spec.value) == spec.maximum, "Each row must edit the correct setting to its cap");
        click(651, y);
        check(panel.settings().*(spec.value) == spec.minimum, "Each row must reach its minimum");
    }
    wheel(100);
    const auto beforeHidden = panel.settings();
    click(919, 700); // First equipment slider lies below the content clip.
    check(panel.settings() == beforeHidden, "Offscreen controls never receive clicks");
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 750, 160));
    wheel(-5);
    check(panel.scrollOffset() == 0, "Wheel cannot scroll an active slider drag");
    panel.setSettings(panel.settings()); // Game synchronizes values every frame.
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 919, 160));
    check(panel.settings().victoryPointsToWin == 25, "Value synchronization preserves drag");
    panel.handleEvent(lost);
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 651, 160));
    check(panel.settings().victoryPointsToWin == 25, "Focus loss cancels menu drag");
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 750, 160));
    panel.cancelInteraction();
    const auto canceled = panel.settings();
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 919, 160));
    check(panel.settings() == canceled, "Hiding the panel must cancel a drag");
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 750, 160));
    SDL_Event escape{}; escape.type = SDL_EVENT_KEY_DOWN; escape.key.key = SDLK_ESCAPE;
    panel.handleEvent(escape);
    check(!panel.isOpen(), "Escape closes menu");
    panel.open();
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 919, 160));
    check(panel.settings() == canceled, "Reopening preserves values and cancels old drag");
    click(950, 90);
    check(!panel.isOpen(), "Close button closes menu");
    panel.open();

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
    SDL_RenderPresent(renderer);
    int labelPixels = 0;
    for (int y = 235; y < 260; ++y)
        for (int x = 330; x < 460; ++x)
        {
            SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
            if (r == 255 && g == 255 && b == 255) ++labelPixels;
        }
    check(labelPixels > 50, "Scaled mode button text remains visible inside the content clip");
    SDL_ReadSurfacePixel(surface, 700, 620, &r, &g, &b, &a);
    check(r == 38 && g == 42 && b == 56, "Content is clipped above footer");
    SDL_Rect priorClip{270, 110, 730, 510};
    SDL_SetRenderClipRect(renderer, &priorClip);
    panel.render(renderer);
    SDL_Rect restoredClip{}; SDL_GetRenderClipRect(renderer, &restoredClip);
    check(SDL_RenderClipEnabled(renderer) && SDL_RectsEqual(&priorClip, &restoredClip), "Menu preserves caller clip");
    SDL_SetRenderClipRect(renderer, nullptr);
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
