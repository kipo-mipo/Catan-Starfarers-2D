#pragma once
#include "LanLobby.hpp"
#include "MatchLayout.hpp"
#include "LocalActionContext.hpp"
#include "MatchStateObserver.hpp"

class GameHUD
{
public:
    void update(float seconds, const LanLobby&, const MatchStateObserver&);
    std::optional<int> handleEvent(const SDL_Event&, const MatchLayout&, const MatchStateObserver&);
    void render(SDL_Renderer*, const MatchLayout&, const LanLobby&, const MatchStateObserver&,
                const LocalActionContext&, const ResourceHand& emphasized, bool drafting = false, bool responses = false) const;
    static void resourceCard(SDL_Renderer*, SDL_FRect, int index, int count, bool hover,
        bool selected, float pulse = 0, int giving = 0);
    std::uint64_t highlightRevision() const { return highlight > 0 ? revision : 0; }
    void clearPointer() { pointer.reset(); pressedCard.reset(); }
private:
    friend struct GameBoardIntegrationTest;
    std::optional<SDL_FPoint> pointer;
    std::optional<int> pressedCard;
    float completed = 0, incoming = 0;
    std::string tradeNotice;
    std::optional<ResourceHand> hand;
    std::array<float,5> pulse{};
    std::uint64_t revision = 0, receipt = 0;
    int activityIndex = 0, resourceIndex = 0;
    float highlight = 0;
    bool choosing = false;

    void history(SDL_Renderer*, const MatchLayout&, const LanLobby&, const MatchStateObserver&) const;
};
