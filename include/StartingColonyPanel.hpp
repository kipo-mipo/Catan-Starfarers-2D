#pragma once
#include "BoardNodePicker.hpp"
#include "Button.hpp"
#include "LanLobby.hpp"

// Local UI only. All decisions/occupancy come from LanLobby's authoritative draft.
class StartingColonyPanel
{
public:
    void handleEvent(const SDL_Event&, LanLobby&);
    void handleBoardEvent(const SDL_Event& event, const board::BoardTopology& topology,
                          const BoardRenderer& camera, SDL_FRect viewport)
    { picker_.handleEvent(event,topology,camera,viewport); }
    void cancelPresses();
    void renderControls(SDL_Renderer*, const LanLobby&) const;
    void update(const LanLobby& lobby);
    void reset();
    void render(SDL_Renderer* renderer, const LanLobby& lobby, const BoardRenderer& camera, SDL_FRect viewport, bool showInspection = true) const;
    const BoardNodePicker& picker() const { return picker_; }
private:
    friend struct GameBoardIntegrationTest;
    friend class Game;
    std::uint64_t revision_ = 0;
    bool canConfirm(const LanLobby& lobby) const;
    std::string selectionRejection(const LanLobby& lobby) const;
    BoardNodePicker picker_;
    Button placeButton_{{0, 365, 352, 44}, "Place Colony"};
    std::optional<board::VertexCoord> submitted_;
    std::uint64_t submittedRevision_ = 0;
    ShipType shipType_ = ShipType::Colony;
    Button colonyShipButton_{{0, 245, 172, 36}, "Colony Ship"};
    Button tradeShipButton_{{180, 245, 172, 36}, "Trade Ship"};
    std::array<Button, 3> bonusButtons_{{
        Button{{332, 50, 174, 44}, "Choose Booster"},
        Button{{332, 120, 174, 44}, "Choose Freight Pod"},
        Button{{332, 190, 174, 44}, "Choose Cannon"}}};
    Button skipButton_{{332, 264, 174, 44}, "Skip Bonus"};
};
