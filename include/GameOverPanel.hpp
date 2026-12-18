#pragma once

#include "Button.hpp"
#include "GameRules.hpp"
#include "LanLobby.hpp"

// Frozen presentation of one committed match. Only selection and view are local.
class GameOverPanel
{
public:
    struct Standing
    {
        LobbyPlayer player;
        VictoryBreakdown points;
        bool operator==(const Standing&) const = default;
    };

    explicit GameOverPanel(const LanLobby&);
    bool viewingBoard() const { return board_; }
    void handleEvent(const SDL_Event&);
    void render(SDL_Renderer*, const LanLobby&) const;
    static constexpr SDL_FRect viewport{40, 90, 1200, 510};

private:
    friend struct GameBoardIntegrationTest;
    std::vector<Standing> rows_;
    int target_;
    std::size_t selected_ = 0;
    bool board_ = false;
    std::vector<Button> choices_;
    Button toggle_{{230,636,240,50}, "View Board",
        {{242,190,92,255},{255,220,143,255},{15,26,45,255}}};
};
