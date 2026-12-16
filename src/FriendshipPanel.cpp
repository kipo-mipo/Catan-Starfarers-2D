#include "TurnPanel.hpp"
#include "MatchUI.hpp"
#include <algorithm>
#include "SpaceArt.hpp"

namespace
{
using namespace ui;
using std::to_string;
using A = FriendshipAbility;

void cardArt(SDL_Renderer* r, const FriendshipCardDefinition& card, SDL_FRect b)
{
    if (card.ability>=A::OreExchange && card.ability<=A::GoodsProduction)
        art::resource(r,(int(card.ability)-int(A::OreExchange))%5,b);
    else
        art::icon(r,card.ability==A::ScientistCannons ? art::Icon::Cannon :
            card.ability>=A::ScientistBoosters ? art::Icon::Booster :
            card.ability==A::FameForSale ? art::Icon::Medal : art::Icon::Alliance,b);
}

std::string usage(const MatchTurnController& turn,int id,A ability)
{
    FriendshipUse use;
    switch (ability)
    {
    case A::GoodsExchange: use=FriendshipUse::Goods; break;
    case A::HelpingHand: use=FriendshipUse::Helping; break;
    case A::FameForSale: use=FriendshipUse::Fame; break;
    case A::GalacticRelief: use=FriendshipUse::Relief; break;
    default: return {};
    }
    return turn.used(id,use) ? "Used this turn" : "Unused this turn";
}

void drawCard(SDL_Renderer* r, SDL_FRect b, const FriendshipCardDefinition& card, std::string_view status)
{
    cardArt(r,card,{12,b.y+7,56,56});
    text(r,{82,b.y+5,306,30},card.name,20);
    text(r,{390,b.y+5,122,30},card.civilization,16,cyan);
    text(r,{508,b.y+5,b.w-524,30},status,16,gold,Align::Right);
    text(r,{82,b.y+34,b.w-100,28},card.description,18,muted);
}
}

