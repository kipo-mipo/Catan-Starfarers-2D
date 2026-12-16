#include "PointerInput.hpp"
#include <cmath>

bool PointerInput::synthetic(const SDL_Event& e)
{
    if (e.type==SDL_EVENT_MOUSE_MOTION) return e.motion.which==SDL_TOUCH_MOUSEID;
    if (e.type==SDL_EVENT_MOUSE_WHEEL) return e.wheel.which==SDL_TOUCH_MOUSEID;
    return (e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_BUTTON_UP) && e.button.which==SDL_TOUCH_MOUSEID;
}

PointerInput::Gesture PointerInput::finger(const SDL_TouchFingerEvent& e,Surface hit,float threshold)
{
    if (e.touchID==SDL_MOUSE_TOUCHID || (!contacts.empty() && device!=e.touchID)) return {};
    const SDL_FPoint point{e.x,e.y};
    if (e.type==SDL_EVENT_FINGER_CANCELED || !std::isfinite(e.x) || !std::isfinite(e.y)) { cancel(); return {}; }
    if (e.type==SDL_EVENT_FINGER_DOWN)
    {
        if (contacts.empty()) { device=e.touchID; surface=hit; start=point; }
        else
        {
            pinched=true;
            if (hit!=Surface::Board || contacts.size()>1) surface=Surface::Control;
        }
        contacts[e.fingerID]=point;
        return {};
    }
    auto it=contacts.find(e.fingerID);
    if (it==contacts.end()) return {};
    const auto previous=it->second;
    it->second=point;
    const float dx=point.x-start.x,dy=point.y-start.y;
    const bool moved=std::hypot(dx,dy)>threshold;
    if (e.type==SDL_EVENT_FINGER_UP)
    {
        const bool tap=!pinched && !dragged && !moved;
        const auto origin=start;
        contacts.erase(it);
        if (contacts.empty()) cancel();
        return tap ? Gesture{Kind::Tap,origin,point} : Gesture{};
    }
    if (pinched)
    {
        if (contacts.size()!=2 || surface!=Surface::Board) return {};
        const auto other=(it==contacts.begin()?contacts.rbegin()->second:contacts.begin()->second);
        const auto mid=[&](SDL_FPoint p){return SDL_FPoint{(p.x+other.x)/2,(p.y+other.y)/2};};
        const auto distance=[&](SDL_FPoint p){return std::hypot(p.x-other.x,p.y-other.y);};
        if (distance(previous)<1 || distance(point)<1) return {};
        return {Kind::Camera,mid(previous),mid(point),distance(point)/distance(previous)};
    }
    if (!dragged && !moved) return {};
    const auto from=dragged?previous:start;
    if (!dragged && surface==Surface::Slider && std::abs(dy)>std::abs(dx)) surface=Surface::List;
    dragged=true;
    if (surface==Surface::Board) return {Kind::Camera,from,point};
    if (surface==Surface::Slider || surface==Surface::Color) return {Kind::Adjust,start,point};
    if (surface==Surface::List)
    {
        scroll+=point.y-from.y;
        const float lines=std::trunc(scroll/32);
        scroll-=lines*32;
        if (lines) return {Kind::Scroll,start,point,lines};
    }
    return {};
}
