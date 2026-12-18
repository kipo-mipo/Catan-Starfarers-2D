#include "GameHUD.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"
#include <algorithm>

namespace
{
using namespace ui;
using std::to_string;
std::string name(const LanLobby& lobby, int id)
{
    for (const auto& p : lobby.roster()) if (p.id == id) return p.name;
    return "Player";
}
std::string phase(const LanLobby& lobby)
{
    if (!lobby.turn()) return "Starting setup";
    const auto& t = *lobby.turn();
    if (t.encounter().active()) return "Encounter";
    if (t.pendingFriendship(*lobby.colonyDraft())) return "Friendship";
    if (t.step() == ProductionStep::GalacticRelief) return "Galactic relief";
    if (t.step() == ProductionStep::Discards) return "Discard cards";
    if (t.step() == ProductionStep::Steal) return "Choose a target";
    if (t.phase() == TurnPhase::TradeAndBuild) return "Trade & Build";
    if (t.phase() == TurnPhase::Flight) return "Flight";
    return "Production";
}
void heading(SDL_Renderer* r, const MatchLayout& l, const LanLobby& lobby, const LocalActionContext& a)
{
    const auto& t = lobby.turn();
    fill(r,l.bar,navy);
    std::string title = phase(lobby);
    if (t) title = "T" + to_string(t->turnNumber()) + "   /   " + title;
    text(r,{12,l.bar.y,l.finish.x-16,21},title,18,cyan);
    std::string who = a.decisionPlayer ? name(lobby,a.decisionPlayer) : "All players";
    if (t && t->total()) who += "    /    Dice  " + to_string(t->total());
    text(r,{12,l.bar.y+20,l.finish.x-16,19},who,16,muted);
}
}

void GameHUD::update(float seconds, const LanLobby& lobby, const MatchStateObserver& observer)
{
    if (!lobby.colonyDraft()) return;
    advancePresentation(seconds);
    if (lobby.interfaceMode()!=LanLobby::Interface::Controller) observePresentation(lobby);
    const auto& state = *lobby.colonyDraft();
    if (lobby.interfaceMode()==LanLobby::Interface::Display)
    {
        highlight = std::max(0.f,highlight-seconds);
        if (revision != state.revision())
        {
            revision=state.revision();
            highlight=.8f;
            activityIndex=0;
        }
        return;
    }
    const int local = lobby.localPlayerId();
    choosing = lobby.turn() && (lobby.turn()->pendingDiscards().contains(local)
        || (lobby.turn()->step() == ProductionStep::Steal && lobby.turn()->decisionPlayer()==local));
    incoming = std::max(0.f, incoming - seconds);
    completed = std::max(0.f, completed - seconds);
    if (const auto& turn = lobby.turn())
    {
        // CSF25 has no automatic flag. Report the observable pilot transition for either finish path.
        const int current=turn->phase()==TurnPhase::Flight ? turn->decisionPlayer() : 0;
        if (flightPilot && current!=flightPilot && !turn->winner(state))
        {
            tradeNotice=name(lobby,flightPilot)+"    /    Flight complete";
            completed=1.05f;
        }
        flightPilot=current;
        if (turn->pendingTrade() && turn->pendingTrade()->version > revision && turn->pendingTrade()->active != local)
            incoming = 1.3f;
        if (!turn->recentTrades().empty() && turn->recentTrades().back().revision > revision)
        {
            const auto& deal = turn->recentTrades().back().agreement;
            tradeNotice = "Trade completed    /    " + name(lobby,deal.active) + "  +  " + name(lobby,deal.partner);
            completed = 2.5f;
        }
    }
    highlight = std::max(0.f,highlight-seconds);
    for (float& timer : pulse) timer = std::max(0.f,timer-seconds);
    const auto* validated = state.privateHand(local);
    if (validated && (!hand || state.revision()>revision))
    {
        if (hand)
            for (int i=0;i<5;++i)
                if ((*validated)[i]!=(*hand)[i]) pulse[i]=.55f;
        hand = *validated;
    }
    if (state.revision()>revision)
    {
        pressedCard.reset();
        revision = state.revision();
        highlight = .8f;
        activityIndex = 0;
    }
    if (!observer.resources().empty() && receipt!=observer.resources().front().revision)
    {
        receipt = observer.resources().front().revision;
        resourceIndex = 0;
    }
}
std::optional<int> GameHUD::handleEvent(const SDL_Event& e, const MatchLayout& l, const MatchStateObserver& observer)
{
    if (e.type == SDL_EVENT_MOUSE_MOTION) pointer = SDL_FPoint{e.motion.x,e.motion.y};
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP)
    {
        std::optional<int> hit;
        const SDL_FPoint point{e.button.x, e.button.y};
        for (int i = 0; i < 5; ++i)
        {
            const auto b = l.card(i);
            if (SDL_PointInRectFloat(&point, &b)) hit = i;
        }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) pressedCard = hit;
        else
        {
            const bool clicked = hit == pressedCard;
            pressedCard.reset();
            if (clicked) return hit;
        }
    }
    if (e.type != SDL_EVENT_MOUSE_WHEEL || choosing) return {};
    const SDL_FPoint p{e.wheel.mouse_x,e.wheel.mouse_y};
    const int amount = wheelSteps(e);
    if (SDL_PointInRectFloat(&p,&l.receipts))
        resourceIndex = std::clamp(resourceIndex-amount,0,std::max(0,static_cast<int>(observer.resources().size())-l.receiptRows));
    if (SDL_PointInRectFloat(&p,&l.activity))
        activityIndex = std::clamp(activityIndex-amount,0,std::max(0,static_cast<int>(observer.activity().size())-l.activityRows));
    return {};
}

