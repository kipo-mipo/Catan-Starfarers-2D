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
        stackedShips_.clear(); encounterRevision_=lobby.colonyDraft()->revision(); encounterSelection_.reset(); encounterPayment_={}; cancelPresses();
    }
    const bool own=context(lobby).encounter && !friendshipPanel(lobby);
    const auto& turn=*lobby.turn(); const auto& e=turn.encounter();
    const auto kind=e.active()?turn.encounterDecision().kind:EncounterChoiceKind::Continue;
    const bool equipment=kind==EncounterChoiceKind::UpgradeGain || kind==EncounterChoiceKind::UpgradeLoss;
    const bool payment=e.active() && turn.encounterDecision().kind==EncounterChoiceKind::Resources;
    const auto choices=turn.encounterChoices(*lobby.colonyDraft());
    const auto* hand=lobby.colonyDraft()->privateHand(lobby.localPlayerId());
    int amount=0;
    if(payment) amount=encounterDefinition(e.card).nodes[e.node].amount;
    for(int i=0;i<6;++i) {
        auto& b=encounterOptions_[i]; b.setVisible(own&&!payment&&kind!=EncounterChoiceKind::Ship&&i<static_cast<int>(choices.size()));
        if (b.isVisible())
        {
            const auto& [id,label]=choices[i];
            if (equipment) b.setBounds({0,122.f+id*64,600,58});
            else b.setBounds({(i%2)*306.f,146.f+(i/2)*64,294,54});
            b.setSelected(encounterSelection_==id);
            b.setText(equipment || (kind==EncounterChoiceKind::Player && id>0) ? "" : label);
        }
    }
    for(int i=0;i<5;++i) {
        encounterMinus_[i].setVisible(own&&payment&&encounterPayment_[i]>0);
        encounterPlus_[i].setVisible(own&&payment&&hand&&encounterPayment_[i]<(*hand)[i]&&handSize(encounterPayment_)<amount);
    }
    if (own && kind!=EncounterChoiceKind::Ship)
    {
        const bool combat=std::any_of(e.history.begin(),e.history.end(),[](const auto& entry){return entry.combat.has_value();});
        const float y=combat ? 426.f : equipment ? 350.f : payment ? 366.f : 156.f+64*((choices.size()+1)/2);
        confirmEncounter_.setBounds({0,y,600,44});
        confirmEncounter_.setText(equipment && encounterSelection_
            ? std::string(kind==EncounterChoiceKind::UpgradeLoss ? "Remove 1 " : "Install 1 ")+upgradeName(static_cast<ShipUpgrade>(*encounterSelection_))
            : "Confirm choice");
    }
    confirmEncounter_.setVisible(own&&(payment?handSize(encounterPayment_)==amount:encounterSelection_.has_value()));
}
bool TurnPanel::handleEncounter(const SDL_Event& event,LanLobby& lobby)
{
    const auto& turn=*lobby.turn();
    if(!turn.encounter().active() || friendshipPanel(lobby)) return false;
    if(choosingShip(lobby) || !context(lobby).encounter) return true;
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
        wrap(r,{0,82,600,38},def.nodes[e.choosingInitial()?0:e.node].prompt,20);
    if (kind==EncounterChoiceKind::UpgradeGain || kind==EncounterChoiceKind::UpgradeLoss)
    {
        const auto& owned=lobby.colonyDraft()->players().at(turn.decisionPlayer()).equipment;
        const auto choices=turn.encounterChoices(*lobby.colonyDraft());
        const bool loss=kind==EncounterChoiceKind::UpgradeLoss;
        for (int i=0;i<3;++i)
        {
            const float y=122.f+64*i;
            const auto it=std::find_if(choices.begin(),choices.end(),[i](auto& item){return item.first==i;});
            const bool eligible=it!=choices.end();
            if (eligible) encounterOptions_[it-choices.begin()].render(r);
            else fill(r,{0,y,600,58},panel);
            art::icon(r,static_cast<art::Icon>(i),{10,y+5,48,48});
            text(r,{72,y,122,58},upgradeName(static_cast<ShipUpgrade>(i)),20,eligible?ink:muted);
            const auto cap=" / "+std::to_string(equipmentCaps[i]);
            text(r,{204,y,158,34},"Owned  "+std::to_string(owned[i])+cap,18);
            progress(r,{204,y+36,136,10},owned[i],equipmentCaps[i]);
            text(r,{374,y,210,58},eligible ? std::string(loss?"After removal  ":"After install  ")+
                std::to_string(owned[i]+(loss?-1:1))+cap : "Unavailable",18,encounterSelection_==i?gold:eligible?cyan:muted);
        }
        text(r,{0,312,600,32},"Physical equipment only. Scientist bonuses are unaffected.",16,muted);
    }
    else if (kind==EncounterChoiceKind::Resources)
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

bool TurnPanel::choosingShip(const LanLobby& lobby) const
{
    return lobby.turn() && lobby.turn()->encounter().active()
        && lobby.turn()->encounterDecision().kind==EncounterChoiceKind::Ship;
}

void TurnPanel::pickEncounterShip(const SDL_Event& event,const LanLobby& lobby,const BoardRenderer& camera,SDL_FRect viewport)
{
    if (!context(lobby).encounter || (event.type!=SDL_EVENT_MOUSE_BUTTON_DOWN && event.type!=SDL_EVENT_MOUSE_BUTTON_UP)
        || event.button.button!=SDL_BUTTON_LEFT) return;
    const auto node=BoardNodePicker::pick(topology(lobby),camera,viewport,{event.button.x,event.button.y},18);
    if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN) { encounterPress_=node; return; }
    const auto pressed=encounterPress_;
    encounterPress_.reset();
    if (node!=pressed) return;
    encounterSelection_.reset();
    stackedShips_.clear();
    if (node) encounterShipsAt(*node,*lobby.colonyDraft(),lobby,viewport);
}

