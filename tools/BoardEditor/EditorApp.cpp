#include "EditorApp.hpp"
#include "board/BoardSerializer.hpp"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <stdexcept>

namespace editor
{
EditorApp::~EditorApp()
{
    if (rendererInitialized_) ImGui_ImplSDLRenderer3_Shutdown();
    if (platformInitialized_) ImGui_ImplSDL3_Shutdown();
    if (imguiInitialized_) ImGui::DestroyContext();
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    if (sdlInitialized_) SDL_Quit();
}

int EditorApp::run(const std::filesystem::path& initialPath, bool smokeTest, const std::filesystem::path& screenshot)
{
    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    sdlInitialized_ = true;
    window_ = SDL_CreateWindow("Hex Board Editor", 1280, 800, SDL_WINDOW_RESIZABLE | (smokeTest ? SDL_WINDOW_HIDDEN : 0));
    if (!window_) throw std::runtime_error(SDL_GetError());
    SDL_SetWindowMinimumSize(window_, 800, 600);
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) throw std::runtime_error(SDL_GetError());
    SDL_SetRenderVSync(renderer_, 1);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    imguiInitialized_ = true;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui::GetStyle().FrameRounding = 4;
    ImGui::GetStyle().WindowRounding = 0;
    platformInitialized_ = ImGui_ImplSDL3_InitForSDLRenderer(window_, renderer_);
    if (!platformInitialized_) throw std::runtime_error("Cannot initialize ImGui SDL3 backend.");
    rendererInitialized_ = ImGui_ImplSDLRenderer3_Init(renderer_);
    if (!rendererInitialized_) throw std::runtime_error("Cannot initialize ImGui SDL_Renderer3 backend.");
    if (!initialPath.empty() && !openFrom(initialPath) && smokeTest) throw std::runtime_error(status_);

    int frames = 0;
    while (running_)
    {
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT || (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED
                && event.window.windowID == SDL_GetWindowID(window_))) request(PendingAction::Quit);
        }
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        drawPanels();
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer_, 18, 24, 33, 255);
        SDL_RenderClear(renderer_);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
        ++frames;
        if (smokeTest && frames == 4 && !screenshot.empty())
        {
            SDL_Surface* surface = SDL_RenderReadPixels(renderer_, nullptr);
            if (!surface) throw std::runtime_error(SDL_GetError());
            const bool saved = SDL_SaveBMP(surface, pathToUtf8(screenshot).c_str());
            SDL_DestroySurface(surface);
            if (!saved) throw std::runtime_error(SDL_GetError());
        }
        if (!SDL_RenderPresent(renderer_)) throw std::runtime_error(SDL_GetError());
        if (smokeTest && frames >= 4) running_ = false;
    }
    return 0;
}

board::HexDefinition* EditorApp::findHex(board::HexCoord coord)
{
    const auto it = std::find_if(board_.hexes.begin(), board_.hexes.end(), [&](const auto& hex) { return hex.coord == coord; });
    return it == board_.hexes.end() ? nullptr : &*it;
}

void EditorApp::changed()
{
    dirty_ = true;
    issues_.clear();
}

void EditorApp::rebuild()
{
    topology_ = board::BoardTopology(board_);
    if (selection_ && !topology_.contains(*selection_)) selection_.reset();
    if (connectionStart_ && !topology_.contains(*connectionStart_)) connectionStart_.reset();
    changed();
}

void EditorApp::deleteHex(board::HexCoord coord)
{
    if (!findHex(coord)) { status_ = "There is no hex here to delete."; return; }
    for (const auto& sector : board_.sectors)
        if (const auto* node = topology_.findNode(sector.node))
            if (std::find(node->hexes.begin(), node->hexes.end(), coord) != node->hexes.end())
            {
                status_ = "Remove the sector on this hex's corner before deleting one of its three surrounding hexes.";
                return;
            }
    std::erase_if(board_.hexes, [&](const auto& hex) { return hex.coord == coord; });
    const board::BoardTopology updated(board_);
    std::erase_if(board_.vertexProperties, [&](const auto& entry) { return !updated.findNode(entry.first); });
    std::erase_if(board_.edgeProperties, [&](const auto& entry) { return !updated.findEdge(entry.first); });
    const auto removed = std::erase_if(board_.connections, [&](const auto& connection)
        { return !updated.contains(connection.from) || !updated.contains(connection.to); });
    selectedConnection_.reset();
    rebuild();
    status_ = "Hex deleted; orphaned properties removed. " + std::to_string(removed) + " invalidated connections removed.";
}

bool EditorApp::commitBoardEdit(board::BoardDefinition candidate)
{
    const auto issues = board::BoardValidator::validate(candidate, board::ValidationMode::Editing);
    for (const auto& issue : issues)
        if (issue.severity == board::Severity::Error)
        {
            status_ = issue.message;
            return false;
        }
    board_ = std::move(candidate);
    rebuild();
    return true;
}

bool EditorApp::openFrom(const std::filesystem::path& path)
{
    try
    {
        auto loaded = board::BoardSerializer::load(path);
        auto topology = board::BoardTopology(loaded);
        board_ = std::move(loaded);
        topology_ = std::move(topology);
        currentPath_ = path;
        dirty_ = false;
        selection_.reset();
        selectedConnection_.reset();
        connectionStart_.reset();
        issues_ = board::BoardValidator::validate(board_);
        fitRequested_ = true;
        status_ = "Opened " + pathToUtf8(path);
        return true;
    }
    catch (const std::exception& exception) { status_ = exception.what(); return false; }
}

bool EditorApp::saveTo(const std::filesystem::path& path)
{
    try
    {
        board::BoardSerializer::save(board_, path);
        currentPath_ = path;
        dirty_ = false;
        status_ = "Saved " + pathToUtf8(path);
        return true;
    }
    catch (const std::exception& exception) { status_ = exception.what(); return false; }
}

void EditorApp::beginSaveAs()
{
    fileDialogSaving_ = true;
    fileDialog_ = true;
    const auto path = currentPath_.empty() ? std::filesystem::path("assets/boards/untitled.json") : currentPath_;
    const auto utf8 = path.u8string();
    pathInput_.assign(utf8.begin(), utf8.end());
}

void EditorApp::request(PendingAction action)
{
    if (pending_ != PendingAction::None || fileDialog_ || overwriteDialog_) return;
    if (dirty_) { pending_ = action; unsavedDialog_ = true; }
    else perform(action);
}

void EditorApp::perform(PendingAction action)
{
    pending_ = PendingAction::None;
    if (action == PendingAction::Quit) running_ = false;
    else if (action == PendingAction::Open)
    {
        fileDialog_ = true;
        fileDialogSaving_ = false;
        pathInput_ = "assets/boards/classic.json";
    }
    else if (action == PendingAction::New)
    {
        board_ = {};
        rebuild();
        selectedConnection_.reset();
        currentPath_.clear();
        dirty_ = false;
        camera_ = {};
        fitRequested_ = true;
        status_ = "New board.";
    }
}
}