void GameHUD::history(SDL_Renderer* r, const MatchLayout& l, const LanLobby& lobby, const MatchStateObserver& observer) const
{
    const float x = l.receipts.x;
    const auto& updates = observer.resources();
    const auto& events = observer.activity();
    text(r,{x,l.receipts.y-36,430,30},"Your hand",headingSize,cyan);
    text(r,{x+430,l.receipts.y-36,236,30},"Private",captionSize,muted,Align::Right);
    if (updates.empty()) text(r,l.receipts,"No resource changes yet.",18,muted,Align::Center);
    for (int i=0; i<l.receiptRows && i+resourceIndex<int(updates.size()); ++i)
    {
        const auto& u=updates[i+resourceIndex];
        const float y=l.receipts.y+i*88;
        box(r,{x,y,666,82});
        text(r,{x+16,y+5,464,30},(u.sourcePlayer ? name(lobby,u.sourcePlayer)+" " : "")+u.cause,20);
        text(r,{x+482,y+5,168,30},"Hand   "+to_string(u.before)+"  to  "+to_string(u.after)+" cards",18,muted,Align::Right);
        text(r,{x+16,y+35,62,42},u.delta == ResourceHand{} ? "Net 0" : "Net",18,muted);
        float left=x+80;
        for (int k=0;k<5;++k) if (const int n=u.delta[k])
        {
            art::resource(r,k,{left,y+35,42,42});
            text(r,{left+48,y+35,70,42},(n>0?"+":"")+to_string(n),22,n>0?cyan:SDL_Color{255,156,136,255});
            left+=110;
        }
    }
    scrollbar(r,l.receipts,resourceIndex,l.receiptRows,int(updates.size()));

    text(r,{x,l.activity.y-36,520,30},"Public activity",headingSize,cyan);
    text(r,{x+520,l.activity.y-36,146,30},"Newest first",captionSize,muted,Align::Right);
    if (events.empty()) text(r,l.activity,"Waiting for the first event.",18,muted,Align::Center);
    const auto roster = lobby.roster();
    for (int i=0; i<l.activityRows && i+activityIndex<int(events.size()); ++i)
    {
        const auto& e=events[i+activityIndex];
        const float y=l.activity.y+i*56;
        fill(r,{x,y,666,52},panel);
        for (const auto& p : roster) if (p.id==e.player)
            ui::identity(r,{x+14,y,206,52},p.name,{p.color.r,p.color.g,p.color.b,255});
        wrap(r,{x+234,y+4,420,44},e.description+(e.partner ? " "+name(lobby,e.partner) : ""),18);
    }
    scrollbar(r,l.activity,activityIndex,l.activityRows,int(events.size()));
}

