#include "Button.hpp"

#include <cstdlib>
#include <iostream>

void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << message << ": " << SDL_GetError() << '\n';
        std::exit(1);
    }
}

SDL_Event mouseEvent(Uint32 type, float x, float y, Uint8 button = SDL_BUTTON_LEFT)
{
    SDL_Event event{};
    event.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION)
    {
        event.motion.x = x;
        event.motion.y = y;
    }
    else
    {
        event.button.x = x;
        event.button.y = y;
        event.button.button = button;
    }
    return event;
}

int main()
{
    Button button({20, 30, 120, 60}, "OK");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_MOTION, 30, 40));
    check(button.isHovered(), "Mouse inside should hover");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_MOTION, 140, 40));
    check(!button.isHovered(), "Right edge should be outside");
    check(!button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 30, 40)),
          "Release without press must not click");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 30, 40));
    check(button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 30, 40)),
          "Press and release inside should click");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 30, 40));
    button.setBounds({20, 30, 120, 60});
    check(button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 30, 40)),
          "Unchanged per-frame layout must preserve a held press");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 30, 40));
    button.setBounds({21, 30, 120, 60});
    check(!button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 30, 40)),
          "A real layout change cancels the old press");
    button.setBounds({20, 30, 120, 60});
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 0, 0));
    check(!button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 30, 40)),
          "Press outside must not click");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 30, 40));
    check(!button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 0, 0)),
          "Release outside must not click");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 30, 40, SDL_BUTTON_RIGHT));
    check(!button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 30, 40, SDL_BUTTON_RIGHT)),
          "Right click must not activate");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 30, 40));
    SDL_Event focusLost{};
    focusLost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    button.handleEvent(focusLost);
    check(!button.isHovered(), "Focus loss should clear hover");
    check(!button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 30, 40)),
          "Focus loss should cancel press");

    button.setPosition(40, 50);
    button.setSize(80, 40);
    button.setColors({{10, 20, 30, 255}, {40, 50, 60, 255}, {255, 255, 255, 255}});
    SDL_Surface* surface = SDL_CreateSurface(160, 120, SDL_PIXELFORMAT_RGBA32);
    check(surface != nullptr, "Create test surface");
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    check(renderer != nullptr, "Create software renderer");
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    button.render(renderer);
    SDL_RenderPresent(renderer);
    Uint8 r, g, b, a;
    check(SDL_ReadSurfacePixel(surface, 41, 51, &r, &g, &b, &a), "Read normal pixel");
    check(r == 10 && g == 20 && b == 30, "Normal background color");

    // The 2x bitmap label occupies a 32x16 box centered at (80,70).
    int textPixels = 0;
    for (int y = 0; y < surface->h; ++y)
    {
        for (int x = 0; x < surface->w; ++x)
        {
            SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
            if (r == 255 && g == 255 && b == 255)
            {
                ++textPixels;
                check(x >= 64 && x < 96 && y >= 62 && y < 78, "Text must be centered");
            }
        }
    }
    check(textPixels > 0, "Label must render");
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_MOTION, 41, 51));
    button.render(renderer);
    SDL_RenderPresent(renderer);
    SDL_ReadSurfacePixel(surface, 41, 51, &r, &g, &b, &a);
    check(r == 40 && g == 50 && b == 60, "Hover background color");
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    const SDL_Rect clip{74, 64, 12, 10};
    SDL_SetRenderClipRect(renderer, &clip);
    button.render(renderer);
    SDL_RenderPresent(renderer);
    SDL_Rect restored{}; SDL_GetRenderClipRect(renderer, &restored);
    check(SDL_RectsEqual(&clip, &restored), "Scaled button labels preserve caller clip");
    int clippedTextPixels = 0;
    for (int y = 0; y < surface->h; ++y)
        for (int x = 0; x < surface->w; ++x)
        {
            SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
            if (r || g || b)
                check(x >= 74 && x < 86 && y >= 64 && y < 74, "Button and enlarged text obey the viewport");
            if (r == 255 && g == 255 && b == 255) ++clippedTextPixels;
        }
    check(clippedTextPixels > 0, "Partially clipped text still draws inside the viewport");
    SDL_SetRenderClipRect(renderer, nullptr);
    button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 41, 51));
    button.setVisible(false);
    check(!button.isVisible() && !button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 41, 51)),
        "Hidden controls cannot receive a stale release");
    button.setVisible(true);
    check(!button.handleEvent(mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, 41, 51)), "Showing a control cancels old presses");
    button.setVisible(false);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255); SDL_RenderClear(renderer); button.render(renderer); SDL_RenderPresent(renderer);
    SDL_ReadSurfacePixel(surface, 41, 51, &r, &g, &b, &a);
    check(!r && !g && !b, "Hidden controls draw no grey placeholder");
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
    std::cout << "Button checks passed\n";
}
