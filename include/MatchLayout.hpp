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

    bool mobile=false;
    int overflow=0, scroll=0;
    int receiptRows=2, activityRows=4;

    // Expand about the safe camera center, including asymmetric sensor cutouts.
    // Input and all HUD hit tests stay in the original safe viewport.
    static SDL_FRect extendedBoard(SDL_FRect board,SDL_FRect canvas,float outputWidth)
    {
        const float center=canvas.x+board.x+board.w/2;
        const float half=std::max(center,outputWidth-center)+1;
        return {center-half,canvas.y+board.y,2*half,board.h};
    }

    // Convert both edges, rounding inward so no control extends into a cutout.
    static SDL_Rect safeOutput(SDL_Rect safe,int windowW,int windowH,int outputW,int outputH)
    {
        const double sx=double(outputW)/windowW,sy=double(outputH)/windowH;
        const int left=int(std::ceil(safe.x*sx)),top=int(std::ceil(safe.y*sy));
        const int right=int(std::floor((safe.x+safe.w)*sx)),bottom=int(std::floor((safe.y+safe.h)*sy));
        return {left,top,std::max(1,right-left),std::max(1,bottom-top)};
    }

    // Scale in display units, then constrain the canvas to fit existing popup widths.
    static MatchLayout touch(int pixelsWide,int pixelsHigh,float density)
    {
        const float w=float(std::max(1,pixelsWide)), h=float(std::max(1,pixelsHigh));
        const float scale=std::min({w/780,h/480,std::max(density,h/720)});
        const float right=std::round(w/scale);
        const float bottom=std::min(800.f,std::round(h/scale));
        MatchLayout l{int(right),int(bottom),true};
        l.mobile=true;
        l.players={0,0,right,56};
        l.bar={0,56,right,52};
        l.board={0,108,right,bottom-186};
        l.hand={0,bottom-78,right,78};
        l.menu={right-80,59,74,46};
        l.fit={right-178,59,92,46};
        l.trade={right-286,59,102,46};
        l.build={right-420,59,128,46};
        l.finish={right-604,59,178,46};
        l.historyPanel();
        return l;
    }

    // Body coordinates start below the header. Only the body scrolls.

    void centerPanel(int bodyWidth, int bodyHeight)
    {
        const int w = std::min(bodyWidth,width-80);
        const int h = std::min(bodyHeight,int(hand.y)-108);
        const int x = (width-w)/2;
        const int y = std::clamp(int(board.y+board.h/2)-(h+84)/2,12,int(hand.y)-h-96);
        overflow=bodyHeight-h;
        scroll=std::clamp(scroll,0,overflow);
        content = {x,y+64,w,h};
        popup = {float(x-22),float(y),float(w+44),float(h+84)};
        close = {float(x+w-88),float(y+12),88,mobile?44.f:36.f};
        leave = {float(x),float(content.y),w/2.f-6,48};
        quit = {float(x+w/2+6),float(content.y),w/2.f-6,48};
    }

    void historyPanel()
    {
        if (mobile)
        {
            receiptRows=1;
            activityRows=2;
            centerPanel(680,276);
            receipts={float(content.x),float(content.y+34),680,88};
            activity={float(content.x),float(content.y+164),680,112};
            return;
        }
        centerPanel(680,476);
        receipts = {float(content.x),float(content.y+34),float(content.w),176};
        activity = {float(content.x),float(content.y+252),float(content.w),224};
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
        l.historyPanel();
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
        const float rise=mobile?67.f:57.f;
        const float y = node.y-rise < board.y+4 ? node.y+21 : node.y-rise;
        SDL_FRect button{std::clamp(node.x-104,board.x+5,board.x+board.w-213),y,208,mobile?46.f:36.f};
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
    SDL_FRect shipAnchor(SDL_FPoint node, bool paid) const
    {
        const float w=paid ? 394.f : 338.f;
        const float h=paid ? 90.f : 66.f;
        const float above=node.y-22-h;
        return {std::clamp(node.x-w/2,board.x+5,board.x+board.w-w-5),
                above<board.y+5 ? node.y+22 : above,w,h};
    }
    SDL_FRect card(int index) const { return slot(hand, index, 5); }
    SDL_FRect player(int index, int count) const { return slot(players, index, count); }
    SDL_FPoint toScreen(SDL_FPoint p) const { return {content.x + p.x, content.y + p.y-scroll}; }
    SDL_Event toPanel(SDL_Event e) const
    {
        if (e.type == SDL_EVENT_MOUSE_MOTION) { e.motion.x -= content.x; e.motion.y -= content.y-scroll; }
        if (e.type == SDL_EVENT_MOUSE_WHEEL) { e.wheel.mouse_x -= content.x; e.wheel.mouse_y -= content.y-scroll; }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP)
        { e.button.x -= content.x; e.button.y -= content.y-scroll; }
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
