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
    int tradeView_ = 0; // Supply, upgrades, production report.
    ResourceCard offered_ = ResourceCard::Ore, requested_ = ResourceCard::Food;
    std::vector<Button> tabs_, offers_, requests_, upgrades_;
    Button trade_{{80, 595, 400, 30}, "Confirm Trade"};
    std::optional<TurnRequest> feedbackRequest_;
    std::uint64_t feedbackRevision_ = 0;
    std::string feedback_;
    bool canTransact(const LanLobby&) const;
    bool canTrade(const LanLobby&) const;
    bool canBuy(const LanLobby&, ShipUpgrade) const;
    void submit(const TurnRequest&, LanLobby&);
    void cancelPresses();
    void renderTradeAndBuild(SDL_Renderer*, const LanLobby&) const;
    std::vector<std::string> reportLines(const LanLobby&) const;
};
