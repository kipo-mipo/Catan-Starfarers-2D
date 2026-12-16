#pragma once

#include "board/BoardTopology.hpp"
#include "DiscoveryState.hpp"
#include "BoardState.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

// Doubles preserve local geometry near the board format's coordinate limits.
struct BoardPoint
{
    double x = 0;
    double y = 0;
};

struct BoardPresentation
{
    std::uint64_t highlightRevision = 0;
    const BoardState* state = nullptr;
    double seconds = 0; // Cosmetic clock, independent of authoritative revisions.
    int inspectingPlayer = 0;
    static float markerRadius(float base, double seconds);
    static void marker(SDL_Renderer*, BoardPoint, float base, double seconds);
    static void outline(SDL_Renderer*, BoardPoint, float radius, SDL_Color);
    static double advance(double time, float delta)
    {
        if (!std::isfinite(delta) || delta <= 0) return time;
        // Every surface completes an integer number of turns in two minutes.
        return std::fmod(time + std::min(delta, .25f), 120.0);
    }
};

class BoardRenderer
{
public:
    void reset();
    bool fitted() const { return fitted_; }
    void fit(const board::BoardTopology& topology, SDL_FRect viewport);
    // Input must already be converted to SDL renderer coordinates.
    void transform(SDL_FPoint from,SDL_FPoint to,double ratio,SDL_FRect viewport);
    void handleEvent(const SDL_Event& event, SDL_FRect viewport);
    void render(SDL_Renderer* renderer, const board::BoardDefinition& definition,
                const board::BoardTopology& topology, SDL_FRect viewport,
                const PublicMatchSetup* setup = nullptr, BoardPresentation presentation = {}) const;

    static BoardPoint world(board::VertexCoord vertex);
    static BoardPoint stationSlotWorld(board::VertexCoord center, int dockIndex);
    BoardPoint toScreen(BoardPoint point, SDL_FRect viewport) const;
    BoardPoint toWorld(BoardPoint point, SDL_FRect viewport) const;

private:
    BoardPoint center_;
    double scale_ = 32;
    bool dragging_ = false;
    bool fitted_ = false;
};
