#include <SDL3/SDL_main.h>

#include "Game.hpp"

#include <filesystem>
#include <string_view>

namespace
{
void locateGameAssets()
{
    namespace fs = std::filesystem;
    std::error_code error;
    if (fs::is_directory("assets/boards", error)) return;

    // Desktop launchers can start outside the project. Check beside the
    // executable, then the roots of single- and multi-config CMake builds.
    const char* base = SDL_GetBasePath();
    if (!base) return;
    auto root = fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(base))).parent_path();
    for (int depth = 0; depth <= 2; ++depth, root = root.parent_path())
    {
        if (fs::is_directory(root / "assets/boards", error)
            && fs::is_regular_file(root / "assets/sectors/starfarers_sector_catalog.json", error))
        {
            fs::current_path(root, error);
            return;
        }
    }
}
}

int main(int, char*[])
{
    locateGameAssets();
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
