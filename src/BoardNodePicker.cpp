#include "BoardNodePicker.hpp"
#include <cmath>

namespace
{
bool inside(SDL_FRect v, BoardPoint p)
{
    return p.x >= v.x && p.y >= v.y && p.x < v.x + v.w && p.y < v.y + v.h;
}
}
std::optional<board::VertexCoord> BoardNodePicker::pick(const board::BoardTopology& topology,
    const BoardRenderer& camera, SDL_FRect viewport, BoardPoint mouse, double radius)
{
    if (!inside(viewport, mouse) || !std::isfinite(radius) || radius < 0) return std::nullopt;
    std::optional<board::VertexCoord> best;
    double distance = radius * radius;
    for (const auto& node : topology.nodes())
    {
        const auto p = camera.toScreen(BoardRenderer::world(node.coord), viewport);
        if (!inside(viewport, p)) continue;
        const double dx = p.x - mouse.x, dy = p.y - mouse.y;
        const double candidate = dx * dx + dy * dy;
        if (candidate < distance || (candidate == distance && (!best || node.coord < *best)))
        { distance = candidate; best = node.coord; }
    }
    return best;
}
void BoardNodePicker::refresh(const board::BoardTopology& topology, const BoardRenderer& camera, SDL_FRect viewport)
{
    hovered_ = mouse_ ? pick(topology, camera, viewport, *mouse_) : std::nullopt;
}
void BoardNodePicker::handleEvent(const SDL_Event& event, const board::BoardTopology& topology,
    const BoardRenderer& camera, SDL_FRect viewport)
{
    if (event.type == SDL_EVENT_MOUSE_MOTION) mouse_ = BoardPoint{event.motion.x, event.motion.y};
    if (event.type == SDL_EVENT_MOUSE_WHEEL) mouse_ = BoardPoint{event.wheel.mouse_x, event.wheel.mouse_y};
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP)
        mouse_ = BoardPoint{event.button.x, event.button.y};
    if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE || event.type == SDL_EVENT_WINDOW_FOCUS_LOST) mouse_.reset();
    refresh(topology, camera, viewport);
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT
        && mouse_ && inside(viewport, *mouse_)) selected_ = hovered_;
}
