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
#include <sstream>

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
// A deliberately tiny test host sends malformed CSF8 traffic over real sockets.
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
        if (n > 0 && std::string(buffer, n) == "CSF8 DISCOVER")
        {
            const auto offer = "CSF8 OFFER 1 " + std::to_string(port);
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
    std::string message = "CSF8 STATE 2 " + std::to_string(playing ? 1 : 0) + " 3 1 " + std::to_string(matchRevision);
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
    return "CSF8 BOARD 1 " + encoded + "\n";
}

std::string snapshot(const StartingColonyDraft& draft)
{
    std::ostringstream out; draft.write(out); return out.str();
}
// Mutate wire fields without going through the authoritative controller.
std::string changeFields(const std::string& wire, std::initializer_list<std::pair<int, std::string>> changes)
{
    std::istringstream in(wire); std::vector<std::string> fields; std::string field;
    while (in >> field) fields.push_back(field);
    for (const auto& [index, value] : changes) fields.at(index) = value;
    std::string result;
    for (const auto& value : fields) result += value + " ";
    return result;
}

// A raw peer bypasses all client convenience checks to test host authority.
class TestClient
{
public:
    explicit TestClient(std::uint16_t port) : discoveryPort(port)
    {
        udp = socket(AF_INET, SOCK_DGRAM, 0); nonblocking(udp);
    }
    ~TestClient() { closeSocket(peer); closeSocket(udp); }
    void update()
    {
        char buffer[65536];
        if (peer == invalidSocket)
        {
            const auto destination = address(discoveryPort);
            const std::string query = "CSF8 DISCOVER";
            sendto(udp, query.data(), static_cast<int>(query.size()), 0, reinterpret_cast<const sockaddr*>(&destination), sizeof(destination));
            sockaddr_in from{}; AddressSize size = sizeof(from);
            const int n = recvfrom(udp, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&from), &size);
            if (n <= 0) return;
            std::istringstream offer(std::string(buffer, n)); std::string magic, kind; std::uint64_t session; int port;
            check(static_cast<bool>(offer >> magic >> kind >> session >> port), "Read offer");
            peer = socket(AF_INET, SOCK_STREAM, 0); auto target = address(static_cast<std::uint16_t>(port));
            check(connect(peer, reinterpret_cast<sockaddr*>(&target), sizeof(target)) == 0, "Connect raw peer");
            nonblocking(peer); output = "CSF8 JOIN \"Raw peer\" 40 80 120\n";
        }
        if (!output.empty())
        {
            const int n = send(peer, output.data(), static_cast<int>(output.size()), 0);
            if (n > 0) output.erase(0, n);
        }
        const int n = recv(peer, buffer, sizeof(buffer), 0);
        if (n > 0) input.append(buffer, n);
    }
    std::string input, output;
private:
    Socket udp = invalidSocket, peer = invalidSocket;
    std::uint16_t discoveryPort;
};

