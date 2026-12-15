#include "Button.hpp"
#include "MatchUI.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

Button::Button(SDL_FRect bounds, std::string text, ButtonColors colors)
    : bounds(bounds), text(std::move(text)), colors(colors)
{
}

void Button::setBounds(SDL_FRect newBounds)
{
    // Layout may run every frame. An unchanged rectangle must preserve an
    // in-progress mouse press until the release arrives in a later frame.
    if (bounds.x == newBounds.x && bounds.y == newBounds.y
        && bounds.w == newBounds.w && bounds.h == newBounds.h) return;
    bounds = newBounds;
    hovered = false;
    pressed = false;
}

void Button::setPosition(float x, float y)
{
    setBounds({x, y, bounds.w, bounds.h});
}

void Button::setSize(float width, float height)
{
    setBounds({bounds.x, bounds.y, width, height});
}

void Button::setColors(ButtonColors newColors)
{
    colors = newColors;
}

void Button::setText(std::string newText)
{
    text = std::move(newText);
}
void Button::setVisible(bool value)
{
    if (visible != value) { hovered = false; pressed = false; }
    visible = value;
}

bool Button::isHovered() const
{
    return hovered;
}

bool Button::contains(float x, float y) const
{
    return x >= bounds.x && x < bounds.x + bounds.w
        && y >= bounds.y && y < bounds.y + bounds.h;
}

bool Button::handleEvent(const SDL_Event& event)
{
    if (!visible) return false;
    switch (event.type)
    {
    case SDL_EVENT_MOUSE_MOTION:
        hovered = contains(event.motion.x, event.motion.y);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT)
        {
            hovered = contains(event.button.x, event.button.y);
            pressed = hovered;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT)
        {
            hovered = contains(event.button.x, event.button.y);
            const bool clicked = pressed && hovered;
            pressed = false;
            return clicked;
        }
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        hovered = false;
        pressed = false;
        break;
    default:
        break;
    }

    return false;
}

void Button::render(SDL_Renderer* renderer) const
{
    if (!visible || bounds.w <= 0.0f || bounds.h <= 0.0f)
    {
        return;
    }

    SDL_Color previousColor;
    SDL_BlendMode previousBlend;
    SDL_GetRenderDrawColor(renderer, &previousColor.r, &previousColor.g,
                           &previousColor.b, &previousColor.a);
    SDL_GetRenderDrawBlendMode(renderer, &previousBlend);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    if (SDL_GetBooleanProperty(SDL_GetRendererProperties(renderer),ui::matchButtons,false))
    {
        const bool active = primary || selected;
        const auto bg = pressed && hovered ? SDL_Color{26,95,111,255}
            : primary ? (hovered ? SDL_Color{112,245,228,255} : ui::cyan)
            : selected ? (hovered ? SDL_Color{35,107,121,255} : SDL_Color{22,73,90,255})
            : hovered ? SDL_Color{43,77,104,255} : SDL_Color{28,46,69,255};
        ui::box(renderer,bounds,bg,hovered || active ? ui::cyan : SDL_Color{54,82,109,255});
        const float inset = bounds.w > 80 ? 7.f : 3.f;
        ui::text(renderer,{bounds.x+inset,bounds.y+(pressed ? 1 : 0),bounds.w-inset*2,bounds.h},text,
            bounds.h >= 32 ? 18 : bounds.h >= 25 ? 16 : 14,
            primary && !(pressed && hovered) ? ui::navy : selected ? ui::cyan : ui::ink,ui::Align::Center);
        SDL_SetRenderDrawColor(renderer,previousColor.r,previousColor.g,previousColor.b,previousColor.a);
        SDL_SetRenderDrawBlendMode(renderer,previousBlend);
        return;
    }
    const SDL_Color background = hovered ? colors.hover : colors.normal;
    SDL_SetRenderDrawColor(renderer, background.r, background.g,
                          background.b, background.a);
    SDL_RenderFillRect(renderer, &bounds);

    if (!text.empty())
    {
        constexpr float glyphSize = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
        const float textWidth = glyphSize * static_cast<float>(SDL_utf8strlen(text.c_str()));
        // Prefer 2x text, shrinking to fit small buttons or long labels.
        const float textScale = std::min({2.0f, bounds.w / textWidth, bounds.h / glyphSize});
        const float x = bounds.x + (bounds.w - textWidth * textScale) / 2.0f;
        const float y = bounds.y + (bounds.h - glyphSize * textScale) / 2.0f;

        float scaleX, scaleY;
        SDL_GetRenderScale(renderer, &scaleX, &scaleY);
        const bool clipped = SDL_RenderClipEnabled(renderer);
        SDL_Rect originalClip{};
        SDL_GetRenderClipRect(renderer, &originalClip);
        SDL_SetRenderScale(renderer, scaleX * textScale, scaleY * textScale);
        if (clipped)
        {
            // Clip coordinates scale with text too. Keep the same physical viewport,
            // rounding inward so enlarged glyphs cannot bleed past its boundary.
            const int left = static_cast<int>(std::ceil(originalClip.x / textScale));
            const int top = static_cast<int>(std::ceil(originalClip.y / textScale));
            const int right = static_cast<int>(std::floor((originalClip.x + originalClip.w) / textScale));
            const int bottom = static_cast<int>(std::floor((originalClip.y + originalClip.h) / textScale));
            const SDL_Rect textClip{left, top, std::max(0, right - left), std::max(0, bottom - top)};
            SDL_SetRenderClipRect(renderer, &textClip);
        }
        SDL_SetRenderDrawColor(renderer, colors.text.r, colors.text.g,
                              colors.text.b, colors.text.a);
        SDL_RenderDebugText(renderer, x / textScale, y / textScale, text.c_str());
        SDL_SetRenderScale(renderer, scaleX, scaleY);
        if (clipped) SDL_SetRenderClipRect(renderer, &originalClip);
    }

    SDL_SetRenderDrawColor(renderer, previousColor.r, previousColor.g,
                          previousColor.b, previousColor.a);
    SDL_SetRenderDrawBlendMode(renderer, previousBlend);
}
