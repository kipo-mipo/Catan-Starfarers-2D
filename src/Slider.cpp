#include "Slider.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

Slider::Slider(SDL_FRect bounds, int minimum, int maximum, int increment, SliderColors colors)
    : bounds(bounds), minimum(minimum), maximum(maximum), increment(increment),
      currentValue(minimum), colors(colors)
{
    if (minimum > maximum || increment <= 0)
        throw std::invalid_argument("Slider requires minimum <= maximum and a positive increment");
}

void Slider::setBounds(SDL_FRect newBounds) { bounds = newBounds; cancelInteraction(); }
void Slider::setPosition(float x, float y) { setBounds({x, y, bounds.w, bounds.h}); }
void Slider::setSize(float width, float height) { setBounds({bounds.x, bounds.y, width, height}); }
void Slider::setColors(SliderColors newColors) { colors = newColors; }
void Slider::setValue(int newValue) { currentValue = snappedValue(newValue); }
int Slider::value() const { return currentValue; }
bool Slider::isHovered() const { return hovered; }
void Slider::cancelInteraction() { hovered = false; dragging = false; }

int Slider::snappedValue(double value) const
{
    const double clamped = std::clamp(value, static_cast<double>(minimum), static_cast<double>(maximum));
    const double step = std::round((clamped - minimum) / increment);
    const double snapped = std::min(static_cast<double>(maximum), minimum + step * increment);
    return static_cast<int>((maximum - clamped < std::abs(snapped - clamped)) ? maximum : snapped);
}

bool Slider::contains(float x, float y) const
{
    return bounds.w > 0 && bounds.h > 0 && x >= bounds.x && x < bounds.x + bounds.w
        && y >= bounds.y && y < bounds.y + bounds.h;
}

float Slider::thumbWidth() const { return std::min(bounds.w, std::min(16.0f, bounds.h)); }

bool Slider::updateFromMouse(float x)
{
    const float travel = bounds.w - thumbWidth();
    if (travel <= 0 || bounds.h <= 0) return false;
    const double fraction = std::clamp((x - bounds.x - thumbWidth() / 2) / travel, 0.0f, 1.0f);
    const int previous = currentValue;
    currentValue = snappedValue(minimum + fraction * (static_cast<double>(maximum) - minimum));
    return previous != currentValue;
}

bool Slider::handleEvent(const SDL_Event& event)
{
    switch (event.type)
    {
    case SDL_EVENT_MOUSE_MOTION:
        hovered = contains(event.motion.x, event.motion.y);
        return dragging && updateFromMouse(event.motion.x);
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT)
        {
            hovered = contains(event.button.x, event.button.y);
            dragging = hovered;
            return dragging && updateFromMouse(event.button.x);
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT)
        {
            const bool changed = dragging && updateFromMouse(event.button.x);
            dragging = false;
            hovered = contains(event.button.x, event.button.y);
            return changed;
        }
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        cancelInteraction();
        break;
    default:
        break;
    }
    return false;
}

void Slider::render(SDL_Renderer* renderer) const
{
    if (bounds.w <= 0 || bounds.h <= 0) return;
    SDL_Color previous;
    SDL_BlendMode blend;
    SDL_GetRenderDrawColor(renderer, &previous.r, &previous.g, &previous.b, &previous.a);
    SDL_GetRenderDrawBlendMode(renderer, &blend);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const auto fillRect = [renderer](SDL_FRect rect, SDL_Color color) {
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
        SDL_RenderFillRect(renderer, &rect);
    };
    const float width = thumbWidth();
    const float fraction = maximum == minimum ? 0.0f : static_cast<float>(
        (static_cast<double>(currentValue) - minimum) / (static_cast<double>(maximum) - minimum));
    const float center = bounds.x + width / 2 + fraction * (bounds.w - width);
    const float trackHeight = std::min(6.0f, bounds.h);
    const float trackY = bounds.y + (bounds.h - trackHeight) / 2;
    fillRect({bounds.x, trackY, bounds.w, trackHeight}, colors.track);
    fillRect({bounds.x, trackY, center - bounds.x, trackHeight}, colors.fill);
    fillRect({center - width / 2, bounds.y, width, bounds.h},
             hovered || dragging ? colors.hover : colors.thumb);
    SDL_SetRenderDrawColor(renderer, previous.r, previous.g, previous.b, previous.a);
    SDL_SetRenderDrawBlendMode(renderer, blend);
}
