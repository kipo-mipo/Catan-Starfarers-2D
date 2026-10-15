#pragma once

#include "board/BoardTopology.hpp"
#include "MatchSetup.hpp"
#include <SDL3/SDL.h>

// Doubles preserve local geometry near the board format's coordinate limits.
struct BoardPoint
{
    double x = 0;
    double y = 0;
};

struct BoardPresentation
{
    // Temporary development presentation; authoritative contents remain separate.
    bool revealAllDiscoveryForTesting = true;
};

class BoardRenderer
{
public:
    void reset();
    void fit(const board::BoardTopology& topology, SDL_FRect viewport);
    // Input must already be converted to SDL renderer coordinates.
    void handleEvent(const SDL_Event& event, SDL_FRect viewport);
    void render(SDL_Renderer* renderer, const board::BoardDefinition& definition,
                const board::BoardTopology& topology, SDL_FRect viewport,
                const ResolvedMatchSetup* setup = nullptr, BoardPresentation presentation = {}) const;

    static BoardPoint world(board::VertexCoord vertex);
    BoardPoint toScreen(BoardPoint point, SDL_FRect viewport) const;
    BoardPoint toWorld(BoardPoint point, SDL_FRect viewport) const;

private:
    BoardPoint center_;
    double scale_ = 32;
    bool dragging_ = false;
};
