#pragma once

#include "board/BoardTopology.hpp"
#include "board/BoardValidator.hpp"
#include "EditorGeometry.hpp"

#include <SDL3/SDL.h>
#include <filesystem>
#include <optional>

namespace editor
{
inline std::filesystem::path pathFromUtf8(std::string_view text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
inline std::string pathToUtf8(const std::filesystem::path& path)
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}
inline bool tagUsed(const board::BoardDefinition& definition, board::StartingTag tag,
                    std::optional<board::VertexCoord> except = {})
{
    for (const auto& sector : definition.sectors)
        if (sector.type == board::SectorType::StartingPlanet && sector.tag == tag && sector.node != except) return true;
    return false;
}

enum class Tool { Select, PlaceHex, DeleteHex, Vertex, Edge, Wormhole, StartingPlanet, OneStar, TwoStar };
inline std::optional<board::SectorType> sectorTool(Tool tool)
{
    if (tool == Tool::StartingPlanet) return board::SectorType::StartingPlanet;
    if (tool == Tool::OneStar) return board::SectorType::OneStar;
    if (tool == Tool::TwoStar) return board::SectorType::TwoStar;
    return {};
}
enum class PendingAction { None, New, Open, Quit };

class EditorApp
{
public:
    EditorApp() = default;
    ~EditorApp();
    EditorApp(const EditorApp&) = delete;
    EditorApp& operator=(const EditorApp&) = delete;
    int run(const std::filesystem::path& initialPath = {}, bool smokeTest = false,
            const std::filesystem::path& screenshot = {});

private:
    void drawPanels();
    void drawInspector();
    void drawCanvas();
    void drawDialogs();
    void clickCanvas(const std::optional<board::HexCoord>& hex, const std::optional<board::BoardLocation>& location);
    void rebuild();
    void changed();
    void request(PendingAction action);
    void perform(PendingAction action);
    bool saveTo(const std::filesystem::path& path);
    bool openFrom(const std::filesystem::path& path);
    void beginSaveAs();
    board::HexDefinition* findHex(board::HexCoord coord);
    void deleteHex(board::HexCoord coord);
    bool commitBoardEdit(board::BoardDefinition candidate);
    Point locationWorld(const board::BoardLocation& location) const;

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    bool sdlInitialized_ = false;
    bool imguiInitialized_ = false;
    bool platformInitialized_ = false;
    bool rendererInitialized_ = false;
    bool running_ = true;
    board::BoardDefinition board_;
    board::BoardTopology topology_{board_};
    Camera camera_;
    Tool tool_ = Tool::Select;
    board::StartingTag placementTag_ = board::StartingTag::Alpha;
    std::optional<board::BoardLocation> selection_;
    std::optional<std::size_t> selectedConnection_;
    std::optional<board::VertexCoord> connectionStart_;
    bool dirty_ = false;
    bool fitRequested_ = true;
    bool showCoordinates_ = true;
    bool showVertices_ = true;
    bool showEdges_ = true;
    bool fileDialog_ = false;
    bool fileDialogSaving_ = false;
    bool overwriteDialog_ = false;
    bool unsavedDialog_ = false;
    PendingAction pending_ = PendingAction::None;
    std::filesystem::path currentPath_;
    std::filesystem::path overwritePath_;
    std::string pathInput_;
    std::string status_ = "Place a hex to begin, or open a sample board.";
    std::vector<board::ValidationIssue> issues_;
};
}
