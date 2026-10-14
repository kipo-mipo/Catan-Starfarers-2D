#include "EditorApp.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>

namespace editor
{
namespace
{
std::string describe(const board::BoardLocation& location)
{
    if (const auto* hex = std::get_if<board::HexCoord>(&location))
        return "Hex (" + std::to_string(hex->q) + ", " + std::to_string(hex->r) + ")";
    if (const auto* vertex = std::get_if<board::VertexCoord>(&location))
        return "Vertex (" + std::to_string(vertex->x) + ", " + std::to_string(vertex->y) + ")";
    const auto edge = std::get<board::EdgeKey>(location);
    return "Edge (" + std::to_string(edge.a.x) + ", " + std::to_string(edge.a.y) + ") - ("
         + std::to_string(edge.b.x) + ", " + std::to_string(edge.b.y) + ")";
}
void adjacentHexes(const std::vector<board::HexCoord>& hexes)
{
    ImGui::Text("Adjacent hexes: %zu", hexes.size());
    for (const auto hex : hexes) ImGui::BulletText("(%d, %d)", hex.q, hex.r);
}
}

void EditorApp::drawPanels()
{
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("Hex Board Editor", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar);
    if (ImGui::BeginMenuBar())
    {
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("New board")) request(PendingAction::New);
            if (ImGui::MenuItem("Open board...")) request(PendingAction::Open);
            if (ImGui::MenuItem("Save")) { if (currentPath_.empty()) beginSaveAs(); else saveTo(currentPath_); }
            if (ImGui::MenuItem("Save As...")) beginSaveAs();
            ImGui::Separator();
            if (ImGui::MenuItem("Quit")) request(PendingAction::Quit);
            ImGui::EndMenu();
        }
        ImGui::TextUnformatted(dirty_ ? "  * Unsaved changes" : "  Saved / unchanged");
        ImGui::EndMenuBar();
    }
    ImGui::BeginChild("Tools and inspector", {310, 0}, ImGuiChildFlags_Borders);
    ImGui::TextUnformatted("BOARD");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##Board name", &board_.name)) changed();
    ImGui::Text("Sectors: %zu", board_.sectors.size());
    ImGui::Text("%zu hexes | %zu nodes | %zu edges", board_.hexes.size(), topology_.nodes().size(), topology_.edges().size());
    ImGui::SeparatorText("Tools");
    const char* labels[] = {"Select", "Place hex", "Delete hex", "Select vertex", "Select edge", "Create wormhole"};
    for (int i = 0; i < 6; ++i)
    {
        if (ImGui::RadioButton(labels[i], tool_ == static_cast<Tool>(i)))
        {
            tool_ = static_cast<Tool>(i);
            connectionStart_.reset();
        }
        if (i % 2 == 0) ImGui::SameLine(145);
    }
    ImGui::SeparatorText("Place node sector");
    for (const auto tool : {Tool::StartingPlanet, Tool::OneStar, Tool::TwoStar})
        if (ImGui::RadioButton(board::sectorName(*sectorTool(tool)), tool_ == tool))
        {
            tool_ = tool;
            connectionStart_.reset();
        }
    if (sectorTool(tool_)) ImGui::TextWrapped("Choose a node with 3 surrounding hexes. Leave one empty hex between sector footprints.");
    const auto startCount = std::count_if(board_.sectors.begin(), board_.sectors.end(),
        [](const auto& sector) { return sector.type == board::SectorType::StartingPlanet; });
    ImGui::Text("Starting planets: %d (minimum 2)", static_cast<int>(startCount));
    if (tool_ == Tool::StartingPlanet)
    {
        if (tagUsed(board_, placementTag_))
            for (const auto tag : board::StartingTags)
                if (!tagUsed(board_, tag)) { placementTag_ = tag; break; }
        if (ImGui::BeginCombo("New tag", board::startingTagName(placementTag_)))
        {
            for (const auto tag : board::StartingTags)
            {
                ImGui::BeginDisabled(tagUsed(board_, tag));
                if (ImGui::Selectable(board::startingTagName(tag), tag == placementTag_)) placementTag_ = tag;
                ImGui::EndDisabled();
            }
            ImGui::EndCombo();
        }
        if (tagUsed(board_, placementTag_)) ImGui::TextWrapped("All six tags are in use. Remove a starting sector to free a tag.");
    }
    if (tool_ == Tool::Wormhole) ImGui::TextWrapped("Choose two nodes. Red nodes are blocked by sectors.");
    if (connectionStart_ && ImGui::Button("Cancel connection")) connectionStart_.reset();
    if (tool_ == Tool::DeleteHex) ImGui::TextWrapped("Remove a sector before deleting its surrounding hexes. Other orphaned labels and connections are removed.");
    ImGui::SeparatorText("View");
    ImGui::Checkbox("Coordinates", &showCoordinates_);
    ImGui::SameLine(); ImGui::Checkbox("Vertices", &showVertices_);
    ImGui::Checkbox("Edges", &showEdges_);
    ImGui::SameLine(); if (ImGui::Button("Fit board")) fitRequested_ = true;
    ImGui::SeparatorText("Inspector");
    drawInspector();
    ImGui::SeparatorText("Special connections");
    if (board_.connections.empty()) ImGui::TextDisabled("No wormholes");
    for (std::size_t i = 0; i < board_.connections.size(); ++i)
    {
        const auto label = "Wormhole " + std::to_string(i + 1);
        if (ImGui::Selectable(label.c_str(), selectedConnection_ == i))
        {
            selectedConnection_ = i;
            selection_.reset();
        }
    }
    ImGui::SeparatorText("Validation and file status");
    if (ImGui::Button("Validate board"))
    {
        issues_ = board::BoardValidator::validate(board_);
        status_ = board::BoardValidator::hasErrors(issues_) ? "Validation found errors." : "Board is structurally valid.";
    }
    ImGui::TextWrapped("%s", status_.c_str());
    for (const auto& issue : issues_)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, issue.severity == board::Severity::Error ? ImVec4(1, .45f, .4f, 1) : ImVec4(.95f, .78f, .42f, 1));
        ImGui::TextWrapped("%s: %s", issue.severity == board::Severity::Error ? "Error" : "Warning", issue.message.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("Canvas", {0, 0}, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    drawCanvas();
    ImGui::EndChild();
    drawDialogs();
    ImGui::End();
}

void EditorApp::drawInspector()
{
    if (selectedConnection_ && *selectedConnection_ < board_.connections.size())
    {
        const auto& connection = board_.connections[*selectedConnection_];
        ImGui::TextUnformatted("Type: Wormhole");
        ImGui::TextWrapped("From: %s", describe(connection.from).c_str());
        ImGui::TextWrapped("To: %s", describe(connection.to).c_str());
        if (ImGui::Button("Remove connection"))
        {
            board_.connections.erase(board_.connections.begin() + static_cast<std::ptrdiff_t>(*selectedConnection_));
            selectedConnection_.reset();
            rebuild();
            status_ = "Connection removed.";
        }
        return;
    }
    if (!selection_) { ImGui::TextWrapped("Click a hex, corner, or edge to inspect it."); return; }
    ImGui::TextWrapped("%s", describe(*selection_).c_str());
    if (const auto* coord = std::get_if<board::HexCoord>(&*selection_))
    {
        if (auto* hex = findHex(*coord))
        {
            ImGui::SetNextItemWidth(190);
            if (ImGui::InputText("Type", &hex->type)) changed();
            ImGui::SetNextItemWidth(190);
            if (ImGui::InputText("Name", &hex->name)) changed();
            if (hex->startingSector)
            {
                ImGui::TextWrapped("Legacy hex starting flag (not a node sector).");
                if (ImGui::Button("Clear legacy flag")) { hex->startingSector = false; changed(); }
            }
            const auto coordinate = *coord;
            if (ImGui::Button("Delete selected hex")) deleteHex(coordinate);
        }
    }
    else if (const auto* vertexCoord = std::get_if<board::VertexCoord>(&*selection_))
    {
        if (const auto* node = topology_.findNode(*vertexCoord))
        {
            ImGui::Text("Node ID: %u (generated)", node->id);
            adjacentHexes(node->hexes);
            ImGui::Text("Neighboring nodes: %zu", node->neighbors.size());
            const auto sector = std::find_if(board_.sectors.begin(), board_.sectors.end(),
                [&](const auto& entry) { return entry.node == *vertexCoord; });
            if (sector != board_.sectors.end())
            {
                ImGui::TextWrapped("%s", board::sectorName(sector->type));
                if (sector->type == board::SectorType::StartingPlanet
                    && ImGui::BeginCombo("Starting tag", sector->tag ? board::startingTagName(*sector->tag) : "Select a tag"))
                {
                    for (const auto tag : board::StartingTags)
                    {
                        ImGui::BeginDisabled(tagUsed(board_, tag, sector->node));
                        if (ImGui::Selectable(board::startingTagName(tag), sector->tag == tag))
                        {
                            sector->tag = tag;
                            changed();
                            status_ = std::string("Starting tag changed to ") + board::startingTagName(tag) + ".";
                        }
                        ImGui::EndDisabled();
                    }
                    ImGui::EndCombo();
                }
                if (ImGui::Button("Remove sector"))
                {
                    board_.sectors.erase(sector);
                    changed();
                    status_ = "Sector removed. Its node and neighbors are available for wormholes again.";
                }
            }
            else ImGui::TextDisabled(node->hexes.size() == 3 ? "Sector site: 3 surrounding hexes" : "Sector site needs 3 surrounding hexes");
            const auto it = board_.vertexProperties.find(*vertexCoord);
            auto label = it == board_.vertexProperties.end() ? std::string{} : it->second.label;
            ImGui::SetNextItemWidth(190);
            if (ImGui::InputText("Label", &label))
            {
                if (label.empty()) board_.vertexProperties.erase(*vertexCoord);
                else board_.vertexProperties[*vertexCoord].label = std::move(label);
                changed();
            }
        }
    }
    else
    {
        const auto key = std::get<board::EdgeKey>(*selection_);
        if (const auto* edge = topology_.findEdge(key))
        {
            ImGui::Text("Edge ID: %u (generated)", edge->id);
            ImGui::Text("Endpoint nodes: %u, %u", edge->nodes[0], edge->nodes[1]);
            adjacentHexes(edge->hexes);
            const auto it = board_.edgeProperties.find(key);
            auto label = it == board_.edgeProperties.end() ? std::string{} : it->second.label;
            ImGui::SetNextItemWidth(190);
            if (ImGui::InputText("Label", &label))
            {
                if (label.empty()) board_.edgeProperties.erase(key);
                else board_.edgeProperties[key].label = std::move(label);
                changed();
            }
        }
    }
}

void EditorApp::drawDialogs()
{
    if (unsavedDialog_) ImGui::OpenPopup("Unsaved changes");
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("Save your changes before continuing?");
        if (ImGui::Button("Save"))
        {
            if (currentPath_.empty())
            {
                unsavedDialog_ = false;
                ImGui::CloseCurrentPopup();
                beginSaveAs();
            }
            else if (saveTo(currentPath_))
            {
                unsavedDialog_ = false;
                ImGui::CloseCurrentPopup();
                perform(pending_);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard"))
        {
            unsavedDialog_ = false;
            ImGui::CloseCurrentPopup();
            perform(pending_);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
        {
            pending_ = PendingAction::None;
            unsavedDialog_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::TextWrapped("%s", status_.c_str());
        ImGui::EndPopup();
    }
    if (fileDialog_) ImGui::OpenPopup("Board file");
    if (ImGui::BeginPopupModal("Board file", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(fileDialogSaving_ ? "Save board as JSON" : "Open board JSON");
        ImGui::TextUnformatted("Enter an absolute path, or a path relative to the working directory.");
        ImGui::SetNextItemWidth(580);
        ImGui::InputText("Path", &pathInput_);
        if (ImGui::Button(fileDialogSaving_ ? "Save file" : "Open file"))
        {
            try
            {
                if (pathInput_.empty()) status_ = "Enter a file path.";
                else
                {
                    const auto path = pathFromUtf8(pathInput_);
                    if (fileDialogSaving_ && std::filesystem::exists(path))
                    {
                        overwritePath_ = path;
                        overwriteDialog_ = true;
                        fileDialog_ = false;
                        ImGui::CloseCurrentPopup();
                    }
                    else if (fileDialogSaving_ ? saveTo(path) : openFrom(path))
                    {
                        fileDialog_ = false;
                        ImGui::CloseCurrentPopup();
                        if (pending_ != PendingAction::None) perform(pending_);
                    }
                }
            }
            catch (const std::exception& exception) { status_ = exception.what(); }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
        {
            fileDialog_ = false;
            pending_ = PendingAction::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::TextWrapped("%s", status_.c_str());
        ImGui::EndPopup();
    }
    if (overwriteDialog_) ImGui::OpenPopup("Replace existing file?");
    if (ImGui::BeginPopupModal("Replace existing file?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("This path already exists. Replace it with the current board?");
        if (ImGui::Button("Replace"))
        {
            if (saveTo(overwritePath_))
            {
                overwriteDialog_ = false;
                ImGui::CloseCurrentPopup();
                if (pending_ != PendingAction::None) perform(pending_);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Back"))
        {
            overwriteDialog_ = false;
            fileDialog_ = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::TextWrapped("%s", status_.c_str());
        ImGui::EndPopup();
    }
}
}
