#pragma once
#include "SectorCatalog.hpp"
#include "board/BoardDefinition.hpp"
#include <filesystem>
#include <vector>

namespace assets
{
std::vector<std::filesystem::path> boards();
board::BoardDefinition boardFile(const std::filesystem::path&);
SectorCatalog catalog(const std::filesystem::path&);
void verifyBundle();
std::filesystem::path userDirectory();
}
