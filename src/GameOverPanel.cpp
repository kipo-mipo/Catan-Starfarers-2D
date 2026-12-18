#include "GameOverPanel.hpp"
#include <algorithm>

namespace
{
constexpr SDL_Color gold{255,208,116,255}, white{242,248,255,255}, muted{161,190,215,255};
constexpr SDL_Color line{52,76,105,255}, surface{20,35,56,255}, cyan{116,228,221,255};

void fill(SDL_Renderer* r, SDL_FRect rect, SDL_Color c)
{
    SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);
    SDL_RenderFillRect(r,&rect);
}

void label(SDL_Renderer* r, float x, float y, const std::string& text, SDL_Color c, float scale = 2)
{
    float sx, sy;
    SDL_GetRenderScale(r,&sx,&sy);
    // The viewport origin is in scaled units, including the phone's safe insets.
    const bool inset=SDL_RenderViewportSet(r);
    SDL_FRect viewport{};
    if (inset) SDL_GetRenderViewportFloat(r,&viewport);
    SDL_SetRenderScale(r,sx*scale,sy*scale);
    if (inset)
    {
        const SDL_FRect scaled{viewport.x/scale,viewport.y/scale,viewport.w/scale,viewport.h/scale};
        SDL_SetRenderViewportFloat(r,&scaled);
    }
    SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);
    SDL_RenderDebugText(r,x/scale,y/scale,text.c_str());
    SDL_SetRenderScale(r,sx,sy);
    if (inset) SDL_SetRenderViewportFloat(r,&viewport);
}

void chip(SDL_Renderer* r, float x, float y, PlayerColor c)
{
    fill(r,{x-1,y-1,22,22},white);
    fill(r,{x,y,20,20},{c.r,c.g,c.b,255});
}

std::string score(int value) { return std::to_string(value) + " VP"; }
void right(SDL_Renderer* r, float x, float y, int value, SDL_Color c)
{
    const auto text = score(value);
    label(r,x-16*static_cast<float>(text.size()),y,text,c);
}

SDL_FRect rowBounds(std::size_t i) { return {76,254+54*static_cast<float>(i),626,48}; }
}

GameOverPanel::GameOverPanel(const LanLobby& lobby) : target_(lobby.settings().victoryPointsToWin)
{
    const auto& state = *lobby.colonyDraft();
    const int winner = lobby.turn()->winner(state);
    const auto roster = lobby.roster();
    for (int id : state.order())
    {
        const auto player = std::find_if(roster.begin(),roster.end(),[id](const auto& p) { return p.id == id; });
        choices_.emplace_back(rowBounds(rows_.size()),"");
        rows_.push_back({*player,GameRules::breakdown(state,id)});
    }
    // Stable sorting keeps the frozen seat order for every tie below the winner.
    std::stable_sort(rows_.begin(),rows_.end(),[winner](const Standing& a, const Standing& b) {
        if ((a.player.id == winner) != (b.player.id == winner)) return a.player.id == winner;
        return a.points.total() > b.points.total();
    });
}

void GameOverPanel::handleEvent(const SDL_Event& event)
{
    if (toggle_.handleEvent(event))
    {
        board_ = !board_;
        toggle_.setText(board_ ? "Final Scores" : "View Board");
        for (auto& choice : choices_) choice.setVisible(!board_);
    }
    if (!board_)
        for (std::size_t i=0; i<choices_.size(); ++i)
            if (choices_[i].handleEvent(event)) selected_ = i;
}

void GameOverPanel::render(SDL_Renderer* r, const LanLobby& lobby) const
{
    const auto& first = rows_.front();
    const std::string title = first.player.name + " wins!";
    fill(r,{0,0,1280,720},{10,20,36,255});
    toggle_.render(r);
    if (board_)
    {
        label(r,44,22,"GAME OVER",gold);
        chip(r,222,20,first.player.color);
        label(r,260,22,title,white);
        right(r,1234,22,first.points.total(),gold);
        label(r,44,58,"Final board   /   Drag to pan   /   Pinch or wheel to zoom   /   Tap to inspect",muted,1.5f);
        return;
    }

    for (int i=1; i<=96; ++i)
    {
        const float x = static_cast<float>((i*857)%1280);
        const float y = static_cast<float>((i*i*459)%720);
        if (x < 50 || x > 1230 || (y < 180 && (x < 196 || x > 1084))) fill(r,{x,y,2,2},line);
    }
    fill(r,{220,50,240,2},line);
    fill(r,{820,50,240,2},line);
    label(r,496,34,"GAME OVER",gold,4);
    const float left = 640-12*static_cast<float>(title.size());
    chip(r,left-40,92,first.player.color);
    label(r,left,90,title,white,3);
    const auto summary = score(first.points.total()) + "   /   Victory target " + score(target_);
    label(r,640-8*static_cast<float>(summary.size()),138,summary,muted);

    fill(r,{60,190,658,410},surface);
    fill(r,{738,190,482,410},surface);
    label(r,94,214,"FINAL STANDINGS",white);
    label(r,452,216,"Select a player",muted,1.5f);
    for (std::size_t i=0; i<rows_.size(); ++i)
    {
        const auto rect = rowBounds(i);
        const auto& row = rows_[i];
        const bool selected = i == selected_;
        const SDL_Color ink = i == 0 ? gold : white;
        const auto bg = selected ? SDL_Color{37,68,91,255} : choices_[i].isHovered() ? line : SDL_Color{24,42,65,255};
        fill(r,rect,bg);
        if (selected) fill(r,{rect.x,rect.y,4,rect.h},cyan);
        label(r,96,rect.y+16,std::to_string(i+1),ink);
        chip(r,134,rect.y+14,row.player.color);
        label(r,172,rect.y+16,row.player.name,ink);
        const bool online = lobby.connected(row.player.id);
        label(r,560,rect.y+19,online ? "Online" : "Offline",online ? cyan : gold,1.25f);
        right(r,680,rect.y+16,row.points.total(),ink);
    }

    const auto& row = rows_[selected_];
    const auto& vp = row.points;
    label(r,766,214,"VP BREAKDOWN",cyan);
    chip(r,766,263,row.player.color);
    label(r,804,266,row.player.name,white);
    const auto source = [&](float y, const char* name, int value) {
        label(r,766,y,name,muted);
        right(r,1190,y,value,white);
    };
    source(322,"Colonies",vp.colonies);
    source(364,"Spaceports",vp.spaceports);
    source(406,"Friendship markers",vp.friendship);
    source(448,"Liberated planets",vp.liberation);
    source(490,"Fame medals",vp.fame);
    fill(r,{766,532,424,2},line);
    label(r,766,556,"TOTAL",cyan);
    right(r,1190,556,vp.total(),cyan);
}
