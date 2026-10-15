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
    void render(SDL_Renderer* renderer, const LanLobby& lobby, const BoardRenderer& camera, SDL_FRect viewport) const;
    const BoardNodePicker& picker() const { return picker_; }
private:
    bool canConfirm(const LanLobby& lobby) const;
    BoardNodePicker picker_;
    Button placeButton_{{80, 365, 400, 48}, "Place Colony"};
    std::optional<board::VertexCoord> submitted_;
    SettlementType submittedType_ = SettlementType::Colony;
};
