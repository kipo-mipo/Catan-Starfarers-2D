#include "SettingsPanel.hpp"

#include <algorithm>
#include <string>

namespace
{
constexpr SDL_FRect menu{260, 60, 760, 600};
constexpr SDL_Rect viewport{280, 120, 700, 490};
constexpr float contentHeight = 1030;
constexpr std::array<float, 9> rowOffsets{30, 580, 630, 680, 770, 820, 870, 920, 970};
bool contains(float x, float y, SDL_FRect rect)
{
    return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}
bool inViewport(float x, float y) { return contains(x, y, {280, 120, 700, 490}); }
void cancelButton(Button& button)
{
    SDL_Event lost{};
    lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    button.handleEvent(lost);
}
}

SettingsPanel::SettingsPanel()
{
    for (const auto& spec : gameSettingSpecs)
        sliders.emplace_back(SDL_FRect{0, 0, 270, 22}, spec.minimum, spec.maximum, 1);
    for (auto mode : {StartingPlacementMode::Classic, StartingPlacementMode::FillEvenly, StartingPlacementMode::CustomRounds})
        modes.emplace_back(SDL_FRect{0, 0, 210, 32}, startingPlacementModeName(mode));
    layoutControls();
    setSettings(currentSettings);
}

void SettingsPanel::layoutControls()
{
    for (std::size_t i = 0; i < sliders.size(); ++i)
        sliders[i].setPosition(650, viewport.y + rowOffsets[i] - scroll);
    for (std::size_t i = 0; i < modes.size(); ++i)
        modes[i].setPosition(290 + static_cast<float>(i) * 225, viewport.y + 112 - scroll);
    decrement.setPosition(650, viewport.y + 164 - scroll);
    increment.setPosition(840, viewport.y + 164 - scroll);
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
void SettingsPanel::open() { cancelInteraction(); opened = true; }
void SettingsPanel::close() { cancelInteraction(); opened = false; }
void SettingsPanel::cancelInteraction()
{
    for (auto& slider : sliders) slider.cancelInteraction();
    for (auto& mode : modes) cancelButton(mode);
    cancelButton(decrement); cancelButton(increment); cancelButton(closeButton);
}

bool SettingsPanel::handleEvent(const SDL_Event& event)
{
    if (!opened) return false;
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE)
    { cancelInteraction(); return false; }
    if ((event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) || closeButton.handleEvent(event))
    { close(); return false; }
    if (event.type == SDL_EVENT_MOUSE_WHEEL)
    {
        const bool dragging = std::any_of(sliders.begin(), sliders.end(), [](const auto& s) { return s.isDragging(); });
        if (!dragging && contains(event.wheel.mouse_x, event.wheel.mouse_y, menu))
        {
            const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
            const float next = std::clamp(scroll - event.wheel.y * direction * 42, 0.0f, contentHeight - viewport.h);
            if (next != scroll) { cancelInteraction(); scroll = next; layoutControls(); }
        }
        return false;
    }
    bool inside = false;
    if (event.type == SDL_EVENT_MOUSE_MOTION) inside = inViewport(event.motion.x, event.motion.y);
    else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP)
        inside = inViewport(event.button.x, event.button.y);
    bool changed = false;
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        // A drag may finish outside the viewport. A new press may never start there.
        if (inside || (sliders[i].isDragging() && event.type != SDL_EVENT_MOUSE_BUTTON_DOWN))
        {
            if (sliders[i].handleEvent(event))
            {
                currentSettings.*(gameSettingSpecs[i].value) = sliders[i].value();
                changed = true;
            }
        }
        else sliders[i].cancelInteraction();
    }
    if (!inside)
    {
        for (auto& mode : modes) cancelButton(mode);
        cancelButton(decrement); cancelButton(increment);
        return changed;
    }
    for (std::size_t i = 0; i < modes.size(); ++i)
        if (modes[i].handleEvent(event))
        {
            currentSettings.startingPlacementMode = static_cast<StartingPlacementMode>(i);
            changed = true;
        }
    if (currentSettings.startingPlacementMode == StartingPlacementMode::CustomRounds)
    {
        const int delta = (increment.handleEvent(event) ? 1 : 0) - (decrement.handleEvent(event) ? 1 : 0);
        const int next = std::clamp(currentSettings.customStartingPlacementRounds + delta, 1, maxCustomStartingPlacementRounds);
        changed = changed || next != currentSettings.customStartingPlacementRounds;
        currentSettings.customStartingPlacementRounds = next;
    }
    else { cancelButton(decrement); cancelButton(increment); }
    return changed;
}

