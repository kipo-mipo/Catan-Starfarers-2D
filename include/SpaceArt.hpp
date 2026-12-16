#pragma once
#include <SDL3/SDL.h>
#include <array>

namespace art
{
// In the shared PlanetResource / ResourceCard order.
constexpr std::array<SDL_Color,5> resources{{
    {205,65,68,255}, {235,145,45,255}, {65,130,225,255}, {65,180,100,255}, {191,95,215,255}}};
enum class Icon { Booster, Pod, Cannon, Ship, Port, Medal, Alliance };
void icon(SDL_Renderer*, Icon, SDL_FRect);
void resource(SDL_Renderer*, int index, SDL_FRect);
bool initialize(SDL_Renderer*);
void invalidate(SDL_Renderer*);
void freighter(SDL_Renderer*, SDL_FPoint);
void stars(SDL_Renderer*, SDL_FRect);
void planet(SDL_Renderer*, SDL_FPoint, float radius, SDL_Color, Uint32 seed, double seconds = 0);
enum class Piece { Colony, Spaceport, ColonyShip, TradeShip };
void piece(SDL_Renderer*, SDL_FPoint, SDL_Color, Piece);
}
