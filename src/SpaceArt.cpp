#include "SpaceArt.hpp"
#include "MatchUI.hpp"
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace art
{
namespace
{
constexpr SDL_Color white{245,245,250,255}, dark{7,14,30,255};
SDL_Color shade(SDL_Color c, float k)
{
    auto channel=[&](Uint8 v){return static_cast<Uint8>(std::clamp(k*v,0.f,255.f));};
    return {channel(c.r),channel(c.g),channel(c.b),c.a};
}

// Small convex facets drawn in design units relative to an icon or a board node.
struct Pen
{
    SDL_Renderer* r;
    float x,y,s;
    void face(SDL_Color color, std::initializer_list<SDL_FPoint> points) const
    {
        SDL_Vertex v[8]{};
        int n=0;
        for (auto p:points)
            v[n++]={{x+p.x*s,y+p.y*s},{color.r/255.f,color.g/255.f,color.b/255.f,color.a/255.f},{}};
        constexpr int fan[]{0,1,2,0,2,3,0,3,4,0,4,5,0,5,6,0,6,7};
        SDL_RenderGeometry(r,nullptr,v,n,fan,(n-2)*3);
    }
    void stroke(SDL_Color c,float ax,float ay,float bx,float by) const
    {
        SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);
        SDL_RenderLine(r,x+ax*s,y+ay*s,x+bx*s,y+by*s);
    }
    void rect(SDL_Color c,float a,float b,float w,float h) const
    { ui::fill(r,{x+a*s,y+b*s,w*s,h*s},c); }
};

constexpr auto skyKey = "starfarers.sky";
// A stationary hemisphere. Each latitude samples a looping strip of terrain.
// Cache the projection, normals, terrain and triangle indices once per detail level.
struct Sphere
{
    static constexpr int samples = 128;
    struct Point { float x,y,light,longitude; };
    int columns, rows;
    std::vector<Point> points;
    std::vector<int> triangles;
    std::vector<std::array<float,samples>> terrain;

    Sphere(int cols, int bands) : columns(cols), rows(bands)
    {
        constexpr float pi = 3.14159265f;
        for (int j=0; j<=rows; ++j)
        {
            const float lat = pi*(float(j)/rows-.5f);
            const float y = std::sin(lat), span = std::max(0.f,std::cos(lat));
            for (int i=0; i<=columns; ++i)
            {
                const float lon = float(i)/columns-.5f;
                const float x = span*std::sin(pi*lon), z = span*std::cos(pi*lon);
                const float light = .54f+.49f*std::clamp(.76f*z-.38f*x-.51f*y,0.f,1.f);
                points.push_back({x,y,light,lon*samples*.5f});
                if (j && i)
                {
                    const int b = int(points.size())-1, a = b-columns-1;
                    triangles.insert(triangles.end(),{a-1,a,b,b,b-1,a-1});
                }
            }
            auto& strip = terrain.emplace_back();
            for (int k=0;k<samples;++k)
            {
                const float u = 2*pi*k/samples;
                const float ridge = std::sin(3*u+9*y+1.7f*std::sin(2*u-7*y));
                const float bands = std::cos(18*y+2*std::sin(4*u+6*y)+ridge);
                const float speckle = std::sin(9*u-23*y)*std::cos(6*u+13*y);
                strip[k] = .91f + span*(.12f*ridge+.085f*bands+.08f*speckle);
            }
        }
    }
};

SDL_Texture* sky(SDL_Renderer* r)
{
    return static_cast<SDL_Texture*>(SDL_GetPointerProperty(SDL_GetRendererProperties(r),skyKey,nullptr));
}
}

void invalidate(SDL_Renderer* r)
{
    if (auto* texture=sky(r)) SDL_DestroyTexture(texture);
    SDL_ClearProperty(SDL_GetRendererProperties(r),skyKey);
}

bool initialize(SDL_Renderer* r)
{
    if (sky(r)) return true;
    auto* surface=SDL_CreateSurface(640,400,SDL_PIXELFORMAT_RGBA32);
    if (!surface) return false;
    std::mt19937 rng(736);
    for (int y=0;y<400;++y)
        for (int x=0;x<640;++x)
        {
            const float t=y+x*.53f+22*std::sin(x*.029f)+9*std::cos(y*.072f+x*.04f);
            const float cloud=std::max(0.f,1-std::abs(t-350)/135);
            const float glow=cloud*cloud*(.6f+.17f*std::sin(x*.035f+y*.061f)+.06f*std::cos(t*.14f));
            const float n=static_cast<float>(rng()%4);
            SDL_WriteSurfacePixel(surface,x,y,Uint8(5+n+25*glow),Uint8(11+n+28*glow),
                Uint8(25+n+72*glow),255);
        }
    auto* texture=SDL_CreateTextureFromSurface(r,surface);
    SDL_DestroySurface(surface);
    return texture && SDL_SetPointerProperty(SDL_GetRendererProperties(r),skyKey,texture);
}