bool TurnPanel::friendshipPanel(const LanLobby& lobby) const
{ return cardsView_ || lobby.turn()->pendingFriendship(*lobby.colonyDraft()).has_value() || lobby.turn()->step()==ProductionStep::GalacticRelief; }
void TurnPanel::updateFriendship(const LanLobby& lobby)
{
    const auto& state=*lobby.colonyDraft(); const auto& turn=*lobby.turn(); const int local=lobby.localPlayerId();
    const auto actions=context(lobby); const auto pending=turn.pendingFriendship(state);
    // Game resets this panel on every match transition. Within a match,
    // tie the local choice and inspection to the actual station entitlement.
    if (pending != pendingCard_)
    {
        pendingCard_ = pending;
        inspectingBoard_ = false;
        selectedCard_.reset();
    }
    if (!actions.friendshipChoice) inspectingBoard_ = false;
    cardsButton_.setSelected(cardsView_);
    const bool collection=cardsView_;
    collectionButton_.setVisible(collection);
    ownedButton_.setVisible(collection);
    collectionButton_.setSelected(!collectionView_);
    ownedButton_.setSelected(collectionView_);
    const auto available=pending?FriendshipCardRules::available(state.boardState(),pending->civilization):std::vector<FriendshipCardId>{};
    if(selectedCard_ && std::find(available.begin(),available.end(),*selectedCard_)==available.end()) selectedCard_.reset();
    for(int i=0;i<5;++i) {
        cardOptions_[i].setVisible(actions.friendshipChoice && i<static_cast<int>(available.size()));
        cardOptions_[i].setSelected(i<int(available.size()) && selectedCard_==available[i]);
        reliefOptions_[i].setVisible(actions.relief && turn.supply()[i]>0);
        reliefOptions_[i].setSelected(selectedRelief_==static_cast<ResourceCard>(i));
    }
    if (actions.friendshipChoice)
    {
        friendshipHeight_=(compactCards_ ? 52 : 84)+76*int(available.size());
        for (int i=0; i<5; ++i) cardOptions_[i].setPosition(0,(compactCards_ ? 52.f : 38.f)+76*i);
        confirmCard_.setBounds(compactCards_ ? SDL_FRect{424,0,256,44} : SDL_FRect{0,float(friendshipHeight_-44),680,44});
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
        helpingOptions_[i].setSelected(i<int(eligible.size()) && std::find(selectedHelping_.begin(),selectedHelping_.end(),eligible[i])!=selectedHelping_.end());
    }
    confirmHelping_.setVisible(abilities && !selectedHelping_.empty());
    if (collection)
    {
        const auto& board=state.boardState();
        const int n=collectionView_ ? int(collectionRows(lobby).size()) : board.tradeStationCount(local);
        const int visible=collectionView_ ? 5 : 4;
        cardsScroll_=std::clamp(cardsScroll_,0,std::max(0,n-visible));
        if (collectionView_) friendshipHeight_=54+82*std::min(visible,n);
        else if (FriendshipCardRules::count(board,local,A::HelpingHand)) friendshipHeight_=464;
        else if (FriendshipCardRules::count(board,local,A::FameForSale)) friendshipHeight_=162;
        else friendshipHeight_=102+86*std::clamp(n,1,visible);
    }
    if(friendshipPanel(lobby)) {
        for(auto* button:{&reportButton_,&trade_,&buildPort_,&confirmMove_,&found_,&stop_}) button->setVisible(false);
        for(auto* buttons:{&offers_,&requests_,&upgrades_}) for(auto& button:*buttons) button.setVisible(false);
    }
}
bool TurnPanel::handleFriendship(const SDL_Event& event,LanLobby& lobby)
{

    if(!friendshipPanel(lobby)) return false;
    const bool abilities=collectionButton_.handleEvent(event);
    if (abilities || ownedButton_.handleEvent(event))
    {
        collectionView_=!abilities;
        cardsScroll_=0;
        cancelPresses();
        update(lobby);
        return true;
    }
    if (cardsView_ && event.type==SDL_EVENT_MOUSE_WHEEL && event.wheel.mouse_x>=0 && event.wheel.mouse_x<680
        && event.wheel.mouse_y>=54 && event.wheel.mouse_y<friendshipHeight_)
        cardsScroll_-=wheelSteps(event);
    const auto& state=*lobby.colonyDraft(); const auto& turn=*lobby.turn();
    if (inspectingBoard_ && !cardsView_) return true;
    if(const auto pending=turn.pendingFriendship(state); !cardsView_ && pending) {
        const auto available=FriendshipCardRules::available(state.boardState(),pending->civilization);
        for(int i=0;i<static_cast<int>(available.size());++i) if(cardOptions_[i].handleEvent(event)) selectedCard_=available[i];
        if(confirmCard_.handleEvent(event) && context(lobby).friendshipChoice && selectedCard_
            && std::find(available.begin(),available.end(),*selectedCard_)!=available.end()) {
            TurnRequest request{TurnAction::ClaimFriendshipCard}; request.friendshipCard=selectedCard_; submit(request,lobby); return true;
        }
    } else if(!cardsView_ && turn.step()==ProductionStep::GalacticRelief) {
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
    }
    updateFriendship(lobby);
    return true;
}

