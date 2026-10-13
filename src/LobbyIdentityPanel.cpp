#include "LobbyIdentityPanel.hpp"
#include "LanLobby.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace
{
constexpr SDL_FRect nameBounds{80, 188, 480, 36};
constexpr float wheelX = 170, wheelY = 318, radius = 65;
constexpr float tau = 2 * std::numbers::pi_v<float>;

PlayerColor hsv(float hue, float saturation, float value)
{
    const float sector = hue * 6;
    const float chroma = value * saturation;
    const float x = chroma * (1 - std::abs(std::fmod(sector, 2.0f) - 1));
    const float m = value - chroma;
    const std::array<std::array<float, 3>, 6> rgb{{
        {chroma, x, 0}, {x, chroma, 0}, {0, chroma, x},
        {0, x, chroma}, {x, 0, chroma}, {chroma, 0, x}}};
    const auto& channels = rgb[static_cast<int>(sector) % 6];
    return {static_cast<Uint8>(std::round((channels[0] + m) * 255)),
            static_cast<Uint8>(std::round((channels[1] + m) * 255)),
            static_cast<Uint8>(std::round((channels[2] + m) * 255))};
}
bool insideName(float x, float y)
{
    return x >= nameBounds.x && x < nameBounds.x + nameBounds.w
        && y >= nameBounds.y && y < nameBounds.y + nameBounds.h;
}
}

std::string LobbyIdentityPanel::name() const
{
    return draftName.find_first_not_of(' ') == std::string::npos ? "Player" : draftName;
}

PlayerColor LobbyIdentityPanel::color() const
{
    return hsv(hue, saturation, 1.0f);
}

void LobbyIdentityPanel::focusName(bool focused, SDL_Window* window)
{
    if (focused == nameFocused) return;
    nameFocused = focused;
    selectAll = focused;
    if (!window) return;
    if (focused) SDL_StartTextInput(window);
    else SDL_StopTextInput(window);
}

void LobbyIdentityPanel::cancelInteraction(SDL_Window* window)
{
    focusName(false, window);
    draggingWheel = false;
}

void LobbyIdentityPanel::insertText(const char* text)
{
    // SDL's current debug font supports ASCII. Ignore unsupported/control characters.
    std::string accepted;
    if (text)
        for (const unsigned char c : std::string(text))
            if (c >= 32 && c <= 126) accepted += static_cast<char>(c);
    if (accepted.empty()) return;
    if (selectAll) { draftName.clear(); cursor = 0; selectAll = false; }
    accepted.resize(std::min(accepted.size(), LanLobby::maxNameLength - draftName.size()));
    draftName.insert(cursor, accepted);
    cursor += accepted.size();
}

void LobbyIdentityPanel::pickColor(float x, float y)
{
    const float dx = x - wheelX, dy = y - wheelY;
    saturation = std::min(std::hypot(dx, dy) / radius, 1.0f);
    if (saturation > 0) hue = std::fmod(std::atan2(dy, dx) / tau + 1, 1.0f);
}

