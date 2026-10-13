#include <SDL3/SDL_main.h>

#include "Game.hpp"

int main(int, char*[])
{
    Game game;

    if (!game.init())
    {
        game.shutdown();
        return 1;
    }

    game.run();
    game.shutdown();

    return 0;
}
