#include "MatchBoard.hpp"

#include "board/BoardSerializer.hpp"
#include "board/BoardValidator.hpp"

#include <iostream>
#include <stdexcept>
#include <utility>

MatchBoardData::MatchBoardData(board::BoardDefinition source)
    : definition(std::move(source)), topology(definition)
{
}

bool MatchBoard::load(const std::filesystem::path& path)
{
    reset();
    try
    {
        return load(board::BoardSerializer::load(path));
    }
    catch (const std::exception& exception)
    {
        error_ = "Could not load " + path.generic_string() + ":\n" + exception.what();
        std::cerr << error_ << '\n';
        return false;
    }
}

bool MatchBoard::load(board::BoardDefinition definition)
{
    reset();
    try
    {
        std::string errors;
        for (const auto& issue : board::BoardValidator::validate(definition))
        {
            if (issue.severity == board::Severity::Error) errors += issue.message + '\n';
            else std::clog << "Board warning: " << issue.message << '\n';
        }
        if (!errors.empty()) throw std::runtime_error(errors);
        if (definition.hexes.empty()) throw std::runtime_error("The board has no hexagons to display.");
        // emplace constructs both owned values together; no borrowed references.
        data_.emplace(std::move(definition));
        return true;
    }
    catch (const std::exception& exception)
    {
        error_ = std::string("Could not initialize board:\n") + exception.what();
        std::cerr << error_ << '\n';
        return false;
    }
}

void MatchBoard::reset()
{
    data_.reset();
    error_.clear();
}