void GameHUD::resourceCard(SDL_Renderer* r, SDL_FRect b, int i, int count, bool hover,
    bool selected, float pulse, int giving, int supply)
{
    const SDL_Color accent=art::resources[i];
    box(r,b,hover || selected ? SDL_Color{29,48,71,255} : panel,hover ? ink : selected ? accent : line);
    SDL_Color glow=accent;
    glow.a=static_cast<Uint8>(24+130*pulse/.55f);
    fill(r,b,glow);
    fill(r,{b.x,b.y+b.h-4,b.w,4},accent);
    if (supply>=0)
    {
        art::resource(r,i,{b.x+3,b.y+9,44,44});
        text(r,{b.x+50,b.y+3,b.w-(giving?90:55),26},resourceName(static_cast<ResourceCard>(i)),18);
        text(r,{b.x+49,b.y+28,35,32},count<0?"-":to_string(count),24);
        text(r,{b.x+86,b.y+30,b.w-92,28},"Supply "+to_string(supply),15,muted,Align::Right);
        if (giving)
        {
            const SDL_FRect badge{b.x+b.w-38,b.y+4,34,24};
            box(r,badge,navy,accent);
            text(r,badge,"x"+to_string(giving),16,ink,Align::Center);
        }
        return;
    }
    if (b.h < 60)
    {
        art::resource(r,i,{b.x+2,b.y+1,28,28});
        text(r,{b.x+28,b.y+1,b.w-30,26},count ? to_string(count) : "-",18,selected ? ink : muted,Align::Center);
        text(r,{b.x,b.y+26,b.w,16},resourceName(static_cast<ResourceCard>(i)),14,ink,Align::Center);
        return;
    }
    const float icon=std::min(b.w*.43f,b.h*.88f);
    art::resource(r,i,{b.x+5,b.y+(b.h-icon)/2-2,icon,icon});
    const float x=b.x+icon+10;
    const auto label=resourceName(static_cast<ResourceCard>(i));
    text(r,{x,b.y+8,b.w-icon-15,20},label,18);
    text(r,{x,b.y+28,b.w-icon-(giving ? 51 : 15),b.h-39},count >= 0 ? to_string(count) : "Pending",count >= 0 ? (b.h < 80 ? 28 : 36) : 14);
    if (giving > 0)
    {
        const SDL_FRect badge{b.x+b.w-39,b.y+b.h-32,35,24};
        box(r,badge,navy,accent);
        text(r,badge,"x"+to_string(giving),16,ink,Align::Center);
        fill(r,{b.x,b.y,b.w,3},accent);
    }
}

