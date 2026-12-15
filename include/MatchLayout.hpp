#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <span>

struct MatchLayout
{
    int width, height;
    bool compact;
    SDL_FRect board, players, hand, bar, fit, menu, history, friends, report, build, trade, finish;
    SDL_FRect popup, close, leave, quit, receipts, activity;
    SDL_Rect content;

    // Specialist panels share a 352-unit canvas. Center just the active rows.
    void centerPanel(int first, int last)
    {
        int x = (width-352)/2, y = int(board.y + board.h/2) - (last-first)/2 + 12;
        content = {x,y-first,352,last+1};
        popup = {float(x-20),float(y-48),392,float(last-first+66)};
        close = {float(x+275),float(y-38),77,28};
        leave = {float(x),float(y),170,38};
        quit = {float(x+182),float(y),170,38};
        receipts = {float(x),float(content.y+165),352,86};
        activity = {float(x),float(content.y+258),352,81};
    }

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
        const float right = float(width), bottom = float(height);
        const float top = compact ? 62.f : 72.f;
        const float cards = compact ? 86.f : 102.f;
        MatchLayout l{width,height,compact};
        l.players = {0,0,right,top};
        l.bar = {0,top,right,42};
        l.board = {0,top+42,right,bottom-top-42-cards};
        l.hand = {0,bottom-cards,right,cards};
        l.menu = {right-76,top+4,68,34};
        l.fit = {right-174,top+4,92,34};
        l.history = {right-257,top+4,77,34};
        l.friends = {right-354,top+4,91,34};
        l.report = {right-436,top+4,76,34};
        l.trade = {right-544,top+4,102,34};
        l.build = {right-677,top+4,127,34};
        l.finish = {right-870,top+4,187,34};
        l.centerPanel(165,339);
        return l;
    }

    // Use the same half-open edges as the camera and node picker. SDL float
    // containment includes the far edge, which is already the next panel.
    bool onBoard(SDL_FPoint p) const
    {
        return p.x>=board.x && p.x<board.x+board.w && p.y>=board.y && p.y<board.y+board.h;
    }
    SDL_FRect anchor(SDL_FPoint node, std::span<const SDL_FPoint> route = {}) const
    {
        const float y = node.y-57 < board.y+4 ? node.y+21 : node.y-57;
        SDL_FRect button{std::clamp(node.x-104,board.x+5,board.x+board.w-213),y,208,36};
        // Prefer directly above. Leave the numbered steps and the ship visible.
        for (int offset : {0,-42,42,-84,84})
        {
            auto candidate=button;
            candidate.y+=offset;
            if (candidate.y<board.y+4 || candidate.y+candidate.h>hand.y-4 ||
                (node.y>candidate.y-16 && node.y<candidate.y+candidate.h+16)) continue;
            const SDL_FRect margin{candidate.x-12,candidate.y-12,candidate.w+24,candidate.h+24};
            if (std::none_of(route.begin(),route.end(),[&](auto point){return SDL_PointInRectFloat(&point,&margin);}))
                return candidate;
        }
        return button;
    }
    SDL_FRect card(int index) const { return slot(hand, index, 5); }
    SDL_FRect player(int index, int count) const { return slot(players, index, count); }
    SDL_FPoint toScreen(SDL_FPoint p) const { return {content.x + p.x, content.y + p.y}; }
    SDL_Event toPanel(SDL_Event e) const
    {
        if (e.type == SDL_EVENT_MOUSE_MOTION) { e.motion.x -= content.x; e.motion.y -= content.y; }
        if (e.type == SDL_EVENT_MOUSE_WHEEL) { e.wheel.mouse_x -= content.x; e.wheel.mouse_y -= content.y; }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP)
        { e.button.x -= content.x; e.button.y -= content.y; }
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
