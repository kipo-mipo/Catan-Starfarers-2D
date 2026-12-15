#include "TurnPanel.hpp"
#include "MatchUI.hpp"
#include <algorithm>
namespace {
void text(SDL_Renderer* r, float y, const std::string& value) { ui::detail(r,y,value); }
std::string name(const LanLobby& lobby,int id) { for(const auto& p:lobby.roster()) if(p.id==id) return p.name; return "Player"; }
}
bool TurnPanel::friendshipPanel(const LanLobby& lobby) const
{ return cardsView_ || lobby.turn()->pendingFriendship(*lobby.colonyDraft()).has_value() || lobby.turn()->step()==ProductionStep::GalacticRelief; }
void TurnPanel::updateFriendship(const LanLobby& lobby)
{
    const auto& state=*lobby.colonyDraft(); const auto& turn=*lobby.turn(); const int local=lobby.localPlayerId();
    const auto actions=context(lobby); const auto pending=turn.pendingFriendship(state);
    const bool relief=turn.step()==ProductionStep::GalacticRelief;
    cardsButton_.setVisible(!pending && !relief);
    cardsButton_.setSelected(cardsView_);
    cardsButton_.setText(cardsView_?"Return to Turn":"Friendship Cards");
    const bool collection=cardsView_ && !pending && !relief;
    collectionButton_.setVisible(collection); collectionButton_.setText(collectionView_?"Card Abilities":"Card Collection");
    const auto available=pending?FriendshipCardRules::available(state.boardState(),pending->civilization):std::vector<FriendshipCardId>{};
    if(selectedCard_ && std::find(available.begin(),available.end(),*selectedCard_)==available.end()) selectedCard_.reset();
    for(int i=0;i<5;++i) {
        cardOptions_[i].setVisible(actions.friendshipChoice && i<static_cast<int>(available.size()));
        if(i<static_cast<int>(available.size())) cardOptions_[i].setText(std::string(selectedCard_==available[i]?"* ":"")+std::string(FriendshipCardRules::definition(available[i])->name));
        reliefOptions_[i].setVisible(actions.relief && turn.supply()[i]>0);
        reliefOptions_[i].setText(std::string(selectedRelief_==static_cast<ResourceCard>(i)?"*":"")+resourceName(static_cast<ResourceCard>(i)));
    }
    confirmCard_.setVisible(actions.friendshipChoice && selectedCard_.has_value());
    confirmRelief_.setVisible(actions.relief && selectedRelief_ && turn.supply()[static_cast<int>(*selectedRelief_)]>0);
    declineRelief_.setVisible(actions.relief);
    const bool abilities=collection && !collectionView_ && !lobby.placementPending();
    buyFame_.setVisible(abilities && turn.fameRejection(state,local).empty());
    const auto eligible=turn.helpingTargets(state,local);
    std::erase_if(selectedHelping_,[&](int id){return std::find(eligible.begin(),eligible.end(),id)==eligible.end();});
    for(int i=0;i<6;++i) {
        helpingOptions_[i].setVisible(abilities && i<static_cast<int>(eligible.size()));
        if(i<static_cast<int>(eligible.size())) helpingOptions_[i].setText(std::string(std::find(selectedHelping_.begin(),selectedHelping_.end(),eligible[i])!=selectedHelping_.end()?"* ":"")+name(lobby,eligible[i]).substr(0,20));
    }
    confirmHelping_.setVisible(abilities && !selectedHelping_.empty());
    cardsScroll_=std::clamp(cardsScroll_,0,std::max(0,static_cast<int>(friendshipLines(lobby).size())-11));
    if(friendshipPanel(lobby)) {
        for(auto* button:{&reportButton_,&trade_,&build_,&buildPort_,&undo_,&clear_,&deselect_,&confirmMove_,&found_,&stop_}) button->setVisible(false);
        for(auto* buttons:{&tabs_,&offers_,&requests_,&upgrades_,&shipTypes_,&docks_}) for(auto& button:*buttons) button.setVisible(false);
    }
}
bool TurnPanel::handleFriendship(const SDL_Event& event,LanLobby& lobby)
{
    if(cardsButton_.handleEvent(event)) { cardsView_=!cardsView_; cancelPresses(); update(lobby); return true; }
    if(!friendshipPanel(lobby)) return false;
    if(collectionButton_.handleEvent(event)) { collectionView_=!collectionView_; cancelPresses(); update(lobby); return true; }
    const auto& state=*lobby.colonyDraft(); const auto& turn=*lobby.turn();
    if(const auto pending=turn.pendingFriendship(state)) {
        const auto available=FriendshipCardRules::available(state.boardState(),pending->civilization);
        for(int i=0;i<static_cast<int>(available.size());++i) if(cardOptions_[i].handleEvent(event)) selectedCard_=available[i];
        if(confirmCard_.handleEvent(event) && context(lobby).friendshipChoice && selectedCard_) {
            TurnRequest request{TurnAction::ClaimFriendshipCard}; request.friendshipCard=selectedCard_; submit(request,lobby); return true;
        }
    } else if(turn.step()==ProductionStep::GalacticRelief) {
        for(int i=0;i<5;++i) if(reliefOptions_[i].handleEvent(event)) selectedRelief_=static_cast<ResourceCard>(i);
        if(confirmRelief_.handleEvent(event) && context(lobby).relief && selectedRelief_) {
            TurnRequest request{TurnAction::ChooseRelief}; request.reliefResource=selectedRelief_; submit(request,lobby); return true;
        }
        if(declineRelief_.handleEvent(event) && context(lobby).relief) { submit({TurnAction::ChooseRelief},lobby); return true; }
    } else if(!collectionView_) {
        if(buyFame_.handleEvent(event) && turn.fameRejection(state,lobby.localPlayerId()).empty()) { submit({TurnAction::BuyFame},lobby); return true; }
        const auto eligible=turn.helpingTargets(state,lobby.localPlayerId());
        for(int i=0;i<static_cast<int>(eligible.size());++i) if(helpingOptions_[i].handleEvent(event)) {
            const auto selected=std::find(selectedHelping_.begin(),selectedHelping_.end(),eligible[i]);
            if(selected!=selectedHelping_.end()) selectedHelping_.erase(selected);
            else if(selectedHelping_.size()<2) selectedHelping_.push_back(eligible[i]);
        }
        if(confirmHelping_.handleEvent(event) && !selectedHelping_.empty()) {
            TurnRequest request{TurnAction::HelpingHand}; request.helpingTargets=selectedHelping_; submit(request,lobby); return true;
        }
    } else if(event.type==SDL_EVENT_MOUSE_WHEEL && event.wheel.mouse_x>=0 && event.wheel.mouse_x<352 && event.wheel.mouse_y>=450 && event.wheel.mouse_y<650)
        cardsScroll_-=static_cast<int>(event.wheel.y*(event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -3 : 3));
    updateFriendship(lobby); return turn.pendingFriendship(state).has_value() || turn.step()==ProductionStep::GalacticRelief;
}
std::vector<std::string> TurnPanel::friendshipLines(const LanLobby& lobby) const
{
    const auto& state=*lobby.colonyDraft(); const auto& turn=*lobby.turn();
    std::vector<std::string> lines;
    for(int id:state.order()) {
        lines.push_back(name(lobby,id)+" - FRIENDSHIP CARDS");
        bool any=false;
        for(const auto& [dock,station]:state.boardState().tradeStations()) if(station.ship.ownerPlayerId==id) {
            if(!station.friendshipCard) { lines.push_back(station.civilization+": selection pending"); continue; }
            any=true; const auto& card=*FriendshipCardRules::definition(*station.friendshipCard);
            lines.push_back(std::string(card.civilization)+": "+std::string(card.name));
            lines.push_back(std::string(card.description));
        }
        if(!any) lines.push_back("No cards claimed yet.");
        lines.push_back("PERMANENT LIBERATION MEDALS (+1 VP each)");
        for (const auto& sector : lobby.matchSetup()->sectors) for (const auto& planet : sector.planets)
            if (const auto* record = state.boardState().liberation(planet.hex); record && record->player == id)
                lines.push_back(std::string(std::holds_alternative<IcePlanetDisc>(planet.disc.content) ? "Ice " : "Pirates ")
                    + "(" + std::to_string(planet.hex.q) + "," + std::to_string(planet.hex.r) + ") | turn " + std::to_string(record->turn));

        lines.push_back("Scientist speed +"+std::to_string(FriendshipCardRules::speedBonus(state.boardState(),id))
            +" | combat +"+std::to_string(FriendshipCardRules::cannonBonus(state.boardState(),id)));
        const auto status=[&](FriendshipAbility a,FriendshipUse u,const char* label) {
            if(FriendshipCardRules::count(state.boardState(),id,a)) lines.push_back(std::string(label)+(turn.used(id,u)?": used this turn":": unused this turn"));
        };
        status(FriendshipAbility::GoodsExchange,FriendshipUse::Goods,"Goods 1:1");
        status(FriendshipAbility::FameForSale,FriendshipUse::Fame,"Fame for Sale");
        status(FriendshipAbility::HelpingHand,FriendshipUse::Helping,"Helping Hand");
    }
    // Wrap long owner/card labels instead of clipping their identifying text.
    std::vector<std::string> wrapped;
    for(const auto& line:lines) for(std::size_t offset=0;offset<line.size();offset+=50) wrapped.push_back(line.substr(offset,50));
    return wrapped;
}
void TurnPanel::renderFriendship(SDL_Renderer* r,const LanLobby& lobby) const
{
    const auto& state=*lobby.colonyDraft(); const auto& turn=*lobby.turn(); const int local=lobby.localPlayerId();
    SDL_SetRenderDrawColor(r,240,240,250,255);
    if(const auto pending=turn.pendingFriendship(state)) {
        text(r,425,pending->civilization+" - FRIENDSHIP CARD SELECTION");
        if(context(lobby).friendshipChoice) text(r,439,"Select one remaining physical card, then confirm.");
        else text(r,450,"Waiting for "+name(lobby,pending->ownerPlayerId).substr(0,25)+"...");
        for(const auto& button:cardOptions_) button.render(r);
        if(selectedCard_) { SDL_SetRenderDrawColor(r,240,240,250,255); text(r,590,std::string(FriendshipCardRules::definition(*selectedCard_)->description)); }
        confirmCard_.render(r);
    } else if(turn.step()==ProductionStep::GalacticRelief) {
        text(r,425,"GALACTIC RELIEF FUND"); text(r,450,"No planetary production: choose 1 supply card.");
        for(const auto& button:reliefOptions_) button.render(r);
        confirmRelief_.render(r); declineRelief_.render(r);
    } else {
        text(r,425,"FRIENDSHIP CARDS"); collectionButton_.render(r);
        SDL_SetRenderDrawColor(r,240,240,250,255);
        if(collectionView_) {
            const auto lines=friendshipLines(lobby);
            for(int i=0;i<11 && i+cardsScroll_<static_cast<int>(lines.size());++i) text(r,455.0f+i*15,lines[i+cardsScroll_]);
            text(r,631,"Scroll to inspect all players' public cards.");
        } else {
            const int fame=state.players().at(local).fameMedalPieces;
            text(r,453,"Fame pieces: "+std::to_string(fame)+" | fame VP: "+std::to_string(fame/2));
            buyFame_.render(r);
            if(!buyFame_.isVisible()) text(r,478,turn.fameRejection(state,local).substr(0,50));
            SDL_SetRenderDrawColor(r,240,240,250,255);
            text(r,515,turn.used(local,FriendshipUse::Helping)?"Helping Hand already used this turn.":"Helping Hand: choose up to 2 eligible opponents.");
            if(turn.helpingTargets(state,local).empty() && !turn.used(local,FriendshipUse::Helping)) text(r,540,"No legal Helping Hand action available.");
            for(const auto& button:helpingOptions_) button.render(r);
            confirmHelping_.render(r);
        }
    }
}