void SettingsPanel::render(SDL_Renderer* renderer) const
{
    if (!opened) return;
    SDL_Color previous;
    SDL_BlendMode previousBlend;
    SDL_GetRenderDrawColor(renderer, &previous.r, &previous.g, &previous.b, &previous.a);
    SDL_GetRenderDrawBlendMode(renderer, &previousBlend);
    const bool hadClip = SDL_RenderClipEnabled(renderer);
    SDL_Rect previousClip;
    SDL_GetRenderClipRect(renderer, &previousClip);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
    const SDL_FRect shade{0, 0, 1280, 720};
    SDL_RenderFillRect(renderer, &shade);
    SDL_SetRenderDrawColor(renderer, 38, 42, 56, 255);
    SDL_RenderFillRect(renderer, &menu);
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    SDL_RenderDebugText(renderer, 280, 84, "MATCH SETTINGS | HOST ONLY");
    SDL_RenderDebugText(renderer, 280, 636, "Wheel to scroll | Drag sliders | Escape to close");
    closeButton.render(renderer);
    SDL_Rect clip = viewport;
    if (hadClip) SDL_GetRectIntersection(&viewport, &previousClip, &clip);
    SDL_SetRenderClipRect(renderer, &clip);
    const auto text = [&](float offset, const std::string& value, SDL_Color color = {240, 240, 250, 255}) {
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
        // Bounded wrapping keeps diagnostics inside the content area.
        for (std::size_t pos = 0; pos < value.size(); pos += 82)
            SDL_RenderDebugText(renderer, 290, viewport.y + offset - scroll + static_cast<float>(pos / 82) * 16,
                value.substr(pos, 82).c_str());
    };
    text(4, "GAME RULES");
    text(90, "Starting colony placement mode");
    for (std::size_t i = 0; i < modes.size(); ++i)
    {
        modes[i].render(renderer);
        if (static_cast<int>(currentSettings.startingPlacementMode) == static_cast<int>(i))
        {
            SDL_SetRenderDrawColor(renderer, 110, 230, 170, 255);
            const SDL_FRect selected{288 + static_cast<float>(i) * 225, viewport.y + 110 - scroll, 214, 36};
            SDL_RenderRect(renderer, &selected);
        }
    }
    if (currentSettings.startingPlacementMode == StartingPlacementMode::CustomRounds)
    {
        text(173, "Custom rounds per player");
        decrement.render(renderer); increment.render(renderer);
        SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
        SDL_RenderDebugText(renderer, 725, viewport.y + 173 - scroll,
            std::to_string(currentSettings.customStartingPlacementRounds).c_str());
    }
    else text(173, "Select Custom Rounds to edit the round count.", {155, 170, 190, 255});
    text(222, "STARTING COLONY SETUP");
    if (!preview) text(250, "Calculation unavailable: select a board.", {255, 170, 155, 255});
    else
    {
        const auto& p = *preview;
        text(246, std::string("Mode: ") + startingPlacementModeName(p.mode));
        text(266, "Starting sectors: " + std::to_string(p.startingSectorCount)
            + " | Available colony sites: " + std::to_string(p.sites.size()));
        text(286, "Connected players: " + std::to_string(p.playerCount));
        if (p.valid)
        {
            text(310, "Rounds/player: " + std::to_string(p.roundsPerPlayer) + " | Total placements: "
                + std::to_string(p.totalPlacements) + " | Unused sites: " + std::to_string(p.unusedSites));
            text(340, "After spaceport upgrade and starting fame (preview):");
            text(360, std::to_string(p.roundsPerPlayer - 1) + " colonies + 1 spaceport per player");
            text(380, "Estimated starting victory points: " + std::to_string(p.projectedStartingVictoryPoints));
            text(410, "Configuration valid.", {110, 230, 170, 255});
            float y = 438;
            for (const auto& warning : p.warnings) { text(y, warning, {255, 210, 120, 255}); y += 40; }
        }
        else text(316, p.error, {255, 170, 155, 255});
    }
    text(550, "STARTING EQUIPMENT");
    text(740, "STARTING RESOURCES");
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        const auto& spec = gameSettingSpecs[i];
        const float y = rowOffsets[i];
        const int value = currentSettings.*spec.value;
        const bool recommended = value >= spec.recommendedMinimum && value <= spec.recommendedMaximum;
        text(y, std::string(spec.label) + ": " + std::to_string(value),
            recommended ? SDL_Color{240, 240, 250, 255} : SDL_Color{255, 210, 120, 255});
        text(y + 24, "Range " + std::to_string(spec.minimum) + "-" + std::to_string(spec.maximum)
            + " | Recommended " + std::to_string(spec.recommendedMinimum) + "-" + std::to_string(spec.recommendedMaximum),
            {155, 170, 190, 255});
        sliders[i].render(renderer);
    }
    SDL_SetRenderClipRect(renderer, hadClip ? &previousClip : nullptr);
    SDL_SetRenderDrawColor(renderer, 90, 130, 180, 255);
    const float thumbHeight = viewport.h * viewport.h / contentHeight;
    const SDL_FRect thumb{992, viewport.y + scroll / (contentHeight - viewport.h) * (viewport.h - thumbHeight), 8, thumbHeight};
    SDL_RenderFillRect(renderer, &thumb);
    SDL_SetRenderDrawColor(renderer, previous.r, previous.g, previous.b, previous.a);
    SDL_SetRenderDrawBlendMode(renderer, previousBlend);
}
