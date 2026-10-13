#include "LobbyIdentityPanel.hpp"

#include <cstdlib>
#include <iostream>

void check(bool condition, const char* message)
{
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
SDL_Event mouse(Uint32 type, float x, float y)
{
    SDL_Event event{};
    event.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) { event.motion.x = x; event.motion.y = y; }
    else { event.button.button = SDL_BUTTON_LEFT; event.button.x = x; event.button.y = y; }
    return event;
}
int main(int argc, char** argv)
{
    LobbyIdentityPanel panel;
    auto click = [&](float x, float y) {
        panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y), nullptr);
        panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_UP, x, y), nullptr);
    };
    auto type = [&](const char* text) {
        SDL_Event event{}; event.type = SDL_EVENT_TEXT_INPUT; event.text.text = text;
        panel.handleEvent(event, nullptr);
    };
    auto key = [&](SDL_Keycode code, SDL_Keymod mod = SDL_KMOD_NONE) {
        SDL_Event event{}; event.type = SDL_EVENT_KEY_DOWN; event.key.key = code; event.key.mod = mod;
        panel.handleEvent(event, nullptr);
    };
    type("Ignored");
    check(panel.name() == "Player", "Text input must require focus");
    click(100, 205);
    type("Kiera Star");
    check(panel.name() == "Kiera Star", "Clicking the name selects the default for replacement");
    key(SDLK_HOME); type("A"); key(SDLK_DELETE);
    check(panel.name() == "Aiera Star", "Support insertion and Delete at the caret");
    key(SDLK_END); key(SDLK_BACKSPACE);
    check(panel.name() == "Aiera Sta", "Support Backspace");
    key(SDLK_A, SDL_KMOD_CTRL); type("12345678901234567890123456789");
    check(panel.name().size() == 24, "Bound the editable name length");
    key(SDLK_A, SDL_KMOD_CTRL); key(SDLK_BACKSPACE);
    check(panel.name() == "Player", "Empty names must use the visible fallback");
    type("Kiera\n\t");
    check(panel.name() == "Kiera", "Control characters must not enter the name");
    key(SDLK_RETURN); type("Ignored");
    check(panel.name() == "Kiera", "Enter must end text editing");
    click(235, 318);
    check(panel.color() == PlayerColor{255, 0, 0}, "Wheel right edge must select saturated red");
    click(170, 318);
    check(panel.color() == PlayerColor{255, 255, 255}, "Wheel center must select white at full brightness");
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 200, 318), nullptr);
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 500, 318), nullptr);
    check(panel.color() == PlayerColor{255, 0, 0}, "Dragging outside wheel must clamp saturation");
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    panel.handleEvent(lost, nullptr);
    panel.handleEvent(mouse(SDL_EVENT_MOUSE_MOTION, 170, 318), nullptr);
    check(panel.color() == PlayerColor{255, 0, 0}, "Focus loss must stop wheel dragging");
    click(138, 373.4f);
    check(panel.color().g >= 254 && panel.color().r <= 5 && panel.color().b <= 5, "Wheel must also reach green");
    click(138, 262.6f);
    check(panel.color().b >= 254 && panel.color().r <= 5 && panel.color().g <= 5, "Wheel must also reach blue");
    click(235, 318);

    SDL_Surface* surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    check(surface != nullptr, "Create render surface");
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    check(renderer != nullptr, "Create software renderer");
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    SDL_RenderClear(renderer);
    panel.render(renderer);
    SDL_RenderPresent(renderer);
    Uint8 r, g, b, a;
    SDL_ReadSurfacePixel(surface, 210, 318, &r, &g, &b, &a);
    check(r > 240 && g < 130 && b < 130 && a == 255, "Wheel must render opaque hue and saturation");
    if (argc > 1) check(SDL_SavePNG(surface, argv[1]), "Save identity panel preview");
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
    std::cout << "Lobby identity input and rendering checks passed\n";
}
