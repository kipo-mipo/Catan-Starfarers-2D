#include <SDL3/SDL_main.h>

#include "EditorApp.hpp"

#include <iostream>
#include <string_view>

int main(int argc, char* argv[])
{
    bool smokeTest = false;
    std::filesystem::path path;
    std::filesystem::path screenshot;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view argument(argv[i]);
        if (argument == "--smoke-test") smokeTest = true;
        else if (argument == "--screenshot" && i + 1 < argc) screenshot = editor::pathFromUtf8(argv[++i]);
        else path = editor::pathFromUtf8(argv[i]);
    }
    try
    {
        editor::EditorApp app;
        return app.run(path, smokeTest, screenshot);
    }
    catch (const std::exception& exception)
    {
        std::cerr << "BoardEditor: " << exception.what() << '\n';
        return 1;
    }
}
