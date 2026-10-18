#include "TurnPanel.hpp"
#include <algorithm>

namespace
{
constexpr const char* resources[]{"Ore", "Fuel", "Carbon", "Food", "Goods"};
const ButtonColors disabled{{48,48,58,255},{48,48,58,255},{150,150,160,255}};
std::string name(const LanLobby& lobby, int id)
{
    for (const auto& p : lobby.roster()) if (p.id == id) return p.name.substr(0, 16);
    return "Waiting";
}
void text(SDL_Renderer* r, float y, const std::string& s) { SDL_RenderDebugText(r, 80, y, s.c_str()); }
}
void TurnPanel::reset()
{
    discard_ = {}; revision_ = 0; reportScroll_ = 0;
    minus_.clear(); plus_.clear(); targets_.clear(); enabled_ = false;
    SDL_Event event{}; event.type = SDL_EVENT_WINDOW_FOCUS_LOST; action_.handleEvent(event);
    for (int i = 0; i < 5; ++i)
    {
        const float y = 220.0f + i * 24;
        minus_.emplace_back(SDL_FRect{360, y, 50, 21}, "-");
        plus_.emplace_back(SDL_FRect{425, y, 50, 21}, "+");
    }
    for (int i = 0; i < 6; ++i) targets_.emplace_back(SDL_FRect{80, 218.0f + i * 19, 400, 17}, "Steal");
}
void TurnPanel::update(const LanLobby& lobby)
{
    if (!lobby.turn()) return;
    if (plus_.empty()) reset();
    const auto& t = *lobby.turn(); const int local = lobby.localPlayerId();
    if (revision_ != lobby.colonyDraft()->revision())
    {
        revision_ = lobby.colonyDraft()->revision();
        if (!t.pendingDiscards().contains(local)) discard_ = {};
        SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        action_.handleEvent(lost);
        for (auto* buttons : {&minus_, &plus_, &targets_}) for (auto& b : *buttons) b.handleEvent(lost);
    }
    enabled_ = !lobby.placementPending() && t.decisionPlayer() == local
        && (t.phase() == TurnPhase::AwaitingProductionRoll || t.mayAdvance());
    std::string label = t.phase() == TurnPhase::AwaitingProductionRoll ? "Roll Dice"
        : t.phase() == TurnPhase::TradeAndBuild ? "Finish Trade & Build"
        : t.phase() == TurnPhase::Flight ? "Skip Flight / End Turn (test)" : "Production pending";
    if (t.pendingDiscards().contains(local))
    {
        enabled_ = !lobby.placementPending() && handSize(discard_) == t.pendingDiscards().at(local);
        label = "Discard " + std::to_string(handSize(discard_)) + " / " + std::to_string(t.pendingDiscards().at(local));
    }
    action_.setText(lobby.placementPending() ? "Waiting for host..." : label);
    action_.setColors(enabled_ ? ButtonColors{} : disabled);
    const auto* hand = lobby.colonyDraft()->privateHand(local);
    for (int i = 0; i < 5; ++i)
    {
        const bool editing = hand && t.pendingDiscards().contains(local) && !lobby.placementPending();
        minus_[i].setColors(editing && discard_[i] > 0 ? ButtonColors{} : disabled);
        plus_[i].setColors(editing && discard_[i] < (*hand)[i] ? ButtonColors{} : disabled);
    }
    const auto roster = lobby.roster();
    for (std::size_t i = 0; i < roster.size(); ++i)
    {
        const int id = roster[i].id;
        targets_[i].setText("Steal from " + name(lobby, id));
        const bool allowed = !lobby.placementPending() && local == t.pilot1() && id != local
            && lobby.colonyDraft()->players().at(id).resourceCount > 0;
        targets_[i].setColors(allowed ? ButtonColors{} : disabled);
    }
    reportScroll_ = std::clamp(reportScroll_, 0, std::max(0, static_cast<int>(reportLines(lobby).size()) - 13));
}
void TurnPanel::handleEvent(const SDL_Event& event, LanLobby& lobby)
{
    if (!lobby.turn()) return;
    update(lobby);
    if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.mouse_x < 490 && event.wheel.mouse_y >= 410)
    { reportScroll_ -= static_cast<int>(event.wheel.y * 3); update(lobby); }
    const auto& t = *lobby.turn(); const int local = lobby.localPlayerId();
    if (t.pendingDiscards().contains(local) && !lobby.placementPending())
    {
        const auto* hand = lobby.colonyDraft()->privateHand(local);
        for (int i = 0; i < 5; ++i)
        {
            if (minus_[i].handleEvent(event) && discard_[i] > 0) --discard_[i];
            if (plus_[i].handleEvent(event) && hand && discard_[i] < (*hand)[i]) ++discard_[i];
        }
    }
    if (t.step() == ProductionStep::Steal)
    {
        const auto roster = lobby.roster();
        for (std::size_t i = 0; i < roster.size(); ++i)
            if (targets_[i].handleEvent(event) && !lobby.placementPending() && local == t.pilot1()
                && roster[i].id != local && lobby.colonyDraft()->players().at(roster[i].id).resourceCount)
            { lobby.requestTurnAction(TurnAction::Steal, roster[i].id); return; }
    }
    if (action_.handleEvent(event) && enabled_)
    {
        const auto action = t.pendingDiscards().contains(local) ? TurnAction::Discard
            : t.phase() == TurnPhase::AwaitingProductionRoll ? TurnAction::Roll
            : t.phase() == TurnPhase::TradeAndBuild ? TurnAction::FinishTradeAndBuild : TurnAction::SkipFlight;
        lobby.requestTurnAction(action, 0, action == TurnAction::Discard ? discard_ : ResourceHand{});
    }
    update(lobby);
}
std::vector<std::string> TurnPanel::reportLines(const LanLobby& lobby) const
{
    const auto& t = *lobby.turn(); const auto& report = t.report();
    std::vector<std::string> lines;
    if (!t.total()) { lines.push_back("Awaiting the production roll."); return lines; }
    lines.push_back("TURN " + std::to_string(t.turnNumber()) + " - PRODUCTION");
    if (t.total() == 7)
    {
        lines.push_back("Seven: no planet production.");
        for (const auto& [id, n] : report.discarded) lines.push_back(name(lobby,id) + " discarded " + std::to_string(n) + " cards.");
        if (t.pendingDiscards().empty()) lines.push_back("Discard phase complete.");
        if (report.stolenFrom) lines.push_back("1 random card stolen from " + name(lobby, report.stolenFrom));
        if (report.stealSkipped) lines.push_back("Steal skipped: all opponents have empty hands.");
    }
    for (int i = 0; i < 5; ++i)
        if (report.shortages[i]) lines.push_back(std::string(resources[i]) + ": shortage; nobody receives production.");
    for (int id : lobby.colonyDraft()->order())
    {
        const auto awarded = report.awarded.find(id), claimed = report.claims.find(id);
        if (claimed != report.claims.end())
            for (int i = 0; i < 5; ++i)
                if (awarded != report.awarded.end() && awarded->second[i])
                    lines.push_back(name(lobby,id) + ": +" + std::to_string(awarded->second[i]) + " " + resources[i]);
        const auto reserve = report.reserveCards.find(id);
        if (reserve != report.reserveCards.end() && reserve->second)
            lines.push_back(name(lobby,id) + ": +" + std::to_string(reserve->second) + " reserve cards");
    }
    if (t.step() == ProductionStep::Complete) lines.push_back("Production complete.");
    if (!t.explanation().empty())
        for (std::size_t i = 0; i < t.explanation().size(); i += 49) lines.push_back(t.explanation().substr(i,49));
    return lines;
}
void TurnPanel::render(SDL_Renderer* r, const LanLobby& lobby) const
{
    if (!lobby.turn()) return;
    const auto& t = *lobby.turn(); const auto& state = *lobby.colonyDraft(); const int local = lobby.localPlayerId();
    SDL_SetRenderDrawColor(r, 240,240,250,255);
    const char* phases[]{"ROLL DICE", "RESOLVING PRODUCTION", "TRADE & BUILD", "FLIGHT"};
    text(r, 110, "TURN " + std::to_string(t.turnNumber()) + " | " + phases[static_cast<int>(t.phase())]);
    text(r, 124, "Pilot 1: " + name(lobby,t.pilot1()).substr(0,10) + (t.pilot2() ? " | Pilot 2: " + name(lobby,t.pilot2()).substr(0,10) : ""));
    text(r, 140, t.total() ? "Dice: [" + std::to_string(t.die1()) + "] + [" + std::to_string(t.die2()) + "] = " + std::to_string(t.total()) : "Dice: [ ] + [ ]");
    text(r, 154, t.decisionPlayer() == local ? "Your action." : "Current player: " + name(lobby,t.decisionPlayer()));
    const auto roster = lobby.roster();
    for (std::size_t i = 0; i < roster.size(); ++i)
    {
        const auto& p = roster[i]; SDL_SetRenderDrawColor(r,p.color.r,p.color.g,p.color.b,255);
        const auto label = p.name.substr(0,10) + " C:" + std::to_string(state.players().at(p.id).resourceCount)
            + " VP:" + std::to_string(state.setupVictoryPoints(p.id));
        SDL_RenderDebugText(r,80 + static_cast<float>(i % 2) * 208,172 + static_cast<float>(i / 2) * 13,label.c_str());
    }
    SDL_SetRenderDrawColor(r,240,240,250,255);
    if (t.step() == ProductionStep::Steal)
    {
        for (std::size_t i = 0; i < roster.size(); ++i) targets_[i].render(r);
        if (const auto* hand = state.privateHand(local))
        {
            std::string own = "Your O/F/C/Fd/G:";
            for (int n : *hand) own += " " + std::to_string(n);
            text(r,338,own);
        }
    }
    else if (const auto* hand = state.privateHand(local))
        for (int i = 0; i < 5; ++i)
        {
            text(r,225.0f + i * 24,std::string(resources[i]) + ": " + std::to_string((*hand)[i])
                + (t.pendingDiscards().contains(local) ? "   discard: " + std::to_string(discard_[i]) : ""));
            if (t.pendingDiscards().contains(local)) { minus_[i].render(r); plus_[i].render(r); }
        }
    if (t.step() == ProductionStep::Discards)
        text(r,207,"Waiting for " + std::to_string(t.pendingDiscards().size()) + " players to discard");
    else if (t.phase() == TurnPhase::TradeAndBuild) text(r,207,"Trading and building are not implemented yet.");
    else if (t.phase() == TurnPhase::Flight) text(r,207,"Spaceship movement is not implemented yet.");
    action_.render(r);
    SDL_SetRenderDrawColor(r,240,240,250,255);
    std::string supply = "Supply O/F/C/Fd/G:";
    for (int n : t.supply()) supply += " " + std::to_string(n);
    text(r,391,supply);
    SDL_SetRenderDrawColor(r,255,180,150,255); text(r,405,lobby.placementError().substr(0,50));
    SDL_SetRenderDrawColor(r,210,220,235,255);
    const auto lines = reportLines(lobby);
    for (int i = 0; i < 13 && i + reportScroll_ < static_cast<int>(lines.size()); ++i)
        text(r,425.0f + i * 15,lines[i + reportScroll_].substr(0,50));
    if (lines.size() > 13) text(r,625,"Scroll here to read the full production report.");
}
