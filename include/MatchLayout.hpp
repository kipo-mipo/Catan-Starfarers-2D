#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

// All coordinates are logical. The specialist controls live in the dock's
// own viewport, so moving it also moves their entire input surface.
struct MatchLayout
{
    int width, height;
    bool compact;
    SDL_FRect board, players, hand, rail;
    SDL_Rect dock;
    SDL_FRect fit, leave, quit, receipts, activity;

    static MatchLayout calculate(int pixelsWide, int pixelsHigh)
    {
        const float w = static_cast<float>(std::max(1, pixelsWide));
        const float h = static_cast<float>(std::max(1, pixelsHigh));
        // Keep the controls readable on high DPI displays. On small windows
        // scale down the whole composition only after exhausting the compact layout.
        const float factor = std::min({w / 1080, h / 720, std::max(1.f, h / 900)});
        const int width = std::max(1080, static_cast<int>(std::round(w / factor)));
        const int height = std::max(720, static_cast<int>(std::round(h / factor)));
        const bool compact = width < 1240;
        const float right = static_cast<float>(width - 376);
        const float bottom = static_cast<float>(height);
        const float top = compact ? 62.f : 72.f;
        const float cards = compact ? 86.f : 102.f;
        return {width, height, compact,
            {0, top, right, bottom - top - cards}, {0, 0, right, top},
            {0, bottom - cards, right, cards}, {right, 0, 376, bottom},
            {width - 364, 0, 352, height - 54},
            {right + 12, bottom - 46, 132, 34}, {right + 152, bottom - 46, 114, 34},
            {right + 274, bottom - 46, 90, 34},
            {right + 12, 165, 352, 86}, {right + 12, 258, 352, 81}};
    }

    // Use the same half-open edges as the camera and node picker. SDL float
    // containment includes the far edge, which is already the next panel.
    bool onBoard(SDL_FPoint p) const
    {
        return p.x>=board.x && p.x<board.x+board.w && p.y>=board.y && p.y<board.y+board.h;
    }
    SDL_FRect card(int index) const { return slot(hand, index, 5); }
    SDL_FRect player(int index, int count) const { return slot(players, index, count); }
    SDL_FPoint toScreen(SDL_FPoint p) const { return {dock.x + p.x, dock.y + p.y}; }
    SDL_Event toDock(SDL_Event e) const
    {
        if (e.type == SDL_EVENT_MOUSE_MOTION) { e.motion.x -= dock.x; e.motion.y -= dock.y; }
        if (e.type == SDL_EVENT_MOUSE_WHEEL) { e.wheel.mouse_x -= dock.x; e.wheel.mouse_y -= dock.y; }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP)
        { e.button.x -= dock.x; e.button.y -= dock.y; }
        return e;
    }
private:
    SDL_FRect slot(SDL_FRect row, int index, int count) const
    {
        const float gap = compact ? 5.f : 8.f;
        const float step = (row.w - gap) / count;
        return {row.x + gap + step * index, row.y + gap, step - gap, row.h - gap * 2};
    }
};
