#include "BoardSelectionPanel.hpp"

#include "GameAssets.hpp"
#include "MatchUI.hpp"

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
        files=assets::boards();
        const auto found=std::find_if(files.begin(),files.end(),[&](const auto& path){return path.filename()==wanted.filename();});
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
        const auto definition = assets::boardFile(files[index]);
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
    using namespace ui;
    const bool host=lobby.state()==LanLobby::State::Hosting;
    const auto& board=lobby.selectedBoard();
    box(renderer,{620,110,600,host?136.f:192.f},navy,line);
    text(renderer,{640,116,400,38},board?displayLine(board->name):"No board selected",23);
    if (board) text(renderer,{1040,116,160,38},std::to_string(board->sectors.size())+" sectors",17,cyan,Align::Right);
    if (host)
    {
        text(renderer,{640,152,560,34},displayLine(error.empty() ?
            (files.empty()?"Add JSON files to assets/boards.":files[index].filename().string()) : "Not selected - "+error),16,error.empty()?muted:gold);
        previous.render(renderer);
        next.render(renderer);
        reload.render(renderer);
    }
    else text(renderer,{640,164,560,46},"Board and match settings chosen by the host",18,muted);
}
