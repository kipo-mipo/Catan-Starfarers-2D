#pragma once

#include "GameSettings.hpp"
#include "Slider.hpp"

#include <vector>

// Game decides whether this host-only panel is visible and interactive.
class SettingsPanel
{
public:
    SettingsPanel();
    void setSettings(const GameSettings& settings);
    const GameSettings& settings() const;
    void cancelInteraction();
    bool handleEvent(const SDL_Event& event);
    void render(SDL_Renderer* renderer) const;

private:
    GameSettings currentSettings;
    std::vector<Slider> sliders;
};
