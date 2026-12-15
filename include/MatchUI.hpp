#pragma once
#include <SDL3/SDL.h>
#include <string_view>

namespace ui
{
constexpr SDL_Color ink{233,244,255,255}, muted{154,181,208,255}, cyan{97,230,222,255},
    gold{255,205,108,255}, line{45,67,94,255}, panel{17,30,49,255}, navy{8,15,29,255};
enum class Align { Left, Center, Right };

bool initialize(SDL_Renderer*);
inline constexpr auto matchButtons = "starfarers.matchButtons";
void fill(SDL_Renderer*, SDL_FRect, SDL_Color);
void border(SDL_Renderer*, SDL_FRect, SDL_Color);
void box(SDL_Renderer*, SDL_FRect, SDL_Color background = panel, SDL_Color edge = line);
void text(SDL_Renderer*, SDL_FRect, std::string_view, int size = 16, SDL_Color = ink, Align = Align::Left);
void wrap(SDL_Renderer*, SDL_FRect, std::string_view, int size = 16, SDL_Color = ink);
void detail(SDL_Renderer*, float y, std::string_view, float x = 0, float width = 352);

class Clip
{
public:
    Clip(SDL_Renderer*, SDL_FRect);
    ~Clip();
    Clip(const Clip&) = delete;
    Clip& operator=(const Clip&) = delete;
private:
    SDL_Renderer* renderer;
    SDL_Rect previous{};
    bool enabled;
};
}
