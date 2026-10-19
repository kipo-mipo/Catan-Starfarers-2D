#pragma once
#include "BoardNodePicker.hpp"
#include "Button.hpp"
#include "LanLobby.hpp"

// Local UI only. All decisions/occupancy come from LanLobby's authoritative draft.
class StartingColonyPanel
{
public:
    void handleEvent(const SDL_Event& event, LanLobby& lobby, const board::BoardTopology& topology,
                     const BoardRenderer& camera, SDL_FRect viewport);
    void update(const LanLobby& lobby);
    void reset();
    void render(SDL_Renderer* renderer, const LanLobby& lobby, const BoardRenderer& camera, SDL_FRect viewport, bool showInspection = true) const;
    const BoardNodePicker& picker() const { return picker_; }
private:
    bool canConfirm(const LanLobby& lobby) const;
    std::string selectionRejection(const LanLobby& lobby) const;
    BoardNodePicker picker_;
    Button placeButton_{{80, 365, 400, 48}, "Place Colony"};
    std::optional<board::VertexCoord> submitted_;
    std::uint64_t submittedRevision_ = 0;
    ShipType shipType_ = ShipType::Colony;
    Button colonyShipButton_{{80, 245, 195, 36}, "Colony Ship"};
    Button tradeShipButton_{{285, 245, 195, 36}, "Trade Ship"};
    std::array<Button, 3> bonusButtons_{{
        Button{{80, 245, 400, 32}, "Choose Booster"},
        Button{{80, 282, 400, 32}, "Choose Freight Pod"},
        Button{{80, 319, 400, 32}, "Choose Cannon"}}};
    Button skipButton_{{80, 356, 400, 32}, "Skip Bonus"};
};
