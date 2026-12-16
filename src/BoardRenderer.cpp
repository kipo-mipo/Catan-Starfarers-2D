#include "BoardRenderer.hpp"
#include "MatchUI.hpp"
#include "SpaceArt.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>

namespace
{
constexpr double MinimumScale = 0.00001;
constexpr double MaximumScale = 220;

bool usable(SDL_FRect viewport)
{
    return std::isfinite(viewport.x) && std::isfinite(viewport.y)
        && std::isfinite(viewport.w) && std::isfinite(viewport.h)
        && viewport.w > 0 && viewport.h > 0;
}

bool contains(SDL_FRect viewport, float x, float y)
{
    return usable(viewport) && x >= viewport.x && y >= viewport.y
        && x < viewport.x + viewport.w && y < viewport.y + viewport.h;
}

SDL_FPoint point(BoardPoint p) { return {static_cast<float>(p.x), static_cast<float>(p.y)}; }

SDL_Color sectorColor(board::SectorType type, bool fill)
{
    switch (type)
    {
    case board::SectorType::StartingPlanet: return fill ? SDL_Color{38, 78, 65, 255} : SDL_Color{97, 221, 163, 255};
    case board::SectorType::OneStar: return fill ? SDL_Color{81, 68, 39, 255} : SDL_Color{250, 198, 83, 255};
    case board::SectorType::TwoStar: return fill ? SDL_Color{39, 60, 89, 255} : SDL_Color{121, 177, 255, 255};
    }
    return {38, 51, 69, 255};
}

void color(SDL_Renderer* renderer, SDL_Color value)
{
    SDL_SetRenderDrawColor(renderer, value.r, value.g, value.b, value.a);
}

void ring(SDL_Renderer* renderer, SDL_FPoint center, float radius)
{
    std::array<SDL_FPoint, 25> points;
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const double angle = 6.283185307179586 * static_cast<double>(i) / 24;
        points[i] = {center.x + radius * static_cast<float>(std::cos(angle)),
                     center.y + radius * static_cast<float>(std::sin(angle))};
    }
    SDL_RenderLines(renderer, points.data(), static_cast<int>(points.size()));
}

void circle(SDL_Renderer* renderer, SDL_FPoint center, float radius, SDL_Color fill)
{
    std::array<SDL_Vertex, 26> vertices;
    std::array<int, 72> indices;
    const SDL_FColor c{fill.r / 255.0f, fill.g / 255.0f, fill.b / 255.0f, fill.a / 255.f};
    vertices[0] = {center, c, {0, 0}};
    for (int i = 0; i <= 24; ++i)
    {
        const double angle = i * 6.283185307179586 / 24;
        vertices[i + 1] = {{center.x + radius * static_cast<float>(std::cos(angle)),
                           center.y + radius * static_cast<float>(std::sin(angle))}, c, {0, 0}};
        if (i < 24) { indices[3 * i] = 0; indices[3 * i + 1] = i + 1; indices[3 * i + 2] = i + 2; }
    }
    SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), indices.data(), static_cast<int>(indices.size()));
}

void label(SDL_Renderer* renderer, SDL_FPoint center, const std::string& text, SDL_Color ink)
{
    const float width = static_cast<float>(text.size()) * 8;
    const SDL_FRect backing{center.x - width / 2 - 2, center.y - 6, width + 4, 12};
    color(renderer, {18, 25, 35, 255});
    SDL_RenderFillRect(renderer, &backing);
    color(renderer, ink);
    ui::text(renderer,backing,text,14,ink,ui::Align::Center);
}
}

BoardPoint BoardRenderer::world(board::VertexCoord vertex)
{
    return {0.8660254037844386 * vertex.x, 0.5 * vertex.y};
}

BoardPoint BoardRenderer::stationSlotWorld(board::VertexCoord center, int dockIndex)
{
    const auto p = world(center);
    const double angle = -1.5707963267948966 + dockIndex * 6.283185307179586 / 5;
    return {p.x + 1.3 * std::cos(angle), p.y + 1.3 * std::sin(angle)};
}

BoardPoint BoardRenderer::toScreen(BoardPoint p, SDL_FRect viewport) const
{
    return {viewport.x + viewport.w / 2 + (p.x - center_.x) * scale_,
            viewport.y + viewport.h / 2 + (p.y - center_.y) * scale_};
}

