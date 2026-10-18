#pragma once
#include "LanLobby.hpp"
#include "Button.hpp"

class TurnPanel
{
public:
    void reset();
    void update(const LanLobby&);
    void handleEvent(const SDL_Event&, LanLobby&);
    void render(SDL_Renderer*, const LanLobby&) const;
private:
    ResourceHand discard_{};
    int reportScroll_ = 0;
    std::uint64_t revision_ = 0;
    Button action_{{80, 350, 400, 34}, "Roll Dice"};
    std::vector<Button> minus_, plus_, targets_;
    bool enabled_ = false;
    std::vector<std::string> reportLines(const LanLobby&) const;
};