void GameHUD::render(SDL_Renderer* r, const MatchLayout& l, const LanLobby& lobby,
    const MatchStateObserver& observer, const LocalActionContext& actions, const ResourceHand& emphasized, bool drafting, SDL_FRect anchor) const
{
    const auto& state = *lobby.colonyDraft();
    const auto roster = lobby.roster();
    fill(r,l.players,navy);
    heading(r,l,lobby,actions);
    if (completed > 0)
    {
        SDL_FRect notice{(l.board.w-400)/2,l.board.y+8,400,32};
        if (SDL_HasRectIntersectionFloat(&notice,&anchor)) notice.y=l.hand.y-notice.h-8;
        box(r,notice,panel,cyan);
        text(r,{notice.x+12,notice.y,notice.w-24,notice.h},tradeNotice,18,cyan,Align::Center);
    }
    // Keep the previous hand only for pulse timing. Draw from the same
    // committed recipient snapshot as the roster and supply.
    const auto* currentHand = state.privateHand(lobby.localPlayerId());
    fill(r,l.hand,navy);
    for (int i=0;i<5;++i)
    {
        const auto b=l.card(i);
        const SDL_Color accent=art::resources[i];
        const bool hover=pointer && SDL_PointInRectFloat(&*pointer,&b);
        const bool selected=emphasized[i]!=0;
        resourceCard(r,b,i,currentHand ? (*currentHand)[i] : -1,hover,selected,pulse[i],drafting ? emphasized[i] : 0,
            l.mobile && lobby.turn() ? lobby.turn()->supply()[i] : -1);
        if (hover)
        {
            const SDL_FRect tip{b.x,b.y-41,b.w,33};
            box(r,tip,panel,accent);
            text(r,tip,lobby.turn() ? std::string(resourceName(static_cast<ResourceCard>(i)))+"  /  Supply  "+to_string(lobby.turn()->supply()[i])
                : "Starting hand pending",16,ink,Align::Center);
        }
    }
    if (lobby.interfaceMode()==LanLobby::Interface::Controller)
    {
        const int local=lobby.localPlayerId();
        const auto& equipment=state.players().at(local).equipment;
        const float h=l.players.h, step=(l.players.w-310)/6;
        for (const auto& p : roster) if (p.id==local)
            ui::identity(r,{12,0,step*2,h},p.name,{p.color.r,p.color.g,p.color.b,255});
        text(r,{12+step*2,0,step,h},to_string(state.setupVictoryPoints(local))+" VP",19,gold,Align::Center);
        for (int i=0;i<3;++i)
        {
            const float x=12+(3+i)*step;
            art::icon(r,static_cast<art::Icon>(i),{x,h/2-20,40,40});
            text(r,{x+42,0,step-44,h},to_string(equipment[i]),22);
        }
        return;
    }
    for (int i=0;i<static_cast<int>(roster.size());++i)
    {
        const auto& p=roster[i];
        const auto& stats=state.players().at(p.id);
        const auto b=l.player(i,static_cast<int>(roster.size()));
        const SDL_Color owner{p.color.r,p.color.g,p.color.b,255};
        const bool local=p.id==lobby.localPlayerId();
        const bool active=p.id==actions.decisionPlayer || (lobby.turn() && (lobby.turn()->pendingDiscards().contains(p.id)
            || (lobby.turn()->step()==ProductionStep::GalacticRelief && lobby.turn()->report().relief.contains(p.id)
                && !lobby.turn()->report().relief.at(p.id))));
        box(r,b,active ? SDL_Color{31,53,74,255} : panel,active ? owner : line);
        if (observer.changedPlayers().contains(p.id) || active)
            fill(r,b,{95,233,225,static_cast<Uint8>(65*highlight)});
        fill(r,{b.x+5,b.y+6,5,b.h-12},owner);
        if (active)
        {
            fill(r,{b.x+14,b.y,32,3},owner);
            if (b.w<210) fill(r,{b.x+b.w-28,b.y,26,3},cyan);
        }
        const float x=b.x+16;
        const bool online = lobby.connected(p.id);
        const float nameWidth = b.w - (b.w >= 210 ? 96 : 67);
        auto display = (local ? "YOU  /  " : "")+p.name;
        const auto limit = static_cast<std::size_t>(nameWidth/7);
        if (display.size()>limit) display=display.substr(0,limit-2)+"...";
        text(r,{x,b.y+3,nameWidth,b.h/2-2},display,18);
        const std::string score=to_string(state.setupVictoryPoints(p.id))+" VP";
        text(r,{x,b.y+b.h/2,42,b.h/2-3},score,16,gold);
        text(r,{x+42,b.y+b.h/2,b.w-64,b.h/2-3},to_string(stats.resourceCount)+" cards"+
            (b.w>=230 ? "     /     Ships  "+to_string(state.boardState().shipCount(p.id)) : ""),16,muted);
        const char* status = !online ? "Offline" : p.id == lobby.hostPlayerId() ? "Host"
            : p.id == lobby.backupPlayerId() ? "Backup" : "Online";
        text(r,{b.x+b.w-74,b.y+4,68,19},status,14,online ? cyan : gold,Align::Right);
        if (pointer && SDL_PointInRectFloat(&*pointer,&b))
        {
            const auto& board=state.boardState();
            const SDL_FRect tip{std::min(b.x,l.board.w-342),l.board.y+5,334,105};
            box(r,tip,panel,owner);
            text(r,{tip.x+12,tip.y+6,310,22},p.name + (online ? "  /  Online" : "  /  Offline"),18);
            const auto& e=stats.equipment;
            text(r,{tip.x+12,tip.y+31,310,20},"Boosters  "+to_string(e[0])+"     Pods  "+to_string(e[1])+"     Cannons  "+to_string(e[2]),16);
            text(r,{tip.x+12,tip.y+54,310,20},"Ships  "+to_string(board.shipCount(p.id))+"    Colonies  "+to_string(board.colonyCount(p.id))+"    Ports  "+to_string(board.spaceportCount(p.id))+"    Stations  "+to_string(board.tradeStationCount(p.id)),16);
            text(r,{tip.x+12,tip.y+77,310,20},"Fame pieces  "+to_string(stats.fameMedalPieces)+"     Liberation medals  "+to_string(board.liberationVictoryPoints(p.id)),16,gold);
        }
    }
}