BoardPoint BoardRenderer::toWorld(BoardPoint p, SDL_FRect viewport) const
{
    return {center_.x + (p.x - viewport.x - viewport.w / 2) / scale_,
            center_.y + (p.y - viewport.y - viewport.h / 2) / scale_};
}

float BoardPresentation::markerRadius(float base, double seconds)
{
    // 75 complete cycles per two-minute clock wrap.
    return base * static_cast<float>(1.05 - .20 * std::cos(seconds * 6.283185307179586 / 1.6));
}

void BoardPresentation::outline(SDL_Renderer* renderer, BoardPoint center, float radius, SDL_Color tint)
{
    color(renderer, tint);
    ring(renderer, point(center), radius);
    ring(renderer, point(center), radius + 1);
}

void BoardPresentation::marker(SDL_Renderer* renderer, BoardPoint center, float base, double seconds)
{
    outline(renderer, center, markerRadius(base, seconds), {97,221,163,255});
}

void BoardRenderer::reset()
{
    center_ = {};
    scale_ = 32;
    fitted_ = false;
    dragging_ = false;
}

void BoardRenderer::fit(const board::BoardTopology& topology, SDL_FRect viewport)
{
    reset();
    if (!usable(viewport) || topology.nodes().empty()) return;
    fitted_ = true;
    BoardPoint low{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    BoardPoint high{-low.x, -low.y};
    for (const auto& node : topology.nodes())
    {
        const auto p = world(node.coord);
        low.x = std::min(low.x, p.x); low.y = std::min(low.y, p.y);
        high.x = std::max(high.x, p.x); high.y = std::max(high.y, p.y);
    }
    center_ = {(low.x + high.x) / 2, (low.y + high.y) / 2};
    scale_ = std::clamp(std::min(std::max(1.0, viewport.w - 64.0) / std::max(1.0, high.x - low.x),
                                std::max(1.0, viewport.h - 64.0) / std::max(1.0, high.y - low.y)),
                        MinimumScale, MaximumScale);
}

void BoardRenderer::transform(SDL_FPoint from,SDL_FPoint to,double ratio,SDL_FRect viewport)
{
    if (!usable(viewport) || !(ratio>0) || !std::isfinite(ratio)) return;
    fitted_=false;
    const auto before=toWorld({from.x,from.y},viewport);
    scale_=std::clamp(scale_*ratio,MinimumScale,MaximumScale);
    const auto after=toWorld({to.x,to.y},viewport);
    center_.x+=before.x-after.x;
    center_.y+=before.y-after.y;
}

void BoardRenderer::handleEvent(const SDL_Event& event, SDL_FRect viewport)
{
    if (!usable(viewport)) { dragging_ = false; return; }
    switch (event.type)
    {
    case SDL_EVENT_MOUSE_WHEEL:
        if (contains(viewport, event.wheel.mouse_x, event.wheel.mouse_y) && std::isfinite(event.wheel.y))
        {
            fitted_ = false;
            const BoardPoint mouse{event.wheel.mouse_x, event.wheel.mouse_y};
            const auto before = toWorld(mouse, viewport);
            const double amount = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
            scale_ = std::clamp(scale_ * std::pow(1.15, std::clamp(amount, -100.0, 100.0)), MinimumScale, MaximumScale);
            const auto after = toWorld(mouse, viewport);
            center_.x += before.x - after.x;
            center_.y += before.y - after.y;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_MIDDLE)
            dragging_ = contains(viewport, event.button.x, event.button.y);
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_MIDDLE) dragging_ = false;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (!(event.motion.state & SDL_BUTTON_MMASK)) dragging_ = false;
        if (dragging_ && std::isfinite(event.motion.xrel) && std::isfinite(event.motion.yrel))
        {
            fitted_ = false;
            center_.x -= event.motion.xrel / scale_;
            center_.y -= event.motion.yrel / scale_;
        }
        break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        dragging_ = false;
        break;
    default: break;
    }
}

