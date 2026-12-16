#pragma once
#include <SDL3/SDL.h>
#include <string_view>

namespace ui
{
constexpr SDL_Color ink{233,244,255,255}, muted{154,181,208,255}, cyan{97,230,222,255},
    gold{255,205,108,255}, line{45,67,94,255}, panel{17,30,49,255}, navy{8,15,29,255};
enum class Align { Left, Center, Right };

bool initialize(SDL_Renderer*);
void invalidate(SDL_Renderer*);
inline constexpr auto matchButtons = "starfarers.matchButtons";
void fill(SDL_Renderer*, SDL_FRect, SDL_Color);
void border(SDL_Renderer*, SDL_FRect, SDL_Color);
void box(SDL_Renderer*, SDL_FRect, SDL_Color background = panel, SDL_Color edge = line);
int textWidth(std::string_view,int size);
void text(SDL_Renderer*, SDL_FRect, std::string_view, int size = 16, SDL_Color = ink, Align = Align::Left);
void wrap(SDL_Renderer*, SDL_FRect, std::string_view, int size = 16, SDL_Color = ink);
constexpr int titleSize = 28, headingSize = 22, bodySize = 18, captionSize = 16;
void identity(SDL_Renderer*, SDL_FRect, std::string_view, SDL_Color);
void progress(SDL_Renderer*, SDL_FRect, int count, int capacity);
void scrollbar(SDL_Renderer*, SDL_FRect, int offset, int visible, int total);
int wheelSteps(const SDL_Event&);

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