std::vector<TurnPanel::CollectionRow> TurnPanel::collectionRows(const LanLobby& lobby) const
{
    const auto& state=*lobby.colonyDraft();
    const auto& board=state.boardState();
    std::vector<CollectionRow> rows;
    for (int id : state.order())
    {
        std::string bonuses;
        if (int n=FriendshipCardRules::speedBonus(board,id)) bonuses+="Speed +"+to_string(n)+"   ";
        if (int n=FriendshipCardRules::cannonBonus(board,id)) bonuses+="Combat +"+to_string(n)+"   ";
        if (int n=board.friendshipVictoryPoints(id)) bonuses+="Markers "+to_string(n)+" VP   ";
        if (int n=state.players().at(id).fameMedalPieces) bonuses+="Fame pieces "+to_string(n);
        rows.push_back({id,nullptr,bonuses,board.liberationVictoryPoints(id),true});
        const auto first=rows.size();
        for (const auto& [dock,station] : board.tradeStations())
            if (station.ship.ownerPlayerId==id && station.friendshipCard)
                rows.push_back({id,FriendshipCardRules::definition(*station.friendshipCard)});
        if (rows.size()==first) rows.push_back({id,nullptr,"No Friendship Cards yet."});
        for (const auto& sector : lobby.matchSetup()->sectors) for (const auto& planet : sector.planets)
            if (const auto* record=board.liberation(planet.hex); record && record->player==id)
                rows.push_back({id,nullptr,std::string(std::holds_alternative<IcePlanetDisc>(planet.disc.content) ? "Ice" : "Pirates")
                    +"   ("+to_string(planet.hex.q)+", "+to_string(planet.hex.r)+")   /   Turn "+to_string(record->turn),1});
    }
    return rows;
}

void TurnPanel::renderFriendship(SDL_Renderer* r,const LanLobby& lobby) const
{
    const auto& state=*lobby.colonyDraft();
    const auto& turn=*lobby.turn();
    const auto& board=state.boardState();
    const int local=lobby.localPlayerId();
    const auto roster=lobby.roster();
    const auto player=[&](int id,SDL_FRect b) {
        for (const auto& p : roster) if (p.id==id)
            ui::identity(r,b,p.name,{p.color.r,p.color.g,p.color.b,255});
    };
    if (const auto pending=turn.pendingFriendship(state); !cardsView_ && pending)
    {
        text(r,{0,0,compactCards_?416.f:680.f,compactCards_?44.f:30.f},pending->civilization+"   /   Select a card, then confirm.",18,muted);
        const auto available=FriendshipCardRules::available(board,pending->civilization);
        for (int i=0;i<int(available.size());++i)
        {
            cardOptions_[i].render(r);
            drawCard(r,cardOptions_[i].rect(),*FriendshipCardRules::definition(available[i]),
                selectedCard_==available[i] ? "Selected" : "");
        }
        confirmCard_.render(r);
        return;
    }
    if (!cardsView_ && turn.step()==ProductionStep::GalacticRelief)
    {
        text(r,{0,0,600,32},"No planetary production. Choose one card from the supply.",18,muted);
        for (int i=0;i<5;++i)
        {
            auto b=reliefOptions_[i].rect();
            if (!reliefOptions_[i].isVisible()) { text(r,b,"Empty",18,muted,Align::Center); continue; }
            reliefOptions_[i].render(r);
            art::resource(r,i,{b.x+26,b.y+6,60,60});
            text(r,{b.x,b.y+64,112,30},resourceName(static_cast<ResourceCard>(i)),18,ink,Align::Center);
        }
        confirmRelief_.render(r);
        declineRelief_.render(r);
        return;
    }
    ownedButton_.render(r);
    collectionButton_.render(r);
    if (collectionView_)
    {
        const auto rows=collectionRows(lobby);
        for (int i=0;i<5 && i+cardsScroll_<int(rows.size());++i)
        {
            const auto& row=rows[i+cardsScroll_];
            const float y=58.f+i*82;
            if (row.header)
            {
                fill(r,{0,y,666,74},{26,49,71,255});
                player(row.player,{14,y+6,380,32});
                text(r,{44,y+37,600,28},row.summary,16,muted);
                if (row.medals)
                {
                    art::icon(r,art::Icon::Medal,{418,y+4,36,36});
                    text(r,{462,y+6,200,32},"Liberation medals   "+to_string(row.medals),18,gold);
                }
            }
            else if (row.card)
            {
                box(r,{0,y,666,74});
                drawCard(r,{0,y,666,74},*row.card,usage(turn,row.player,row.card->ability));
            }
            else if (row.medals)
            {
                art::icon(r,art::Icon::Medal,{12,y+9,54,54});
                text(r,{82,y+4,564,32},"Permanent liberation medal   +1 VP",20,gold);
                text(r,{82,y+36,564,30},row.summary,18,muted);
            }
            else text(r,{44,y,620,70},row.summary,18,muted);
        }
        scrollbar(r,{0,58,680,402},cardsScroll_,5,int(rows.size()));
        return;
    }

    const bool fame=FriendshipCardRules::count(board,local,A::FameForSale)>0;
    const bool helping=FriendshipCardRules::count(board,local,A::HelpingHand)>0;
    if (fame)
    {
        box(r,{0,60,680,96});
        art::icon(r,art::Icon::Medal,{14,78,58,58});
        text(r,{84,68,360,32},"Fame for Sale",22);
        text(r,{84,102,366,38},buyFame_.isVisible() ? "Exchange 1 Goods for a fame piece." : turn.fameRejection(state,local),18,muted);
        buyFame_.render(r);
    }
    if (helping)
    {
        const auto ids=turn.helpingTargets(state,local);
        text(r,{0,168,680,34},"A Helping Hand",22,cyan);
        text(r,{0,202,680,32},turn.used(local,FriendshipUse::Helping) ? "Used this turn" :
            ids.empty() ? "No eligible targets right now." : "Choose up to two opponents.",18,muted);
        for (int i=0;i<int(ids.size());++i)
        {
            helpingOptions_[i].render(r);
            const auto b=helpingOptions_[i].rect();
            player(ids[i],{b.x+14,b.y,b.w-24,b.h});
        }
        confirmHelping_.render(r);
    }
    if (!fame && !helping)
    {
        text(r,{0,60,680,34},"Your card effects",22,cyan);
        int n=0;
        for (const auto& row : collectionRows(lobby)) if (row.player==local && row.card)
        {
            const int index=n++-cardsScroll_;
            if (index<0 || index>=4) continue;
            const SDL_FRect b{0,102.f+86*index,666,78};
            box(r,b);
            drawCard(r,b,*row.card,usage(turn,local,row.card->ability));
        }
        scrollbar(r,{0,102,680,336},cardsScroll_,4,n);
        if (!n) text(r,{0,110,680,60},"No Friendship Cards yet.",18,muted);
    }
}

