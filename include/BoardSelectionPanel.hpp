#pragma once

#include "Button.hpp"
#include "LanLobby.hpp"

#include <filesystem>
#include <vector>

// Local file browsing belongs to the UI; LanLobby owns the accepted definition.
class BoardSelectionPanel
{
public:
    void update(LanLobby& lobby);
    void handleEvent(const SDL_Event& event, LanLobby& lobby);
    void render(SDL_Renderer* renderer, const LanLobby& lobby) const;

private:
    void refresh(LanLobby& lobby);
    void select(LanLobby& lobby);
    void cancelInteraction();

    bool wasHost = false;
    std::vector<std::filesystem::path> files;
    std::size_t index = 0;
    std::string error;
    Button previous{{640, 198, 130, 30}, "Previous"};
    Button next{{780, 198, 130, 30}, "Next"};
    Button reload{{920, 198, 280, 30}, "Refresh / Reload"};
};
