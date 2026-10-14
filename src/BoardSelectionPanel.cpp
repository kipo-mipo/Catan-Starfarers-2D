#include "BoardSelectionPanel.hpp"

#include "board/BoardSerializer.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <stdexcept>

namespace
{
std::string displayLine(std::string text)
{
    // File names and board metadata can contain characters the debug font cannot render.
    for (char& c : text) if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) c = '?';
    if (text.size() > 70) text = text.substr(0, 67) + "...";
    return text;
}
}

void BoardSelectionPanel::cancelInteraction()
{
    SDL_Event cancel{};
    cancel.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    previous.handleEvent(cancel);
    next.handleEvent(cancel);
    reload.handleEvent(cancel);
}

void BoardSelectionPanel::update(LanLobby& lobby)
{
    const bool host = lobby.state() == LanLobby::State::Hosting;
    if (host && !wasHost) refresh(lobby);
    if (!host || lobby.matchStarted()) cancelInteraction();
    if (!host) error.clear();
    wasHost = host;
}

void BoardSelectionPanel::refresh(LanLobby& lobby)
{
    const auto wanted = files.empty() ? std::filesystem::path("assets/boards/classic.json") : files[index];
    files.clear();
    index = 0;
    try
    {
        for (const auto& entry : std::filesystem::directory_iterator("assets/boards"))
        {
            auto extension = entry.path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (entry.is_regular_file() && extension == ".json") files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        const auto found = std::find(files.begin(), files.end(), wanted);
        if (found != files.end()) index = static_cast<std::size_t>(found - files.begin());
        if (files.empty()) throw std::runtime_error("No JSON boards found in assets/boards.");
        select(lobby);
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        std::cerr << "Board selection: " << error << '\n';
    }
}

void BoardSelectionPanel::select(LanLobby& lobby)
{
    if (files.empty()) return;
    try
    {
        const auto definition = board::BoardSerializer::load(files[index]);
        if (!lobby.setBoard(definition)) throw std::runtime_error(lobby.boardError());
        error.clear();
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        std::cerr << "Board selection: " << files[index] << ": " << error << '\n';
    }
}

void BoardSelectionPanel::handleEvent(const SDL_Event& event, LanLobby& lobby)
{
    if (lobby.state() != LanLobby::State::Hosting || lobby.matchStarted())
    {
        cancelInteraction();
        return;
    }
    const bool back = previous.handleEvent(event);
    const bool forward = next.handleEvent(event);
    const bool refreshClicked = reload.handleEvent(event);
    if ((back || forward) && !files.empty())
    {
        index = back ? (index + files.size() - 1) % files.size() : (index + 1) % files.size();
        select(lobby);
    }
    if (refreshClicked) refresh(lobby);
}

void BoardSelectionPanel::render(SDL_Renderer* renderer, const LanLobby& lobby) const
{
    const SDL_FRect bounds{620, 120, 600, 116};
    SDL_SetRenderDrawColor(renderer, 38, 42, 56, 255);
    SDL_RenderFillRect(renderer, &bounds);
    SDL_SetRenderDrawColor(renderer, 240, 240, 250, 255);
    const bool host = lobby.state() == LanLobby::State::Hosting;
    SDL_RenderDebugText(renderer, 640, 132, host ? "BOARD LAYOUT | HOST ONLY" : "BOARD LAYOUT | CHOSEN BY HOST");
    const auto selected = displayLine(lobby.selectedBoard() ? "Selected: " + lobby.selectedBoard()->name : "No board selected - required to start");
    SDL_RenderDebugText(renderer, 640, 151, selected.c_str());
    if (const auto& definition = lobby.selectedBoard())
    {
        const auto count = "Sectors: " + std::to_string(definition->sectors.size());
        SDL_RenderDebugText(renderer, 640, 164, count.c_str());
    }
    if (host)
    {
        const auto detail = displayLine(error.empty() ? (files.empty() ? "Add JSON files to assets/boards." : files[index].filename().string()) : "Not selected: " + error);
        SDL_SetRenderDrawColor(renderer, error.empty() ? 155 : 255, error.empty() ? 170 : 170, error.empty() ? 190 : 155, 255);
        SDL_RenderDebugText(renderer, 640, 181, detail.c_str());
        previous.render(renderer);
        next.render(renderer);
        reload.render(renderer);
    }
    else
    {
        SDL_RenderDebugText(renderer, 640, 181, "The complete layout is received from the host over LAN.");
    }
}