void freighter(SDL_Renderer* r, SDL_FPoint center)
{
    const Pen p{r,center.x,center.y,1.8f};
    constexpr SDL_Color hull{169,198,218,255}, steel{68,100,142,255}, shadow{31,50,78,255};
    p.face(steel,{{-34,-6},{-78,-37},{-23,-29},{36,-21}});
    p.face(hull,{{-78,-37},{-23,-29},{-39,-25}});
    p.face(shadow,{{-64,5},{43,-25},{91,-23},{57,-5},{-46,30}});
    p.face(hull,{{-64,5},{13,-23},{73,-28},{91,-23},{-22,10}});
    p.face(steel,{{-22,10},{91,-23},{57,-5},{-22,19}});
    p.face(dark,{{34,-20},{66,-26},{80,-23},{49,-16}});
    p.face(ui::cyan,{{48,-21},{65,-24},{70,-23},{50,-19}});
    for (float x : {-52.f,-32.f,-12.f})
    {
        float y=-x*.32f;
        p.face(shadow,{{x,y-11},{x+15,y-16},{x+16,y+4},{x+2,y+8}});
        p.face(ui::gold,{{x,y-11},{x+15,y-16},{x+15,y-9},{x+1,y-5}});
    }
    p.face(hull,{{-26,22},{37,-4},{-32,53},{-68,61}});
    p.face(steel,{{-68,61},{37,-4},{-32,53}});
    for (float y : {1.f,19.f})
    {
        p.face({37,119,171,255},{{-133,y+26},{-57,y-5},{-52,y+7}});
        p.face(ui::cyan,{{-92,y+12},{-57,y-4},{-53,y+5}});
        p.face(shadow,{{-59,y-5},{-36,y-11},{-30,y+1},{-55,y+7}});
    }
}

void stars(SDL_Renderer* r, SDL_FRect b)
{
    if (auto* texture=sky(r)) SDL_RenderTexture(r,texture,nullptr,&b);
    else ui::fill(r,b,ui::navy);
    // A fixed background is independent of game randomness and hidden sectors.
    std::mt19937 rng(231);
    for (int i=0;i<720;++i)
    {
        const float x=b.x+b.w*(rng()%10000)/10000.f, y=b.y+b.h*(rng()%10000)/10000.f;
        const auto c=shade({160,211,255,255},.18f+(rng()%70)*.01f);
        if (i%43==0)
        {
            ui::fill(r,{x-3,y,7,1},shade(c,.52f));
            ui::fill(r,{x,y-3,1,7},shade(c,.52f));
        }
        SDL_SetRenderDrawColor(r,c.r,c.g,c.b,255);
        SDL_RenderPoint(r,x,y);
    }
}

void icon(SDL_Renderer* r, Icon kind, SDL_FRect b)
{
    const Pen p{r,b.x,b.y,b.w/64};
    SDL_Color previous{};
    SDL_GetRenderDrawColor(r,&previous.r,&previous.g,&previous.b,&previous.a);
    constexpr SDL_Color steel{92,133,172,255}, pale{181,212,232,255};
    using ui::cyan;
    using ui::gold;
    switch (kind)
    {
    case Icon::Booster:
        p.face(gold,{{22,40},{42,40},{32,62}});
        p.face(white,{{28,40},{36,40},{32,54}});
        p.face(steel,{{14,43},{22,28},{42,28},{50,43}});
        p.face(pale,{{22,18},{32,3},{42,18},{42,36},{22,36}});
        p.face(steel,{{32,3},{42,18},{42,36},{32,36}});
        p.rect(cyan,19,30,26,5);
        break;
    case Icon::Pod:
        p.face(steel,{{6,21},{32,8},{58,21},{58,45},{32,58},{6,45}});
        p.face(pale,{{6,21},{32,8},{58,21},{32,34}});
        p.face({48,89,130,255},{{32,34},{58,21},{58,45},{32,58}});
        for (float x:{13.f,22.f})
        {
            p.face(gold,{{x,17},{x+4,15},{x+30,28},{x+26,30}});
            p.rect(gold,x+26,28-(x-13)/2,4,22);
        }
        p.stroke(cyan,11,32,26,40);
        break;
    case Icon::Cannon:
        p.face(steel,{{6,47},{16,32},{48,32},{58,47},{58,53},{6,53}});
        for (float x:{12.f,36.f})
        {
            p.face(pale,{{x,35},{x+9,9},{x+21,9},{x+13,35}});
            p.face(steel,{{x+8,35},{x+16,9},{x+21,9},{x+13,35}});
            p.rect(gold,x+7,11,14,5);
        }
        p.rect(cyan,22,42,20,4);
        break;
    case Icon::Ship:
        p.face(steel,{{3,51},{32,8},{61,51},{32,41}});
        p.face(pale,{{22,39},{32,3},{42,39},{32,52}});
        p.face(cyan,{{26,32},{32,16},{38,32}});
        for(float x:{11.f,46.f}) p.rect(gold,x,51,6,7);
        break;
    case Icon::Port:
        p.face(steel,{{3,32},{32,3},{61,32},{32,61}});
        p.face(dark,{{9,32},{32,9},{55,32},{32,55}});
        for (float x:{15.f,43.f}) p.rect(pale,x,11,6,42);
        p.rect(cyan,20,20,24,5);
        p.rect(steel,27,29,10,14);
        p.rect(gold,27,39,10,4);
        break;
    case Icon::Medal:
        p.face(steel,{{7,4},{24,4},{36,28},{22,33}});
        p.face(cyan,{{40,4},{57,4},{42,33},{28,28}});
        p.face(gold,{{12,33},{32,21},{52,33},{52,50},{32,61},{12,50}});
        p.face(dark,{{21,41},{32,29},{43,41},{32,53}});
        p.rect(gold,28,37,8,8);
        break;
    case Icon::Alliance:
        for(float x:{4.f,25.f})
        {
            p.face(x<20 ? cyan : gold,{{x,32},{x+17,9},{x+34,32},{x+17,55}});
            p.face(dark,{{x+7,32},{x+17,19},{x+27,32},{x+17,45}});
        }
        p.rect(pale,21,30,22,4);
        break;
    }
    SDL_SetRenderDrawColor(r,previous.r,previous.g,previous.b,previous.a);
}

