#pragma once

#include "GameSettings.hpp"
#include "Slider.hpp"
#include "Button.hpp"
#include "StartingPlacement.hpp"

#include <optional>
#include <vector>

// Modal host menu. Game consumes every event routed here, including close events.
class SettingsPanel
{
public:
    SettingsPanel();
    void setSettings(const GameSettings& settings);
    const GameSettings& settings() const;
    void cancelInteraction();
    void open();
    void close();
    bool isOpen() const { return opened; }
    float scrollOffset() const { return scroll; }
    void setPreview(std::optional<StartingPlacementResult> plan) { preview = std::move(plan); }
    const std::optional<StartingPlacementResult>& placementPreview() const { return preview; }
    bool sliderAt(SDL_FPoint) const;
    bool handleEvent(const SDL_Event& event);
    void render(SDL_Renderer* renderer) const;

private:
    void layoutControls(); // Only when scrolling changes; setBounds cancels drags.
    GameSettings currentSettings;
    std::vector<Slider> sliders;
    std::vector<Button> modes;
    Button decrement{{0, 0, 48, 42}, "-"};
    Button increment{{0, 0, 48, 42}, "+"};
    Button closeButton{{900, 74, 100, 40}, "Close"};
    bool opened = false;
    float scroll = 0;
    std::optional<StartingPlacementResult> preview;
};
