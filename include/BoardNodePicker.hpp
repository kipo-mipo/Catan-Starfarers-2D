#pragma once
#include "BoardRenderer.hpp"
#include <optional>

// Inputs are logical renderer coordinates, after SDL's event conversion.
class BoardNodePicker
{
public:
    static std::optional<board::VertexCoord> pick(const board::BoardTopology& topology,
        const BoardRenderer& camera, SDL_FRect viewport, BoardPoint mouse, double radius = 12);
    void handleEvent(const SDL_Event& event, const board::BoardTopology& topology,
                     const BoardRenderer& camera, SDL_FRect viewport);
    void refresh(const board::BoardTopology& topology, const BoardRenderer& camera, SDL_FRect viewport);
    void clearHover() { hovered_.reset(); mouse_.reset(); }
    void clearSelection() { selected_.reset(); }
    void reset() { selected_.reset(); hovered_.reset(); mouse_.reset(); }
    const std::optional<board::VertexCoord>& selected() const { return selected_; }
    const std::optional<board::VertexCoord>& hovered() const { return hovered_; }
private:
    std::optional<BoardPoint> mouse_;
    std::optional<board::VertexCoord> selected_, hovered_;
};
