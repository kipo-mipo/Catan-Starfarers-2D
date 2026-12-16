#include <SDL3/SDL_main.h>

#include "Game.hpp"

#include <string_view>

int main(int argc, char* argv[])
{
    Game game;

    bool preview=false;
    for (int i=1;i<argc;++i) if (std::string_view(argv[i])=="--mobile-preview") preview=true;
    if (!game.init(preview))
    {
        game.shutdown();
        return 1;
    }

    game.run();
    game.shutdown();

    return 0;
}
