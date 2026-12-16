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

void invalidate(SDL_Renderer* r)
{
    if (auto* texture=font(r)) SDL_DestroyTexture(texture);
    SDL_ClearProperty(SDL_GetRendererProperties(r),fontKey);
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

int textWidth(std::string_view value,int size)
{
    const int row=rowFor(size);
    return measure(value,row)*size/sizes[row];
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
    const float step = size + 4.f;
    if (measure(value,row)*float(size)/sizes[row]<=b.w)
    {
        text(r,b,value,size,c);
        return;
    }
    for (float y=b.y; y+step<=b.y+b.h && !value.empty(); y+=step)
    {
        auto n = value.size();
        if (y+2*step<=b.y+b.h)
            while (n && measure(value.substr(0,n),row)*float(size)/sizes[row]>b.w)
            {
                const auto space = value.rfind(' ',n-1);
                if (space == std::string_view::npos || !space) break;
                n = space;
            }
        text(r,{b.x,y,b.w,step},value.substr(0,n),size,c);
        value.remove_prefix(std::min(value.size(),n+1));
    }
}
void identity(SDL_Renderer* r, SDL_FRect b, std::string_view name, SDL_Color player)
{
    const float y = b.y+b.h/2;
    box(r,{b.x,y-10,20,20},player,muted);
    text(r,{b.x+30,b.y,b.w-30,b.h},name,bodySize);
}

void progress(SDL_Renderer* r, SDL_FRect b, int count, int capacity)
{
    const float step = b.w/capacity;
    for (int i=0; i<capacity; ++i)
        fill(r,{b.x+step*i,b.y,step-4,b.h},i<count ? cyan : line);
}

void scrollbar(SDL_Renderer* r, SDL_FRect b, int offset, int visible, int total)
{
    if (total<=visible) return;
    const float thumb = std::max(18.f,b.h*visible/total);
    fill(r,{b.x+b.w-5,b.y,5,b.h},line);
    fill(r,{b.x+b.w-5,b.y+(b.h-thumb)*offset/(total-visible),5,thumb},cyan);
}

int wheelSteps(const SDL_Event& e)
{
    const float dy = e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
    if (!std::isfinite(dy)) return 0;
    return int(std::clamp(dy>0 ? std::ceil(dy) : std::floor(dy),-100.f,100.f));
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
