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
void die(SDL_Renderer* r, float x, int value)
{
    box(r,{x,37,32,32},value ? ink : panel,muted);
    for (int i=0;i<9;++i)
    {
        const bool dot = (i==4 && value%2) || ((i==0 || i==8) && value>=2)
            || ((i==2 || i==6) && value>=4) || ((i==3 || i==5) && value==6);
        if (dot) fill(r,{x+5+8*(i%3),42.f+8*(i/3),6,6},navy);
    }
}
void heading(SDL_Renderer* r, const MatchLayout& l, const LanLobby& lobby, const LocalActionContext& a)
{
    const float x = l.rail.x + 12;
    const auto& t = lobby.turn();
    const int local = lobby.localPlayerId();
    const auto& state = *lobby.colonyDraft();
    const bool yours = a.discard || a.respondTrade || a.relief || (a.decisionPlayer == local && !a.pending);
    text(r,{x,10,152,18},t ? "TURN  " + to_string(t->turnNumber()) : "MATCH  /  SETUP",16,cyan);
    text(r,{x+152,10,200,18},a.pending ? "HOST CONFIRMATION" : yours ? "YOUR ACTION"
        : a.decisionPlayer ? name(lobby,a.decisionPlayer) : "WAITING",16,gold,Align::Right);
    text(r,{x,32,222,40},phase(lobby),36);
    if (t)
    {
        if (t->total()) text(r,{x+223,37,48,32},to_string(t->total()),22,gold,Align::Right);
        die(r,x+279,t->die1());
        die(r,x+320,t->die2());
        text(r,{x,76,352,20},"Pilot 1   "+name(lobby,t->pilot1())
            +(t->pilot2() ? "      /      Pilot 2   "+name(lobby,t->pilot2()) : ""),16,muted);
    }
    else
    {
        text(r,{x,76,352,20},lobby.selectedBoard()->name,16,muted);
        if (state.phase() == MatchSetupPhase::StartingColonies)
            text(r,{x+245,40,107,26},"Round  "+to_string(state.round())+" / "+to_string(state.plan().roundsPerPlayer),18,ink,Align::Right);
    }
    std::string message = a.message(name(lobby,a.decisionPlayer),local);
    if (a.setupPlacement) message = a.setupShips ? "Choose a ship and select a launch site."
        : state.phase() == MatchSetupPhase::StartingSpaceports ? "Select one of your colonies to upgrade."
        : "Select a highlighted node for your colony.";
    else if (a.setupBonus) message = "Choose a starting mothership upgrade.";
    else if (a.roll) message = "Roll the dice to determine production.";
    else if (a.shake) message = "Shake the mothership to determine speed.";
    else if (a.movement) message = "Select a ship, then plot its route on the map.";
    else if (a.tradeAndBuild) message = a.finalizeTrade ? "Review the agreement in Players to finalize."
        : a.manageTrade ? "Waiting for replies. You can still trade with the supply or build."
        : a.offerTrade ? "Click a resource in your hand to offer a trade."
        : "Trade with the supply or build, then finish when ready.";
    else if (t && !a.pending && !a.respondTrade && !a.withdrawTrade && !a.relief && !a.discard &&
        !t->encounter().active() && !t->pendingFriendship(state) && a.decisionPlayer && !yours &&
        (t->phase()==TurnPhase::TradeAndBuild || t->phase()==TurnPhase::Flight))
        message = "Waiting for " + name(lobby,a.decisionPlayer) + " to finish their turn";
    box(r,{x,104,352,52},{21,42,61,255});
    fill(r,{x,104,3,52},yours ? cyan : gold);
    wrap(r,{x+12,110,330,40},message,18);
}
}

