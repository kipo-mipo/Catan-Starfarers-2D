#include "LanLobby.hpp"
#include "board/BoardSerializer.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <chrono>
#include <algorithm>
#include <functional>
#include <iostream>
#include <thread>

namespace
{
using namespace std::chrono_literals;
#ifdef _WIN32
using Socket = SOCKET;
using AddressSize = int;
constexpr Socket invalidSocket = INVALID_SOCKET;
void closeSocket(Socket s) { if (s != invalidSocket) closesocket(s); }
void nonblocking(Socket s) { u_long mode = 1; ioctlsocket(s, FIONBIO, &mode); }
#else
using Socket = int;
using AddressSize = socklen_t;
constexpr Socket invalidSocket = -1;
void closeSocket(Socket s) { if (s != invalidSocket) close(s); }
void nonblocking(Socket s) { fcntl(s, F_SETFL, O_NONBLOCK); }
#endif
void check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
sockaddr_in address(std::uint16_t port)
{
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}
// A deliberately tiny test host sends malformed CSF6 traffic over real sockets.
// It does not invoke LanLobby's host-side generator or message construction.
class TestHost
{
public:
    explicit TestHost(std::uint16_t discoveryPort)
    {
        udp = socket(AF_INET, SOCK_DGRAM, 0); listener = socket(AF_INET, SOCK_STREAM, 0);
        check(udp != invalidSocket && listener != invalidSocket, "Create test host sockets");
        auto discovery = address(discoveryPort), tcp = address(0);
        check(::bind(udp, reinterpret_cast<sockaddr*>(&discovery), sizeof(discovery)) == 0, "Bind test discovery port");
        check(::bind(listener, reinterpret_cast<sockaddr*>(&tcp), sizeof(tcp)) == 0 && listen(listener, 1) == 0, "Listen for test client");
        AddressSize size = sizeof(tcp);
        check(getsockname(listener, reinterpret_cast<sockaddr*>(&tcp), &size) == 0, "Read ephemeral TCP port");
        port = ntohs(tcp.sin_port);
        nonblocking(udp); nonblocking(listener);
    }
    ~TestHost() { closeSocket(peer); closeSocket(listener); closeSocket(udp); }
    void update()
    {
        char buffer[4096]; sockaddr_in from{}; AddressSize size = sizeof(from);
        const int n = recvfrom(udp, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&from), &size);
        if (n > 0 && std::string(buffer, n) == "CSF6 DISCOVER")
        {
            const auto offer = "CSF6 OFFER 1 " + std::to_string(port);
            sendto(udp, offer.data(), static_cast<int>(offer.size()), 0, reinterpret_cast<sockaddr*>(&from), size);
        }
        if (peer == invalidSocket)
        {
            peer = accept(listener, nullptr, nullptr);
            if (peer != invalidSocket) nonblocking(peer);
        }
        if (peer != invalidSocket)
        {
            recv(peer, buffer, sizeof(buffer), 0);
            if (!output.empty())
            {
#ifdef MSG_NOSIGNAL
                constexpr int flags = MSG_NOSIGNAL;
#else
                constexpr int flags = 0;
#endif
                const int sent = send(peer, output.data(), static_cast<int>(std::min<std::size_t>(output.size(), 16000)), flags);
                if (sent > 0) output.erase(0, sent);
            }
        }
    }
    std::string output;
private:
    Socket udp = invalidSocket, listener = invalidSocket, peer = invalidSocket;
    std::uint16_t port = 0;
};

void pump(LanLobby& client, TestHost& host, std::function<bool()> done)
{
    const auto end = std::chrono::steady_clock::now() + 5s;
    do
    {
        host.update(); client.update();
        if (done()) return;
        std::this_thread::sleep_for(2ms);
    } while (std::chrono::steady_clock::now() < end);
    throw std::runtime_error("Protocol test timed out: " + client.status());
}
void settle(LanLobby& client, TestHost& host)
{
    const auto end = std::chrono::steady_clock::now() + 50ms;
    pump(client, host, [&] { return std::chrono::steady_clock::now() >= end; });
}
std::string state(bool playing, int matchRevision, int mode = 0, int rounds = 3)
{
    std::string message = "CSF6 STATE 2 " + std::to_string(playing ? 1 : 0) + " 3 1 " + std::to_string(matchRevision);
    const GameSettings settings;
    for (const auto& spec : gameSettingSpecs) message += " " + std::to_string(settings.*spec.value);
    message += " " + std::to_string(mode) + " " + std::to_string(rounds);
    return message + " \"Host\" 255 255 255 \"Client\" 90 80 70\n";
}
std::string boardMessage(const board::BoardDefinition& board)
{
    std::string encoded;
    constexpr char digits[] = "0123456789abcdef";
    for (unsigned char c : board::BoardSerializer::toJson(board)) { encoded += digits[c >> 4]; encoded += digits[c & 15]; }
    return "CSF6 BOARD 1 " + encoded + "\n";
}
}

