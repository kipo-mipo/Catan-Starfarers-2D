#pragma once

#include "GameTypes.hpp"
#include <SDL3/SDL.h>

#include <string>

// Local name editing and a hue/saturation wheel at full brightness, with RGB output.
class LobbyIdentityPanel
{
public:
    void useCompactLayout() { nameBounds.y=104; nameBounds.h=56; }
    bool handleEvent(const SDL_Event& event, SDL_Window* window);
    void cancelInteraction(SDL_Window* window);
    void updateKeyboard(SDL_Window*,SDL_Renderer*) const;
    void render(SDL_Renderer* renderer) const;
    std::string name() const;
    PlayerColor color() const;

private:
    SDL_FRect nameBounds{80,188,480,46};
    void focusName(bool focused, SDL_Window* window);
    void insertText(const char* text);
    void pickColor(float x, float y);

    std::string draftName = "Player";
    std::size_t cursor = 6;
    bool nameFocused = false;
    bool selectAll = false;
    bool draggingWheel = false;
    float hue = 0;
    float saturation = 0;
};
