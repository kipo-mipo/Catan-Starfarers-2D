#include "TurnPanel.hpp"
#include "MatchUI.hpp"
#include <algorithm>
namespace {
void text(SDL_Renderer* r,float y,const std::string& value) { ui::detail(r,y,value); }
std::string name(const LanLobby& lobby,int id) { for(const auto& p:lobby.roster()) if(p.id==id) return p.name; return "Player"; }
}
void TurnPanel::updateEncounter(const LanLobby& lobby)
{
    if(encounterOptions_.empty()) {
        for(int i=0;i<6;++i) encounterOptions_.emplace_back(SDL_FRect{(i%2)*180.f,497.0f+(i/2)*32,172,28},"Choice");
        for(int i=0;i<5;++i) {
            encounterMinus_.emplace_back(SDL_FRect{236,490.0f+i*21,55,19},"-");
            encounterPlus_.emplace_back(SDL_FRect{297,490.0f+i*21,55,19},"+");
        }
    }
    if(encounterRevision_!=lobby.colonyDraft()->revision()) {
        encounterRevision_=lobby.colonyDraft()->revision(); encounterSelection_.reset(); encounterPayment_={}; cancelPresses();
    }
    const bool own=context(lobby).encounter && !friendshipPanel(lobby);
    const auto& turn=*lobby.turn(); const auto& e=turn.encounter();
    const bool payment=e.active() && turn.encounterDecision().kind==EncounterChoiceKind::Resources;
    const auto choices=turn.encounterChoices(*lobby.colonyDraft());
    const auto* hand=lobby.colonyDraft()->privateHand(lobby.localPlayerId());
    int amount=0;
    if(payment) amount=encounterDefinition(e.card).nodes[e.node].amount;
    for(int i=0;i<6;++i) {
        auto& b=encounterOptions_[i]; b.setVisible(own&&!payment&&i<static_cast<int>(choices.size()));
        if(i<static_cast<int>(choices.size())) b.setText(std::string(encounterSelection_==choices[i].first?"* ":"")+(choices[i].first==-1?std::string("No choice: Continue"):choices[i].second));
    }
    for(int i=0;i<5;++i) {
        encounterMinus_[i].setVisible(own&&payment&&encounterPayment_[i]>0);
        encounterPlus_[i].setVisible(own&&payment&&hand&&encounterPayment_[i]<(*hand)[i]&&handSize(encounterPayment_)<amount);
    }
    confirmEncounter_.setVisible(own&&(payment?handSize(encounterPayment_)==amount:encounterSelection_.has_value()));
}
bool TurnPanel::handleEncounter(const SDL_Event& event,LanLobby& lobby)
{
    const auto& turn=*lobby.turn();
    if(!turn.encounter().active() || friendshipPanel(lobby)) return false;
    if(!context(lobby).encounter) return true;
    const auto choices=turn.encounterChoices(*lobby.colonyDraft());
    for(int i=0;i<static_cast<int>(choices.size());++i)
        if(encounterOptions_[i].handleEvent(event)) { encounterSelection_=choices[i].first; updateEncounter(lobby); return true; }
    for(int i=0;i<5;++i) {
        if(encounterMinus_[i].handleEvent(event)) { --encounterPayment_[i]; updateEncounter(lobby); return true; }
        if(encounterPlus_[i].handleEvent(event)) { ++encounterPayment_[i]; updateEncounter(lobby); return true; }
    }
    if(confirmEncounter_.handleEvent(event)) {
        TurnRequest request{TurnAction::ChooseEncounter};
        request.encounterChoice=turn.encounterDecision(encounterSelection_.value_or(0));
        if(request.encounterChoice->kind==EncounterChoiceKind::Resources) request.encounterChoice->cards=encounterPayment_;
        submit(request,lobby);
    }
    return true;
}
void TurnPanel::renderEncounter(SDL_Renderer* r,const LanLobby& lobby) const
{
    const auto& turn=*lobby.turn(); const auto& e=turn.encounter(); const auto& def=encounterDefinition(e.card);
    text(r,420,"Prototype Encounters - Not Official 2019 Card Text");
    text(r,435,def.title+(def.global?" - GLOBAL EVENT":""));
    const bool result=!e.choosingInitial()&&e.node==-1;
    if(result) {
        const auto& record=e.history.back();
        const std::string outcome=record.outcome;
        for(std::size_t i=0;i<outcome.size();i+=50) text(r,451+static_cast<float>(i/50)*13,outcome.substr(i,50));
    } else {
        text(r,451,(!e.choosingInitial()&&!e.history.empty()?e.history.back().outcome:def.introduction).substr(0,50));
        const auto& node=def.nodes[e.choosingInitial()?0:e.node];
        text(r,466,node.prompt.substr(0,50));
        if(node.prompt.size()>50) text(r,479,node.prompt.substr(50,50));
    }
    const bool own=context(lobby).encounter;
    if(!own) {
        text(r,502,turn.winner(*lobby.colonyDraft())?"Match finished - "+name(lobby,turn.winner(*lobby.colonyDraft())).substr(0,20)+" wins.":"Waiting for "+name(lobby,e.decisionPlayer()).substr(0,20)+"...");
        text(r,519,"Your hand and the board remain available.");
    }
    const auto kind=turn.encounterDecision().kind;
    if(own&&kind==EncounterChoiceKind::Resources)
        for(int i=0;i<5;++i) {
            text(r,494.0f+i*21,std::string(resourceName(static_cast<ResourceCard>(i)))+": "+std::to_string(encounterPayment_[i]));
            encounterMinus_[i].render(r); encounterPlus_[i].render(r);
        }
    else for(const auto& b:encounterOptions_) b.render(r);
    // Both rolls remain visible on all clients, including a follow-up equipment decision.
    const CombatResult* combat=nullptr;
    for(auto it=e.history.rbegin();it!=e.history.rend();++it) if(it->combat) { combat=&*it->combat; break; }
    if(combat) {
        const auto line=[&](int id,const CombatRoll& roll) {
            return name(lobby,id).substr(0,9)+": "+movementBallName(roll.balls.first)+"+"+movementBallName(roll.balls.second)
                +" C"+std::to_string(roll.cannons)+" S"+std::to_string(roll.scientist)+" = "+std::to_string(roll.strength());
        };
        // Keep the complete six-option grid and every payment row unobstructed.
        text(r,637,line(combat->pilot,combat->active));
        text(r,651,line(combat->adversary,combat->opposing));
    }
    confirmEncounter_.render(r);
}
