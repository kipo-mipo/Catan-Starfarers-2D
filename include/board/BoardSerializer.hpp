#pragma once

#include "board/BoardDefinition.hpp"

#include <filesystem>
#include <string_view>

namespace board
{
class BoardSerializer
{
public:
    // Failures throw std::runtime_error with a user-facing diagnostic.
    static BoardDefinition fromJson(std::string_view text);
    static std::string toJson(const BoardDefinition& definition);
    static BoardDefinition load(const std::filesystem::path& path);
    static void save(const BoardDefinition& definition, const std::filesystem::path& path);
};
}
