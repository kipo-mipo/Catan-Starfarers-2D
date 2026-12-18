#include "JoinPanel.hpp"
#include "MatchUI.hpp"

void JoinPanel::updateKeyboard(SDL_Window* window) const
{
    if (active == Field::None) return;
    auto* renderer = SDL_GetRenderer(window);
    const auto bounds = active == Field::Address ? addressBox.rect() : portBox.rect();
    float x,y,right,bottom;
    if (!SDL_RenderCoordinatesToWindow(renderer,bounds.x,bounds.y,&x,&y) ||
        !SDL_RenderCoordinatesToWindow(renderer,bounds.x+bounds.w,bounds.y+bounds.h,&right,&bottom)) return;
    const SDL_Rect rect{int(x),int(y),int(right-x),int(bottom-y)};
    SDL_SetTextInputArea(window,&rect,rect.w/2);
}

void JoinPanel::focus(Field next, SDL_Window* window)
{
    if (next == Field::None && active != Field::None) SDL_StopTextInput(window);
    active = next;
    done.setVisible(active!=Field::None);
    if (active == Field::None) return;
    updateKeyboard(window);
    // SDL's UIKit backend uses the decimal pad, which has no Return key.
    const auto props = SDL_CreateProperties();
    SDL_SetNumberProperty(props,SDL_PROP_TEXTINPUT_TYPE_NUMBER,SDL_TEXTINPUT_TYPE_NUMBER);
    if (!SDL_StartTextInputWithProperties(window,props)) SDL_Log("Keyboard: %s",SDL_GetError());
    SDL_DestroyProperties(props);
}

void JoinPanel::cancel(SDL_Window* window)
{
    focus(Field::None,window);
    SDL_Event lost{};
    lost.type=SDL_EVENT_WINDOW_FOCUS_LOST;
    for (auto* b : {&addressBox,&portBox,&done,&connect,&back}) b->handleEvent(lost);
}

bool JoinPanel::handleEvent(const SDL_Event& e, SDL_Window* window, LanLobby& lobby)
{
    if (back.handleEvent(e) || (e.type==SDL_EVENT_KEY_DOWN && e.key.key==SDLK_ESCAPE))
    {
        cancel(window);
        lobby.leave();
        return true;
    }
    if (lobby.state()==LanLobby::State::Connecting) return false;
    if (addressBox.handleEvent(e)) focus(Field::Address,window);
    if (portBox.handleEvent(e)) focus(Field::Port,window);
    if (done.handleEvent(e)) focus(Field::None,window);
    if (connect.handleEvent(e))
    {
        SDL_Log("[LAN] Connect tapped, validating IPv4 and TCP port");
        cancel(window);
        lobby.joinDirect(address,port);
        return false;
    }
    if (active==Field::None) return false;
    auto& value = active==Field::Address ? address : port;
    if (e.type==SDL_EVENT_TEXT_INPUT && e.text.text)
    {
        std::string input=e.text.text;
        if (active==Field::Address && input==",") input="."; // Localized decimal separator.
        if (value.size()+input.size() <= (active==Field::Address ? 15u : 5u)
            && input.find_first_not_of(active==Field::Address ? "0123456789." : "0123456789")==std::string::npos)
            value+=input;
    }
    if (e.type==SDL_EVENT_KEY_DOWN)
    {
        if (e.key.key==SDLK_BACKSPACE && !value.empty()) value.pop_back();
        if (e.key.key==SDLK_TAB || e.key.key==SDLK_RETURN)
            focus(active==Field::Address ? Field::Port : Field::None,window);
    }
    return false;
}

void JoinPanel::render(SDL_Renderer* r, const LanLobby& lobby)
{
    using namespace ui;
    const bool busy=lobby.state()==LanLobby::State::Connecting;
    const bool failed=lobby.state()==LanLobby::State::Error;
    box(r,{40,12,688,420},navy,line);
    text(r,{66,18,480,44},"Join LAN Game",30);
    text(r,{572,18,128,44},LanLobby::protocol,20,cyan,Align::Right);
    text(r,{66,64,324,30},"Host IPv4 address",20,muted);
    text(r,{404,64,154,30},"TCP port",20,muted);
    addressBox.setText(address+(active==Field::Address ? "|" : ""));
    portBox.setText(port+(active==Field::Port ? "|" : ""));
    addressBox.setSelected(active==Field::Address);
    portBox.setSelected(active==Field::Port);
    connect.setPrimary();
    connect.setText(failed ? "Retry" : "Connect");
    addressBox.render(r);
    portBox.render(r);
    done.render(r);
    if (!busy) connect.render(r);
    back.render(r);
    if (busy) text(r,connect.rect(),"Connecting...",24,cyan);
    wrap(r,{66,280,634,62},failed || busy ? lobby.status() :
        "Use the address and port shown in the Windows host's lobby.",21,failed ? gold : ink);
    if (failed)
        wrap(r,{66,344,634,78},"On iPhone, check Settings > Privacy & Security > Local Network. Allow Starfarers 2D, then retry.",19,muted);
}
