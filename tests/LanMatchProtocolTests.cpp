#include "FullMatchTestSupport.hpp"
#include "LanLobby.hpp"
#include "../src/ReconnectToken.hpp"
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
#include <source_location>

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
// A deliberately tiny test host sends malformed CSF25 traffic over real sockets.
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
        const auto n = recvfrom(udp, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&from), &size);
        if (n > 0 && std::string(buffer, n) == "CSF25 DISCOVER")
        {
            const auto offer = "CSF25 OFFER 1 " + std::to_string(port);
            sendto(udp, offer.data(), static_cast<int>(offer.size()), 0, reinterpret_cast<sockaddr*>(&from), size);
        }
        if (peer == invalidSocket)
        {
            peer = accept(listener, nullptr, nullptr);
            if (peer != invalidSocket) nonblocking(peer);
        }
        if (peer != invalidSocket)
        {
            const auto received = recv(peer, buffer, sizeof(buffer), 0);
            if (received > 0) input.append(buffer, received);
            if (!output.empty())
            {
#ifdef MSG_NOSIGNAL
                constexpr int flags = MSG_NOSIGNAL;
#else
                constexpr int flags = 0;
#endif
                const auto sent = send(peer, output.data(), static_cast<int>(std::min<std::size_t>(output.size(), 16000)), flags);
                if (sent > 0) output.erase(0, sent);
            }
        }
    }
    std::string input, output;
private:
    Socket udp = invalidSocket, listener = invalidSocket, peer = invalidSocket;
    std::uint16_t port = 0;
};

