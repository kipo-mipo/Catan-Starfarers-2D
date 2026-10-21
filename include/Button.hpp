#pragma once

#include <SDL3/SDL.h>

#include <string>

struct ButtonColors
{
    SDL_Color normal{60, 80, 110, 255};
    SDL_Color hover{90, 130, 180, 255};
    SDL_Color text{255, 255, 255, 255};
};

class Button
{
public:
    Button(SDL_FRect bounds, std::string text, ButtonColors colors = {});

    void setBounds(SDL_FRect bounds);
    void setPosition(float x, float y);
    void setSize(float width, float height);
    void setColors(ButtonColors colors);
    // Single-line ASCII text, drawn with SDL's built-in bitmap font.
    void setText(std::string text);
    void setVisible(bool visible);
    bool isVisible() const { return visible; }

    bool isHovered() const;
    // Mouse coordinates must be in renderer coordinates. Returns true only
    // when a left-button press starts here and is released inside the button.
    bool handleEvent(const SDL_Event& event);
    void render(SDL_Renderer* renderer) const;

private:
    bool contains(float x, float y) const;

    SDL_FRect bounds;
    std::string text;
    ButtonColors colors;
    bool hovered = false;
    bool pressed = false;
    bool visible = true;
};
