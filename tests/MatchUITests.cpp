#include "MatchLayout.hpp"
#include "MatchUI.hpp"
#include "BoardRenderer.hpp"
#include "SpaceArt.hpp"
#include <limits>
#include <cstdlib>
#include <iostream>

namespace
{
void check(bool pass, const char* message)
{
    if (!pass) { std::cerr << message << " " << SDL_GetError() << '\n'; std::exit(1); }
}
void layout(int w,int h)
{
    const auto l=MatchLayout::calculate(w,h);
    check(l.width >= 1080 && l.height >= 720 && std::abs(l.width*h-l.height*w)<=std::max(w,h),
        "Logical aspect follows output");
    const auto inside=[&](SDL_FRect b) {
        return b.x>=0 && b.y>=0 && b.x+b.w<=l.width+.01f && b.y+b.h<=l.height+.01f;
    };
    check(inside(l.board) && inside(l.bar) && l.board.w*l.board.h>760*390 &&
        l.board.w==l.width && inside(l.popup),"Room for map and entire action panel");
    if (w==1280) check(l.board.w>=.70f*l.width,"Desktop board width");
    check(l.compact==(w==1024 || w==800),"Compact layout only on narrow windows");
    for (const auto b:{l.hand,l.players,l.bar,l.fit})
        check(inside(b) && (b.x>=l.board.x+l.board.w || b.y>=l.board.y+l.board.h || b.y+b.h<=l.board.y),
            "Board cannot overlap HUD");
    check(!l.onBoard({l.board.w,200}) && !l.onBoard({200,l.hand.y}) && l.onBoard({l.board.w-1,l.hand.y-1}),
        "Edge pixels have exactly one input owner");
    check(!SDL_HasRectIntersectionFloat(&l.receipts,&l.activity) &&
        !SDL_HasRectIntersectionFloat(&l.fit,&l.leave) && !SDL_HasRectIntersectionFloat(&l.leave,&l.quit) &&
        inside(l.quit) && inside(l.leave),"Utility controls and scrolling regions separated");
    for (int i=0;i<5;++i)
    {
        const auto card=l.card(i);
        check(inside(card) && card.w>=128 && card.h>=76,"Five readable resource cards");
        const SDL_FPoint point{card.x+card.w/2,card.y+card.h/2};
        check(!l.onBoard(point) && SDL_PointInRectFloat(&point,&card),"Card input belongs only to HUD");
        if (i) check(l.card(i-1).x+l.card(i-1).w<card.x,"Resource gap");
    }
    for (int n=2;n<=6;++n)
        for (int i=0;i<n;++i)
            check(inside(l.player(i,n)) && l.player(i,n).w>106,"Public roster fits");
    check(ui::titleSize>=26 && ui::bodySize>=18 && ui::captionSize>=15,"Popup type hierarchy");
    for (auto size : {SDL_Point{412,48},SDL_Point{540,111},SDL_Point{540,407},
                      SDL_Point{600,408},SDL_Point{680,464},SDL_Point{680,508}})
    {
        auto m=l;
        m.centerPanel(size.x,size.y);
        check(inside(m.popup) && m.popup.y+m.popup.h<l.hand.y && m.content.w==size.x && m.content.h==size.y &&
            m.close.y+m.close.h<m.content.y && m.content.y+m.content.h<=m.popup.y+m.popup.h,
            "Popup fits and header never covers content or hand");
    }
    auto oversized=l;
    oversized.centerPanel(2*l.width,2*l.height);
    check(inside(oversized.popup) && oversized.popup.y+oversized.popup.h<l.hand.y,
        "Oversized requests still reserve margins");
    const auto screen=l.toScreen({151,310});
    SDL_Event e{};
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.x=screen.x; e.button.y=screen.y;
    const auto local=l.toPanel(e);
    check(local.button.x==151 && local.button.y==310,"Popup inverse hit test");
    for (auto node : {SDL_FPoint{1,l.board.y+1},SDL_FPoint{l.board.w-1,l.hand.y-1}})
    {
        for (bool paid : {false,true})
        {
            const auto group=l.shipAnchor(node,paid);
            check(inside(group) && group.y>=l.board.y && group.y+group.h<=l.hand.y &&
                  !SDL_PointInRectFloat(&node,&group),"Ship actions stay inside viewport at edges");
        }
        auto b=l.anchor(node);
        check(inside(b) && b.y>=l.board.y && b.y+b.h<=l.hand.y && !SDL_PointInRectFloat(&node,&b),"Edge action follows node without hiding it");
    }
    BoardRenderer camera;
    const auto p=camera.toWorld(camera.toScreen({-3,1.5},l.board),l.board);
    check(std::abs(p.x+3)<.001 && std::abs(p.y-1.5)<.001,"Camera round trip");
}
}

