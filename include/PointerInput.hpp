#pragma once
#include <SDL3/SDL.h>
#include <map>

// SDL converts fingers and desktop pointers to the same logical canvas first.
// A tap is tentative until release. No control sees a press during a pinch.
class PointerInput
{
public:
    enum class Surface { Board, List, Control, Slider, Color };
    enum class Kind { None, Tap, Camera, Scroll, Adjust };
    struct Gesture
    {
        Kind kind=Kind::None;
        SDL_FPoint from{}, to{};
        float scale=1;
    };
    static bool synthetic(const SDL_Event&);
    Gesture finger(const SDL_TouchFingerEvent&,Surface,float threshold);
    void cancel() { *this={}; }
private:
    std::map<SDL_FingerID,SDL_FPoint> contacts;
    SDL_TouchID device=0;
    Surface surface=Surface::Control;
    SDL_FPoint start{};
    bool dragged=false, pinched=false;
    float scroll=0;
};
