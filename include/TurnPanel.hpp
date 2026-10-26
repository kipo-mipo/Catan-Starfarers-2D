#pragma once
#include "LanLobby.hpp"
#include "Button.hpp"
#include "BoardNodePicker.hpp"
#include "LocalActionContext.hpp"

class TurnPanel
{
public:
    void reset();
    void update(const LanLobby&);
    void handleEvent(const SDL_Event&, LanLobby&);
    void render(SDL_Renderer*, const LanLobby&) const;
    bool selectingShips(const LanLobby&) const;
    bool selectingFlight(const LanLobby&) const;
    void handleBoardEvent(const SDL_Event&, const LanLobby&, const board::BoardTopology&, const BoardRenderer&, SDL_FRect);
    void renderConstructionSites(SDL_Renderer*, const LanLobby&, const BoardRenderer&, SDL_FRect) const;
private:
    friend struct GameBoardIntegrationTest;
    std::uint32_t selectedShip_ = 0, stationFeedback_ = 0;
    std::optional<board::VertexCoord> inspectedOutpost_;
    std::optional<TradeStationDock> selectedDock_;
    std::vector<Button> docks_;
    ShipMoveRequest selectedMove() const;
    std::vector<board::VertexCoord> route_;
    std::optional<board::VertexCoord> pressedFlightNode_;
    std::optional<board::VertexCoord> selectedPosition_;
    std::uint64_t flightMatch_ = 0;
    int flightTurn_ = 0, flightPilot_ = 0;
    bool inFlight_ = false;
    bool flightReport_ = false;
    Button reportButton_{{350, 389, 130, 24}, "Production"};
    Button undo_{{80, 563, 125, 27}, "Undo Step"};
    Button clear_{{215, 563, 125, 27}, "Clear Route"};
    Button deselect_{{350, 563, 130, 27}, "Change Ship"};
    Button confirmMove_{{80, 598, 400, 29}, "Confirm Movement"};
    Button stop_{{80, 563, 260, 27}, "Stop Moving This Ship"};
    Button found_{{80, 598, 400, 29}, "Establish Colony"};
    LocalActionContext context(const LanLobby&) const;
    const board::BoardTopology& topology(const LanLobby&) const;
    mutable std::optional<board::BoardTopology> topology_;
    mutable std::uint64_t topologyMatch_ = 0;
    std::string foundingRejection(const LanLobby&) const;
    std::string moveRejection(const LanLobby&) const;
    void updateFlight(const LanLobby&);
    void handleFlightBoardEvent(const SDL_Event&, const LanLobby&, const board::BoardTopology&, const BoardRenderer&, SDL_FRect);
    void renderFlight(SDL_Renderer*, const LanLobby&) const;
    void renderRoute(SDL_Renderer*, const LanLobby&, const BoardRenderer&, SDL_FRect) const;
    ResourceHand discard_{};
    int reportScroll_ = 0;
    std::uint64_t revision_ = 0;
    Button action_{{80, 350, 400, 34}, "Roll Dice"};
    std::vector<Button> minus_, plus_, targets_;
    bool enabled_ = false;
    int tradeView_ = 0; // Supply, upgrades, ships, production report.
    BoardNodePicker shipPicker_;
    ShipType shipType_ = ShipType::Colony;
    std::vector<Button> shipTypes_;
    Button build_{{80, 601, 400, 28}, "Confirm Build Ship"};
    std::string buildRejection(const LanLobby&) const;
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