void TurnPanel::renderProductionOverview(SDL_Renderer* r, const LanLobby& lobby) const
{
    using namespace ui;
    const int local = lobby.localPlayerId();
    const auto& board = lobby.colonyDraft()->boardState();
    // Use only the public view. Include this turn's new settlements, cards
    // and liberations when looking ahead to the next production roll.
    std::array<ResourceHand,13> claims{};
    for (int roll=2; roll<=12; ++roll)
    {
        const auto report = calculateProduction(topology(lobby),*lobby.matchSetup(),board,roll,lobby.turn()->turnNumber()+1);
        if (report.claims.contains(local)) claims[roll] = report.claims.at(local);
    }
    text(r,{4,0,670,28},"Possible cards per roll, including Green Folk bonuses, before supply limits",18,muted);
    for (int roll=2; roll<=12; ++roll)
        text(r,{150.f+48*(roll-2),32,46,30},std::to_string(roll),18,cyan,Align::Center);
    for (int i=0; i<5; ++i)
    {
        const float y=64.f+i*44;
        fill(r,{0,y,680,42},panel);
        art::resource(r,i,{5,y+1,40,40});
        text(r,{52,y,98,42},resourceName(static_cast<ResourceCard>(i)),18);
        for (int roll=2; roll<=12; ++roll)
        {
            const int n=claims[roll][i];
            text(r,{150.f+48*(roll-2),y,46,42},n ? std::to_string(n) : "-",20,n ? gold : line,Align::Center);
        }
    }
}
