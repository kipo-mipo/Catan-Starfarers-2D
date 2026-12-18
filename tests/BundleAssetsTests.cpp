#include "GameAssets.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>

int main()
{
    if (!SDL_Init(0)) return 1;
    try
    {
        namespace fs=std::filesystem;
        const fs::path base(SDL_GetBasePath());
        const auto files=assets::boards();
        for (const auto& entry:fs::directory_iterator(base/"assets/boards"))
        {
            const auto path=entry.path().lexically_relative(base);
            if (path.extension()==".json" && std::find(files.begin(),files.end(),path)==files.end())
                throw std::runtime_error("Packaged board missing from manifest");
        }
        assets::verifyBundle();
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        SDL_Quit();
        return 1;
    }
    SDL_Quit();
}
