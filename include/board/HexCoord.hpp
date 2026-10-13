#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <utility>

namespace board
{
struct HexCoord
{
    int q = 0;
    int r = 0;
    auto operator<=>(const HexCoord&) const = default;
};

struct VertexCoord
{
    int x = 0;
    int y = 0;
    auto operator<=>(const VertexCoord&) const = default;
};

// A persistent edge key always sorts its two coordinate endpoints.
struct EdgeKey
{
    VertexCoord a;
    VertexCoord b;

    EdgeKey() = default;
    EdgeKey(VertexCoord first, VertexCoord second) : a(first), b(second)
    {
        if (b < a) std::swap(a, b);
    }
    auto operator<=>(const EdgeKey&) const = default;
};

using NodeId = std::uint32_t;
using EdgeId = std::uint32_t;

// Board format limits protect integer arithmetic and interactive editing.
inline constexpr int MaxHexCoordinate = 1'000'000;
inline constexpr std::size_t MaxHexCount = 10'000;
bool isValid(HexCoord hex);
std::array<VertexCoord, 6> corners(HexCoord hex);
std::array<HexCoord, 6> neighbors(HexCoord hex);
}