void GameHUD::controllerHome(SDL_Renderer* r, const MatchLayout& l, const LanLobby& lobby,
    const LocalActionContext& actions) const
{
    art::stars(r,l.board);
    const float x=l.board.w/2, y=l.board.y+l.board.h/2;
    const std::string who=name(lobby,actions.decisionPlayer);
    const auto& turn=lobby.turn();
    const bool offer=actions.respondTrade &&
        turn->pendingTrade()->responses.at(lobby.localPlayerId()).status==PlayerTradeStatus::Waiting;
    const auto title=actions.tradeAndBuild ? "Your turn" : actions.pending ? "Sending action" :
        offer ? "Trade offer" : "Waiting";
    text(r,{x-320,y-90,640,48},title,32,cyan,Align::Center);
    const auto message=actions.tradeAndBuild ? "Trade, build or finish this phase." :
        actions.respondTrade && !offer ? "Waiting for the trade to finish." :
        !actions.pending && turn && turn->encounter().active() && !actions.encounter &&
            actions.decisionPlayer==lobby.localPlayerId() ? "Resolving the encounter..." :
        actions.message(who,lobby.localPlayerId());
    text(r,{x-340,y-42,680,42},message,22,ink,Align::Center);
    if (!actions.tradeAndBuild)
        text(r,{x-320,y+24,640,40},"Your next decision will appear here.",18,muted,Align::Center);
}

void GameHUD::display(SDL_Renderer* r, const MatchLayout& l, const LanLobby& lobby,
    const MatchStateObserver& observer) const
{
    const auto& state=*lobby.colonyDraft();
    const auto& turn=lobby.turn();
    const auto actions=LocalActionContext::query(state,turn ? &*turn : nullptr,0,false);
    auto roster=lobby.roster();
    std::stable_sort(roster.begin(),roster.end(),[&](const auto& a,const auto& b) {
        return state.setupVictoryPoints(a.id)>state.setupVictoryPoints(b.id);
    });
    fill(r,l.players,navy);
    for (int i=0;i<int(roster.size());++i)
    {
        const auto& p=roster[i];
        const auto b=l.player(i,int(roster.size()));
        const SDL_Color color{p.color.r,p.color.g,p.color.b,255};
        const bool active=p.id==actions.decisionPlayer;
        box(r,b,active ? SDL_Color{31,53,74,255} : panel,active ? color : line);
        fill(r,{b.x,b.y,5,b.h},color);
        text(r,{b.x+14,b.y,b.w-22,b.h/2},p.name,20);
        text(r,{b.x+14,b.y+b.h/2,b.w-22,b.h/2},to_string(state.setupVictoryPoints(p.id))+" VP",19,gold);
    }
    fill(r,l.bar,navy);
    const std::string title=turn ? "Turn "+to_string(turn->turnNumber())+"   /   "+phase(lobby) :
        "Setup   /   "+actions.activity;
    const auto actor=actions.decisionPlayer ? name(lobby,actions.decisionPlayer) : "All players";
    const auto dice=turn && turn->total() ? "    /    Dice  "+to_string(turn->total()) : "";
    text(r,{18,l.bar.y,l.fit.x-32,l.bar.h},title+"    /    "+actor+dice,21,cyan);

    const auto& events=observer.activity();
    const auto b=l.activity;
    fill(r,b,navy);
    text(r,{16,b.y,134,b.h},"Turn history",20,cyan);
    if (events.empty()) text(r,{166,b.y,b.w-184,b.h},"Waiting for the first move",18,muted);
    const float step=b.h/l.activityRows;
    for (int i=0;i<l.activityRows && i+activityIndex<int(events.size());++i)
    {
        const auto& e=events[activityIndex+i];
        const auto lineText=name(lobby,e.player)+" "+e.description+(e.partner ? " "+name(lobby,e.partner) : "");
        text(r,{166,b.y+i*step,b.w-192,step},lineText,19,i ? muted : ink);
    }
    scrollbar(r,b,activityIndex,l.activityRows,int(events.size()));
}

