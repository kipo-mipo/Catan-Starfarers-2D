#include "EditorApp.hpp"

#include <imgui.h>

#include <algorithm>
#include <limits>

namespace editor
{
namespace
{
ImVec2 vector(Point point) { return {static_cast<float>(point.x), static_cast<float>(point.y)}; }
Point point(ImVec2 value) { return {value.x, value.y}; }
ImU32 sectorColor(board::SectorType type)
{
    if (type == board::SectorType::StartingPlanet) return IM_COL32(97, 221, 163, 255);
    if (type == board::SectorType::OneStar) return IM_COL32(250, 198, 83, 255);
    return IM_COL32(121, 177, 255, 255);
}
const char* sectorSymbol(board::SectorType type)
{
    if (type == board::SectorType::StartingPlanet) return "SP";
    return type == board::SectorType::OneStar ? "*" : "**";
}
}

Point EditorApp::locationWorld(const board::BoardLocation& location) const
{
    if (const auto* hex = std::get_if<board::HexCoord>(&location)) return world(*hex);
    if (const auto* vertex = std::get_if<board::VertexCoord>(&location)) return world(*vertex);
    const auto edge = std::get<board::EdgeKey>(location);
    const auto a = world(edge.a);
    const auto b = world(edge.b);
    return {(a.x + b.x) / 2, (a.y + b.y) / 2};
}

void EditorApp::drawCanvas()
{
    const auto origin = point(ImGui::GetCursorScreenPos());
    auto available = ImGui::GetContentRegionAvail();
    available.x = std::max(available.x, 1.0f);
    available.y = std::max(available.y, 1.0f);
    const auto size = point(available);
    ImGui::InvisibleButton("Board canvas", available, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    const auto& io = ImGui::GetIO();
    const auto mouse = point(io.MousePos);
    if (fitRequested_)
    {
        fitRequested_ = false;
        if (topology_.nodes().empty()) camera_ = {};
        else
        {
            Point low{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
            Point high{-low.x, -low.y};
            for (const auto& node : topology_.nodes())
            {
                const auto position = world(node.coord);
                low.x = std::min(low.x, position.x); low.y = std::min(low.y, position.y);
                high.x = std::max(high.x, position.x); high.y = std::max(high.y, position.y);
            }
            camera_.center = {(low.x + high.x) / 2, (low.y + high.y) / 2};
            camera_.scale = std::clamp(std::min(std::max(1.0, size.x - 100) / (high.x - low.x),
                                               std::max(1.0, size.y - 100) / (high.y - low.y)), 0.00001, 100.0);
        }
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0))
    {
        camera_.center.x -= io.MouseDelta.x / camera_.scale;
        camera_.center.y -= io.MouseDelta.y / camera_.scale;
    }
    if (hovered && io.MouseWheel != 0) camera_.zoomAt(std::pow(1.15, io.MouseWheel), mouse, origin, size);
    const auto screen = [&](Point position) { return camera_.toScreen(position, origin, size); };
    const auto hexUnderMouse = hovered ? hexAt(camera_.toWorld(mouse, origin, size)) : std::nullopt;
    const bool nodesOnly = tool_ == Tool::Vertex || tool_ == Tool::Wormhole || sectorTool(tool_).has_value();
    std::set<board::VertexCoord> occupiedNodes;
    for (const auto& sector : board_.sectors) occupiedNodes.insert(sector.node);
    std::optional<board::BoardLocation> location;
    double closestNode = 13;
    if (hovered && tool_ != Tool::Edge && (showVertices_ || nodesOnly || !board_.sectors.empty()))
        for (const auto& node : topology_.nodes())
        {
            const auto position = screen(world(node.coord));
            const double distance = std::hypot(mouse.x - position.x, mouse.y - position.y);
            if ((showVertices_ || nodesOnly || occupiedNodes.contains(node.coord)) && distance < closestNode)
                { closestNode = distance; location = node.coord; }
        }
    if (hovered && !location && (showEdges_ || tool_ == Tool::Edge) && !nodesOnly)
    {
        double closestEdge = 7;
        for (const auto& edge : topology_.edges())
        {
            const double distance = distanceToSegment(mouse, screen(world(edge.key.a)), screen(world(edge.key.b)));
            if (distance < closestEdge) { closestEdge = distance; location = edge.key; }
        }
    }
    if (!location && !nodesOnly && tool_ != Tool::Edge && hexUnderMouse && findHex(*hexUnderMouse)) location = *hexUnderMouse;
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clickCanvas(hexUnderMouse, location);

    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(vector(origin), vector({origin.x + size.x, origin.y + size.y}), true);
    draw->AddRectFilled(vector(origin), vector({origin.x + size.x, origin.y + size.y}), IM_COL32(18, 25, 35, 255));
    std::map<board::HexCoord, board::SectorType> footprints;
    for (const auto& sector : board_.sectors)
        if (const auto* node = topology_.findNode(sector.node))
            for (const auto hex : node->hexes) footprints.emplace(hex, sector.type);
    for (const auto& hex : board_.hexes)
    {
        const auto center = screen(world(hex.coord));
        const double radius = camera_.scale;
        if (center.x + radius < origin.x || center.x - radius > origin.x + size.x
            || center.y + radius < origin.y || center.y - radius > origin.y + size.y) continue;
        ImVec2 vertices[6];
        const auto corners = board::corners(hex.coord);
        for (int i = 0; i < 6; ++i) vertices[i] = vector(screen(world(corners[i])));
        const bool selected = selection_ && *selection_ == board::BoardLocation{hex.coord};
        const bool highlighted = hexUnderMouse == hex.coord && (tool_ == Tool::PlaceHex || tool_ == Tool::DeleteHex
            || (location && *location == board::BoardLocation{hex.coord}));
        auto fill = IM_COL32(38, 51, 69, 255);
        if (const auto sector = footprints.find(hex.coord); sector != footprints.end())
        {
            if (sector->second == board::SectorType::StartingPlanet) fill = IM_COL32(38, 78, 65, 255);
            else if (sector->second == board::SectorType::OneStar) fill = IM_COL32(81, 68, 39, 255);
            else fill = IM_COL32(39, 60, 89, 255);
        }
        if (highlighted) fill = tool_ == Tool::DeleteHex ? IM_COL32(130, 53, 59, 255) : IM_COL32(54, 82, 107, 255);
        if (selected) fill = IM_COL32(48, 98, 126, 255);
        draw->AddConvexPolyFilled(vertices, 6, fill);
        // A thin outline remains when the ordinary-edge overlay is hidden.
        draw->AddPolyline(vertices, 6, IM_COL32(69, 88, 108, 255), ImDrawFlags_Closed, 1);
        if (showCoordinates_ && camera_.scale >= 24)
        {
            const auto label = std::to_string(hex.coord.q) + ", " + std::to_string(hex.coord.r);
            const auto extent = ImGui::CalcTextSize(label.c_str());
            draw->AddText({static_cast<float>(center.x) - extent.x / 2, static_cast<float>(center.y) - extent.y / 2}, IM_COL32(225, 234, 244, 255), label.c_str());
        }
    }
    if (tool_ == Tool::PlaceHex && hexUnderMouse && !findHex(*hexUnderMouse))
    {
        ImVec2 vertices[6];
        const auto corners = board::corners(*hexUnderMouse);
        for (int i = 0; i < 6; ++i) vertices[i] = vector(screen(world(corners[i])));
        draw->AddConvexPolyFilled(vertices, 6, IM_COL32(71, 156, 137, 70));
        draw->AddPolyline(vertices, 6, IM_COL32(111, 211, 180, 255), ImDrawFlags_Closed, 2);
    }
    if (showEdges_ || tool_ == Tool::Edge)
        for (const auto& edge : topology_.edges())
        {
            const board::BoardLocation key = edge.key;
            const bool selected = selection_ == key;
            const bool highlight = location == key;
            draw->AddLine(vector(screen(world(edge.key.a))), vector(screen(world(edge.key.b))),
                selected ? IM_COL32(255, 195, 95, 255) : highlight ? IM_COL32(245, 226, 165, 255) : IM_COL32(93, 119, 144, 255),
                selected || highlight ? 4.0f : 1.5f);
        }
    for (std::size_t i = 0; i < board_.connections.size(); ++i)
    {
        const auto& connection = board_.connections[i];
        const auto from = vector(screen(locationWorld(connection.from)));
        const auto to = vector(screen(locationWorld(connection.to)));
        const auto color = selectedConnection_ == i ? IM_COL32(248, 205, 255, 255) : IM_COL32(181, 119, 228, 255);
        draw->AddLine(from, to, color, 3);
        draw->AddCircle(from, 7, color, 12, 2);
        draw->AddCircle(to, 7, color, 12, 2);
    }
    const auto blockedNodes = board::BoardValidator::blockedWormholeNodes(board_, topology_);
    if (showVertices_ || nodesOnly)
        for (const auto& node : topology_.nodes())
        {
            const board::BoardLocation key = node.coord;
            const bool selected = selection_ == key;
            const bool highlight = location == key;
            draw->AddCircleFilled(vector(screen(world(node.coord))), selected || highlight ? 6.0f : 3.5f,
                tool_ == Tool::Wormhole && blockedNodes.contains(node.coord) ? IM_COL32(238, 95, 103, 255)
                : selected ? IM_COL32(255, 194, 90, 255) : highlight ? IM_COL32(255, 239, 190, 255) : IM_COL32(130, 190, 191, 255));
        }
    // Sector markers remain visible and selectable even when the node overlay is hidden.
    for (const auto& sector : board_.sectors)
    {
        const auto center = vector(screen(world(sector.node)));
        const auto color = sectorColor(sector.type);
        draw->AddCircleFilled(center, 13, IM_COL32(20, 29, 40, 255));
        draw->AddCircle(center, 13, color, 24, selection_ == board::BoardLocation{sector.node} ? 3.5f : 2.0f);
        const auto* symbol = sectorSymbol(sector.type);
        const auto extent = ImGui::CalcTextSize(symbol);
        draw->AddText({center.x - extent.x / 2, center.y - extent.y / 2}, color, symbol);
        if (sector.type == board::SectorType::StartingPlanet && camera_.scale >= 24)
        {
            const auto* label = sector.tag ? board::startingTagName(*sector.tag) : "untagged";
            draw->AddText({center.x + 16, center.y - ImGui::GetFontSize() / 2}, color, label);
        }
    }
    if (connectionStart_)
    {
        const auto start = vector(screen(locationWorld(*connectionStart_)));
        draw->AddCircle(start, 10, IM_COL32(230, 179, 255, 255), 16, 3);
        if (hovered) draw->AddLine(start, io.MousePos, IM_COL32(230, 179, 255, 150), 2);
    }
    draw->AddText(vector({origin.x + 12, origin.y + 12}), IM_COL32(165, 184, 205, 255), "Middle drag: pan  |  Wheel: zoom  |  Select nodes near corners");
    draw->PopClipRect();
}

void EditorApp::clickCanvas(const std::optional<board::HexCoord>& hex, const std::optional<board::BoardLocation>& location)
{
    selectedConnection_.reset();
    if (tool_ == Tool::PlaceHex)
    {
        if (!hex) { status_ = "Outside supported coordinate range."; return; }
        if (findHex(*hex)) { status_ = "A hex already exists here."; return; }
        if (board_.hexes.size() >= board::MaxHexCount) { status_ = "Board is at the 10000 hex limit."; return; }
        board_.hexes.push_back({*hex});
        selection_ = *hex;
        rebuild();
        status_ = "Hex placed.";
    }
    else if (tool_ == Tool::DeleteHex)
    {
        if (hex) deleteHex(*hex);
    }
    else if (tool_ == Tool::Wormhole)
    {
        const auto* node = location ? std::get_if<board::VertexCoord>(&*location) : nullptr;
        if (!node) { status_ = "Wormholes must connect nodes. Click an existing vertex."; return; }
        if (board::BoardValidator::blockedWormholeNodes(board_, topology_).contains(*node))
        {
            status_ = "Wormholes cannot occupy a sector node or its three directly connected nodes.";
            return;
        }
        if (!connectionStart_) { connectionStart_ = *node; status_ = "Choose the second wormhole node."; return; }
        auto candidate = board_;
        candidate.connections.push_back({board::ConnectionType::Wormhole, *connectionStart_, *node});
        if (!commitBoardEdit(std::move(candidate))) return;
        connectionStart_.reset();
        selectedConnection_ = board_.connections.size() - 1;
        selection_.reset();
        status_ = "Wormhole created. Its gameplay behavior is left to the game.";
    }
    else if (const auto type = sectorTool(tool_))
    {
        const auto* node = location ? std::get_if<board::VertexCoord>(&*location) : nullptr;
        if (!node) { status_ = "Click a node with three surrounding hexagons to place a sector."; return; }
        auto candidate = board_;
        const auto tag = *type == board::SectorType::StartingPlanet
            ? std::optional{placementTag_} : std::nullopt;
        candidate.sectors.push_back({*node, *type, tag});
        if (!commitBoardEdit(std::move(candidate))) return;
        selection_ = *node;
        status_ = std::string(board::sectorName(*type)) + " placed.";
    }
    else selection_ = location;
}
}