void resource(SDL_Renderer* r, int index, SDL_FRect b)
{
    const Pen p{r,b.x,b.y,b.w/64};
    const SDL_Color c=resources[index], mid=shade(c,.68f), deep=shade(c,.36f);
    switch (index)
    {
    case 0: // Faceted ferrous rock with a chipped satellite.
        p.face(c,{{5,35},{15,17},{37,10},{51,23},{45,44},{20,53}});
        p.face({255,151,131,255},{{5,35},{15,17},{37,10},{23,29}});
        p.face(mid,{{23,29},{37,10},{51,23}});
        p.face(deep,{{23,29},{51,23},{45,44},{20,53}});
        p.face(c,{{23,29},{41,32},{20,53}});
        p.face(mid,{{5,35},{23,29},{20,53}});
        p.face({255,129,119,255},{{46,44},{57,36},{61,46},{52,55},{44,53}});
        p.face(deep,{{46,44},{61,46},{52,55},{44,53}});
        p.stroke(white,15,17,37,10);
        p.stroke(white,5,35,15,17);
        p.stroke(c,25,31,48,25);
        break;
    case 1: // Power cell, collar, luminous plasma and contact pins.
        p.rect(mid,24,4,16,7);
        p.face(deep,{{13,16},{20,9},{44,9},{51,16},{51,49},{44,56},{20,56},{13,49}});
        p.rect(c,17,18,30,28);
        p.rect({255,195,66,255},22,18,20,28);
        p.face(white,{{33,19},{27,33},{31,33},{34,31},{38,19}});
        p.face(white,{{27,33},{37,30},{30,45},{31,33}});
        for (float y:{11.f,46.f})
        {
            p.rect({116,126,144,255},15,y,34,8);
            p.rect({203,219,223,255},20,y,13,7);
            p.rect(deep,38,y,7,8);
            p.stroke(white,17,y,47,y);
        }
        p.rect(white,18,21,2,20);
        p.rect(c,51,24,3,15);
        break;
    case 2: // Cluster of graphite prisms.
        for (auto offset:{SDL_FPoint{15,23},SDL_FPoint{49,17},SDL_FPoint{31,5}})
        {
            const Pen q{r,b.x+offset.x*p.s,b.y+offset.y*p.s,p.s};
            const float h=54-offset.y;
            q.face(mid,{{-11,11},{1,0},{10,9},{10,h-4},{0,h},{-11,h-6}});
            q.face({120,195,255,255},{{-11,11},{1,0},{-2,17}});
            q.face(c,{{1,0},{10,9},{-2,17}});
            q.face(deep,{{-2,17},{10,9},{10,h-4},{0,h}});
            q.stroke(c,0,h,-2,17);
            q.stroke(white,-11,11,1,0);
        }
        break;
    case 3: // Hydroponic seedling and nutrient tray.
        p.face(c,{{31,43},{14,37},{5,17},{23,21},{32,33}});
        p.face({156,236,132,255},{{5,17},{23,21},{32,33},{31,39}});
        p.face(c,{{31,35},{36,16},{57,7},{53,27},{40,36}});
        p.face({172,244,154,255},{{31,35},{36,16},{57,7}});
        p.stroke(white,32,36,52,12);
        p.rect(c,30,32,4,14);
        p.face(mid,{{13,44},{51,44},{43,57},{21,57}});
        p.rect({147,178,186,255},12,42,40,6);
        p.rect(white,16,42,17,3);
        p.rect(ui::cyan,25,50,14,3);
        break;
    case 4: // Sealed container, two side faces and shock straps.
        p.face({223,155,255,255},{{6,19},{33,7},{58,19},{32,32}});
        p.face(c,{{6,19},{32,32},{32,59},{6,46}});
        p.face(mid,{{32,32},{58,19},{58,46},{32,59}});
        for (float dx:{6.f,20.f})
        {
            p.face(deep,{{6+dx,19+dx/2},{9+dx,20+dx/2},{9+dx,47+dx/2},{6+dx,46+dx/2}});
            p.stroke(white,6+dx,19+dx/2,32+dx,7+dx/2);
            p.stroke(deep,32+dx,32-dx/2,32+dx,58-dx/2);
        }
        p.face(white,{{40,34},{50,29},{50,36},{40,41}});
        p.stroke(white,6,19,32,32);
        p.stroke(white,32,32,58,19);
        break;
    }
}