void GameHUD::observePresentation(const LanLobby& lobby)
{
    const auto& t=lobby.turn();
    if (!t || t->winner(*lobby.colonyDraft())) { presentation={}; return; }
    auto& p=presentation;
    if (p.match!=lobby.matchId() || p.turn!=t->turnNumber())
    {
        p={};
        p.match=lobby.matchId();
        p.turn=t->turnNumber();
    }
    // Coalesce a delayed snapshot to its newest relevant result. Older outcomes
    // stay in activity, without a backlog of animations blocking live input.
    const auto revisionNow=lobby.colonyDraft()->revision();
    if (revisionNow<=p.revision) return;
    if (t->total() && !p.rolled)
    {
        p.rolled=true;
        p.kind=Event::Dice;
        p.age=0;
        p.duration=2.1f;
    }
    const auto& flight=t->flight();
    if (flight.turn==p.turn && flight.result && flight.shakeRevision>p.revision)
    {
        p.kind=Event::Shake;
        p.age=0;
        p.duration=2.4f;
        p.localSpeed=t->flightSpeed(lobby.localPlayerId());
    }
    // Encounter outcomes include private decisions. The display only
    // animates the public dice and mothership results.
    if (lobby.interfaceMode()!=LanLobby::Interface::Display && flight.turn==p.turn)
        for (const auto& record : t->encounter().history)
        {
            if (record.revision<=p.revision || record.outcome=="Initial choice committed." ||
                record.outcome=="Encounter complete. Resume Flight." ||
                record.outcome=="The next player resolves the global event.") continue;
            p.kind=Event::Outcome;
            p.age=0;
            p.duration=record.combat || record.effects.size()>1 ? 3.15f : 2.65f;
            p.record=record;
        }
    p.revision=revisionNow;
}