void BoardRenderer::render(SDL_Renderer* renderer, const board::BoardDefinition& definition,
                           const board::BoardTopology& topology, SDL_FRect viewport,
                           const PublicMatchSetup* setup, BoardPresentation presentation) const
{
    if (!usable(viewport)) return;
    SDL_Color previousColor;
    SDL_GetRenderDrawColor(renderer, &previousColor.r, &previousColor.g, &previousColor.b, &previousColor.a);
    SDL_BlendMode mode; SDL_GetRenderDrawBlendMode(renderer,&mode);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    ui::Clip clip(renderer,viewport);
    art::stars(renderer,viewport);

    std::map<board::HexCoord, board::SectorType> footprints;
    for (const auto& sector : definition.sectors)
        if (const auto* node = topology.findNode(sector.node))
            for (const auto hex : node->hexes) footprints.emplace(hex, sector.type);

    for (const auto& hex : definition.hexes)
    {
        SDL_Color fill{19, 36, 59, 110};
        if (const auto sector = footprints.find(hex.coord); sector != footprints.end())
            fill = sectorColor(sector->second, true);
        const SDL_FColor fillColor{fill.r / 255.0f, fill.g / 255.0f, fill.b / 255.0f, fill.a / 255.f};
        std::array<SDL_Vertex, 6> vertices;
        std::array<SDL_FPoint, 7> outline;
        const auto corners = board::corners(hex.coord);
        for (std::size_t i = 0; i < corners.size(); ++i)
        {
            outline[i] = point(toScreen(world(corners[i]), viewport));
            vertices[i] = {outline[i], fillColor, {0, 0}};
        }
        outline.back() = outline.front();
        constexpr int indices[]{0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5};
        SDL_RenderGeometry(renderer, nullptr, vertices.data(), 6, indices, 12);
        color(renderer, {46, 67, 95, 255});
        SDL_RenderLines(renderer, outline.data(), static_cast<int>(outline.size()));
    }

    color(renderer, {181, 119, 228, 255});
    for (const auto& connection : definition.connections)
    {
        const auto from = point(toScreen(world(connection.from), viewport));
        const auto to = point(toScreen(world(connection.to), viewport));
        // Parallel strokes and endpoint rings distinguish wormholes from grid edges.
        const float dx = to.x - from.x, dy = to.y - from.y;
        const float length = std::hypot(dx, dy);
        const float nx = length > 0 ? -dy / length : 0;
        const float ny = length > 0 ? dx / length : 0;
        for (int offset = -1; offset <= 1; ++offset)
            SDL_RenderLine(renderer, from.x + nx * offset, from.y + ny * offset,
                           to.x + nx * offset, to.y + ny * offset);
        ring(renderer, from, 7);
        ring(renderer, to, 7);
    }

    std::map<board::VertexCoord, const ResolvedSector*> resolved;
    if (setup)
        for (const auto& sector : setup->sectors) resolved.emplace(sector.node, &sector);
    for (const auto& sector : definition.sectors)
    {
        const auto center = point(toScreen(world(sector.node), viewport));
        const auto found = resolved.find(sector.node);
        if (found != resolved.end())
        {
            const auto& content = *found->second;
            const auto record = setup->discovery.records().find(sector.node);
            if (record != setup->discovery.records().end() && record->second.revision == presentation.highlightRevision)
            {
                color(renderer, {255, 220, 80, 255});
                ring(renderer, center, static_cast<float>(scale_ * 1.8));
            }
            for (const auto& planet : content.planets)
            {
                // Use the same integer geometry as corners(), with no transient NodeId.
                const auto hexCenter = world({2 * planet.hex.q + planet.hex.r, 3 * planet.hex.r});
                const auto position = point(toScreen(hexCenter, viewport));
                const float radius = static_cast<float>(scale_ * 0.55);
                if (position.x+radius*1.2f<viewport.x || position.x-radius*1.2f>viewport.x+viewport.w ||
                    position.y+radius*1.2f<viewport.y || position.y-radius*1.2f>viewport.y+viewport.h) continue;
                const auto tint = art::resources[static_cast<int>(planet.resource)];
                // Only public, resolved sectors reach this loop.
                const Uint32 seed = Uint32(planet.hex.q)*73856093u ^ Uint32(planet.hex.r)*19349663u;
                art::planet(renderer,position,radius,tint,seed,presentation.seconds);
                const auto* liberated = presentation.state ? presentation.state->liberation(planet.hex) : nullptr;
                const bool ice = !liberated && std::holds_alternative<IcePlanetDisc>(planet.disc.content);
                const bool pirate = !liberated && std::holds_alternative<PirateBaseDisc>(planet.disc.content);
                if (presentation.inspectingPlayer && presentation.state && !ice && !pirate)
                {
                    for (auto node : board::corners(planet.hex))
                    {
                        const auto& settlements = presentation.state->settlements();
                        const auto settlement = settlements.find(node);
                        if (settlement==settlements.end() || settlement->second.ownerPlayerId!=presentation.inspectingPlayer) continue;
                        color(renderer,ui::gold);
                        ring(renderer,position,radius+2);
                        break;
                    }
                }
                if (ice || pirate)
                {
                    circle(renderer, position, radius * 0.8f, ice ? SDL_Color{115, 200, 235, 255} : SDL_Color{105, 25, 40, 255});
                    color(renderer, ice ? SDL_Color{220, 250, 255, 255} : SDL_Color{255, 110, 100, 255});
                    ring(renderer, position, radius * .78f);
                    // A small snowflake / crossed cannon barrels above the token.
                    const float y = position.y - radius * 0.52f, d = radius * 0.18f;
                    SDL_RenderLine(renderer, position.x-d, y-d, position.x+d, y+d);
                    SDL_RenderLine(renderer, position.x-d, y+d, position.x+d, y-d);
                    if (ice) SDL_RenderLine(renderer, position.x, y-d*1.4f, position.x, y+d*1.4f);
                }
                if (liberated && liberated->revision == presentation.highlightRevision)
                { color(renderer, {255,220,80,255}); ring(renderer, position, radius * 1.15f); }
                if (scale_ >= 15) label(renderer, position, discLabel(liberated ? liberated->production : planet.disc),
                    {255, 255, 255, 255});
            }
            if (scale_ >= 15)
            {
                if (content.type == SectorContentType::AlienOutpost)
                    label(renderer, {center.x, center.y + static_cast<float>(scale_ * 1.8)}, content.civilization, {110, 235, 230, 255});
                else if (content.type == SectorContentType::Empty)
                    label(renderer, center, "EMPTY", {160, 170, 183, 255});
                else if (content.startingTag)
                    label(renderer, center, board::startingTagName(*content.startingTag), {97, 221, 163, 255});
            }
            if (content.type == SectorContentType::AlienOutpost)
            {
                color(renderer, {110, 235, 230, 255});
                ring(renderer, center, static_cast<float>(scale_ * 0.65));
                for (int dock = 0; dock < 5; ++dock)
                {
                    const auto p = toScreen(stationSlotWorld(sector.node, dock), viewport);
                    const float radius = static_cast<float>(scale_ * 0.15);
                    const SDL_FRect slot{static_cast<float>(p.x) - radius, static_cast<float>(p.y) - radius, radius * 2, radius * 2};
                    SDL_RenderRect(renderer, &slot);
                    if (scale_ >= 15) ui::text(renderer,{slot.x-2,slot.y-15,14,14},std::to_string(dock+1),14,ui::cyan);
                }
            }
            continue;
        }
        const SDL_FRect backing{center.x - 10, center.y - 7, 20, 14};
        circle(renderer,center,12,{13,25,43,255});
        color(renderer,sectorColor(sector.type,false));
        ring(renderer,center,12);
        for (float direction : {-1.f,1.f})
        {
            const float x=center.x + direction*14;
            SDL_RenderLine(renderer,x,center.y,x+direction*4,center.y);
        }
        if (sector.type == board::SectorType::StartingPlanet)
            ui::text(renderer,backing,"SP",14,sectorColor(sector.type,false),ui::Align::Center);
        else
        {
            const int stars=sector.type==board::SectorType::OneStar ? 1 : 2;
            for (int i=0;i<stars;++i)
            {
                const float x=center.x + (stars==1 ? 0 : i*10-5);
                const float y=center.y;
                for (int j=-3;j<=3;++j)
                {
                    const float d=6.f/(1+std::abs(j))-1;
                    SDL_RenderLine(renderer,x+j,y-d,x+j,y+d);
                }
            }
        }
    }

    SDL_SetRenderDrawBlendMode(renderer,mode);
    color(renderer, previousColor);
}
