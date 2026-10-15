#pragma once

#include <SDL3/SDL.h>

struct SliderColors
{
    SDL_Color track{60, 70, 90, 255};
    SDL_Color fill{90, 130, 180, 255};
    SDL_Color thumb{200, 220, 250, 255};
    SDL_Color hover{255, 255, 255, 255};
};

// Integer slider. Values snap to minimum + N * increment; maximum is also
// reachable when the range is not evenly divisible by the increment.
class Slider
{
public:
    Slider(SDL_FRect bounds, int minimum, int maximum, int increment = 1,
           SliderColors colors = {});

    void setBounds(SDL_FRect bounds);
    void setPosition(float x, float y);
    void setSize(float width, float height);
    void setColors(SliderColors colors);
    void setValue(int value);
    int value() const;
    bool isHovered() const;
    bool isDragging() const { return dragging; }
    void cancelInteraction();
    // Use renderer coordinates, as with Button. True means the value changed.
    bool handleEvent(const SDL_Event& event);
    void render(SDL_Renderer* renderer) const;

private:
    bool contains(float x, float y) const;
    float thumbWidth() const;
    bool updateFromMouse(float x);
    int snappedValue(double value) const;

    SDL_FRect bounds;
    int minimum;
    int maximum;
    int increment;
    int currentValue;
    SliderColors colors;
    bool hovered = false;
    bool dragging = false;
};
