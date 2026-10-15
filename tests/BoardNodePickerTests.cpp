#include "BoardNodePicker.hpp"
#include <iostream>
#include <stdexcept>

void check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
int main()
{
    try
    {
        board::BoardDefinition definition;
        definition.hexes.push_back({{0, 0}});
        definition.hexes.push_back({{1, 0}});
        const board::BoardTopology topology(definition);
        BoardRenderer camera;
        constexpr SDL_FRect viewport{500, 110, 760, 590};
        BoardNodePicker picker;
        const auto verify = [&] {
            for (const auto& node : topology.nodes())
            {
                const auto p = camera.toScreen(BoardRenderer::world(node.coord), viewport);
                check(BoardNodePicker::pick(topology, camera, viewport, p) == node.coord, "Pick arbitrary stable vertex");
                check(BoardNodePicker::pick(topology, camera, viewport, {p.x + 4, p.y - 3}) == node.coord, "Nearest within radius");
            }
        };
        verify();
        const auto upper = camera.toScreen(BoardRenderer::world({1, -1}), viewport);
        const auto lower = camera.toScreen(BoardRenderer::world({1, 1}), viewport);
        check(BoardNodePicker::pick(topology, camera, viewport,
            {upper.x, (upper.y + lower.y) / 2}, 20) == board::VertexCoord{1, -1}, "Coordinate tie-breaker");
        SDL_Event event{}; event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.button = SDL_BUTTON_MIDDLE; event.button.x = 800; event.button.y = 400;
        camera.handleEvent(event, viewport);
        event = {}; event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.x = 830; event.motion.y = 420; event.motion.xrel = 30; event.motion.yrel = 20;
        camera.handleEvent(event, viewport); verify();
        event = {}; event.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.mouse_x = 880; event.wheel.mouse_y = 405; event.wheel.y = 2;
        camera.handleEvent(event, viewport); verify();
        auto selected = topology.nodes().front().coord;
        auto p = camera.toScreen(BoardRenderer::world(selected), viewport);
        event = {}; event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.button = SDL_BUTTON_LEFT; event.button.x = static_cast<float>(p.x); event.button.y = static_cast<float>(p.y);
        picker.handleEvent(event, topology, camera, viewport);
        check(picker.selected() == selected && picker.hovered() == selected, "Local selection and hover");
        event.button.x = 100; event.button.y = 390;
        picker.handleEvent(event, topology, camera, viewport);
        check(picker.selected() == selected && !picker.hovered(), "UI click ignored and hover cleared");
        check(!BoardNodePicker::pick(topology, camera, viewport, {499, 400}), "Outside viewport ignored");
        event.button.x = 510; event.button.y = 120;
        picker.handleEvent(event, topology, camera, viewport);
        check(!picker.selected(), "Empty board clears selection");

        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy"); SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        check(SDL_Init(SDL_INIT_VIDEO), "SDL init");
        SDL_Window* window = SDL_CreateWindow("Picker test", 1920, 1080, SDL_WINDOW_RESIZABLE);
        SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
        check(renderer && SDL_SetRenderLogicalPresentation(renderer, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX), "Logical presentation");
        for (const auto size : {SDL_Point{1920,1080}, SDL_Point{900,900}})
        {
            SDL_SetWindowSize(window, size.x, size.y);
            SDL_RenderClear(renderer); SDL_RenderPresent(renderer);
            float x = 0, y = 0;
            SDL_RenderCoordinatesToWindow(renderer, static_cast<float>(p.x), static_cast<float>(p.y), &x, &y);
            event.button.windowID = SDL_GetWindowID(window); event.button.x = x; event.button.y = y;
            check(SDL_ConvertEventToRenderCoordinates(renderer, &event), "Convert resized input");
            picker.handleEvent(event, topology, camera, viewport);
            check(picker.selected() == selected, "Resize and letterbox retain stable selection");
        }
        SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); SDL_Quit();
        std::cout << "Node picking, pan, zoom, local state and logical resize passed.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