void GameHUD::update(float seconds, const LanLobby& lobby, const MatchStateObserver& observer)
{
    if (!lobby.colonyDraft()) return;
    const auto& state = *lobby.colonyDraft();
    const int local = lobby.localPlayerId();
    choosing = lobby.turn() && (lobby.turn()->pendingDiscards().contains(local)
        || (lobby.turn()->step() == ProductionStep::Steal && lobby.turn()->decisionPlayer()==local));
    incoming = std::max(0.f, incoming - seconds);
    completed = std::max(0.f, completed - seconds);
    if (const auto& turn = lobby.turn())
    {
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
    const int amount = static_cast<int>(e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y);
    if (SDL_PointInRectFloat(&p,&l.receipts))
        resourceIndex = std::clamp(resourceIndex-amount,0,std::max(0,static_cast<int>(observer.resources().size())-1));
    if (SDL_PointInRectFloat(&p,&l.activity))
        activityIndex = std::clamp(activityIndex-amount,0,std::max(0,static_cast<int>(observer.activity().size())-3));
    return {};
}

void GameHUD::history(SDL_Renderer* r, const MatchLayout& l, const LanLobby& lobby, const MatchStateObserver& observer) const
{
    const float x = l.receipts.x;
    box(r,l.receipts);
    text(r,{x+10,171,210,18},"HAND HISTORY",14,cyan);
    const auto& updates = observer.resources();
    if (updates.empty()) text(r,{x+10,195,332,32},"No resource changes yet",16,muted);
    else
    {
        const auto& u = updates.at(resourceIndex);
        text(r,{x+172,171,170,18},"Scroll   "+to_string(resourceIndex+1)+" / "+to_string(updates.size()),14,muted,Align::Right);
        text(r,{x+10,192,332,20},(u.sourcePlayer ? name(lobby,u.sourcePlayer)+" " : "")+u.cause,16);
        text(r,{x+10,216,72,23},to_string(u.before)+" > "+to_string(u.after),16,ink);
        for (int i=0;i<5;++i)
        {
            const float left=x+84+i*52;
            fill(r,{left,220,4,15},art::resources[i]);
            text(r,{left+9,216,37,23},u.delta[i] ? (u.delta[i]>0 ? "+" : "")+to_string(u.delta[i]) : "-",
                16,u.delta[i] ? ink : muted);
        }
    }
    box(r,l.activity);
    text(r,{x+10,262,180,18},"PUBLIC ACTIVITY",14,cyan);
    const auto& events = observer.activity();
    if (events.size()>3) text(r,{x+182,262,160,18},"Scroll for more",14,muted,Align::Right);
    if (events.empty()) text(r,{x+10,288,332,22},"Waiting for the first event",16,muted);
    for (int i=0;i<3 && i+activityIndex<static_cast<int>(events.size());++i)
    {
        const auto& e = events[i+activityIndex];
        text(r,{x+10,281.f+17*i,332,17},name(lobby,e.player)+" "+e.description+
            (e.partner ? " "+name(lobby,e.partner) : ""),14,i ? muted : ink);
    }
}

void GameHUD::resourceCard(SDL_Renderer* r, SDL_FRect b, int i, int count, bool hover,
    bool selected, float pulse, int giving)
{
    const SDL_Color accent=art::resources[i];
    box(r,b,hover || selected ? SDL_Color{29,48,71,255} : panel,hover ? ink : selected ? accent : line);
    SDL_Color glow=accent;
    glow.a=static_cast<Uint8>(24+130*pulse/.55f);
    fill(r,b,glow);
    fill(r,{b.x,b.y+b.h-4,b.w,4},accent);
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
    const MatchStateObserver& observer, const LocalActionContext& actions, const ResourceHand& emphasized, bool drafting, bool responses) const
{
    const auto& state = *lobby.colonyDraft();
    const auto roster = lobby.roster();
    fill(r,l.players,navy);
    fill(r,l.rail,{12,22,38,250});
    fill(r,{l.rail.x,0,1,l.rail.h},line);
    heading(r,l,lobby,actions);
    if (lobby.turn() && !choosing && !responses) history(r,l,lobby,observer);
    if (incoming > 0 && lobby.turn() && lobby.turn()->pendingTrade())
        border(r,{l.rail.x+12,104,352,52},gold);
    if (completed > 0)
    {
        const SDL_FRect notice{(l.board.w-400)/2,l.board.y+8,400,32};
        box(r,notice,panel,cyan);
        text(r,{notice.x+12,notice.y,notice.w-24,notice.h},tradeNotice,18,cyan,Align::Center);
    }
    fill(r,l.hand,navy);
    for (int i=0;i<5;++i)
    {
        const auto b=l.card(i);
        const SDL_Color accent=art::resources[i];
        const bool hover=pointer && SDL_PointInRectFloat(&*pointer,&b);
        const bool selected=emphasized[i]!=0;
        resourceCard(r,b,i,hand ? (*hand)[i] : -1,hover,selected,pulse[i],drafting ? emphasized[i] : 0);
        if (hover)
        {
            const SDL_FRect tip{b.x,b.y-41,b.w,33};
            box(r,tip,panel,accent);
            text(r,tip,lobby.turn() ? std::string(resourceName(static_cast<ResourceCard>(i)))+"  /  Supply  "+to_string(lobby.turn()->supply()[i])
                : "Starting hand pending",16,ink,Align::Center);
        }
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
        const float nameWidth = b.w-(active && b.w>=210 ? 96 : 24);
        auto display = (local ? "YOU  /  " : "")+p.name;
        const auto limit = static_cast<std::size_t>(nameWidth/7);
        if (display.size()>limit) display=display.substr(0,limit-2)+"...";
        text(r,{x,b.y+3,nameWidth,b.h/2-2},display,18);
        const std::string score=to_string(state.setupVictoryPoints(p.id))+" VP";
        text(r,{x,b.y+b.h/2,42,b.h/2-3},score,16,gold);
        text(r,{x+42,b.y+b.h/2,b.w-64,b.h/2-3},to_string(stats.resourceCount)+" cards"+
            (b.w>=230 ? "     /     Ships  "+to_string(state.boardState().shipCount(p.id)) : ""),16,muted);
        if (active && b.w>=210)
            text(r,{b.x+b.w-82,b.y+4,72,19},"ACTIVE",14,cyan,Align::Right);
        if (pointer && SDL_PointInRectFloat(&*pointer,&b))
        {
            const auto& board=state.boardState();
            const SDL_FRect tip{std::min(b.x,l.board.w-342),l.board.y+5,334,105};
            box(r,tip,panel,owner);
            text(r,{tip.x+12,tip.y+6,310,22},p.name,18);
            const auto& e=stats.equipment;
            text(r,{tip.x+12,tip.y+31,310,20},"Boosters  "+to_string(e[0])+"     Pods  "+to_string(e[1])+"     Cannons  "+to_string(e[2]),16);
            text(r,{tip.x+12,tip.y+54,310,20},"Ships  "+to_string(board.shipCount(p.id))+"    Colonies  "+to_string(board.colonyCount(p.id))+"    Ports  "+to_string(board.spaceportCount(p.id))+"    Stations  "+to_string(board.tradeStationCount(p.id)),16);
            text(r,{tip.x+12,tip.y+77,310,20},"Fame pieces  "+to_string(stats.fameMedalPieces)+"     Liberation medals  "+to_string(board.liberationVictoryPoints(p.id)),16,gold);
        }
    }
}