void pump(LanLobby& client, TestHost& host, std::function<bool()> done, std::source_location location = std::source_location::current())
{
    const auto end = std::chrono::steady_clock::now() + 5s;
    do
    {
        host.update(); client.update();
        if (done()) return;
        std::this_thread::sleep_for(2ms);
    } while (std::chrono::steady_clock::now() < end);
    throw std::runtime_error("Protocol test timed out at line " + std::to_string(location.line()) + ": " + client.status());
}
void settle(LanLobby& client, TestHost& host)
{
    const auto end = std::chrono::steady_clock::now() + 50ms;
    pump(client, host, [&] { return std::chrono::steady_clock::now() >= end; });
}
std::string state(bool playing, int matchRevision, int mode = 0, int rounds = 3, const GameSettings& settings = {})
{
    std::string message = "CSF25 STATE 2 " + std::to_string(playing ? 1 : 0) + " 3 1 " + std::to_string(matchRevision);
    for (const auto& spec : gameSettingSpecs) message += " " + std::to_string(settings.*spec.value);
    message += " " + std::to_string(mode) + " " + std::to_string(rounds);
    return message + " \"Host\" 255 255 255 \"Client\" 90 80 70\n";
}
std::string boardMessage(const board::BoardDefinition& board)
{
    std::string encoded;
    constexpr char digits[] = "0123456789abcdef";
    for (unsigned char c : board::BoardSerializer::toJson(board)) { encoded += digits[c >> 4]; encoded += digits[c & 15]; }
    return "CSF25 BOARD 1 " + encoded + "\n";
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

// Use the real controller, but deliberately send only the last snapshot of
// each turn. The client must never publish even a winning TURN before HAND.
void skippedTurns(const board::BoardDefinition& board, const SectorCatalog& catalog)
{
    const fullmatch::Config config{"Skipped snapshots",2,42,734,42,9};
    const auto settings = config.settings();
    const auto full = generateMatchSetup(board,catalog,config.discoverySeed);
    auto view = publicMatchSetup(full,DiscoveryState(board));
    const board::BoardTopology topology(board);
    HostResourceReserve reserve(2,config.privateSeed,catalog.discs.at(DiscPool::Reserve));
    StartingColonyDraft draft(board,calculateStartingPlacementPlan(board,settings,2),
        shuffledDraftOrder({1,2},config.seed),settings);
    constexpr std::uint16_t port = 45942;
    LanLobby client(port);
    TestHost host(port);
    client.begin();
    host.output = boardMessage(board) + state(false,0,0,3,settings)
        + "CSF25 MATCH 1 1 " + PublicMatchSetupSerializer::toJson(view,board) + "\n"
        + "CSF25 DRAFT 1 " + snapshot(draft) + "\n" + state(true,1,0,3,settings);
    pump(client,host,[&] { return client.matchStarted(); });
    while (draft.phase() != MatchSetupPhase::ReadyForFirstTurn) fullmatch::setupStep(draft,reserve);
    MatchTurnController turn(draft,config.seed,reserve.supply(),config.encounterSeed());
    const auto publish = [&] {
        auto old = snapshot(*client.colonyDraft());
        const auto previous = client.matchSetup();
        const auto rev = std::to_string(draft.revision());
        host.output += "CSF25 DRAFT 1 " + snapshot(draft) + "\nCSF25 VIEW 1 " + rev + " "
            + PublicMatchSetupSerializer::toJson(view,board) + "\nCSF25 TURN 1 " + rev + " " + fullmatch::wire(turn) + "\n";
        settle(client,host);
        check(client.colonyDraft() && snapshot(*client.colonyDraft()) == old && client.matchSetup() == previous
            && (!client.turn() || !client.turn()->winner(*client.colonyDraft())), "Unpaired public state became playable");
        std::ostringstream hand;
        hand << "CSF25 HAND 1 " << rev << " 2 " << draft.players().at(2).resourceCount;
        for (int n : *draft.privateHand(2)) hand << ' ' << n;
        for (int n : draft.privateReserveDraw(2)) hand << ' ' << n;
        host.output += hand.str() + " 0\n";
        pump(client,host,[&] { return client.colonyDraft() && client.colonyDraft()->revision() == draft.revision(); });
        const auto& replica = *client.colonyDraft();
        check(client.matchSetup() == view && snapshot(replica) == snapshot(draft)
            && fullmatch::wire(*client.turn()) == fullmatch::wire(turn)
            && client.turn()->winner(replica) == turn.winner(draft)
            && !replica.privateHand(1) && *replica.privateHand(2) == *draft.privateHand(2),
            "Skipped turns did not recover public state and recipient hand");
    };
    fullmatch::Trace trace{config};
    try
    {
        publish();
        bool encounter = false;
        while (!turn.winner(draft))
        {
            const int id = fullmatch::actor(turn,draft);
            const auto request = fullmatch::decide(turn,draft,topology,view);
            trace.begin(request,id);
            std::string error;
            if (!turn.applyDiscovery(request,id,draft,reserve,topology,full,view.discovery,error)) throw std::runtime_error(error);
            trace.commit(draft.revision());
            view = publicMatchSetup(full,view.discovery);
            encounter |= request.action == TurnAction::ChooseEncounter;
            if (request.action == TurnAction::FinishFlight || turn.winner(draft)) publish();
        }
        check(encounter && turn.playerTradeCount() && draft.boardState().paidSpaceportCount()
            && draft.boardState().foundedCount() && FriendshipCardRules::claimCount(draft.boardState()),
            "Skipped fixture must include encounters, finalization, port, colony, station and card");
    }
    catch (...) { trace.report(draft,&turn); throw; }
}

// A raw peer bypasses all client convenience checks to test host authority.
class TestClient
{
public:
    explicit TestClient(std::uint16_t port) : discoveryPort(port)
    {
        udp = socket(AF_INET, SOCK_DGRAM, 0); nonblocking(udp);
    }
    TestClient(std::uint16_t port, std::string handshake) : discoveryPort(0)
    {
        peer = socket(AF_INET, SOCK_STREAM, 0);
        auto target = address(port);
        check(connect(peer, reinterpret_cast<sockaddr*>(&target), sizeof(target)) == 0, "Connect raw return");
        nonblocking(peer);
        output = std::move(handshake);
    }
    bool closed = false, confirmed = false;
    ~TestClient() { closeSocket(peer); closeSocket(udp); }
    void update()
    {
        char buffer[65536];
        if (peer == invalidSocket)
        {
            const auto destination = address(discoveryPort);
            const std::string query = "CSF25 DISCOVER";
            sendto(udp, query.data(), static_cast<int>(query.size()), 0, reinterpret_cast<const sockaddr*>(&destination), sizeof(destination));
            sockaddr_in from{}; AddressSize size = sizeof(from);
            const auto n = recvfrom(udp, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&from), &size);
            if (n <= 0) return;
            std::istringstream offer(std::string(buffer, n)); std::string magic, kind; std::uint64_t session; int port;
            check(static_cast<bool>(offer >> magic >> kind >> session >> port), "Read offer");
            peer = socket(AF_INET, SOCK_STREAM, 0); auto target = address(static_cast<std::uint16_t>(port));
            check(connect(peer, reinterpret_cast<sockaddr*>(&target), sizeof(target)) == 0, "Connect raw peer");
            nonblocking(peer); output = "CSF25 JOIN \"Raw peer\" 40 80 120\n";
        }
        if (!output.empty())
        {
            const auto n = send(peer, output.data(), static_cast<int>(output.size()), 0);
            if (n > 0) output.erase(0, n);
        }
        const auto n = recv(peer, buffer, sizeof(buffer), 0);
        if (n > 0) input.append(buffer, n);
        if (!confirmed && input.starts_with("CSF25 SEAT 2 ") && input.find('\n')!=std::string::npos)
        {
            output = "CSF25 PROOF " + lan::proof(input.substr(13,64),"clientjoin") + "\n";
            confirmed = true;
        }
        if (n == 0) closed = true;
#ifdef _WIN32
        if (n < 0 && WSAGetLastError() == WSAECONNRESET) closed = true;
#else
        if (n < 0 && errno == ECONNRESET) closed = true;
#endif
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
            host.update(0); client->update();
            if (done()) return;
            std::this_thread::sleep_for(2ms);
        } while (std::chrono::steady_clock::now() < end);
        throw std::runtime_error("Raw client test timed out: " + host.status());
    };
    wait([&] { return host.players().size() == 2; });
    wait([&] { return client->input.find("CSF25 SEAT 2 ") != std::string::npos; });
    const auto key = client->input.substr(client->input.find("CSF25 SEAT 2 ")+13,64);
    check(lan::validToken(key),"Seat has a private credential");
    check(host.setBoard(board), "Select raw-test board");
    std::uint64_t action = 0;
    const auto send = [&](std::uint64_t match, std::uint64_t revision, std::uint64_t id, board::VertexCoord node, bool upgrade = false) {
        client->input.clear();
        client->output += std::string(upgrade ? "CSF25 UPGRADE_PORT " : "CSF25 PLACE ") + std::to_string(match) + " " + std::to_string(revision) + " "
            + std::to_string(id) + " 0 " + std::to_string(node.x) + " " + std::to_string(node.y) + "\n";
    };
    const auto rejected = [&] {
        const auto before = host.colonyDraft() ? host.colonyDraft()->revision() : 0;
        wait([&] { return client->input.find("CSF25 REJECT") != std::string::npos; });
        check(host.players().size() == 2, "Invalid action preserves connection");
        check((host.colonyDraft() ? host.colonyDraft()->revision() : 0) == before, "Rejection preserves occupancy and turn");
    };
    send(0, 0, ++action, {0, 0}); rejected(); // Before initialization.
    GameSettings tradeSettings; tradeSettings.startingOre=4; tradeSettings.startingFuel=4; tradeSettings.startingGoods=4;
    tradeSettings.startingCarbon=3; tradeSettings.startingFood=2;
    check(host.setSettings(tradeSettings), "Configure raw transaction resources");
    const auto rollsSeven = [](std::uint32_t seed) {
        std::mt19937 rng(seed ^ 0x44494345u); std::uniform_int_distribution<int> die(1,6);
        const int first=die(rng), second=die(rng); return first+second==7;
    };
    std::uint32_t seed = 0;
    while (shuffledDraftOrder({1, 2}, seed).front() != 2 || rollsSeven(seed)) ++seed;
    check(host.startMatch(seed), "Start raw test");
    wait([&] { return client->input.find("CSF25 MATCH ") != std::string::npos; });
    {
        std::istringstream lines(client->input); std::string line; bool inspected = false;
        while (std::getline(lines, line)) if (line.starts_with("CSF25 MATCH "))
        {
            std::istringstream packet(line); std::string magic, kind, payload; std::uint64_t boardId, matchId;
            packet >> magic >> kind >> boardId >> matchId; std::getline(packet >> std::ws, payload);
            const auto received = PublicMatchSetupSerializer::fromJson(payload, board);
            check(received == *host.matchSetup() && received.discovery.records().empty(), "Actual MATCH payload is public baseline");
            check(payload.find("seed") == std::string::npos, "Actual MATCH carries no generation seed");
            for (const auto& sector : received.sectors) check(sector.startingTag.has_value(), "Actual MATCH contains no hidden resolved sector");
            const auto full = generateMatchSetup(board, SectorCatalogLoader::load(catalog), 42);
            for (const auto& sector : full.sectors) if (!sector.startingTag)
            {
                check(payload.find(sector.catalogId) == std::string::npos, "Actual MATCH omits hidden sector identity");
                if (!sector.civilization.empty()) check(payload.find(sector.civilization) == std::string::npos, "Actual MATCH omits hidden civilization");
            }
            inspected = true;
        }
        check(inspected, "Inspected actual initial network message");
    }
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
    check(host.colonyDraft()->phase() == MatchSetupPhase::StartingShips, "Final host upgrade completes setup");
    send(match, 8, ++action, sites[3], true); rejected(); // Finished.

    const auto sendSetup = [&](const char* command, std::uint64_t revision, std::uint64_t actionId, const std::string& values,
                               std::uint64_t matchId = 0) {
        client->input.clear();
        client->output += std::string("CSF25 ") + command + " " + std::to_string(matchId ? matchId : match)
            + " " + std::to_string(revision) + " " + std::to_string(actionId) + " 0" + values + "\n";
    };
    const auto coordinates = [](board::VertexCoord node) { return " " + std::to_string(node.x) + " " + std::to_string(node.y); };
    const auto launch = host.colonyDraft()->legalLaunchSites(2).front();
    sendSetup("BONUS", 8, ++action, " 0"); rejected();
    sendSetup("SKIP_BONUS", 8, ++action, ""); rejected();
    sendSetup("DEPLOY_SHIP", 8, ++action, coordinates(launch) + " 99"); rejected();
    sendSetup("DEPLOY_SHIP", 8, ++action, coordinates(launch) + " -1"); rejected();
    sendSetup("DEPLOY_SHIP", 7, ++action, coordinates(launch) + " 0"); rejected();
    sendSetup("DEPLOY_SHIP", 8, ++action, coordinates(launch) + " 0", match - 1); rejected();
    sendSetup("DEPLOY_SHIP", 8, ++action, coordinates(sites[0]) + " 0"); rejected();
    sendSetup("DEPLOY_SHIP", 8, ++action, " 2147483647 0 0"); rejected();
    sendSetup("DEPLOY_SHIP", 8, ++action, coordinates(board.sectors.front().node) + " 0"); rejected();
    sendSetup("DEPLOY_SHIP", 8, ++action, coordinates(launch) + " 1");
    wait([&] { return host.colonyDraft()->revision() == 9; });
    check(host.colonyDraft()->boardState().findShip(1)->ownerPlayerId == 2, "Connection assigns stable ship ownership");
    sendSetup("DEPLOY_SHIP", 8, action, coordinates(launch) + " 1"); rejected();
    sendSetup("DEPLOY_SHIP", 9, ++action, coordinates(launch) + " 0"); rejected();
    check(host.requestStartingShip(ShipType::Colony, host.colonyDraft()->legalLaunchSites(1).front()), "Host-local ship deployment");
    sendSetup("DEPLOY_SHIP", 10, ++action, coordinates(launch) + " 0"); rejected();
    sendSetup("BONUS", 10, ++action, " 99"); rejected();
    sendSetup("BONUS", 10, ++action, " -1"); rejected();
    sendSetup("BONUS", 9, ++action, " 0"); rejected();
    sendSetup("BONUS", 10, ++action, " 0", match - 1); rejected();
    sendSetup("SKIP_BONUS", 10, ++action, ""); rejected();
    sendSetup("BONUS", 10, ++action, " 0");
    wait([&] { return host.colonyDraft()->revision() == 11; });
    sendSetup("BONUS", 10, action, " 0"); rejected();
    sendSetup("BONUS", 11, ++action, " 0"); rejected();
    client->input.clear();
    check(host.requestStartingBonus(ShipUpgrade::Cannon), "Host completes bonuses and automatic grants");
    wait([&] { return client->input.find("CSF25 HAND ") != std::string::npos; });
    check(host.colonyDraft()->phase() == MatchSetupPhase::ReadyForFirstTurn && host.colonyDraft()->revision() == 13,
        "Final choice and single grant have monotonic revisions");
    std::istringstream packets(client->input); std::string line;
    while (std::getline(packets, line))
    {
        if (!line.starts_with("CSF25 HAND ")) continue;
        std::istringstream packet(line.substr(11));
        std::uint64_t handMatch = 0, revision = 0; int recipient = 0, size = 0; ResourceHand hand{};
        check(static_cast<bool>(packet >> handMatch >> revision >> recipient >> size), "Private packet header");
        for (int& cards : hand) check(static_cast<bool>(packet >> cards), "Private packet counts");
        check(handMatch == match && revision == 13 && recipient == 2 && size == 20
            && hand == *host.colonyDraft()->privateHand(2), "Raw connection receives only its own exact hand");
    }
    sendSetup("BONUS", 13, ++action, " 0"); rejected();
    sendSetup("SKIP_BONUS", 13, ++action, ""); rejected();
    sendSetup("DEPLOY_SHIP", 13, ++action, coordinates(launch) + " 1"); rejected();
    const auto sendTurn = [&](std::uint64_t matchId, std::uint64_t revision, std::uint64_t actionId, int kind, int target = 0) {
        client->input.clear();
        client->output += "CSF25 TURN_ACTION " + std::to_string(matchId) + " " + std::to_string(revision) + " "
            + std::to_string(actionId) + " 0 " + std::to_string(kind) + " " + std::to_string(target) + " 0 0 0 0 0 -1 -1 -1 -1 0 0 0 0 0 -1 -1 -1 0 0\n";
    };
    sendTurn(match + 1, 13, ++action, 0); rejected();
    sendTurn(match, 12, ++action, 0); rejected();
    sendTurn(match, 13, ++action, 0); rejected();
    host.update(.3f);
    wait([&] { return host.colonyDraft()->revision() == 14; });
    const int rolled1 = host.turn()->die1(), rolled2 = host.turn()->die2();
    sendTurn(match, 14, action, 0); rejected(); // Replay, even with a fresh revision.
    sendTurn(match, 13, ++action, 0); rejected(); // Stale revision.
    sendTurn(match, 14, ++action, 0); rejected(); // Already rolled.
    sendTurn(match, 14, ++action, 4); rejected(); // Cannot bypass production/trade.
    check(host.turn()->die1() == rolled1 && host.turn()->die2() == rolled2, "Rejected requests never reroll dice");

    const auto sendTransaction = [&](const TurnRequest& request, std::uint64_t revision, std::uint64_t actionId, std::uint64_t matchOverride = 0) {
        client->input.clear(); std::ostringstream packet;
        packet << "CSF25 TURN_ACTION " << (matchOverride ? matchOverride : match) << ' ' << revision << ' ' << actionId << " 0 ";
        writeTurnRequest(packet,request); client->output += packet.str() + "\n";
    };
    check(host.turn()->phase()==TurnPhase::TradeAndBuild,"Raw transaction phase");
    const auto beforeCards=host.colonyDraft()->revision();
    TurnRequest noClaim{TurnAction::ClaimFriendshipCard}; noClaim.friendshipCard=FriendshipCardId::ScientistBoosters;
    sendTransaction(noClaim,beforeCards,++action); rejected();
    sendTransaction({TurnAction::BuyFame},beforeCards,++action); rejected();
    TurnRequest noHelp{TurnAction::HelpingHand}; noHelp.helpingTargets={1};
    sendTransaction(noHelp,beforeCards,++action); rejected();
    TurnRequest noRelief{TurnAction::ChooseRelief}; noRelief.reliefResource=ResourceCard::Ore;
    sendTransaction(noRelief,beforeCards,++action); rejected();
    sendTransaction(noClaim,beforeCards-1,++action); rejected();
    sendTransaction(noClaim,beforeCards,action); rejected();
    check(host.colonyDraft()->revision()==beforeCards,"Unauthorized, stale and replayed card actions change nothing");

    const auto report=host.turn()->report();
    TurnRequest portRequest{TurnAction::BuildSpaceport};
    for (const auto& [node, settlement] : host.colonyDraft()->boardState().settlements())
        if (settlement.ownerPlayerId==2 && settlement.type==SettlementType::Colony) portRequest.spaceportBuild=SpaceportBuildRequest{node};
    check(portRequest.spaceportBuild.has_value(),"Raw peer owns a colony");
    sendTransaction(portRequest,beforeCards-1,++action); rejected();
    sendTransaction(portRequest,beforeCards,++action,match+1); rejected();
    sendTransaction(portRequest,beforeCards,++action);
    wait([&] { return host.colonyDraft()->revision()==beforeCards+1; });
    sendTransaction(portRequest,beforeCards+1,action); rejected();
    sendTransaction(portRequest,beforeCards+1,++action); rejected();
    check(host.colonyDraft()->boardState().spaceportCount(2)==2 && host.turn()->transactionCount()==1,
        "Socket-derived Spaceport owner, stale and replayed requests rejected");
    TurnRequest trade{TurnAction::TradeWithSupply}; trade.trade=SupplyTrade{ResourceCard::Ore,ResourceCard::Food};
    TurnRequest buy{TurnAction::BuyMothershipUpgrade}; buy.upgrade=ShipUpgrade::Booster;
    check(!host.requestTurnAction(buy),"Host-local wrong actor rejected through controller");
    auto revision=host.colonyDraft()->revision();
    sendTransaction(trade,revision,++action); wait([&] { return host.colonyDraft()->revision()==revision+1; });
    revision=host.colonyDraft()->revision(); const int boosters=host.colonyDraft()->players().at(2).equipment[0];
    sendTransaction(buy,revision,++action); wait([&] { return host.colonyDraft()->revision()==revision+1; });
    check(host.colonyDraft()->players().at(2).equipment[0]==boosters+1,"Raw client buys one booster");
    sendTransaction(buy,host.colonyDraft()->revision(),action); rejected();
    sendTransaction(buy,revision,++action); rejected();
    check(host.colonyDraft()->players().at(2).equipment[0]==boosters+1,"Replay and stale purchases cannot duplicate equipment");
    trade.trade=SupplyTrade{ResourceCard::Goods,ResourceCard::Carbon}; revision=host.colonyDraft()->revision();
    sendTransaction(trade,revision,++action); wait([&] { return host.colonyDraft()->revision()==revision+1; });
    check(host.turn()->report()==report,"Wire transactions preserve production report");
    TurnRequest ship{TurnAction::BuildShip};
    ship.shipBuild=ShipBuildRequest{ShipType::Trade,host.colonyDraft()->constructionSites(2).front()};
    auto invalidShip=ship; invalidShip.shipBuild->launchNode={123456,123456};
    sendTransaction(invalidShip,host.colonyDraft()->revision(),++action); rejected();
    const auto oldShips=host.colonyDraft()->boardState().ships();
    const auto shipRevision=host.colonyDraft()->revision();
    const auto newId=host.colonyDraft()->boardState().nextShipId();
    sendTransaction(ship,shipRevision,++action);
    wait([&] { return host.colonyDraft()->revision()==shipRevision+1; });
    check(host.colonyDraft()->boardState().findShip(newId)->ownerPlayerId==2,"Socket identity owns constructed ship");
    sendTransaction(ship,host.colonyDraft()->revision(),action); rejected();
    sendTransaction(ship,shipRevision,++action); rejected();
    sendTransaction(ship,host.colonyDraft()->revision(),++action); rejected();
    check(host.colonyDraft()->boardState().ships().size()==oldShips.size()+1,"Replayed, stale and occupied requests create no extra ships");
    // The socket is Pilot 1. The host-local user may consent but cannot finalize.
    TurnRequest direct{TurnAction::ProposePlayerTrade};
    direct.playerTrade = PlayerTradeRequest{0, 0, 0, {{0,1}, {1}}};
    revision = host.colonyDraft()->revision();
    sendTransaction(direct,revision,++action,match+1); rejected();
    sendTransaction(direct,revision-1,++action); rejected();
    TurnRequest unknown{TurnAction::AcceptPlayerTrade};
    unknown.playerTrade = PlayerTradeRequest{6, revision, revision, {}, revision};
    sendTransaction(unknown,revision,++action); rejected();
    sendTransaction(direct,revision,++action);
    wait([&] { return host.turn()->pendingTrade().has_value(); });
    const auto open = *host.turn()->pendingTrade();
    TurnRequest accept{TurnAction::AcceptPlayerTrade};
    accept.playerTrade = open.intent(1);
    sendTransaction(accept,open.version,++action); rejected(); // Cannot consent on behalf of host.
    const auto bank = host.turn()->supply();
    const auto beforeTrade = *host.colonyDraft()->privateHand(2);
    check(host.requestTurnAction(accept) && !host.requestTurnAction(accept), "Exactly one host-local consent");
    revision = host.colonyDraft()->revision();
    TurnRequest finalize{TurnAction::FinalizePlayerTrade};
    finalize.playerTrade = accept.playerTrade;
    sendTransaction(finalize,revision,++action); rejected(); // Obsolete response version.
    finalize.playerTrade->responseVersion = revision;
    finalize.playerTrade->version = revision;
    sendTransaction(finalize,revision,++action); rejected(); // Obsolete terms version.
    finalize.playerTrade->version = open.version;
    --finalize.playerTrade->tradeId;
    sendTransaction(finalize,revision,++action); rejected();
    finalize.playerTrade->tradeId = open.tradeId;
    check(!host.requestTurnAction(finalize), "Partner cannot finalize");
    sendTransaction(finalize,revision,action); rejected();
    sendTransaction(finalize,revision,++action);
    wait([&] { return host.colonyDraft()->revision() == revision+1; });
    sendTransaction(finalize,revision+1,action); rejected();
    sendTransaction(finalize,revision+1,++action); rejected();
    check(!host.turn()->pendingTrade() && host.turn()->playerTradeCount() == 1 && bank == host.turn()->supply()
        && *host.colonyDraft()->privateHand(2) == PlayerTradeRules::after(beforeTrade, {0,1}, {1}),
        "Sender-authenticated direct trade commits once after Spaceport and ship");
    // A subsequent accepted action verifies synchronization after replay rejections.
    client->input.clear();
    trade.trade=SupplyTrade{ResourceCard::Goods,ResourceCard::Fuel};
    revision=host.colonyDraft()->revision();
    if (host.colonyDraft()->privateHand(2)->at(4)>=2)
    {
        sendTransaction(trade,revision,++action); wait([&] { return host.colonyDraft()->revision()==revision+1; });
    }
    else
    {
        sendTurn(match,revision,++action,3); wait([&] { return host.colonyDraft()->revision()==revision+1; });
    }
    wait([&] { return client->input.find("CSF25 HAND " + std::to_string(match) + " " + std::to_string(host.colonyDraft()->revision()) + " 2 ")!=std::string::npos; });
    std::istringstream updates(client->input); bool matchedHand=false;
    while (std::getline(updates,line))
    {
        if (!line.starts_with("CSF25 HAND ")) continue;
        std::istringstream packet(line.substr(11)); std::uint64_t m=0,r=0; int recipient=0,size=0; ResourceHand hand{};
        packet >> m >> r >> recipient >> size; for(int& n:hand) packet >> n;
        check(recipient==2,"Transactions never send another owner's hand");
        if (r==host.colonyDraft()->revision()) { matchedHand=true; check(hand==*host.colonyDraft()->privateHand(2),"Transaction hand matches authoritative hand"); }
    }
    check(matchedHand,"Latest transaction delivered private hand");
    if(host.turn()->phase()==TurnPhase::TradeAndBuild)
    {
        revision=host.colonyDraft()->revision(); sendTransaction({TurnAction::FinishTradeAndBuild},revision,++action);
        wait([&] { return host.colonyDraft()->revision()==revision+1; });
    }
    TurnRequest movement{TurnAction::MoveShip}; movement.shipMove=ShipMoveRequest{newId,{{99999,99999}}};
    sendTransaction(movement,host.colonyDraft()->revision(),++action); rejected(); // Before shake.
    revision=host.colonyDraft()->revision(); sendTransaction({TurnAction::ShakeMothership},revision,++action); rejected();
    host.update(.3f);
    wait([&] { return host.colonyDraft()->revision()==revision+1; });
    while(host.turn()->encounter().active())
    {
        sendTransaction(movement,host.colonyDraft()->revision(),++action); rejected();
        revision=host.colonyDraft()->revision();
        const auto request=encounterTestRequest(*host.turn(),*host.colonyDraft());
        if(host.turn()->automaticAction(*host.colonyDraft())) host.update(4);
        else if(host.turn()->decisionPlayer()==host.localPlayerId()) check(host.requestTurnAction(request),"Host global decision");
        else {
            auto stale=request; ++stale.encounterChoice->encounter;
            sendTransaction(stale,revision,++action); rejected();
            sendTransaction(request,revision-1,++action); rejected();
            sendTransaction(request,revision,++action,match+1); rejected();
            auto malformed=request;malformed.encounterChoice->cards[0]=28;
            sendTransaction(malformed,revision,++action); rejected();
            check(host.colonyDraft()->revision()==revision,"Rejected encounter packets do not mutate state");
            sendTransaction(request,revision,++action);
        }
        wait([&] { return host.colonyDraft()->revision()==revision+1; });
    }
    const board::BoardTopology movementTopology(*host.selectedBoard()); const FlightRules movementRules(movementTopology,*host.matchSetup());
    const auto movingShip=*host.colonyDraft()->boardState().findShip(newId);
    bool foundRoute=false;
    for(auto node:movementRules.nextSteps(movingShip.position))
        if(movementRules.destinationRejection(movingShip,node,*host.colonyDraft()).empty()&&!movementRules.colonySite(node))
        { movement.shipMove->path={node}; foundRoute=true; break; }
    check(foundRoute,"Raw move has an actual displaced destination");
    check(!host.requestTurnAction(movement),"Wrong socket/player cannot move another owner's ship");
    revision=host.colonyDraft()->revision();
    sendTransaction(movement,revision-1,++action); rejected();
    sendTransaction(movement,revision,++action,match+1); rejected();
    auto impossible=movement; impossible.shipMove->path={{99999,99999}};
    sendTransaction(impossible,revision,++action); rejected();
    sendTransaction(movement,revision,++action); wait([&] { return host.colonyDraft()->revision()==revision+1; });
    check(host.colonyDraft()->boardState().findShip(newId)->position==movement.shipMove->path.back(),"Host applies complete route endpoint");
    sendTransaction(movement,host.colonyDraft()->revision(),action); rejected(); // Duplicate action ID.
    sendTransaction(movement,revision,++action); rejected(); // Stale action revision.
    sendTransaction(movement,host.colonyDraft()->revision(),++action); rejected(); // Second route.
    check(host.turn()->flight().moves.size()==1,"Only one movement accepted after replay attempts");
    TurnRequest founding{TurnAction::FoundColony}; founding.foundingShip = newId;
    const auto foundingRevision = host.colonyDraft()->revision();
    sendTransaction(founding, foundingRevision - 1, ++action); rejected();
    sendTransaction(founding, foundingRevision, ++action, match + 1); rejected();
    sendTransaction(founding, foundingRevision, action); rejected(); // Replayed action ID.
    sendTransaction(founding, foundingRevision, ++action); rejected(); // Not a colony site.
    founding.foundingShip = 999;
    sendTransaction(founding, foundingRevision, ++action); rejected();
    check(host.colonyDraft()->revision() == foundingRevision && host.colonyDraft()->boardState().findShip(newId),
        "Malformed, stale, replayed and wrong-match founding requests preserve the ship");

    client.reset();
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (!host.pausedFor() && std::chrono::steady_clock::now() < end)
    { host.update(); std::this_thread::sleep_for(2ms); }
    check(host.pausedFor()==2 && host.colonyDraft()->revision()==foundingRevision, "Disconnect freezes completed draft");
    const auto nonce = lan::randomToken();
    const auto resume = "CSF25 RESUME 2 " + nonce + "\n";
    const auto challenge = [&] {
        client = std::make_unique<TestClient>(host.listeningPort(),resume);
        wait([&]{ return client->input.find('\n') != std::string::npos; });
        std::istringstream response(client->input);
        std::string magic, kind, salt, proof;
        check(bool(response>>magic>>kind>>salt>>proof) && kind=="CHALLENGE" && lan::validToken(salt)
            && lan::matches(lan::proof(key,"host"+nonce+salt),proof),"Host proves possession");
        return "CSF25 PROOF " + lan::proof(key,"client"+nonce+salt) + "\n";
    };
    const auto denied = [&] {
        wait([&]{return client->closed;});
        check(host.pausedFor()==2 && client->input.find("HAND")==std::string::npos
            && client->input.find("BOARD")==std::string::npos, "No match data before authentication");
    };
    client = std::make_unique<TestClient>(host.listeningPort(),"CSF25 JOIN \"Raw peer\" 40 80 120\n");
    denied();
    const auto oldProof = challenge();
    client->output = "CSF25 PROOF " + lan::randomToken() + "\n";
    denied();
    const auto newProof = challenge();
    check(oldProof!=newProof,"Each socket has a fresh challenge");
    client->output = oldProof;
    denied();
    const auto valid = challenge();
    client->output = valid;
    wait([&]{return client->input.find("CSF25 HAND ")!=std::string::npos;});
    check(!host.pausedFor() && host.players().size()==2 && host.colonyDraft()->revision()==foundingRevision,
        "Correct proof restores exactly one existing seat");
    TestClient duplicate(host.listeningPort(),resume);
    wait([&]{ duplicate.update(); return duplicate.closed; });
    check(host.connected(2) && duplicate.input.empty(),"Active connection cannot be displaced");
    sendTransaction({TurnAction::FinishFlight},foundingRevision,++action);
    rejected(); // A stale pre-disconnection epoch cannot finish this Flight.
    check(client->input.find("Connection status changed")!=std::string::npos,"Reject stale epoch");
    client.reset();
    const auto pausedDeadline = std::chrono::steady_clock::now()+5s;
    while (!host.pausedFor() && std::chrono::steady_clock::now()<pausedDeadline) host.update(0);
    check(host.returnToLobby(), "Host ends paused match");
    client = std::make_unique<TestClient>(port);
    wait([&] { return host.players().size() == 2; });
    check(host.startMatch(seed), "Restart raw match");
    check(host.matchId() > match && host.colonyDraft()->revision() == 0, "New match identity and empty board");
    sendTurn(match, 0, ++action, 0); rejected();
    check(!host.turn(), "Restart clears trade history and pending consent");
    sendTransaction(finalize, 0, ++action, match); rejected();
    sendTransaction(founding, 0, ++action, match); rejected(); // Previous match's founding request.
    sendTransaction(movement,0,++action); rejected(); // Old match movement cannot touch restarted setup.
    send(match, 0, ++action, sites[0]); rejected(); // Old match, even with valid action/turn/site.
    send(match, 0, ++action, sites[0], true); rejected(); // Old upgrade request after restart.
    sendSetup("DEPLOY_SHIP", 0, ++action, coordinates(launch) + " 0", match); rejected();
    sendSetup("BONUS", 0, ++action, " 0", match); rejected();
    sendSetup("SKIP_BONUS", 0, ++action, "", match); rejected();
    check(host.colonyDraft()->boardState().ships().empty() && !host.colonyDraft()->privateHand(1)
        && host.colonyDraft()->bonusPool() == std::array<int, 3>{2, 1, 1}, "Restart clears ships, private hands and bonuses");
    send(host.matchId(), 0, ++action, sites[0]); wait([&] { return host.colonyDraft()->revision() == 1; });
    client.reset();
    const auto departure = std::chrono::steady_clock::now() + 5s;
    while (!host.pausedFor() && std::chrono::steady_clock::now() < departure)
    { host.update(); std::this_thread::sleep_for(2ms); }
    check(host.pausedFor()==2 && host.colonyDraft()->revision()==1 && !host.skipPlayerTurn(),
        "Departure during draft retains occupancy and prohibits skipping");
}
}

