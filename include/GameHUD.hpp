#pragma once
#include "LanLobby.hpp"
#include "MatchLayout.hpp"
#include "LocalActionContext.hpp"
#include "MatchStateObserver.hpp"

class GameHUD
{
public:
    bool presenting() const { return presentation.age<presentation.duration; }
    void advancePresentation(float seconds) { presentation.age+=seconds; }
    void renderPresentation(SDL_Renderer*,const MatchLayout&,const LanLobby&) const;
    void update(float seconds, const LanLobby&, const MatchStateObserver&);
    void display(SDL_Renderer*, const MatchLayout&, const LanLobby&, const MatchStateObserver&) const;
    void controllerHome(SDL_Renderer*, const MatchLayout&, const LanLobby&, const LocalActionContext&) const;
    std::optional<int> handleEvent(const SDL_Event&, const MatchLayout&, const MatchStateObserver&);
    void render(SDL_Renderer*, const MatchLayout&, const LanLobby&, const MatchStateObserver&,
                const LocalActionContext&, const ResourceHand& emphasized, bool drafting = false, SDL_FRect anchor = {}) const;
    static void resourceCard(SDL_Renderer*, SDL_FRect, int index, int count, bool hover,
        bool selected, float pulse = 0, int giving = 0, int supply = -1);
    std::uint64_t highlightRevision() const { return highlight > 0 ? revision : 0; }
    void clearPointer() { pointer.reset(); pressedCard.reset(); }
    void history(SDL_Renderer*, const MatchLayout&, const LanLobby&, const MatchStateObserver&) const;
private:
    friend struct GameBoardIntegrationTest;
    enum class Event { Dice, Shake, Outcome };
    struct Presentation
    {
        std::uint64_t match=0, revision=0;
        int turn=0, localSpeed=0;
        bool rolled=false;
        float age=0, duration=0;
        Event kind=Event::Dice;
        EncounterRecord record;
    } presentation;
    void observePresentation(const LanLobby&);
    std::optional<SDL_FPoint> pointer;
    std::optional<int> pressedCard;
    int flightPilot=0;
    float completed = 0, incoming = 0;
    std::string tradeNotice;
    std::optional<ResourceHand> hand;
    std::array<float,5> pulse{};
    std::uint64_t revision = 0, receipt = 0;
    int activityIndex = 0, resourceIndex = 0;
    float highlight = 0;
    bool choosing = false;
};
