#pragma once

#include "board/HexCoord.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace editor
{
struct Point
{
    double x = 0;
    double y = 0;
};

inline Point world(board::VertexCoord vertex) { return {0.8660254037844386 * vertex.x, 0.5 * vertex.y}; }
inline Point world(board::HexCoord hex) { return {1.7320508075688772 * (hex.q + 0.5 * hex.r), 1.5 * hex.r}; }

// One transform is shared by drawing and picking. World math uses doubles so
// nearby corners remain distinct even at large supported coordinates.
struct Camera
{
    Point center;
    double scale = 64;

    Point toScreen(Point point, Point origin, Point size) const
    {
        return {origin.x + size.x / 2 + (point.x - center.x) * scale,
                origin.y + size.y / 2 + (point.y - center.y) * scale};
    }
    Point toWorld(Point point, Point origin, Point size) const
    {
        return {center.x + (point.x - origin.x - size.x / 2) / scale,
                center.y + (point.y - origin.y - size.y / 2) / scale};
    }
    void zoomAt(double factor, Point mouse, Point origin, Point size)
    {
        const auto before = toWorld(mouse, origin, size);
        scale = std::clamp(scale * factor, 0.00001, 220.0);
        const auto after = toWorld(mouse, origin, size);
        center.x += before.x - after.x;
        center.y += before.y - after.y;
    }
};

inline std::optional<board::HexCoord> hexAt(Point point)
{
    const double q = point.x / 1.7320508075688772 - point.y / 3;
    const double r = point.y * 2 / 3;
    if (!std::isfinite(q) || !std::isfinite(r)
        || std::abs(q) > board::MaxHexCoordinate + 2.0 || std::abs(r) > board::MaxHexCoordinate + 2.0) return {};
    double roundedQ = std::round(q);
    double roundedR = std::round(r);
    const double s = -q - r;
    const double roundedS = std::round(s);
    const double dq = std::abs(roundedQ - q);
    const double dr = std::abs(roundedR - r);
    if (dq > dr && dq > std::abs(roundedS - s)) roundedQ = -roundedR - roundedS;
    else if (dr > std::abs(roundedS - s)) roundedR = -roundedQ - roundedS;
    const board::HexCoord result{static_cast<int>(roundedQ), static_cast<int>(roundedR)};
    return board::isValid(result) ? std::optional{result} : std::nullopt;
}

inline double distanceToSegment(Point point, Point a, Point b)
{
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double lengthSquared = dx * dx + dy * dy;
    const double t = lengthSquared > 0 ? std::clamp(((point.x - a.x) * dx + (point.y - a.y) * dy) / lengthSquared, 0.0, 1.0) : 0;
    return std::hypot(point.x - a.x - t * dx, point.y - a.y - t * dy);
}
}