int main(int argc, char** argv)
{
    try
    {
        check(argc == 3, "Supply board and catalog paths");
        const auto board = board::BoardSerializer::load(argv[1]);
        const auto setup = generateMatchSetup(board, SectorCatalogLoader::load(argv[2]), 987654321);
        const auto publicSetup = publicMatchSetup(setup, DiscoveryState(board));
        const auto payload = PublicMatchSetupSerializer::toJson(publicSetup, board);
        const auto plan = calculateStartingPlacementPlan(board, GameSettings{}, 2);
        StartingColonyDraft draft(board, plan, {2, 1});
        std::ostringstream initial;
        draft.write(initial);
        const auto draftMessage = "CSF25 DRAFT 1 " + initial.str() + "\n";
        const auto matchOnly = "CSF25 MATCH 1 1 " + payload + "\n";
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
        invalid("CSF21 KEEP\n");
        invalid("CSF20 KEEP\n"); // An older build cannot silently join this session.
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
        invalid(matchOnly + "CSF25 DRAFT 1 0 0 1 0 2 1 1 3 0\n" + state(true, 1)); // Duplicate owner IDs.
        invalid(matchOnly + "CSF25 DRAFT 1 0 0 1 0 2 1 2 4 0\n" + state(true, 1)); // Wrong rounds.
        invalid(matchOnly + draftMessage + draftMessage); // Duplicate pending draft.
        invalid("CSF25 MATCH 2 1 " + payload + "\n" + state(true, 1)); // Wrong board revision.
        invalid("CSF25 MATCH 1 0 " + payload + "\n"); // Invalid setup revision.
        invalid("CSF25 MATCH 1 -1 " + payload + "\n"); // Unsigned parsing must reject negative text.
        invalid(match + state(true, 2)); // State/setup revisions disagree.
        invalid(match + state(false, 0)); // Pending setup cannot silently join a lobby state.
        invalid(match + match); // Duplicate pending setup.
        invalid("CSF25 MATCH 1 1 " + payload.substr(0, payload.size() / 2) + "\n");
        invalid("CSF25 MATCH 1 1 " + std::string(MatchSetupSerializer::maxBytes + 1, 'x') + "\n");
        // Valid JSON with incomplete sector content, bypassing host-side serialization checks.
        const std::string empty = "{\"version\":1,\"seed\":1,\"catalogId\":\"test\",\"sectors\":[]}";
        invalid("CSF25 MATCH 1 1 " + empty + "\n" + state(true, 1));

        auto colonies = draft;
        std::string setupError;
        for (int i = 0; i < plan.totalPlacements; ++i)
            check(colonies.place(colonies.activePlayer(), plan.sites[i], setupError), "Prepare full colony snapshot");
        auto onePort = colonies;
        check(onePort.upgradeStartingSpaceport(2, plan.sites[0], setupError), "Prepare first spaceport snapshot");
        auto allPorts = onePort;
        check(allPorts.upgradeStartingSpaceport(1, plan.sites[1], setupError), "Prepare finished snapshot");
        const auto message = [](const std::string& data) { return "CSF25 DRAFT 1 " + data + "\n"; };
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

        auto allShips = allPorts;
        for (int id : allShips.order())
            check(allShips.deployStartingShip(id, id == 1 ? ShipType::Colony : ShipType::Trade,
                allShips.legalLaunchSites(id).front(), setupError), "Prepare ships snapshot");
        auto allBonuses = allShips;
        for (int id : allBonuses.order()) check(allBonuses.chooseStartingBonus(id, ShipUpgrade::Booster, setupError), "Prepare bonuses");
        auto ready = allBonuses;
        HostResourceReserve reserve(2, 123);
        check(ready.dealStartingResources(reserve, setupError), "Prepare ready and private hand");
        const auto handMessage = [&](const ResourceHand& hand, int recipient = 2, int revision = 13, int matchId = 1, int size = 3, ResourceHand draw = {}) {
            std::ostringstream out; out << "CSF25 HAND " << matchId << ' ' << revision << ' ' << recipient << ' ' << size;
            for (int cards : hand) out << ' ' << cards;
            for (int cards : draw) out << ' ' << cards;
            return out.str() + " 0\n";
        };
        const int shipCountField = 9 + 4 * plan.totalPlacements;
        const int shipField = shipCountField + 1;
        const int bonusField = shipField + 18 + 1; // Nine fields/ship plus next identity.
        const int grantField = bonusField + 3;
        const int poolField = grantField + 2;
        invalid(starting + message(changeFields(snapshot(allShips), {{1, "1"}}))); // Ships before ship phase.
        invalid(starting + message(changeFields(snapshot(allShips), {{shipField, "0"}}))); // Zero ID.
        invalid(starting + message(changeFields(snapshot(allShips), {{shipField + 9, "1"}}))); // Repeated ID.
        invalid(starting + message(changeFields(snapshot(allShips), {{shipField + 10, "2"}}))); // Second ship owned by first player.
        invalid(starting + message(changeFields(snapshot(allShips), {{shipField + 2, "7"}}))); // Invalid type.
        invalid(starting + message(changeFields(snapshot(allShips), {{shipField + 3, "2147483647"}})));
        invalid(starting + message(changeFields(snapshot(allShips), {{shipField + 3, std::to_string(plan.sites[0].x)},
            {shipField + 4, std::to_string(plan.sites[0].y)}}))); // Ship on settlement.
        invalid(starting + message(changeFields(snapshot(allShips), {{shipField + 12, std::to_string(allShips.boardState().findShip(1)->position.x)},
            {shipField + 13, std::to_string(allShips.boardState().findShip(1)->position.y)}}))); // Duplicate occupancy.
        invalid(starting + message(changeFields(snapshot(allBonuses), {{bonusField + 1, "1"}}))); // Illegal skip.
        invalid(starting + message(changeFields(snapshot(ready), {{poolField, "2"}}))); // Invented bonus pool.
        invalid(starting + message(changeFields(snapshot(ready), {{poolField + 3, "7"}}))); // Over-cap equipment.
        invalid(starting + message(changeFields(snapshot(ready), {{poolField + 6, "6"}}))); // Repeated resource grant.
        invalid(starting + message(changeFields(snapshot(ready), {{poolField + 7, "3"}}))); // Wrong base fame.
        invalid(starting + message(changeFields(snapshot(ready), {{grantField, "2"}}))); // Repeated grant flag.
        invalid(starting + message(changeFields(snapshot(ready), {{grantField + 1, "1"}}))); // Wrong first player.
        invalid(starting + message(snapshot(ready) + " Ore Fuel Goods")); // Private identities in public data.
        invalid(starting + handMessage(*ready.privateHand(2))); // Hand without public ready state.
        auto changedShip = changeFields(snapshot(allShips), {{shipField + 2, "0"}});
        invalid(starting + message(snapshot(allShips)) + message(changedShip)); // Valid type, rewritten accepted ship.
        auto changedBonus = allShips;
        check(changedBonus.chooseStartingBonus(2, ShipUpgrade::Cannon, setupError)
            && changedBonus.chooseStartingBonus(1, ShipUpgrade::Booster, setupError), "Prepare alternate valid bonuses");
        invalid(starting + message(snapshot(allBonuses)) + message(snapshot(changedBonus))); // Rewrite accepted bonus.
        MatchTurnController initialTurn(ready, 42, reserve.supply());
        std::ostringstream turnWire; initialTurn.write(turnWire);
        const auto turnMessage = "CSF25 TURN 1 13 " + turnWire.str() + "\n";
        const auto viewMessage = "CSF25 VIEW 1 13 " + payload + "\n";
        const auto readyView = starting + message(snapshot(ready)) + viewMessage;
        const auto publicReady = readyView + turnMessage;
        invalid(starting + message(snapshot(ready)) + turnMessage + handMessage(*ready.privateHand(2))); // Missing VIEW.
        invalid(starting + message(snapshot(ready)) + turnMessage + viewMessage); // Late, unvalidated VIEW.
        invalid(starting + message(snapshot(ready)) + "CSF25 VIEW 1 12 " + payload + "\n");
        invalid(publicReady + turnMessage); // Never overwrite staged TURN.
        invalid(readyView + "CSF25 TURN 1 13 " + changeFields(turnWire.str(),{{4,"7"}}) + "\n");
        invalid(readyView + "CSF25 TURN 1 13 " + changeFields(turnWire.str(),{{0,"2"}}) + "\n");
        invalid(readyView + "CSF25 TURN 1 13 " + changeFields(turnWire.str(),{{8,"29"}}) + "\n");
        invalid(readyView + "CSF25 TURN 1 13 "
            + changeFields(turnWire.str(),{{8,"20"},{9,"20"},{10,"20"},{11,"20"},{12,"20"}}) + "\n"); // Public supply plus hands exceeds inventory.
        auto impossibleSupply = turnWire.str();
        const auto& ownHand=*ready.privateHand(2);
        const int heldType=static_cast<int>(std::find_if(ownHand.begin(),ownHand.end(),[](int n) { return n>0; })-ownHand.begin());
        impossibleSupply=changeFields(impossibleSupply,{{8+heldType,"20"}});
        invalid(readyView + "CSF25 TURN 1 13 " + impossibleSupply + "\n" + handMessage(ownHand));
        invalid(publicReady + handMessage(*ready.privateHand(2), 1));
        invalid(publicReady + handMessage(*ready.privateHand(2), 2, 12));
        invalid(publicReady + handMessage(*ready.privateHand(2), 2, 13, 2));
        invalid(publicReady + handMessage(*ready.privateHand(2), 2, 13, 1, 4));
        auto badHand = *ready.privateHand(2); ++badHand[0];
        invalid(publicReady + handMessage(badHand));
        badHand = *ready.privateHand(2); badHand[0] = -1;
        invalid(publicReady + handMessage(badHand));
        invalid(publicReady + "CSF25 HAND 1 13 2 3 1 1\n");
        invalid(publicReady + message(snapshot(allShips))); // Regression while waiting on private hand.
        {
            // Recover a later turn without receiving the intermediate roll/phase snapshots.
            auto later = ready; auto inventory = reserve; auto turns = initialTurn; std::string error;
            check(turns.apply(TurnAction::Roll,turns.pilot1(),0,{},later,inventory,board::BoardTopology(board),setup,error), "Prepare later roll");
            if (turns.step()==ProductionStep::Steal)
                check(turns.apply(TurnAction::Steal,turns.pilot1(),1,{},later,inventory,board::BoardTopology(board),setup,error), "Prepare later theft");
            const auto productionState=later; const auto productionTurn=turns;
            // Skip two complete negotiations, including the response and finalization.
            PlayerTradeTerms swap;
            for (int i=0; i<5; ++i) for (int j=0; j<5; ++j)
                if (i != j && later.privateHand(2)->at(i) && later.privateHand(1)->at(j))
                {
                    swap = {};
                    swap.offeredByActive[i] = swap.requestedFromPartner[j] = 1;
                }
            const auto applyTrade = [&](TurnAction action, int sender) {
                TurnRequest request{action};
                if (action == TurnAction::ProposePlayerTrade) request.playerTrade = PlayerTradeRequest{0, 0, 0, swap};
                else request.playerTrade = turns.pendingTrade()->intent(1);
                check(turns.apply(request, sender, later, inventory, board::BoardTopology(board), setup, error), "Prepare skipped negotiation");
            };
            for (int i=0; i<2; ++i)
            {
                applyTrade(TurnAction::ProposePlayerTrade, 2);
                applyTrade(TurnAction::AcceptPlayerTrade, 1);
                applyTrade(TurnAction::FinalizePlayerTrade, 2);
                std::swap(swap.offeredByActive, swap.requestedFromPartner);
            }
            const auto traded = later;
            const auto agreed = turns;
            for (int i=0;i<3;++i)
            {
                const auto upgrade=static_cast<ShipUpgrade>(i);
                while (upgradePurchaseRejection(upgrade,*later.privateHand(turns.pilot1()),later.players().at(turns.pilot1())).empty())
                {
                    TurnRequest request{TurnAction::BuyMothershipUpgrade}; request.upgrade=upgrade;
                    check(turns.apply(request,turns.pilot1(),later,inventory,board::BoardTopology(board),setup,error),"Prepare skipped purchase");
                }
            }
            for (int i=0;i<5;++i)
            {
                const SupplyTrade choice{static_cast<ResourceCard>(i),static_cast<ResourceCard>((i+1)%5)};
                while (supplyTradeRejection(choice,*later.privateHand(turns.pilot1()),inventory.supply()).empty())
                {
                    TurnRequest request{TurnAction::TradeWithSupply}; request.trade=choice;
                    check(turns.apply(request,turns.pilot1(),later,inventory,board::BoardTopology(board),setup,error),"Prepare skipped trade");
                }
            }
            check(turns.transactionCount()>2,"Recovery fixture includes paid transactions");
            DiscoveryState recoveryDiscovery(board);
            const auto completeMessage = [&](const StartingColonyDraft& state,const MatchTurnController& turn,bool includeHand) {
                std::ostringstream out; out << message(snapshot(state));
                out << "CSF25 VIEW 1 " << state.revision() << ' '
                    << PublicMatchSetupSerializer::toJson(publicMatchSetup(setup, recoveryDiscovery), board) << '\n';
                out << "CSF25 TURN 1 " << state.revision() << ' '; turn.write(out); out << '\n';
                if(includeHand) out << handMessage(*state.privateHand(2),2,static_cast<int>(state.revision()),1,state.players().at(2).resourceCount,state.privateReserveDraw(2));
                return out.str();
            };
            {
                // Hold back only HAND at the first seven. The public roll,
                // transfer, awards and recipient hand must publish atomically.
                std::uint32_t seed=0;
                for (;;++seed)
                {
                    std::mt19937 dice(seed ^ 0x44494345u);
                    std::uniform_int_distribution<int> die(1,6);
                    if (die(dice)+die(dice)==7) break;
                }
                auto theft=ready;
                auto deck=reserve;
                MatchTurnController seven(theft,seed,deck.supply());
                TestHost host(port);
                LanLobby recipient(port,"catalog-deliberately-absent.json");
                recipient.begin();
                host.output=boardMessage(board)+state(false,0)+publicReady+handMessage(*ready.privateHand(2));
                const board::BoardTopology topology(board);
                check(seven.apply(TurnAction::Roll,2,0,{},theft,deck,topology,setup,error) &&
                      seven.step()==ProductionStep::Steal,"First seven goes directly to theft with three starting cards");
                host.output+=completeMessage(theft,seven,true);
                pump(recipient,host,[&] { return recipient.turn() && recipient.turn()->step()==ProductionStep::Steal; });
                check(seven.apply(TurnAction::Steal,2,1,{},theft,deck,topology,setup,error),"Resolve first seven");
                host.output+=completeMessage(theft,seven,false);
                settle(recipient,host);
                check(recipient.turn()->step()==ProductionStep::Steal && *recipient.colonyDraft()->privateHand(2)==ownHand,
                      "Delayed theft HAND cannot publish a partial transfer");
                host.output+=handMessage(*theft.privateHand(2),2,int(theft.revision()),1,theft.players().at(2).resourceCount,theft.privateReserveDraw(2));
                pump(recipient,host,[&] { return recipient.colonyDraft()->revision()==theft.revision(); });
                host.output+=completeMessage(theft,seven,true);
                settle(recipient,host);
                check(recipient.state()==LanLobby::State::Joined && recipient.colonyDraft()->revision()==theft.revision()
                      && *recipient.colonyDraft()->privateHand(2)==*theft.privateHand(2)
                      && recipient.colonyDraft()->privateReserveDraw(2)==theft.privateReserveDraw(2)
                      && !recipient.colonyDraft()->privateHand(1),"Duplicate completed theft preserves only recipient's cards");
                recipient.leave();
            }
            {
                // Use a separate action sequence for the racing request. Later
                // setup fixtures exercise their own connection's first action.
                LanLobby racingClient(port, "catalog-deliberately-absent.json");
                TestHost host(port); racingClient.begin();
                host.output=boardMessage(board)+state(false,0)+publicReady+handMessage(*ready.privateHand(2))
                    +completeMessage(productionState,productionTurn,true);
                pump(racingClient,host,[&] { return racingClient.turn() && racingClient.turn()->phase()==TurnPhase::TradeAndBuild; });
                TurnRequest racing{TurnAction::ProposePlayerTrade};
                racing.playerTrade = PlayerTradeRequest{0, 0, 0, swap};
                check(racingClient.requestTurnAction(racing), "Queue competing proposal before next snapshot");
                host.output+=completeMessage(traded,agreed,false); settle(racingClient,host);
                check(!racingClient.turn()->playerTradeCount(), "Trade commits wait for private HAND");
                host.output+=handMessage(*traded.privateHand(2),2,static_cast<int>(traded.revision()),1,traded.players().at(2).resourceCount,traded.privateReserveDraw(2));
                pump(racingClient,host,[&] { return racingClient.colonyDraft()->revision()==traded.revision(); });
                check(racingClient.turn()->playerTradeCount()==2 && racingClient.turn()->recentTrades()==agreed.recentTrades()
                    && !racingClient.colonyDraft()->privateHand(1), "Skipped exchanges recover exact public history privately");
                check(racingClient.placementPending() && !racingClient.requestTurnAction(racing), "Unrelated HAND cannot acknowledge our request");
                const auto header = host.input.find("CSF25 TURN_ACTION ");
                check(header != std::string::npos, "Competing request reached host");
                std::istringstream request(host.input.substr(header));
                std::string prefix, verb;
                std::uint64_t matchId, expected, sequence;
                check(bool(request >> prefix >> verb >> matchId >> expected >> sequence), "Read competing action ID");
                host.output += "CSF25 REJECT 1 " + std::to_string(sequence) + " \"Stale offer\"\n";
                pump(racingClient,host,[&] { return !racingClient.placementPending(); });
                check(racingClient.placementError() == "Stale offer", "Only matching rejection ends pending state");
                host.output+=completeMessage(later,turns,false); settle(racingClient,host);
                check(racingClient.colonyDraft()->players()==productionState.players() && racingClient.turn()->supply()==productionTurn.supply()
                    && *racingClient.colonyDraft()->privateHand(2)==*productionState.privateHand(2),"Purchase public state waits for recipient hand");
                host.output+=handMessage(*later.privateHand(2),2,static_cast<int>(later.revision()),1,later.players().at(2).resourceCount,later.privateReserveDraw(2));
                pump(racingClient,host,[&] { return racingClient.colonyDraft()->revision()==later.revision(); });
                check(racingClient.colonyDraft()->players()==later.players() && racingClient.turn()->supply()==turns.supply()
                    && racingClient.turn()->report()==productionTurn.report() && !racingClient.colonyDraft()->privateHand(1),"Skipped paid snapshots recover equipment, supply and privacy");
                racingClient.leave();
            }
            check(turns.apply(TurnAction::FinishTradeAndBuild,turns.pilot1(),0,{},later,inventory,board::BoardTopology(board),setup,error)
                && turns.apply(TurnAction::ShakeMothership,turns.pilot1(),0,{},later,inventory,board::BoardTopology(board),setup,error), "Prepare skipped phases");
            resolveTestEncounter(turns,later,inventory,board::BoardTopology(board),setup);
            const board::BoardTopology flightTopology(board); const FlightRules flightRules(flightTopology,setup);
            bool moved=false;
            for(const auto& [shipId,ship]:later.boardState().ships()) if(ship.ownerPlayerId==turns.pilot1())
            {
                for(auto node:flightRules.nextSteps(ship.position))
                    if(flightRules.destinationRejection(ship,node,later).empty()&&!flightRules.colonySite(node))
                    {
                        TurnRequest movement{TurnAction::MoveShip}; movement.shipMove=ShipMoveRequest{shipId,{node}};
                        check(turns.applyDiscovery(movement,turns.pilot1(),later,inventory,flightTopology,setup,recoveryDiscovery,error),"Prepare skipped movement");
                        moved=true; break;
                    }
                if(moved) break;
            }
            check(moved,"Recovery includes actual displacement");
            {
                TestHost host(port); client.begin();
                host.output=boardMessage(board)+state(false,0)+publicReady+handMessage(*ready.privateHand(2))
                    +completeMessage(productionState,productionTurn,true);
                pump(client,host,[&] { return client.turn()&&client.turn()->phase()==TurnPhase::TradeAndBuild; });
                host.output+=completeMessage(later,turns,false); settle(client,host);
                check(client.colonyDraft()->boardState()==productionState.boardState(),"Movement stays staged until matching hand");
                host.output+=handMessage(*later.privateHand(2),2,static_cast<int>(later.revision()),1,later.players().at(2).resourceCount,later.privateReserveDraw(2));
                pump(client,host,[&] { return client.colonyDraft()->revision()==later.revision(); });
                check(client.colonyDraft()->boardState()==later.boardState()&&client.turn()->flight()==turns.flight()
                    &&!client.colonyDraft()->privateHand(1),"Skipped Flight actions reconstruct movement and preserve privacy");
                client.leave();
            }
            check(turns.apply(TurnAction::FinishFlight,turns.pilot1(),0,{},later,inventory,board::BoardTopology(board),setup,error), "Finish skipped Flight");
            std::ostringstream latestTurn; turns.write(latestTurn);
            const auto latest = message(snapshot(later)) + "CSF25 VIEW 1 " + std::to_string(later.revision()) + " "
                + PublicMatchSetupSerializer::toJson(publicMatchSetup(setup, recoveryDiscovery), board) + "\nCSF25 TURN 1 " + std::to_string(later.revision()) + " " + latestTurn.str() + "\n";
            TestHost host(port); client.begin();
            host.output = boardMessage(board)+state(false,0)+publicReady+handMessage(*ready.privateHand(2));
            pump(client,host,[&] { return client.turn().has_value(); });
            host.output += latest;
            settle(client,host);
            check(client.turn()->turnNumber()==1 && client.colonyDraft()->revision()==13,"New public turn waits for matching private revision");
            host.output += handMessage(*later.privateHand(2),2,static_cast<int>(later.revision()),1,later.players().at(2).resourceCount,later.privateReserveDraw(2));
            pump(client,host,[&] { return client.turn() && client.turn()->turnNumber()==2; });
            check(*client.colonyDraft()->privateHand(2)==*later.privateHand(2),"Skipped intermediate turns recover own hand");
            check(client.colonyDraft()->boardState()==later.boardState(),"Completed Flight positions survive delayed snapshot");
            client.leave();
        }
        {
            TestHost host(port); client.begin();
            host.output = boardMessage(board) + state(false, 0) + publicReady;
            pump(client, host, [&] { return client.matchStarted(); });
            settle(client, host);
            check(client.colonyDraft()->phase() != MatchSetupPhase::ReadyForFirstTurn
                && !client.colonyDraft()->privateHand(2), "Public ready is staged until private hand arrives");
            host.output += handMessage(*ready.privateHand(2));
            pump(client, host, [&] { return client.colonyDraft()->phase() == MatchSetupPhase::ReadyForFirstTurn; });
            check(client.colonyDraft()->boardState() == ready.boardState() && client.colonyDraft()->players() == ready.players()
                && *client.colonyDraft()->privateHand(2) == *ready.privateHand(2) && !client.colonyDraft()->privateHand(1),
                "Later complete snapshot recovers all phases and only own hand");
            host.output += message(snapshot(ready)) + viewMessage + turnMessage + handMessage(*ready.privateHand(2)); settle(client, host);
            check(client.colonyDraft()->revision() == 13 && client.colonyDraft()->players().at(2).resourceCount == 3,
                "Duplicate public/private delivery is idempotent");
            // A valid-size hand cannot rewrite an already accepted private draw.
            badHand = *ready.privateHand(2);
            const auto nonzero = std::find_if(badHand.begin(), badHand.end(), [](int value) { return value > 0; });
            const auto index = std::distance(badHand.begin(), nonzero); --badHand[index]; ++badHand[(index + 1) % 5];
            host.output += handMessage(badHand);
            pump(client, host, [&] { return client.state() == LanLobby::State::Error; });
            client.leave();
        }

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
            check(client.matchSetup() == publicSetup, "Committed setup matches full authoritative data without a local catalog");
            check(client.colonyDraft()->order() == std::vector<int>({2, 1}), "Client uses transmitted order");
            check(client.requestColony(plan.sites[0]) && client.placementPending(), "Client tracks pending request");
            check(!client.requestColony(plan.sites[1]), "Only one client request in flight");
            host.output += "CSF25 REJECT 1 1 \"Test rejection\"\n";
            pump(client, host, [&] { return !client.placementPending(); });
            check(client.placementError() == "Test rejection" && client.colonyDraft()->revision() == 0,
                "Controlled rejection gives feedback without speculative occupancy");
            check(client.requestColony(plan.sites[0]), "Retry after rejection");
            std::string error;
            check(draft.place(2, plan.sites[0], error), "Prepare authoritative placement");
            std::ostringstream placed; draft.write(placed);
            host.output += "CSF25 DRAFT 1 " + placed.str() + "\n";
            pump(client, host, [&] { return client.colonyDraft()->revision() == 1; });
            check(!client.placementPending(), "Authoritative snapshot resolves accepted request");
            host.output += draftMessage; settle(client, host);
            check(client.colonyDraft()->revision() == 1, "Older snapshot cannot overwrite new occupancy");
            host.output += "CSF25 DRAFT 1 " + placed.str() + "\n"; settle(client, host);
            check(client.colonyDraft()->boardState() == draft.boardState(), "Duplicate snapshot is idempotent");
            host.output += message(snapshot(colonies)); // Skip all remaining individual placements.
            pump(client, host, [&] { return client.colonyDraft()->phase() == MatchSetupPhase::StartingSpaceports; });
            check(client.colonyDraft()->activePlayer() == 2, "Client agrees on first spaceport player");
            check(client.requestStartingSpaceport(plan.sites[0]) && client.placementPending(), "Upgrade request pending");
            check(!client.requestStartingSpaceport(plan.sites[3])
                && client.colonyDraft()->completedSpaceports() == 0, "No duplicate request or speculative upgrade");
            host.output += "CSF25 REJECT 1 3 \"Choose again\"\n";
            pump(client, host, [&] { return !client.placementPending(); });
            check(client.placementError() == "Choose again" && client.colonyDraft()->revision() == 6, "Upgrade rejection preserves snapshot");
            check(client.requestStartingSpaceport(plan.sites[0]), "Retry upgrade after rejection");
            host.output += message(snapshot(allPorts)); // Both upgrades coalesced into one complete snapshot.
            pump(client, host, [&] { return client.colonyDraft()->phase() == MatchSetupPhase::StartingShips; });
            check(!client.placementPending() && client.colonyDraft()->boardState() == allPorts.boardState(), "Skipped upgrade recovery resolves pending request");
            host.output += message(snapshot(colonies)) + message(snapshot(onePort)) + message(snapshot(allPorts));
            settle(client, host);
            check(client.colonyDraft()->boardState() == allPorts.boardState() && client.colonyDraft()->revision() == 8,
                "Old and repeated snapshots cannot revert or duplicate upgrades");
            host.output += state(true, 1); settle(client, host);
            check(client.matchSetup() == publicSetup, "Heartbeat does not reroll or replace setup");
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
            host.output += "CSF25 MATCH 1 2 " + payload + "\n";
            pump(client, host, [&] { return client.state() == LanLobby::State::Error; });
            check(!client.matchSetup(), "Live match setup cannot be replaced");
            client.leave();
        }
        hostValidation(board, argv[2]);
        skippedTurns(board,SectorCatalogLoader::load(argv[2]));
        std::cout << "Atomic match transfer, malformed input, bounds, host validation and replay checks passed.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
