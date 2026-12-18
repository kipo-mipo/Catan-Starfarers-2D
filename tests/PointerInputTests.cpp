#include "PointerInput.hpp"
#include "BoardRenderer.hpp"
#include <stdexcept>
#include "MatchLayout.hpp"

int main()
{
    using Hit=PointerInput::Surface;
    using Kind=PointerInput::Kind;
    PointerInput input;
    auto check=[](bool ok){ if (!ok) throw std::runtime_error("Pointer gesture invariant"); };
    auto send=[&](SDL_EventType type,int id,float x,float y,Hit hit=PointerInput::Surface::Board) {
        SDL_TouchFingerEvent e{};
        e.type=type; e.fingerID=id; e.x=x; e.y=y;
        return input.finger(e,hit,9);
    };
    check(send(SDL_EVENT_FINGER_DOWN,1,50,60).kind==Kind::None);
    const auto tap=send(SDL_EVENT_FINGER_UP,1,51,61);
    check(tap.kind==Kind::Tap && tap.from.x==50 && tap.to.y==61);
    check(send(SDL_EVENT_FINGER_UP,1,51,61).kind==Kind::None);
    send(SDL_EVENT_FINGER_DOWN,1,50,60);
    check(send(SDL_EVENT_FINGER_MOTION,1,120,60).kind==Kind::Camera);
    check(send(SDL_EVENT_FINGER_UP,1,50,60).kind==Kind::None);
    send(SDL_EVENT_FINGER_DOWN,1,50,60);
    send(SDL_EVENT_FINGER_DOWN,2,100,60);
    auto pinch=send(SDL_EVENT_FINGER_MOTION,2,150,60);
    check(pinch.kind==Kind::Camera && pinch.scale==2);
    BoardRenderer camera;
    SDL_FRect viewport{0,0,400,300};
    const auto anchor=camera.toWorld({75,60},viewport);
    camera.transform(pinch.from,pinch.to,pinch.scale,viewport);
    check(std::abs(camera.toScreen(anchor,viewport).x-100)<.001);
    check(send(SDL_EVENT_FINGER_UP,2,150,60).kind==Kind::None);
    check(send(SDL_EVENT_FINGER_UP,1,50,60).kind==Kind::None);
    send(SDL_EVENT_FINGER_DOWN,1,100,100,Hit::List);
    check(send(SDL_EVENT_FINGER_MOTION,1,100,60).kind==Kind::Scroll);
    check(send(SDL_EVENT_FINGER_UP,1,100,60).kind==Kind::None);
    send(SDL_EVENT_FINGER_DOWN,1,100,100);
    send(SDL_EVENT_FINGER_CANCELED,1,100,100);
    check(send(SDL_EVENT_FINGER_UP,1,100,100).kind==Kind::None);
    send(SDL_EVENT_FINGER_DOWN,1,100,100,Hit::Control);
    send(SDL_EVENT_FINGER_DOWN,2,130,130,Hit::Board);
    check(send(SDL_EVENT_FINGER_UP,2,130,130).kind==Kind::None);
    check(send(SDL_EVENT_FINGER_UP,1,100,100).kind==Kind::None);
    send(SDL_EVENT_FINGER_DOWN,1,30,40,Hit::Control);
    send(SDL_EVENT_FINGER_MOTION,1,70,40,Hit::Control);
    check(send(SDL_EVENT_FINGER_UP,1,30,40,Hit::Control).kind==Kind::None);
    const auto safe=MatchLayout::safeOutput({40,12,800,360},900,400,2700,1200);
    check(safe.x==120 && safe.y==36 && safe.w==2400 && safe.h==1080);
    const auto inset=MatchLayout::safeOutput({7,11,502,304},520,330,780,495);
    check(inset.x==11 && inset.y==17 && inset.x+inset.w<=763 && inset.y+inset.h<=472);
    // Landscape point sizes, asymmetric camera insets in both orientations and Retina scale.
    struct Screen { int w,h,left,right,bottom,density; };
    for (auto s : {Screen{667,375,0,0,0,2},Screen{812,375,44,44,21,3},
                   Screen{844,390,47,47,21,3},Screen{852,393,59,24,21,3},Screen{932,430,24,59,21,3}})
    {
        const auto pixels=MatchLayout::safeOutput({s.left,0,s.w-s.left-s.right,s.h-s.bottom},
            s.w,s.h,s.w*s.density,s.h*s.density);
        const auto layout=MatchLayout::touch(pixels.w,pixels.h,float(s.density));
        const float scale=std::min(pixels.w/float(layout.width),pixels.h/float(layout.height));
        const SDL_FRect canvas{pixels.x/scale,pixels.y/scale,float(layout.width),float(layout.height)};
        const float width=s.w*s.density/scale;
        const auto paint=MatchLayout::extendedBoard(layout.board,canvas,width);
        check(paint.x<=0 && paint.x+paint.w>=width);
        const auto hit=camera.toScreen(anchor,layout.board);
        const auto drawn=camera.toScreen(anchor,paint);
        check(std::abs(hit.x+canvas.x-drawn.x)<.001f && std::abs(hit.y+canvas.y-drawn.y)<.001f);
        check(layout.mobile && layout.board.h>0 && layout.board.y+layout.board.h==layout.hand.y);
        for (auto b : {layout.menu,layout.finish,layout.trade,layout.fit,layout.card(4),layout.player(5,6),
                       layout.anchor({0,layout.board.y}),layout.shipAnchor({layout.board.w,layout.hand.y-1},true)})
            check(b.x>=0 && b.y>=0 && b.x+b.w<=layout.width && b.y+b.h<=layout.height);
    }
    for (auto [w,h] : {SDL_Point{800,360},SDL_Point{1024,768},SDL_Point{2532,1170},SDL_Point{390,844},SDL_Point{1280,720}})
    {
        auto layout=MatchLayout::touch(w,h,w>2000?3.f:1.f);
        check(layout.finish.x>0 && layout.menu.h>=44 && layout.card(4).x+layout.card(4).w<=layout.width);
        layout.centerPanel(680,508);
        layout.scroll=layout.overflow;
        check(layout.content.w==680 && layout.toScreen({680,508}).y<=layout.hand.y);
        SDL_Event e{};
        e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
        e.button.y=layout.toScreen({10,492}).y;
        check(layout.toPanel(e).button.y==492);
    }
    SDL_Event mouse{};
    mouse.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    check(!PointerInput::synthetic(mouse));
    mouse.button.which=SDL_TOUCH_MOUSEID;
    check(PointerInput::synthetic(mouse));
}