int main(int argc, char** argv)
{
    try
    {
        check(argc == 3, "Supply board and catalog paths");
        const auto board = board::BoardSerializer::load(argv[1]);
        const auto setup = generateMatchSetup(board, SectorCatalogLoader::load(argv[2]), 987654321);
        const auto payload = MatchSetupSerializer::toJson(setup, board);
        const auto match = "CSF6 MATCH 1 1 " + payload + "\n";
        constexpr std::uint16_t port = 45876;
        // LanLobby initializes the platform socket runtime; this client has no catalog.
        LanLobby client(port, "catalog-deliberately-absent.json");
        const auto invalid = [&](const std::string& wire) {
            TestHost host(port); client.begin();
            host.output = boardMessage(board) + state(false, 0);
            pump(client, host, [&] { return client.state() == LanLobby::State::Joined; });
            host.output += wire;
            pump(client, host, [&] { return client.state() == LanLobby::State::Error; });
            check(!client.matchStarted() && !client.matchSetup(), "Invalid traffic must never expose a match");
            client.leave();
        };
        invalid(state(false, 0, -1));
        invalid(state(false, 0, 3));
        invalid(state(false, 0, 2, 0));
        invalid(state(false, 0, 2, -1));
        invalid(state(false, 0, 2, 2147483647));
        invalid(match + state(true, 1, 2, 10000)); // Structurally valid, insufficient capacity.
        invalid(match + state(true, 1) + state(true, 1, 2, 2)); // Cannot change mode during play.
        invalid(match + state(true, 1) + state(true, 1, 0, 4)); // Saved custom count also freezes.
        invalid(state(true, 1)); // Start without any setup.
        invalid("CSF6 MATCH 2 1 " + payload + "\n" + state(true, 1)); // Wrong board revision.
        invalid("CSF6 MATCH 1 0 " + payload + "\n"); // Invalid setup revision.
        invalid("CSF6 MATCH 1 -1 " + payload + "\n"); // Unsigned parsing must reject negative text.
        invalid(match + state(true, 2)); // State/setup revisions disagree.
        invalid(match + state(false, 0)); // Pending setup cannot silently join a lobby state.
        invalid(match + match); // Duplicate pending setup.
        invalid("CSF6 MATCH 1 1 " + payload.substr(0, payload.size() / 2) + "\n");
        invalid("CSF6 MATCH 1 1 " + std::string(MatchSetupSerializer::maxBytes + 1, 'x') + "\n");
        // Valid JSON with incomplete sector content, bypassing host-side serialization checks.
        const std::string empty = "{\"version\":1,\"seed\":1,\"catalogId\":\"test\",\"sectors\":[]}";
        invalid("CSF6 MATCH 1 1 " + empty + "\n" + state(true, 1));

        {
            TestHost host(port); client.begin();
            host.output = boardMessage(board) + state(false, 0);
            pump(client, host, [&] { return client.state() == LanLobby::State::Joined; });
            const auto cut = match.size() / 2;
            host.output += match.substr(0, cut);
            settle(client, host);
            check(!client.matchStarted() && !client.matchSetup(), "Partial TCP match message stays private");
            host.output += match.substr(cut);
            settle(client, host);
            check(!client.matchStarted() && !client.matchSetup(), "Complete setup waits for matching STATE commit");
            host.output += state(true, 1);
            pump(client, host, [&] { return client.matchStarted(); });
            check(client.matchSetup() == setup, "Committed setup matches full authoritative data without a local catalog");
            host.output += state(true, 1); settle(client, host);
            check(client.matchSetup() == setup, "Heartbeat does not reroll or replace setup");
            host.output += state(false, 0);
            pump(client, host, [&] { return !client.matchStarted(); });
            check(!client.matchSetup(), "Return-to-lobby clears resolved data");
            host.output += match; // Revision 1 was already committed, so replay is stale.
            pump(client, host, [&] { return client.state() == LanLobby::State::Error; });
            check(!client.matchSetup(), "Stale match revision rejected");
            client.leave();
        }
        {
            TestHost host(port); client.begin();
            host.output = boardMessage(board) + match + state(true, 1);
            pump(client, host, [&] { return client.matchStarted(); });
            host.output += "CSF6 MATCH 1 2 " + payload + "\n";
            pump(client, host, [&] { return client.state() == LanLobby::State::Error; });
            check(!client.matchSetup(), "Live match setup cannot be replaced");
            client.leave();
        }
        std::cout << "Atomic match transfer, malformed input, bounds and stale revision checks passed.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
