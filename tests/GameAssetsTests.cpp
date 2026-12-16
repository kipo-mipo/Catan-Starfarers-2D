#include "GameAssets.hpp"
#include <SDL3/SDL.h>
#include <iostream>
#include <stdexcept>

int main()
{
    if (!SDL_Init(0))
    {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }
    try
    {
        const auto start = std::filesystem::current_path();
        if (std::filesystem::exists("assets"))
            throw std::runtime_error("Test must start outside the asset root");

        const auto boards = assets::boards();
        if (boards.size() != 1 || boards.front().filename() != "classic.json")
            throw std::runtime_error("Expected the fixture board");
        const auto classic = assets::boardFile(boards.front());
        if (classic.name != "Classic" || classic.sectors.empty())
            throw std::runtime_error("Could not read the Classic board");
        const auto catalog = assets::catalog("assets/sectors/starfarers_sector_catalog.json");
        if (catalog.sectors.empty() || std::filesystem::current_path() != start)
            throw std::runtime_error("Catalog loading must preserve the working directory");
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        SDL_Quit();
        return 1;
    }
    SDL_Quit();
}
