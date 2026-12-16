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
    SDL_FRect rect() const { return bounds; }
    SDL_FPoint center() const { return {bounds.x + bounds.w/2, bounds.y + bounds.h/2}; }
    void setPrimary(bool value = true) { primary = value; }
    void setSelected(bool value) { selected = value; }
    void setText(std::string text);
    void setVisible(bool visible);
    bool isVisible() const { return visible; }

    bool isHovered() const;
    // Mouse coordinates must be in renderer coordinates. Returns true only
    // when a left-button press starts here and is released inside the button.
    bool handleEvent(const SDL_Event& event);
    void render(SDL_Renderer* renderer) const;

    bool contains(float x, float y) const;

private:
    SDL_FRect bounds;
    std::string text;
    ButtonColors colors;
    bool hovered = false;
    bool pressed = false;
    bool primary = false;
    bool selected = false;
    bool visible = true;
};
