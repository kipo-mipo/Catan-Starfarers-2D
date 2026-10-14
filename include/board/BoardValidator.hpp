#pragma once

#include "board/BoardDefinition.hpp"

#include <set>

namespace board
{
class BoardTopology;
enum class Severity { Error, Warning };
// Editing permits incomplete setup; completed maps require tagged starts.
enum class ValidationMode { Complete, Editing };
struct ValidationIssue
{
    Severity severity;
    std::string message;
};

class BoardValidator
{
public:
    // Games may append their own issues without changing general topology rules.
    static std::vector<ValidationIssue> validate(const BoardDefinition& definition, ValidationMode mode = ValidationMode::Complete);
    static bool hasErrors(const std::vector<ValidationIssue>& issues);
    // Occupied sector nodes and their ordinary edge-neighbors are unavailable.
    static std::set<VertexCoord> blockedWormholeNodes(const BoardDefinition& definition, const BoardTopology& topology);
};
}
