#pragma once
#include "LanLobby.hpp"
#include "MatchLayout.hpp"
#include "LocalActionContext.hpp"
#include "MatchStateObserver.hpp"

class GameHUD
{
public:
    void update(float seconds, const LanLobby&, const MatchStateObserver&);
    void handleEvent(const SDL_Event&, const MatchLayout&, const MatchStateObserver&);
    void render(SDL_Renderer*, const MatchLayout&, const LanLobby&, const MatchStateObserver&,
                const LocalActionContext&, const ResourceHand& emphasized) const;
    std::uint64_t highlightRevision() const { return highlight > 0 ? revision : 0; }
    void clearPointer() { pointer.reset(); }
private:
    friend struct GameBoardIntegrationTest;
    std::optional<SDL_FPoint> pointer;
    std::optional<ResourceHand> hand;
    std::array<float,5> pulse{};
    std::uint64_t revision = 0, receipt = 0;
    int activityIndex = 0, resourceIndex = 0;
    float highlight = 0;
    bool choosing = false;

    void history(SDL_Renderer*, const MatchLayout&, const LanLobby&, const MatchStateObserver&) const;
};