void planetArt()
{
    check(BoardPresentation::advance(4,-1)==4 && BoardPresentation::advance(4,std::numeric_limits<float>::infinity())==4 &&
        BoardPresentation::advance(4,std::numeric_limits<float>::quiet_NaN())==4 &&
        BoardPresentation::advance(119.875,999)==.125,"Clock handles invalid frames and wraps");
    check(std::abs(BoardPresentation::markerRadius(10,0)-8.5f)<.001f &&
          std::abs(BoardPresentation::markerRadius(10,.8)-12.5f)<.001f &&
          BoardPresentation::markerRadius(10,0)==BoardPresentation::markerRadius(10,1.6),"Smooth marker cycle");
    double time=0;
    for (int i=0;i<60;++i) time=BoardPresentation::advance(time,1.f/60);
    check(std::abs(time-1)<.00001,"Elapsed seconds determine surface position");
    auto* surface=SDL_CreateSurface(144,144,SDL_PIXELFORMAT_RGBA32);
    auto* renderer=SDL_CreateSoftwareRenderer(surface);
    check(renderer!=nullptr,"Planet test renderer");
    const auto marker=[&](double seconds) {
        SDL_SetRenderDrawColor(renderer,0,0,0,255);
        SDL_RenderClear(renderer);
        BoardPresentation::marker(renderer,{72,72},10,seconds);
        SDL_RenderPresent(renderer);
        std::vector<int> pixels;
        int left=144,right=0,top=144,bottom=0;
        for (int y=0;y<144;++y) for (int x=0;x<144;++x)
        {
            Uint8 r,g,b,a;
            SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a);
            if (r!=97 || g!=221 || b!=163) continue;
            pixels.push_back(y*144+x);
            left=std::min(left,x); right=std::max(right,x);
            top=std::min(top,y); bottom=std::max(bottom,y);
        }
        check(!pixels.empty() && std::abs(left+right-144)<=2 && std::abs(top+bottom-144)<=2,
              "Marker center stays fixed");
        return pixels;
    };
    const auto small=marker(0);
    check(small!=marker(.8) && small==marker(0),"Fixed-time marker frames repeat");
    for (auto color : art::resources)
    {
        auto render=[&](double t) {
            SDL_SetRenderDrawColor(renderer,0,0,0,255);
            SDL_RenderClear(renderer);
            art::planet(renderer,{72,72},60,color,17,t);
            SDL_RenderPresent(renderer);
            std::vector<int> pixels;
            for (int y=0;y<144;++y) for (int x=0;x<144;++x)
            {
                Uint8 r,g,b,a;
                SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a);
                const float distance=std::hypot(x-72.f,y-72.f);
                if (distance>61.5f) check(!(r||g||b),"No rim, bloom or terrain outside silhouette");
                if (distance<57) check(r && g && b && std::abs(r*color.g-g*color.r)<700 &&
                    std::abs(g*color.b-b*color.g)<700,"Solid resource-tinted interior");
                pixels.push_back((r<<16)|(g<<8)|b);
            }
            return pixels;
        };
        const auto first=render(0), later=render(6);
        check(first==render(0) && first==render(120),"Fixed clock repeatable and wrap seamless");
        int changes=0;
        for (std::size_t i=0;i<first.size();++i)
        {
            check(bool(first[i])==bool(later[i]),"Surface rotation preserves silhouette");
            if (first[i]!=later[i]) ++changes;
        }
        check(changes>2000,"Visible surface motion");
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
}

int main()
{
    planetArt();
    layout(1280,720); layout(1600,900); layout(1024,768); layout(800,600);
    layout(960,540); layout(1920,1080); layout(3440,1440);
    auto* surface=SDL_CreateSurface(400,100,SDL_PIXELFORMAT_RGBA32);
    auto* r=SDL_CreateSoftwareRenderer(surface);
    check(r && ui::initialize(r) && ui::initialize(r),"Font atlas initializes once per renderer");
    SDL_SetRenderDrawColor(r,0,0,0,255); SDL_RenderClear(r);
    SDL_Rect outer{10,10,350,80};
    SDL_SetRenderClipRect(r,&outer);
    {
        ui::Clip clip(r,{5,20,390,80});
        ui::text(r,{0,20,390,40},"Trade & Build",28);
        ui::fill(r,{0,70,400,30},ui::cyan);
    }
    SDL_Rect restored{};
    SDL_GetRenderClipRect(r,&restored);
    check(SDL_RectsEqual(&restored,&outer),"Parent clip restored");
    SDL_SetRenderClipRect(r,nullptr);
    SDL_RenderPresent(r);
    int lit=0;
    for (int y=0;y<100;++y) for (int x=0;x<400;++x)
    {
        Uint8 red,green,blue,alpha;
        SDL_ReadSurfacePixel(surface,x,y,&red,&green,&blue,&alpha);
        if (green)
        {
            check(x>=10 && x<360 && y>=20 && y<90,"Nested clip intersection respected");
            if (y<70) ++lit;
        }
    }
    check(lit>150,"Embedded font renders visible glyphs");
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(surface);
    SDL_Quit();
}
