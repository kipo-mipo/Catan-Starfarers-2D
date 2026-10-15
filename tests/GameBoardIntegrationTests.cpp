#include "Game.hpp"
#include "board/BoardSerializer.hpp"

#include <chrono>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>

using namespace std::chrono_literals;

namespace
{
void check(bool condition, const char* message)
{
    if (!condition) { std::cerr << message << ": " << SDL_GetError() << '\n'; std::exit(1); }
}
}

struct GameBoardIntegrationTest
{
    static void run(const std::filesystem::path& maps, const char* preview)
    {
        const auto originalDirectory = std::filesystem::current_path();
        const auto temporary = originalDirectory / ("game-board-test-"
            + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        const auto mapFile = temporary / "assets/boards/classic.json";
        const auto alternativeFile = temporary / "assets/boards/tagged-starts.json";
        const auto invalidFile = temporary / "assets/boards/zz-invalid.json";
        std::filesystem::create_directories(mapFile.parent_path());
        std::filesystem::copy_file(maps / "classic.json", mapFile);
        auto alternative = board::BoardSerializer::load(maps / "classic.json");
        alternative.name = "Temporary alternate layout";
        alternative.sectors.erase(std::find_if(alternative.sectors.begin(), alternative.sectors.end(), [](const auto& s) {
            return s.type == board::SectorType::OneStar;
        }));
        board::BoardSerializer::save(alternative, alternativeFile);
        const auto catalogFile = temporary / "assets/sectors/starfarers_sector_catalog.json";
        std::filesystem::create_directories(catalogFile.parent_path());
        std::filesystem::copy_file(maps.parent_path() / "sectors/starfarers_sector_catalog.json", catalogFile);
        std::ofstream(invalidFile) << "{ invalid json";
        std::filesystem::current_path(temporary);

        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        constexpr std::uint16_t port = 45875;
        Game game(port);
        Game otherGame(port, maps.parent_path() / "sectors/starfarers_sector_catalog.json");
        auto& peer = otherGame.lobby;
        check(game.init() && otherGame.init(), "Initialize two actual Games with headless SDL windows");
        const auto pump = [&](auto done)
        {
            const auto deadline = std::chrono::steady_clock::now() + 8s;
            do
            {
                game.update(0.005f);
                otherGame.update(0.005f);
                if (done()) return;
                std::this_thread::sleep_for(5ms);
            } while (std::chrono::steady_clock::now() < deadline);
            std::cerr << game.lobby.status() << '\n' << peer.status() << '\n';
            check(false, "LAN transition timed out");
        };
        const auto click = [&](float x, float y) {
            SDL_Event event{};
            event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            event.button.windowID = SDL_GetWindowID(game.window);
            event.button.button = SDL_BUTTON_LEFT;
            event.button.x = x; event.button.y = y;
            check(SDL_PushEvent(&event), "Queue button press");
            event.type = SDL_EVENT_MOUSE_BUTTON_UP;
            check(SDL_PushEvent(&event), "Queue button release");
            game.handleEvents();
        };

        game.lobby.begin();
        pump([&] { return game.lobby.state() == LanLobby::State::Hosting; });
        peer.begin();
        pump([&] { return game.lobby.canStart() && peer.roster().size() == 2; });
        const auto classicDefinition = *game.lobby.selectedBoard();
        click(830, 210); // Next layout.
        const auto hostDefinition = board::BoardSerializer::load(alternativeFile);
        pump([&] { return peer.selectedBoard() == hostDefinition; });
        check(game.lobby.selectedBoard() == hostDefinition && hostDefinition != classicDefinition,
              "Next button selects and synchronizes a different layout");
        click(830, 210); // Invalid file must preserve the previous choice.
        check(game.lobby.selectedBoard() == hostDefinition, "Invalid file preserves accepted selection");
        game.render();
        click(690, 210); // Previous returns to the valid file.
        game.render();
        if (preview)
        {
            SDL_Surface* frame = SDL_RenderReadPixels(game.renderer, nullptr);
            check(frame && SDL_SavePNG(frame, (std::string(preview) + "-lobby.png").c_str()), "Save lobby selector preview");
            SDL_DestroySurface(frame);
        }
        // The selected data is frozen in memory: no match-time filesystem dependency.
        std::filesystem::remove(mapFile);
        std::filesystem::remove(alternativeFile);
        std::filesystem::remove(invalidFile);
        check(game.lobby.startMatch(42), "Start host match");
        pump([&] { return peer.matchStarted() && game.matchBoard.data().has_value(); });
        check(game.lobby.matchSetup() == peer.matchSetup() && peer.matchSetup()->seed == 42, "Match setup and seed agree");
        check(otherGame.matchBoard.data() && otherGame.matchBoard.data()->definition == hostDefinition,
              "Second Game initializes the same board");
        check(game.gameRules.has_value() && game.matchPlayers.size() == 2, "Preserve runtime initialization");
        check(game.matchBoard.data()->definition == hostDefinition, "Match uses host-selected data after files disappear");
        game.render();
        otherGame.render();
        const SDL_Rect boardPixels{500, 110, 760, 590};
        SDL_Surface* hostFrame = SDL_RenderReadPixels(game.renderer, &boardPixels);
        SDL_Surface* clientFrame = SDL_RenderReadPixels(otherGame.renderer, &boardPixels);
        check(hostFrame && clientFrame && hostFrame->format == clientFrame->format
            && hostFrame->w == clientFrame->w && hostFrame->h == clientFrame->h, "Read matching board frames");
        for (int row = 0; row < hostFrame->h; ++row)
            check(std::memcmp(static_cast<char*>(hostFrame->pixels) + row * hostFrame->pitch,
                              static_cast<char*>(clientFrame->pixels) + row * clientFrame->pitch,
                              hostFrame->w * SDL_BYTESPERPIXEL(hostFrame->format)) == 0,
                  "Both Game windows render pixel-identical authoritative board contents");
        SDL_DestroySurface(hostFrame); SDL_DestroySurface(clientFrame);
        if (preview)
        {
            SDL_Surface* client = SDL_RenderReadPixels(otherGame.renderer, nullptr);
            check(client && SDL_SavePNG(client, (std::string(preview) + "-client.png").c_str()), "Save client match preview");
            SDL_DestroySurface(client);
            SDL_Surface* frame = SDL_RenderReadPixels(game.renderer, nullptr);
            check(frame && SDL_SavePNG(frame, preview), "Save actual match UI preview");
            SDL_DestroySurface(frame);
        }

        // A peer departure ends the match and returns the remaining host to its lobby.
        peer.leave();
        pump([&] { return !game.gameRules && game.lobby.roster().size() == 1; });
        check(!game.matchBoard.data() && game.matchBoard.error().empty() && game.matchPlayers.empty(),
              "Departure must release all local match data");
        game.render();

        peer.begin();
        pump([&] { return game.lobby.canStart() && peer.roster().size() == 2; });
        check(game.lobby.startMatch(), "Restart retains the chosen layout");
        pump([&] { return peer.matchStarted() && game.matchBoard.data().has_value(); });
        check(game.matchBoard.data()->definition == hostDefinition, "Restart preserves authoritative layout");
        peer.leave();
        pump([&] { return !game.gameRules; });
        game.lobby.leave();
        game.update(0.005f);
        game.lobby.begin();
        pump([&] { return game.lobby.state() == LanLobby::State::Hosting; });
        peer.begin();
        pump([&] { return peer.roster().size() == 2; });
        check(!game.lobby.selectedBoard() && !game.lobby.startMatch(), "Missing files block a new lobby's start");
        game.render();
        std::filesystem::copy_file(maps / "classic.json", mapFile);
        click(1000, 210); // Refresh / Reload discovers repaired files.
        pump([&] { return peer.selectedBoard() == classicDefinition; });
        check(game.lobby.canStart(), "Refresh recovers from missing board files");
        peer.leave();
        pump([&] { return game.lobby.roster().size() == 1; });

        std::filesystem::remove(catalogFile); // Client initialization must not need a local catalog.

        // Reverse roles to exercise the same initialization on a connected client.
        game.lobby.leave();
        game.update(0.005f);
        std::filesystem::remove(mapFile);
        peer.begin();
        pump([&] { return peer.state() == LanLobby::State::Hosting; });
        check(peer.setBoard(hostDefinition), "Peer selects a board absent from the game filesystem");
        game.lobby.begin();
        pump([&] { return peer.canStart() && game.lobby.roster().size() == 2; });
        click(830, 210);
        click(1000, 210);
        check(game.lobby.selectedBoard() == hostDefinition, "Client selector controls cannot change the host board");
        check(peer.startMatch(42), "Start peer-hosted match");
        pump([&] { return game.matchBoard.data().has_value(); });
        check(game.lobby.state() == LanLobby::State::Joined && game.matchPlayers.size() == 2,
              "Client must initialize its own runtime players and board");
        check(game.matchBoard.data()->definition == hostDefinition, "Client match uses received layout without any local files");
        check(game.lobby.matchSetup() == peer.matchSetup(), "Client receives setup without any catalog file");
        game.render();

        // Use the actual Leave Lobby button event path for the final departure.
        click(100, 530);
        game.update(0.005f);
        check(game.lobby.state() == LanLobby::State::Idle && !game.matchBoard.data() && !game.gameRules,
              "Leave button returns to idle lobby and unloads the board");
        game.render();
        peer.leave();
        // SDL_Quit is process-wide: destroy the second window first, then shut SDL down once.
        SDL_DestroyRenderer(otherGame.renderer); otherGame.renderer = nullptr;
        SDL_DestroyWindow(otherGame.window); otherGame.window = nullptr;
        game.shutdown();
        std::filesystem::current_path(originalDirectory);
        std::filesystem::remove(mapFile);
        std::filesystem::remove(mapFile.parent_path());
        std::filesystem::remove(catalogFile.parent_path());
        std::filesystem::remove(temporary / "assets");
        std::filesystem::remove(temporary);
    }
};

int main(int argc, char** argv)
{
    check(argc >= 2, "Supply the sample map directory");
    const auto maps = std::filesystem::absolute(argv[1]);
    const auto preview = argc >= 3 ? std::filesystem::absolute(argv[2]).string() : std::string{};
    GameBoardIntegrationTest::run(maps, preview.empty() ? nullptr : preview.c_str());
    std::cout << "Game board selection, LAN layout synchronization, reload recovery and leave UI checks passed\n";
}