void GameHUD::renderPresentation(SDL_Renderer* r,const MatchLayout& l,const LanLobby& lobby) const
{
    const auto& p=presentation;
    if (!presenting() || !lobby.turn()) return;
    const auto& t=*lobby.turn();
    const float x=l.board.w/2, y=l.board.y+l.board.h/2;
    const float opacity=std::clamp((p.duration-p.age)*4,0.f,1.f);
    const auto tint=[&](SDL_Color c) { c.a=Uint8(c.a*opacity); return c; };
    const bool outcome=p.kind==Event::Outcome;
    const float halfWidth=outcome ? 310.f : 238.f;
    const float halfHeight=outcome ? 78.f+18.f*(p.record.effects.size()+int(p.record.combat.has_value())) : 137.f;
    const auto label=[&](float offset,const std::string& value,int size,SDL_Color color) {
        text(r,{x-halfWidth+25,y+offset-20,2*halfWidth-50,40},value,size,tint(color),Align::Center);
    };
    const auto circle=[&](float cx,float cy,int radius,SDL_Color c) {
        c=tint(c);
        SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);
        for (int i=-radius;i<=radius;++i)
        {
            float w=std::sqrt(float(radius*radius-i*i));
            SDL_RenderLine(r,cx-w,cy+i,cx+w,cy+i);
        }
    };
    fill(r,l.board,tint({3,10,22,100}));
    box(r,{x-halfWidth,y-halfHeight,2*halfWidth,2*halfHeight},tint({10,22,40,248}),tint(line));
    fill(r,{x-42,y-halfHeight,84,3},tint(cyan));
    const bool rolling=p.age<.85f;
    const float energy=std::max(0.f,1-p.age/.85f);
    if (p.kind==Event::Dice)
    {
        label(-103,"PRODUCTION     /     " + name(lobby,t.pilot1()),18,cyan);
        for (int side : {-1,1})
        {
            const float cx=x+side*(56+energy*23*std::cos(17*p.age));
            const float cy=y-25+energy*21*std::sin(24*p.age+side);
            const int face=rolling ? 1+(int(p.age*18)+side+2)%6 : side<0 ? t.die1() : t.die2();
            fill(r,{cx-38,cy-33,76,77},tint(muted));
            box(r,{cx-38,cy-38,76,76},tint(ink),tint(cyan));
            for (int i=0;i<9;++i)
                if ((i==4 && face%2) || ((i==0 || i==8) && face>=2) ||
                    ((i==2 || i==6) && face>=4) || ((i==3 || i==5) && face==6))
                    circle(cx+20*(i%3-1),cy+20*(i/3-1),6,navy);
        }
        label(58,rolling ? "Rolling..." : to_string(t.total()),rolling ? 20 : 44,gold);
        if (!rolling) label(99,t.total()==7 ? "Seven" : "Production total",16,muted);
    }
    else if (p.kind==Event::Shake)
    {
        const auto& result=*t.flight().result;
        label(-106,"MOTHERSHIP     /     " + name(lobby,t.pilot1()),18,cyan);
        const float center=x+energy*std::sin(40*p.age)*16;
        circle(center,y-42,37,{54,85,122,255});
        for (int i=0;i<17;++i)
        {
            const float half=70+i*3.f;
            fill(r,{center-half,y-59+i,2*half,1},tint({72,112,148,255}));
        }
        fill(r,{center-118,y-42,236,3},tint(cyan));
        for (int side : {-1,1})
        {
            const auto ball=side<0 ? result.first : result.second;
            constexpr SDL_Color colors[]{{7,9,17,255},{57,145,253,255},{255,203,50,255},{246,79,75,255}};
            const float cx=center+side*(41+energy*25*std::sin(23*p.age));
            const float cy=y-12+energy*32*std::cos(19*p.age+side);
            circle(cx,cy,25,muted);
            circle(cx,cy,23,rolling ? line : colors[int(ballColor(ball))]);
            circle(cx-8,cy-10,5,{255,255,255,160});
            if (!rolling) text(r,{cx-42,y+16,84,24},std::string(movementBallName(ball))+" "+to_string(ballValue(ball)),16,tint(ink),Align::Center);
        }
        if (!rolling)
        {
            std::string speed="Base speed  "+to_string(result.baseSpeed);
            if (p.localSpeed) speed+="     /     Your speed  "+to_string(p.localSpeed);
            label(64,speed,24,ink);
            label(102,result.encounter ? "Black ball   /   Encounter" : "Flight",18,gold);
        }
    }
    else
    {
        const auto& record=p.record;
        text(r,{x-286,y-halfHeight+10,572,42},encounterDefinition(t.encounter().card).title,26,tint(cyan),Align::Center);
        wrap(r,{x-278,y-halfHeight+55,556,72},record.outcome,20,tint(ink));
        float row=144-halfHeight;
        if (record.combat)
        {
            const auto& c=*record.combat;
            label(row,name(lobby,c.pilot)+"  "+to_string(c.active.strength())+"   vs   "+
                to_string(c.opposing.strength())+"  "+name(lobby,c.adversary)+(c.won() ? "    Victory" : "    Defeat"),18,gold);
            row+=36;
        }
        for (const auto& effect : record.effects)
        {
            std::string detail=name(lobby,effect.player);
            const auto change=[&](int n,const char* item){
                if (n) detail+="    "+std::string(n>0 ? "+" : "")+to_string(n)+" "+item;
            };
            change(effect.resources,"cards");
            change(effect.fame,"fame");
            for (int i=0;i<3;++i) change(effect.equipment[i],upgradeName(static_cast<ShipUpgrade>(i)));
            if (effect.restrictedShip)
            {
                const auto* ship=lobby.colonyDraft()->boardState().historicalShip(effect.restrictedShip);
                if (ship) detail+="    "+std::string(shipName(ship->type))+" restricted";
            }
            fill(r,{x-282,y+row-15,564,30},tint(panel));
            label(row,detail,18,ink);
            row+=36;
        }
    }
    fill(r,{x-halfWidth+1,y+halfHeight-5,(2*halfWidth-2)*(1-p.age/p.duration),3},tint(cyan));
}
