#pragma once

#include "board/BoardDefinition.hpp"
#include "board/BoardTopology.hpp"

#include <filesystem>
#include <optional>
#include <string>

// Immutable map configuration and derived adjacency, not future gameplay state.
struct MatchBoardData
{
    explicit MatchBoardData(board::BoardDefinition definition);
    board::BoardDefinition definition;
    board::BoardTopology topology;
};

class MatchBoard
{
public:
    // Called once on the match transition. A failure clears any previous map.
    bool load(const std::filesystem::path& path);
    bool load(board::BoardDefinition definition);
    void reset();
    const std::optional<MatchBoardData>& data() const { return data_; }
    const std::string& error() const { return error_; }

private:
    std::optional<MatchBoardData> data_;
    std::string error_;
};