void TurnPanel::encounterShipsAt(board::VertexCoord node,const StartingColonyDraft& state,
    const LanLobby& lobby,SDL_FRect viewport)
{
    for (const auto& [id,label] : lobby.turn()->encounterChoices(state))
    {
        const auto* ship=state.boardState().findShip(id);
        if (!ship || ship->position!=node) continue;
        const auto type=shipName(ship->type);
        stackedShips_.emplace_back(id,Button{{},name(lobby,ship->ownerPlayerId)+" / "+type+" #"+std::to_string(id)});
    }
    if (stackedShips_.size()==1)
    {
        encounterSelection_=stackedShips_.front().first;
        stackedShips_.clear();
    }
    else if (!stackedShips_.empty())
    {
        const float width=std::min(280.f,viewport.w/float(stackedShips_.size()));
        float x=viewport.x+(viewport.w-width*stackedShips_.size())/2;
        for (auto& [id,b] : stackedShips_) { b.setBounds({x,viewport.y+4,width-4,46}); x+=width; }
    }
}

void TurnPanel::highlightShips(SDL_Renderer* r,const LanLobby& lobby,const BoardRenderer& camera,SDL_FRect viewport, double seconds) const
{
    if (!context(lobby).encounter) return;
    ui::Clip clip(r,viewport);
    const auto& state=*lobby.colonyDraft();
    const auto* selected=encounterSelection_ ? state.boardState().findShip(*encounterSelection_) : nullptr;
    for (const auto& [id,label] : lobby.turn()->encounterChoices(state))
    {
        const auto* ship=state.boardState().findShip(id);
        if (!ship) continue;
        const auto p=camera.toScreen(BoardRenderer::world(ship->position),viewport);
        if (selected && selected->position==ship->position) BoardPresentation::outline(r,p,17,ui::gold);
        else BoardPresentation::marker(r,p,15,seconds);
    }
}
