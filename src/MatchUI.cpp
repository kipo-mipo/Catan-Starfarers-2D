#include "MatchUI.hpp"
#include <algorithm>
#include <cmath>
#include <string>

namespace ui
{
namespace
{
#include "metrics.hpp"
constexpr unsigned char atlas[]{
#include "barlow.inc"
};
constexpr auto fontKey = "starfarers.font";
SDL_Texture* font(SDL_Renderer* r)
{
    return static_cast<SDL_Texture*>(SDL_GetPointerProperty(SDL_GetRendererProperties(r), fontKey, nullptr));
}
int rowFor(int size)
{
    int row = 0;
    while (row < 5 && sizes[row] < size) ++row;
    return row;
}
int glyph(char c) { return (c >= 32 && c <= 126 ? c : '?') - 32; }
int measure(std::string_view value, int row)
{
    int width = 0;
    for (char c : value) width += advances[row][glyph(c)];
    return width;
}
void color(SDL_Renderer* r, SDL_Color c) { SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a); }
}

bool initialize(SDL_Renderer* r)
{
    if (font(r)) return true;
    auto* surface = SDL_LoadPNG_IO(SDL_IOFromConstMem(atlas, sizeof(atlas)), true);
    if (!surface) return false;
    auto* texture = SDL_CreateTextureFromSurface(r, surface);
    SDL_DestroySurface(surface);
    if (!texture) return false;
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    // SDL destroys all associated textures with this renderer. No global cache.
    return SDL_SetPointerProperty(SDL_GetRendererProperties(r), fontKey, texture);
}

void fill(SDL_Renderer* r, SDL_FRect b, SDL_Color c)
{
    color(r,c);
    SDL_RenderFillRect(r,&b);
}
void border(SDL_Renderer* r, SDL_FRect b, SDL_Color c)
{
    color(r,c);
    SDL_RenderRect(r,&b);
}
void box(SDL_Renderer* r, SDL_FRect b, SDL_Color background, SDL_Color edge)
{
    fill(r,b,background);
    border(r,b,edge);
}

void text(SDL_Renderer* r, SDL_FRect b, std::string_view value, int size, SDL_Color c, Align align)
{
    if (value.empty() || b.w <= 0 || b.h <= 0) return;
    auto* texture = font(r);
    if (!texture)
    {
        // Standalone board renderers without a HUD still have legible tokens.
        color(r,c);
        SDL_RenderDebugText(r,b.x + (b.w - value.size()*8.f)/2,b.y + b.h/2-4,std::string(value).c_str());
        return;
    }
    const int row = rowFor(size);
    const int width = measure(value,row);
    const float scale = std::min(static_cast<float>(size)/sizes[row], b.w/std::max(1,width));
    float x = b.x;
    if (align != Align::Left) x += (b.w - width*scale) * (align == Align::Right ? 1.f : .5f);
    SDL_SetTextureColorMod(texture,c.r,c.g,c.b);
    SDL_SetTextureAlphaMod(texture,c.a);
    for (char letter : value)
    {
        const int g = glyph(letter);
        const float advance = static_cast<float>(advances[row][g]);
        if (letter != ' ')
        {
            const SDL_FRect source{48.f*(g%16), 48.f*(row*6+g/16), advance+8, 48};
            const SDL_FRect target{std::round(x-4*scale), std::round(b.y+b.h/2-24*scale), source.w*scale, 48*scale};
            SDL_RenderTexture(r,texture,&source,&target);
        }
        x += advance*scale;
    }
}
void wrap(SDL_Renderer* r, SDL_FRect b, std::string_view value, int size, SDL_Color c)
{
    const int row = rowFor(size);
    const float step = size + 2.f;
    for (float y=b.y; y+step<=b.y+b.h && !value.empty(); y+=step)
    {
        auto n = value.size();
        if (y+2*step<=b.y+b.h)
            while (n && measure(value.substr(0,n),row)>b.w)
            {
                const auto space = value.rfind(' ',n-1);
                if (space == std::string_view::npos || !space) break;
                n = space;
            }
        text(r,{b.x,y,b.w,step},value.substr(0,n),size,c);
        value.remove_prefix(std::min(value.size(),n+1));
    }
}
void detail(SDL_Renderer* r, float y, std::string_view value, float x, float width)
{
    SDL_Color c{};
    SDL_GetRenderDrawColor(r,&c.r,&c.g,&c.b,&c.a);
    text(r,{x,y-2,width,14},value,14,c);
}

Clip::Clip(SDL_Renderer* r, SDL_FRect bounds) : renderer(r), enabled(SDL_RenderClipEnabled(r))
{
    SDL_GetRenderClipRect(r,&previous);
    SDL_Rect next{static_cast<int>(bounds.x),static_cast<int>(bounds.y),static_cast<int>(bounds.w),static_cast<int>(bounds.h)};
    if (enabled && !SDL_GetRectIntersection(&next,&previous,&next)) next = {};
    SDL_SetRenderClipRect(r,&next);
}
Clip::~Clip() { SDL_SetRenderClipRect(renderer,enabled ? &previous : nullptr); }
}