void hostValidation(const board::BoardDefinition& board, const char* catalog)
{
    constexpr std::uint16_t port = 45877;
    LanLobby host(port, catalog); host.begin();
    auto client = std::make_unique<TestClient>(port);
    const auto wait = [&](auto done) {
        const auto end = std::chrono::steady_clock::now() + 8s;
        do {
            host.update(); client->update();
            if (done()) return;
            std::this_thread::sleep_for(2ms);
        } while (std::chrono::steady_clock::now() < end);
        throw std::runtime_error("Raw client test timed out: " + host.status());
    };
    wait([&] { return host.players().size() == 2; });
    check(host.setBoard(board), "Select raw-test board");
    std::uint64_t action = 0;
    const auto send = [&](std::uint64_t match, std::uint64_t revision, std::uint64_t id, board::VertexCoord node, bool upgrade = false) {
        client->input.clear();
        client->output += std::string(upgrade ? "CSF8 UPGRADE_PORT " : "CSF8 PLACE ") + std::to_string(match) + " " + std::to_string(revision) + " "
            + std::to_string(id) + " " + std::to_string(node.x) + " " + std::to_string(node.y) + "\n";
    };
    const auto rejected = [&] {
        const auto before = host.colonyDraft() ? host.colonyDraft()->revision() : 0;
        wait([&] { return client->input.find("CSF8 REJECT") != std::string::npos; });
        check(host.players().size() == 2, "Invalid action preserves connection");
        check((host.colonyDraft() ? host.colonyDraft()->revision() : 0) == before, "Rejection preserves occupancy and turn");
    };
    send(0, 0, ++action, {0, 0}); rejected(); // Before initialization.
    std::uint32_t seed = 0;
    while (shuffledDraftOrder({1, 2}, seed).front() != 2) ++seed;
    check(host.startMatch(seed), "Start raw test");
    const auto match = host.matchId();
    const auto sites = host.colonyDraft()->plan().sites;
    send(match, 0, ++action, sites[0], true); rejected(); // Wrong phase.
    send(match, 0, ++action, {2147483647, -2147483647}); rejected();
    send(match, 0, ++action, board.sectors.front().node); rejected();
    const board::BoardTopology topology(board);
    const auto ordinary = std::find_if(topology.nodes().begin(), topology.nodes().end(), [&](const auto& n) {
        return !host.colonyDraft()->isSite(n.coord) && !host.colonyDraft()->isCenter(n.coord);
    });
    check(ordinary != topology.nodes().end(), "Find ordinary node");
    send(match, 0, ++action, ordinary->coord); rejected();
    send(match, 0, ++action, sites[0]);
    wait([&] { return host.colonyDraft()->revision() == 1; });
    check(host.colonyDraft()->boardState().settlements().at(sites[0]).ownerPlayerId == 2, "Socket determines owner");
    send(match, 0, action, sites[1]); rejected(); // Replay action ID.
    send(match, 0, ++action, sites[1]); rejected(); // Stale revision.
    send(match, 1, ++action, sites[1]); rejected(); // Wrong player even with current revision.
    check(host.requestColony(sites[1]) && host.requestColony(sites[2]), "Host uses same validation for its two snake turns");
    send(match, 3, ++action, sites[0]); rejected(); // Occupied site on correct player's turn.
    send(match, 3, ++action, sites[3]); wait([&] { return host.colonyDraft()->revision() == 4; });
    send(match, 4, ++action, sites[4]); wait([&] { return host.colonyDraft()->revision() == 5; });
    check(host.requestColony(sites[5]), "Final host colony");
    send(match, 6, ++action, sites[6]); rejected(); // Complete phase.
    check(host.colonyDraft()->phase() == MatchSetupPhase::StartingSpaceports, "Host enters spaceports");
    send(match - 1, 6, ++action, sites[0], true); rejected();
    send(match, 5, ++action, sites[0], true); rejected();
    send(match, 6, action, sites[0], true); rejected(); // Replay rejected request ID.
    send(match, 6, ++action, sites[1], true); rejected(); // Host-owned colony.
    send(match, 6, ++action, sites[6], true); rejected(); // Empty node.
    send(match, 6, ++action, board.sectors.front().node, true); rejected();
    send(match, 6, ++action, {2147483647, 0}, true); rejected();
    check(!host.requestStartingSpaceport(sites[1]), "Host-local wrong turn rejected too");
    send(match, 6, ++action, sites[0], true);
    wait([&] { return host.colonyDraft()->revision() == 7; });
    check(host.colonyDraft()->boardState().settlements().at(sites[0]) == Settlement{2, SettlementType::Spaceport},
        "Remote identity owns the upgraded settlement");
    send(match, 7, action, sites[3], true); rejected(); // Replay accepted request ID.
    send(match, 7, ++action, sites[3], true); rejected(); // Wrong turn, cannot get second port.
    check(host.requestStartingSpaceport(sites[1]), "Host-local upgrade through same authoritative path");
    check(host.colonyDraft()->phase() == MatchSetupPhase::AwaitingStartingShips, "Final host upgrade completes setup");
    send(match, 8, ++action, sites[3], true); rejected(); // Finished.

    client.reset();
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (host.matchStarted() && std::chrono::steady_clock::now() < end)
    { host.update(); std::this_thread::sleep_for(2ms); }
    check(!host.colonyDraft(), "Disconnect clears completed draft");
    client = std::make_unique<TestClient>(port);
    wait([&] { return host.players().size() == 2; });
    check(host.startMatch(seed), "Restart raw match");
    check(host.matchId() > match && host.colonyDraft()->revision() == 0, "New match identity and empty board");
    send(match, 0, ++action, sites[0]); rejected(); // Old match, even with valid action/turn/site.
    send(match, 0, ++action, sites[0], true); rejected(); // Old upgrade request after restart.
    send(host.matchId(), 0, ++action, sites[0]); wait([&] { return host.colonyDraft()->revision() == 1; });
    client.reset();
    const auto departure = std::chrono::steady_clock::now() + 5s;
    while (host.matchStarted() && std::chrono::steady_clock::now() < departure)
    { host.update(); std::this_thread::sleep_for(2ms); }
    check(!host.colonyDraft(), "Departure during draft clears occupancy");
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
        const auto plan = calculateStartingPlacementPlan(board, GameSettings{}, 2);
        StartingColonyDraft draft(board, plan, {2, 1});
        std::ostringstream initial;
        draft.write(initial);
        const auto draftMessage = "CSF8 DRAFT 1 " + initial.str() + "\n";
        const auto matchOnly = "CSF8 MATCH 1 1 " + payload + "\n";
        const auto match = matchOnly + draftMessage;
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
        invalid(matchOnly + state(true, 1)); // Initial draft must participate in atomic start.
        invalid(matchOnly + "CSF8 DRAFT 1 0 0 1 0 2 1 1 3 0\n" + state(true, 1)); // Duplicate owner IDs.
        invalid(matchOnly + "CSF8 DRAFT 1 0 0 1 0 2 1 2 4 0\n" + state(true, 1)); // Wrong rounds.
        invalid(matchOnly + draftMessage + draftMessage); // Duplicate pending draft.
        invalid("CSF8 MATCH 2 1 " + payload + "\n" + state(true, 1)); // Wrong board revision.
        invalid("CSF8 MATCH 1 0 " + payload + "\n"); // Invalid setup revision.
        invalid("CSF8 MATCH 1 -1 " + payload + "\n"); // Unsigned parsing must reject negative text.
        invalid(match + state(true, 2)); // State/setup revisions disagree.
        invalid(match + state(false, 0)); // Pending setup cannot silently join a lobby state.
        invalid(match + match); // Duplicate pending setup.
        invalid("CSF8 MATCH 1 1 " + payload.substr(0, payload.size() / 2) + "\n");
        invalid("CSF8 MATCH 1 1 " + std::string(MatchSetupSerializer::maxBytes + 1, 'x') + "\n");
        // Valid JSON with incomplete sector content, bypassing host-side serialization checks.
        const std::string empty = "{\"version\":1,\"seed\":1,\"catalogId\":\"test\",\"sectors\":[]}";
        invalid("CSF8 MATCH 1 1 " + empty + "\n" + state(true, 1));

        auto colonies = draft;
        std::string setupError;
        for (int i = 0; i < plan.totalPlacements; ++i)
            check(colonies.place(colonies.activePlayer(), plan.sites[i], setupError), "Prepare full colony snapshot");
        auto onePort = colonies;
        check(onePort.upgradeStartingSpaceport(2, plan.sites[0], setupError), "Prepare first spaceport snapshot");
        auto allPorts = onePort;
        check(allPorts.upgradeStartingSpaceport(1, plan.sites[1], setupError), "Prepare finished snapshot");
        const auto message = [](const std::string& data) { return "CSF8 DRAFT 1 " + data + "\n"; };
        const auto starting = match + state(true, 1);
        // Header fields: revision, phase, active, upgrades, count, IDs, rounds, occupancy.
        invalid(starting + message(changeFields(snapshot(colonies), {{0, "7"}}))); // Revision without an action.
        invalid(starting + message(changeFields(snapshot(colonies), {{1, "0"}}))); // Completed colonies with wrong phase.
        invalid(starting + message(changeFields(snapshot(onePort), {{2, "2"}}))); // Wrong active player.
        invalid(starting + message(changeFields(snapshot(onePort), {{3, "2"}}))); // Invented upgrade count.
        invalid(starting + message(changeFields(snapshot(allPorts), {{1, "1"}}))); // Final transition missing.
        invalid(starting + message(changeFields(snapshot(allPorts), {{1, "3"}}))); // Unknown enum.
        invalid(starting + message(changeFields(snapshot(colonies), {{5, "1"}, {6, "2"}}))); // Reordered frozen draft.
        invalid(starting + message(changeFields(snapshot(colonies), {{7, "4"}}))); // Changed frozen plan.
        invalid(starting + message(changeFields(snapshot(onePort), {{12, "9"}}))); // Unknown piece enum.
        invalid(starting + message(snapshot(onePort) + " extra"));
        invalid(starting + message(snapshot(onePort).substr(0, snapshot(onePort).size() - 2))); // Truncated settlement.
        // A port during an incomplete colony draft, with otherwise matching revision/counts.
        auto early = draft; check(early.place(2, plan.sites[0], setupError), "Prepare early snapshot");
        invalid(starting + message(changeFields(snapshot(early), {{0, "2"}, {3, "1"}, {12, "1"}})));
        // Valid standalone snapshots can still rewrite already accepted history.
        auto changedOwner = draft;
        for (int i = 0; i < plan.totalPlacements; ++i)
            check(changedOwner.place(changedOwner.activePlayer(), plan.sites[i == 0 ? 1 : i == 1 ? 0 : i], setupError), "Prepare swapped owners");
        invalid(starting + message(snapshot(colonies)) + message(snapshot(changedOwner)));
        auto wrongUpgrade = colonies;
        check(wrongUpgrade.upgradeStartingSpaceport(2, plan.sites[3], setupError), "Prepare alternate choice");
        invalid(starting + message(snapshot(onePort)) + message(snapshot(wrongUpgrade))); // Change accepted choice at equal revision.
        check(wrongUpgrade.upgradeStartingSpaceport(1, plan.sites[1], setupError), "Prepare newer alternate choice");
        invalid(starting + message(snapshot(onePort)) + message(snapshot(wrongUpgrade))); // Revert plus new upgrade.
        const auto entryIndex = [&](board::VertexCoord node) {
            const auto& entries = colonies.boardState().settlements();
            return 9 + 4 * static_cast<int>(std::distance(entries.begin(), entries.find(node)));
        };
        const int firstType = entryIndex(plan.sites[0]) + 3;
        const int hostType = entryIndex(plan.sites[1]) + 3;
        const int secondType = entryIndex(plan.sites[3]) + 3;
        invalid(starting + message(changeFields(snapshot(onePort), {{firstType, "0"}, {hostType, "1"}}))); // Wrong player credited.
        invalid(starting + message(changeFields(snapshot(allPorts), {{hostType, "0"}, {secondType, "1"}}))); // Two ports for one player.
        auto missing = draft;
        for (int i = 0; i < plan.totalPlacements; ++i)
            check(missing.place(missing.activePlayer(), plan.sites[i == 0 ? 6 : i], setupError), "Prepare missing accepted node");
        invalid(starting + message(snapshot(early)) + message(snapshot(missing)));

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
            check(client.colonyDraft()->order() == std::vector<int>({2, 1}), "Client uses transmitted order");
            check(client.requestColony(plan.sites[0]) && client.placementPending(), "Client tracks pending request");
            check(!client.requestColony(plan.sites[1]), "Only one client request in flight");
            host.output += "CSF8 REJECT 1 1 \"Test rejection\"\n";
            pump(client, host, [&] { return !client.placementPending(); });
            check(client.placementError() == "Test rejection" && client.colonyDraft()->revision() == 0,
                "Controlled rejection gives feedback without speculative occupancy");
            check(client.requestColony(plan.sites[0]), "Retry after rejection");
            std::string error;
            check(draft.place(2, plan.sites[0], error), "Prepare authoritative placement");
            std::ostringstream placed; draft.write(placed);
            host.output += "CSF8 DRAFT 1 " + placed.str() + "\n";
            pump(client, host, [&] { return client.colonyDraft()->revision() == 1; });
            check(!client.placementPending(), "Authoritative snapshot resolves accepted request");
            host.output += draftMessage; settle(client, host);
            check(client.colonyDraft()->revision() == 1, "Older snapshot cannot overwrite new occupancy");
            host.output += "CSF8 DRAFT 1 " + placed.str() + "\n"; settle(client, host);
            check(client.colonyDraft()->boardState() == draft.boardState(), "Duplicate snapshot is idempotent");
            host.output += message(snapshot(colonies)); // Skip all remaining individual placements.
            pump(client, host, [&] { return client.colonyDraft()->phase() == MatchSetupPhase::StartingSpaceports; });
            check(client.colonyDraft()->activePlayer() == 2, "Client agrees on first spaceport player");
            check(client.requestStartingSpaceport(plan.sites[0]) && client.placementPending(), "Upgrade request pending");
            check(!client.requestStartingSpaceport(plan.sites[3])
                && client.colonyDraft()->completedSpaceports() == 0, "No duplicate request or speculative upgrade");
            host.output += "CSF8 REJECT 1 3 \"Choose again\"\n";
            pump(client, host, [&] { return !client.placementPending(); });
            check(client.placementError() == "Choose again" && client.colonyDraft()->revision() == 6, "Upgrade rejection preserves snapshot");
            check(client.requestStartingSpaceport(plan.sites[0]), "Retry upgrade after rejection");
            host.output += message(snapshot(allPorts)); // Both upgrades coalesced into one complete snapshot.
            pump(client, host, [&] { return client.colonyDraft()->phase() == MatchSetupPhase::AwaitingStartingShips; });
            check(!client.placementPending() && client.colonyDraft()->boardState() == allPorts.boardState(), "Skipped upgrade recovery resolves pending request");
            host.output += message(snapshot(colonies)) + message(snapshot(onePort)) + message(snapshot(allPorts));
            settle(client, host);
            check(client.colonyDraft()->boardState() == allPorts.boardState() && client.colonyDraft()->revision() == 8,
                "Old and repeated snapshots cannot revert or duplicate upgrades");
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
            host.output += "CSF8 MATCH 1 2 " + payload + "\n";
            pump(client, host, [&] { return client.state() == LanLobby::State::Error; });
            check(!client.matchSetup(), "Live match setup cannot be replaced");
            client.leave();
        }
        hostValidation(board, argv[2]);
        std::cout << "Atomic match transfer, malformed input, bounds, host validation and replay checks passed.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