void planet(SDL_Renderer* r, SDL_FPoint center, float radius, SDL_Color c, Uint32 seed, double seconds)
{
    static const Sphere far(6,6), normal(12,10), near(32,24);
    const auto& mesh = radius < 7 ? far : radius < 22 ? normal : near;
    const double turns = (seed % 997)/997.0 + seconds*(3+(seed/997)%4)/120.0;
    const float offset = float((turns-std::floor(turns))*Sphere::samples);
    SDL_Vertex vertices[33*25];
    int index=0;
    for (const auto& p : mesh.points)
    {
        float surface = 1;
        if (radius >= 7)
        {
            const auto& strip = mesh.terrain[index/(mesh.columns+1)];
            const float u = p.longitude+offset+Sphere::samples;
            const int k = int(u);
            surface = std::lerp(strip[k%Sphere::samples],strip[(k+1)%Sphere::samples],u-k);
        }
        const float light = std::min(1.08f,p.light*surface)/255.f;
        vertices[index++] = {{center.x+p.x*radius,center.y+p.y*radius},
            {c.r*light,c.g*light,c.b*light,1},{}};
    }
    SDL_RenderGeometry(r,nullptr,vertices,index,mesh.triangles.data(),int(mesh.triangles.size()));
}

void piece(SDL_Renderer* r, SDL_FPoint center, SDL_Color c, Piece kind)
{
    const Pen p{r,std::floor(center.x),std::floor(center.y),1};
    if (kind==Piece::Colony || kind==Piece::Spaceport)
    {
        if (kind==Piece::Spaceport)
        {
            p.face(dark,{{0,-12},{12,0},{0,12},{-12,0}});
            p.stroke(white,0,-12,12,0); p.stroke(white,12,0,0,12);
            p.stroke(white,0,12,-12,0); p.stroke(white,-12,0,0,-12);
            p.rect(white,-7,-8,2,15); p.rect(white,5,-8,2,15);
            p.rect(ui::cyan,-3,-8,6,2);
        }
        else
        {
            p.face(white,{{-8,6},{-8,-2},{-3,-7},{3,-7},{8,-2},{8,6}});
            p.face(dark,{{-7,5},{-7,-1},{-3,-6},{3,-6},{7,-1},{7,5}});
            p.rect(dark,-9,5,18,3);
        }
        p.rect(c,-5,-3,10,8);
        p.rect(c,-3,-5,6,3);
        p.rect(white,-3,3,6,1);
    }
    else if (kind==Piece::ColonyShip)
    {
        p.face(white,{{-11,8},{0,-12},{11,8}});
        p.face(dark,{{-9,7},{0,-10},{9,7}});
        p.face(c,{{-8,6},{0,-8},{8,6}});
        p.rect(dark,-3,3,6,6); p.rect(ui::cyan,-2,8,4,2);
        p.rect(white,-1,-5,2,3);
    }
    else
    {
        p.face(white,{{0,-11},{10,0},{0,11},{-10,0}});
        p.face(dark,{{0,-9},{9,0},{0,9},{-9,0}});
        p.rect(c,-4,-5,8,11);
        for (float x:{-10.f,5.f})
        {
            p.rect(white,x,-6,5,12); p.rect(dark,x+1,-5,3,10);
            p.rect(c,x+1,-4,3,8); p.rect(ui::cyan,x+1,6,3,2);
        }
        p.rect(white,-2,-5,4,2);
    }
}
}
