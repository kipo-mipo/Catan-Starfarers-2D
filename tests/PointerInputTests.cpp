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
    const auto safe=MatchLayout::safeOutput({40,12,800,360},900,400,2700,1200);
    check(safe.x==120 && safe.y==36 && safe.w==2400 && safe.h==1080);
    const auto inset=MatchLayout::safeOutput({7,11,502,304},520,330,780,495);
    check(inset.x==11 && inset.y==17 && inset.x+inset.w<=763 && inset.y+inset.h<=472);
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
