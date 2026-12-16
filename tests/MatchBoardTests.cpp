#include "MatchBoard.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"
#include "BoardRenderer.hpp"
#include "board/BoardValidator.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>

namespace
{
void check(bool condition, const char* message)
{
    if (!condition) { std::cerr << message << ": " << SDL_GetError() << '\n'; std::exit(1); }
}

bool near(BoardPoint a, BoardPoint b)
{
    return std::abs(a.x - b.x) < 0.00001 && std::abs(a.y - b.y) < 0.00001;
}

SDL_Color pixel(SDL_Surface* surface, BoardPoint p)
{
    SDL_Color result;
    check(SDL_ReadSurfacePixel(surface, static_cast<int>(std::round(p.x)), static_cast<int>(std::round(p.y)),
        &result.r, &result.g, &result.b, &result.a), "Read rendered pixel");
    return result;
}

bool sameColor(SDL_Color a, SDL_Color b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}
}

int main(int argc, char** argv)
{
    check(argc >= 2, "Supply the sample map directory");
    const auto classic = std::filesystem::path(argv[1]) / "classic.json";
    MatchBoard match;
    check(match.load(classic), "Load the actual classic map");
    const auto& data = *match.data();
    std::array<int, 3> counts{};
    for (const auto& sector : data.definition.sectors)
    {
        ++counts[static_cast<std::size_t>(sector.type)];
        const auto* node = data.topology.findNode(sector.node);
        check(node && node->hexes.size() == 3, "Every sector must have a three-hex footprint");
    }
    check(counts == std::array{4, 8, 7}, "Classic needs four starts, eight one-star and seven two-star sectors");
    check(data.definition.hexes.size() > 19, "Sectors must not be confused with hex faces");

    // An independent instance keeps its own definition, topology, and camera.
    MatchBoard other;
    check(other.load(classic) && other.data()->definition == data.definition, "Independent loads must match");
    check(other.data()->topology.nodes() == data.topology.nodes(), "Independent topology must match");
    constexpr SDL_FRect viewport{500, 110, 760, 590};
    BoardRenderer view;
    view.fit(data.topology, viewport);
    BoardRenderer otherView = view;
    for (const auto& node : data.topology.nodes())
    {
        const auto p = view.toScreen(BoardRenderer::world(node.coord), viewport);
        check(p.x >= viewport.x + 31 && p.x <= viewport.x + viewport.w - 31
            && p.y >= viewport.y + 31 && p.y <= viewport.y + viewport.h - 31, "Fit must include every node with padding");
        check(near(view.toWorld(p, viewport), BoardRenderer::world(node.coord)), "Camera transform round trip");
    }
    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.mouse_x = 800; wheel.wheel.mouse_y = 300; wheel.wheel.y = 3;
    const auto anchor = view.toWorld({800, 300}, viewport);
    view.handleEvent(wheel, viewport);
    check(near(anchor, view.toWorld({800, 300}, viewport)), "Zoom must keep the mouse's world point fixed");
    check(!near(view.toScreen({0, 0}, viewport), otherView.toScreen({0, 0}, viewport)), "Views zoom independently");
    const auto beforeOutside = view.toScreen({0, 0}, viewport);
    wheel.wheel.mouse_x = 100;
    view.handleEvent(wheel, viewport);
    check(near(beforeOutside, view.toScreen({0, 0}, viewport)), "Wheel over controls must not zoom");

    SDL_Event drag{};
    drag.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    drag.button.button = SDL_BUTTON_MIDDLE; drag.button.x = 800; drag.button.y = 300;
    view.handleEvent(drag, viewport);
    drag = {};
    drag.type = SDL_EVENT_MOUSE_MOTION;
    drag.motion.state = SDL_BUTTON_MMASK; drag.motion.xrel = 30; drag.motion.yrel = -20;
    view.handleEvent(drag, viewport);
    check(near(view.toScreen({0, 0}, viewport), {beforeOutside.x + 30, beforeOutside.y - 20}), "Middle drag pans in screen units");
    SDL_Event focus{}; focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    view.handleEvent(focus, viewport);
    const auto afterDrag = view.toScreen({0, 0}, viewport);
    view.handleEvent(drag, viewport);
    check(near(afterDrag, view.toScreen({0, 0}, viewport)), "Focus loss cancels dragging");
    // Game uses a fixed logical 1280x720 canvas; a physical resize changes neither transform nor framing.
    SDL_Event resize{}; resize.type = SDL_EVENT_WINDOW_RESIZED;
    view.handleEvent(resize, viewport);
    check(near(afterDrag, view.toScreen({0, 0}, viewport)), "Resize must not reset the camera");
    wheel.wheel.mouse_x = 800;
    for (const float amount : {10000.0f, -10000.0f, std::numeric_limits<float>::quiet_NaN()})
    {
        wheel.wheel.y = amount;
        view.handleEvent(wheel, viewport);
        const auto p = view.toWorld({800, 300}, viewport);
        check(std::isfinite(p.x) && std::isfinite(p.y), "Extreme and invalid wheel values must stay finite");
    }
    const board::BoardTopology empty(board::BoardDefinition{});
    view.fit(empty, {0, 0, 0, 0});
    check(near(view.toWorld(view.toScreen({1, 2}, viewport), viewport), {1, 2}), "Empty/zero-size fit must remain invertible");
    board::BoardDefinition far;
    far.hexes.push_back({{board::MaxHexCoordinate, board::MaxHexCoordinate}});
    view.fit(board::BoardTopology(far), viewport);
    check(near(view.toWorld(view.toScreen(BoardRenderer::world(board::corners(far.hexes[0].coord)[0]), viewport), viewport),
               BoardRenderer::world(board::corners(far.hexes[0].coord)[0])), "Large-coordinate geometry retains precision");

    view.fit(data.topology, viewport);
    SDL_Surface* surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    check(surface != nullptr, "Create render test surface");
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    check(renderer != nullptr, "Create SDL software renderer");
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    SDL_RenderClear(renderer);
    view.render(renderer, data.definition, data.topology, viewport);
    SDL_RenderPresent(renderer);
    check(sameColor(pixel(surface, {499, 400}), {30, 30, 40, 255}), "Board must not paint over sidebar controls");
    for (const auto& sector : data.definition.sectors)
    {
        const SDL_Color expected = sector.type == board::SectorType::StartingPlanet ? SDL_Color{38, 78, 65, 255}
            : sector.type == board::SectorType::OneStar ? SDL_Color{81, 68, 39, 255} : SDL_Color{39, 60, 89, 255};
        for (const auto hex : data.topology.findNode(sector.node)->hexes)
        {
            // Average the shared corners to sample safely inside each hex.
            BoardPoint center;
            for (const auto corner : board::corners(hex))
            {
                const auto p = BoardRenderer::world(corner);
                center.x += p.x / 6; center.y += p.y / 6;
            }
            check(sameColor(pixel(surface, view.toScreen(center, viewport)), expected), "All three sector hexes must receive the correct shading");
        }
    }
    // Optional artifact for visual inspection, written only when requested.
    if (argc >= 3) check(SDL_SavePNG(surface, argv[2]), "Save board render preview");

    auto withWormhole = data.definition;
    const auto blocked = board::BoardValidator::blockedWormholeNodes(data.definition, data.topology);
    std::vector<board::VertexCoord> available;
    for (const auto& node : data.topology.nodes())
        if (!blocked.contains(node.coord)) available.push_back(node.coord);
    check(available.size() >= 2, "Find legal wormhole endpoints");
    withWormhole.connections.push_back({board::ConnectionType::Wormhole, available.front(), available.back()});
    const board::BoardTopology wormholeTopology(withWormhole);
    view.render(renderer, withWormhole, wormholeTopology, viewport);
    SDL_RenderPresent(renderer);
    const auto from = view.toScreen(BoardRenderer::world(available.front()), viewport);
    const auto to = view.toScreen(BoardRenderer::world(available.back()), viewport);
    check(sameColor(pixel(surface, {(from.x + to.x) / 2, (from.y + to.y) / 2}), {181, 119, 228, 255}),
          "Wormholes use a distinct line color");
    // A public three-world rendering fixture on real Classic hexes. Other
    // sectors remain unknown. No private match setup or random engine required.
    check(ui::initialize(renderer) && art::initialize(renderer),"Initialize board artwork");
    constexpr SDL_FRect screen{0,0,1280,720};
    view.fit(data.topology,screen);
    const auto node=data.definition.sectors.front().node;
    const auto slots=physicalPlanetSlots(data.topology,node);
    PublicMatchSetup visible;
    ResolvedSector system;
    system.node=node;
    system.type=SectorContentType::PlanetarySystem;
    for (int i=0;i<3;++i)
    {
        ResolvedPlanet planet;
        planet.hex=slots[i];
        planet.resource=static_cast<PlanetResource>(i);
        planet.disc.content=ProductionDisc{{8}};
        if (i==1) planet.disc.content=IcePlanetDisc{3};
        if (i==2) planet.disc.content=PirateBaseDisc{4};
        system.planets.push_back(planet);
    }
    visible.sectors.push_back(system);
    const auto snapshot=visible;
    const auto center=view.toScreen(BoardRenderer::world(node),screen);
    drag={}; drag.type=SDL_EVENT_MOUSE_BUTTON_DOWN; drag.button.button=SDL_BUTTON_MIDDLE;
    drag.button.x=640; drag.button.y=360;
    view.handleEvent(drag,screen);
    drag={}; drag.type=SDL_EVENT_MOUSE_MOTION; drag.motion.state=SDL_BUTTON_MMASK;
    drag.motion.xrel=float(640-center.x); drag.motion.yrel=float(360-center.y);
    view.handleEvent(drag,screen);
    wheel.wheel.mouse_x=640; wheel.wheel.mouse_y=360; wheel.wheel.y=9;
    view.handleEvent(wheel,screen);
    const auto frame=[&](double seconds,const PublicMatchSetup* setup,const char* file) {
        view.render(renderer,data.definition,data.topology,screen,setup,{0,nullptr,seconds});
        SDL_RenderPresent(renderer);
        if (file) check(SDL_SavePNG(surface,file),"Save fixed-time board preview");
        return std::vector<Uint8>(static_cast<Uint8*>(surface->pixels),
            static_cast<Uint8*>(surface->pixels)+surface->pitch*surface->h);
    };
    const auto fog=frame(0,nullptr,nullptr);
    check(fog==frame(6,nullptr,nullptr),"Unrevealed sectors have no animated content");
    const auto first=frame(0,&visible,"planets-0.png");
    const auto later=frame(6,&visible,"planets-6.png");
    check(first!=later && first==frame(0,&visible,nullptr) && visible==snapshot,"Only presentation changes");
    for (auto hex : slots)
    {
        const auto p=view.toScreen(BoardRenderer::world({2*hex.q+hex.r,3*hex.r}),screen);
        int bright=0;
        for (int y=int(p.y)-5;y<=int(p.y)+4;++y) for (int x=int(p.x)-6;x<=int(p.x)+5;++x)
        {
            const auto i=y*surface->pitch+4*x;
            check(first[i]==later[i] && first[i+1]==later[i+1] && first[i+2]==later[i+2],"Stationary disc center");
            if (first[i]>160 && first[i+1]>160 && first[i+2]>160) ++bright;
        }
        check(bright>2,"Readable production or special requirement");
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();

    match.reset();
    check(!match.data() && match.error().empty(), "Leaving must clear board and error");
    const auto temporary = std::filesystem::current_path() / ("match-board-test-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
    check(!match.load(temporary) && !match.data() && match.error().find("Cannot open") != std::string::npos,
          "Missing maps must produce useful diagnostics");
    { std::ofstream file(temporary); file << "{broken json"; }
    check(!match.load(temporary) && match.error().find("Malformed") != std::string::npos, "Malformed maps must be caught");
    // V2 input can be opened by the editor but still must pass complete-match validation.
    { std::ofstream file(temporary); file << R"({"version":2,"name":"Incomplete","hexes":[],"vertices":[],"edges":[],"connections":[],"sectors":[]})"; }
    check(!match.load(temporary) && match.error().find("starting planet") != std::string::npos, "Incomplete maps must fail complete validation");
    check(match.load(classic) && match.error().empty(), "A later match can recover after an error");
    { std::ofstream file(temporary); file << R"({"version":2,"name":"Duplicate","hexes":[{"coord":{"q":0,"r":0},"type":"sector","name":"","startingSector":false},{"coord":{"q":0,"r":0},"type":"sector","name":"","startingSector":false}],"vertices":[],"edges":[],"connections":[],"sectors":[]})"; }
    check(!match.load(temporary) && !match.data() && match.error().find("Duplicate hex") != std::string::npos,
          "Bad topology input must clear the previous board and report its cause");
    std::filesystem::remove(temporary);
    check(other.data().has_value(), "Other instance's board survives local reset or failure");
    check(match.load(classic) && match.data()->definition == other.data()->definition, "Restart must use a fresh valid map");
    std::cout << "Match board loading, lifecycle, camera and rendering checks passed\n";
}
