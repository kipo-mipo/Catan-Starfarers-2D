#pragma once

#include "Button.hpp"
#include "LanLobby.hpp"

class JoinPanel
{
public:
    JoinPanel() { done.setVisible(false); }
    bool handleEvent(const SDL_Event&, SDL_Window*, LanLobby&); // true on Back
    void cancel(SDL_Window*);
    void updateKeyboard(SDL_Window*) const;
    void render(SDL_Renderer*, const LanLobby&);

private:
    enum class Field { None, Address, Port };
    void focus(Field, SDL_Window*);
    Field active = Field::None;
    std::string address, port;
    Button addressBox{{66,100,324,60},""};
    Button portBox{{404,100,154,60},""};
    Button done{{572,100,128,60},"Done"};
    Button connect{{66,198,324,62},"Connect"};
    Button back{{404,198,154,62},"Back"};
};
