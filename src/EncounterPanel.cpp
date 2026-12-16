#include "TurnPanel.hpp"
#include "MatchUI.hpp"
#include <algorithm>
#include "SpaceArt.hpp"
namespace {
using namespace ui;
std::string name(const LanLobby& lobby,int id) { for(const auto& p:lobby.roster()) if(p.id==id) return p.name; return "Player"; }
}
void TurnPanel::updateEncounter(const LanLobby& lobby)
{
    if(encounterOptions_.empty()) {
        for(int i=0;i<6;++i) encounterOptions_.emplace_back(SDL_FRect{(i%2)*306.f,146.f+(i/2)*64,294,54},"Choice");
        for(int i=0;i<5;++i) {
            encounterMinus_.emplace_back(SDL_FRect{402,144.f+i*42,52,36},"-");
            encounterPlus_.emplace_back(SDL_FRect{538,144.f+i*42,52,36},"+");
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
        if (b.isVisible())
        {
            const auto& [id,label]=choices[i];
            b.setSelected(encounterSelection_==id);
            b.setText(turn.encounterDecision().kind==EncounterChoiceKind::Player && id>0 ? "" : label);
        }
    }
    for(int i=0;i<5;++i) {
        encounterMinus_[i].setVisible(own&&payment&&encounterPayment_[i]>0);
        encounterPlus_[i].setVisible(own&&payment&&hand&&encounterPayment_[i]<(*hand)[i]&&handSize(encounterPayment_)<amount);
    }
    if (own)
    {
        const bool combat=std::any_of(e.history.begin(),e.history.end(),[](const auto& entry){return entry.combat.has_value();});
        const float y=combat ? 426.f : payment ? 366.f : 156.f+64*((choices.size()+1)/2);
        confirmEncounter_.setPosition(0,y);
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
    const auto kind=turn.encounterDecision().kind;
    text(r,{0,0,370,32},def.title,22,cyan);
    text(r,{370,0,230,32},def.global ? "Global event" : "Prototype encounter",16,muted,Align::Right);
    wrap(r,{0,38,600,48},!e.choosingInitial() && !e.history.empty() ? e.history.back().outcome : def.introduction,18,muted);
    if (e.choosingInitial() || e.node>=0)
        wrap(r,{0,86,600,50},def.nodes[e.choosingInitial()?0:e.node].prompt,20);
    if (kind==EncounterChoiceKind::Resources)
    {
        for (int i=0;i<5;++i)
        {
            const float y=encounterMinus_[i].rect().y;
            fill(r,{0,y,600,36},panel);
            art::resource(r,i,{8,y,36,36});
            text(r,{58,y,318,36},resourceName(static_cast<ResourceCard>(i)),18);
            text(r,{454,y,84,36},std::to_string(encounterPayment_[i]),22,cyan,Align::Center);
            encounterMinus_[i].render(r);
            encounterPlus_[i].render(r);
        }
    }
    else
    {
        const auto choices=turn.encounterChoices(*lobby.colonyDraft());
        for (int i=0;i<int(choices.size());++i)
        {
            const auto& button=encounterOptions_[i];
            button.render(r);
            const auto b=button.rect();
            const auto id=choices[i].first;
            if (id<0) continue;
            const SDL_FRect icon{b.x+10,b.y+5,44,44};
            if (kind==EncounterChoiceKind::Resource) art::resource(r,id,icon);
            if (kind==EncounterChoiceKind::UpgradeGain || kind==EncounterChoiceKind::UpgradeLoss)
                art::icon(r,static_cast<art::Icon>(id),icon);
            if (kind==EncounterChoiceKind::Player)
                for (const auto& p : lobby.roster()) if (p.id==id)
                    ui::identity(r,{b.x+16,b.y,b.w-32,b.h},p.name,{p.color.r,p.color.g,p.color.b,255});
        }
    }
    for (auto it=e.history.rbegin();it!=e.history.rend();++it) if (it->combat)
    {
        const auto combatLine=[&](float y,int id,const CombatRoll& roll) {
            text(r,{0,y,200,28},name(lobby,id),18);
            text(r,{208,y,390,28},std::string(movementBallName(roll.balls.first))+" + "+movementBallName(roll.balls.second)
                +"    Cannons "+std::to_string(roll.cannons)+"    Scientist "+std::to_string(roll.scientist)
                +"    = "+std::to_string(roll.strength()),18,gold);
        };
        combatLine(354,it->combat->pilot,it->combat->active);
        combatLine(384,it->combat->adversary,it->combat->opposing);
        break;
    }
    confirmEncounter_.render(r);
}
