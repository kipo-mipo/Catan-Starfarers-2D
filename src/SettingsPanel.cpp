#include "SettingsPanel.hpp"

#include <string>

namespace
{
constexpr float panelX = 620;
constexpr float rowY = 190;
constexpr float rowHeight = 52;
}

SettingsPanel::SettingsPanel()
{
    for (std::size_t i = 0; i < gameSettingSpecs.size(); ++i)
    {
        const auto& spec = gameSettingSpecs[i];
        sliders.emplace_back(SDL_FRect{panelX + 252, rowY + static_cast<float>(i) * rowHeight + 8, 270, 22},
                             spec.minimum, spec.maximum, 1);
    }
    setSettings(currentSettings);
}

void SettingsPanel::setSettings(const GameSettings& settings)
{
    currentSettings = settings;
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        sliders[i].setValue(settings.*(gameSettingSpecs[i].value));
        currentSettings.*(gameSettingSpecs[i].value) = sliders[i].value();
    }
}

const GameSettings& SettingsPanel::settings() const { return currentSettings; }

void SettingsPanel::cancelInteraction()
{
    for (auto& slider : sliders) slider.cancelInteraction();
}

bool SettingsPanel::handleEvent(const SDL_Event& event)
{
    bool changed = false;
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        if (sliders[i].handleEvent(event))
        {
            currentSettings.*(gameSettingSpecs[i].value) = sliders[i].value();
            changed = true;
        }
    }
    return changed;
}

void SettingsPanel::render(SDL_Renderer* renderer) const
{
    SDL_Color previous;
    SDL_GetRenderDrawColor(renderer, &previous.r, &previous.g, &previous.b, &previous.a);
    const SDL_FRect background{panelX, 120, 600, 568};
    SDL_SetRenderDrawColor(renderer, 38, 42, 56, 255);
    SDL_RenderFillRect(renderer, &background);
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    SDL_RenderDebugText(renderer, panelX + 20, 140, "MATCH SETTINGS  |  HOST ONLY");
    SDL_RenderDebugText(renderer, panelX + 20, 162, "Drag or click a slider. All values use steps of 1.");
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        const auto& spec = gameSettingSpecs[i];
        const float y = rowY + static_cast<float>(i) * rowHeight;
        const int value = currentSettings.*(spec.value);
        SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
        SDL_RenderDebugText(renderer, panelX + 20, y, spec.label);
        const std::string recommended = "Recommended: " + std::to_string(spec.recommendedMinimum)
            + "-" + std::to_string(spec.recommendedMaximum);
        SDL_SetRenderDrawColor(renderer, 155, 170, 190, 255);
        SDL_RenderDebugText(renderer, panelX + 20, y + 17, recommended.c_str());
        SDL_RenderDebugText(renderer, panelX + 252, y + 34, std::to_string(spec.minimum).c_str());
        SDL_RenderDebugText(renderer, panelX + 506, y + 34, std::to_string(spec.maximum).c_str());
        if (value < spec.recommendedMinimum || value > spec.recommendedMaximum)
            SDL_SetRenderDrawColor(renderer, 255, 200, 110, 255);
        else
            SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
        SDL_RenderDebugText(renderer, panelX + 548, y + 15, std::to_string(value).c_str());
        sliders[i].render(renderer);
    }
    SDL_SetRenderDrawColor(renderer, 155, 170, 190, 255);
    SDL_RenderDebugText(renderer, panelX + 20, 664, "Applies to every player when the host starts the match.");
    SDL_SetRenderDrawColor(renderer, previous.r, previous.g, previous.b, previous.a);
}
