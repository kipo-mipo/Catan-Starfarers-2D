#include "GameAssets.hpp"
#include "board/BoardSerializer.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <memory>
#include <stdexcept>

namespace assets
{
namespace fs=std::filesystem;
namespace
{
fs::path utf8Path(const char* name)
{
    return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(name)));
}
fs::path resolve(const fs::path& path)
{
    if (path.is_absolute()) return path;
#if defined(SDL_PLATFORM_ANDROID)
    return path; // SDL_IOFromFile searches APK assets by relative name.
#elif defined(SDL_PLATFORM_IOS) || defined(STARFARERS_BUNDLE_TEST)
    // SDL returns NSBundle.resourcePath on iOS. Never probe outside the bundle.
    const auto* base=SDL_GetBasePath();
    if (!base) throw std::runtime_error(SDL_GetError());
    return utf8Path(base)/path;
#else
    if (fs::is_directory("assets/boards") || fs::is_regular_file(path)) return path;
    const auto* base=SDL_GetBasePath();
    if (!base) return path;
    fs::path root=utf8Path(base);
    // SDL includes the final separator. Search the executable directory and
    // two distinct parents, covering a Visual Studio build/Debug layout.
    if (!root.has_filename()) root=root.parent_path();
    for (int i=0;i<3;++i,root=root.parent_path())
        if (fs::is_directory(root/"assets/boards")) return root/path;
    return path;
#endif
}

std::string read(const fs::path& path,Sint64 limit)
{
    const auto name=resolve(path).generic_u8string();
    std::unique_ptr<SDL_IOStream,decltype(&SDL_CloseIO)> file(
        SDL_IOFromFile(reinterpret_cast<const char*>(name.c_str()),"rb"),SDL_CloseIO);
    if (!file) throw std::runtime_error(path.generic_string()+": "+SDL_GetError());
    const auto length=SDL_GetIOSize(file.get());
    if (length<0 || length>limit) throw std::runtime_error("Invalid asset size");
    std::string data(static_cast<std::size_t>(length),'\0');
    if (SDL_ReadIO(file.get(),data.data(),data.size())!=data.size())
        throw std::runtime_error("Incomplete asset read");
    return data;
}
}

std::vector<fs::path> boards()
{
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS) || defined(STARFARERS_BUNDLE_TEST)
    return {
#include "packaged_boards.inc"
    };
#else
    std::vector<fs::path> files;
    for (const auto& entry:fs::directory_iterator(resolve("assets/boards")))
    {
        auto ext=entry.path().extension().string();
        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
        if (entry.is_regular_file() && ext==".json") files.push_back(entry.path());
    }
    std::sort(files.begin(),files.end());
    return files;
#endif
}

board::BoardDefinition boardFile(const fs::path& path)
{
    return board::BoardSerializer::fromJson(read(path,16*1024*1024));
}
SectorCatalog catalog(const fs::path& path)
{
    return SectorCatalogLoader::fromJson(read(path,1024*1024));
}
void verifyBundle()
{
    const auto files=boards();
    if (files.empty()) throw std::runtime_error("Empty packaged board manifest");
    for (const auto& file:files) boardFile(file);
    if (catalog("assets/sectors/starfarers_sector_catalog.json").sectors.empty())
        throw std::runtime_error("Empty sector catalog");
}
fs::path userDirectory()
{
    std::unique_ptr<char,decltype(&SDL_free)> path(SDL_GetPrefPath("Starfarers","Starfarers2D"),SDL_free);
    if (!path) throw std::runtime_error(SDL_GetError());
    return utf8Path(path.get());
}
}