bool LobbyIdentityPanel::handleEvent(const SDL_Event& event, SDL_Window* window)
{
    const auto previousName = name();
    const auto previousColor = color();
    switch (event.type)
    {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT)
        {
            const bool wasFocused = nameFocused;
            focusName(insideName(event.button.x, event.button.y), window);
            if (nameFocused && wasFocused)
            {
                cursor = std::min(draftName.size(), static_cast<std::size_t>(
                    std::max(0.0f, std::round((event.button.x - nameBounds.x - 10) / 8))));
                selectAll = false;
            }
            draggingWheel = std::hypot(event.button.x - wheelX, event.button.y - wheelY) <= radius;
            if (draggingWheel) pickColor(event.button.x, event.button.y);
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (draggingWheel) pickColor(event.motion.x, event.motion.y);
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT)
        {
            if (draggingWheel) pickColor(event.button.x, event.button.y);
            draggingWheel = false;
        }
        break;
    case SDL_EVENT_TEXT_INPUT:
        if (nameFocused) insertText(event.text.text);
        break;
    case SDL_EVENT_KEY_DOWN:
        if (!nameFocused) break;
        if ((event.key.mod & SDL_KMOD_CTRL) && event.key.key == SDLK_A) selectAll = true;
        else if ((event.key.mod & SDL_KMOD_CTRL) && event.key.key == SDLK_V)
        {
            char* text = SDL_GetClipboardText();
            insertText(text);
            SDL_free(text);
        }
        else if (event.key.key == SDLK_BACKSPACE || event.key.key == SDLK_DELETE)
        {
            if (selectAll) { draftName.clear(); cursor = 0; selectAll = false; }
            else if (event.key.key == SDLK_BACKSPACE && cursor > 0) draftName.erase(--cursor, 1);
            else if (event.key.key == SDLK_DELETE && cursor < draftName.size()) draftName.erase(cursor, 1);
        }
        else if (event.key.key == SDLK_LEFT || event.key.key == SDLK_RIGHT
            || event.key.key == SDLK_HOME || event.key.key == SDLK_END)
        {
            if (event.key.key == SDLK_HOME) cursor = 0;
            else if (event.key.key == SDLK_END) cursor = draftName.size();
            else if (event.key.key == SDLK_LEFT) cursor = cursor > 0 ? cursor - 1 : 0;
            else cursor = std::min(cursor + 1, draftName.size());
            selectAll = false;
        }
        else if (event.key.key == SDLK_RETURN || event.key.key == SDLK_ESCAPE || event.key.key == SDLK_TAB)
            focusName(false, window);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        cancelInteraction(window);
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        draggingWheel = false;
        break;
    default: break;
    }
    return name() != previousName || color() != previousColor;
}

void LobbyIdentityPanel::render(SDL_Renderer* renderer) const
{
    SDL_Color previous;
    SDL_GetRenderDrawColor(renderer, &previous.r, &previous.g, &previous.b, &previous.a);
    SDL_SetRenderDrawColor(renderer, 220, 225, 240, 255);
    SDL_RenderDebugText(renderer, 80, 168, "YOUR NAME  |  up to 24 ASCII characters");
    SDL_SetRenderDrawColor(renderer, 45, 50, 65, 255);
    SDL_RenderFillRect(renderer, &nameBounds);
    SDL_SetRenderDrawColor(renderer, nameFocused ? 150 : 85, nameFocused ? 190 : 100, 220, 255);
    SDL_RenderRect(renderer, &nameBounds);
    if (nameFocused && selectAll)
    {
        const SDL_FRect selection{90, 198, static_cast<float>(draftName.size()) * 8, 16};
        SDL_SetRenderDrawColor(renderer, 60, 95, 145, 255);
        SDL_RenderFillRect(renderer, &selection);
    }
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    SDL_RenderDebugText(renderer, 90, 202, draftName.empty() ? "Player" : draftName.c_str());
    if (nameFocused && !selectAll && (SDL_GetTicks() / 500) % 2 == 0)
    {
        const float x = 90 + static_cast<float>(cursor) * 8;
        SDL_RenderLine(renderer, x, 198, x, 215);
    }
    SDL_RenderDebugText(renderer, 80, 240, "YOUR COLOR");

    constexpr int segments = 120;
    std::array<SDL_Vertex, segments * 3> vertices{};
    constexpr float value = 1.0f;
    const auto center = hsv(0, 0, value);
    for (int i = 0; i < segments; ++i)
    {
        auto& vertex = vertices[i * 3];
        vertex = {{wheelX, wheelY}, {center.r / 255.0f, center.g / 255.0f, center.b / 255.0f, 1}, {0, 0}};
        for (int j = 0; j < 2; ++j)
        {
            const float h = static_cast<float>(i + j) / segments;
            const auto c = hsv(h, 1, value);
            vertices[i * 3 + j + 1] = {{wheelX + radius * std::cos(h * tau), wheelY + radius * std::sin(h * tau)},
                {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1}, {0, 0}};
        }
    }
    SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), nullptr, 0);
    const float x = wheelX + radius * saturation * std::cos(hue * tau);
    const float y = wheelY + radius * saturation * std::sin(hue * tau);
    const SDL_FRect outer{x - 5, y - 5, 10, 10}, inner{x - 4, y - 4, 8, 8};
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderRect(renderer, &outer);
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_RenderRect(renderer, &inner);
    SDL_SetRenderDrawColor(renderer, previous.r, previous.g, previous.b, previous.a);
}
