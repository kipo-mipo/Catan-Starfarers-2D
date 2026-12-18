#include "LanLobby.hpp"
#include "LanDiscovery.hpp"
#include "ReconnectToken.hpp"
#include "RecoveryCheckpoint.hpp"
#include "board/BoardSerializer.hpp"
#include "board/BoardValidator.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <charconv>
#include <cstdlib>
#include <iostream>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace
{
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
#ifdef _WIN32
using Socket = SOCKET;
using AddressSize = int;
constexpr Socket invalidSocket = INVALID_SOCKET;
void closeSocket(Socket s) { if (s != invalidSocket) closesocket(s); }
int socketError() { return WSAGetLastError(); }
bool pending(int e) { return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
bool nonblocking(Socket s) { u_long mode = 1; return ioctlsocket(s, FIONBIO, &mode) == 0; }
#else
using Socket = int;
using AddressSize = socklen_t;
constexpr Socket invalidSocket = -1;
void closeSocket(Socket s) { if (s != invalidSocket) close(s); }
int socketError() { return errno; }
bool pending(int e) { return e == EWOULDBLOCK || e == EAGAIN || e == EINPROGRESS; }
bool nonblocking(Socket s) { return fcntl(s, F_SETFL, O_NONBLOCK) == 0; }
#endif
struct SocketOwner
{
    Socket value = invalidSocket;
    ~SocketOwner() { closeSocket(value); }
    SocketOwner() = default;
    SocketOwner(const SocketOwner&) = delete;
    SocketOwner& operator=(const SocketOwner&) = delete;
    SocketOwner(SocketOwner&& other) noexcept : value(std::exchange(other.value, invalidSocket)) {}
    SocketOwner& operator=(SocketOwner&& other) noexcept
    {
        if (this != &other) reset(std::exchange(other.value, invalidSocket));
        return *this;
    }
    void reset(Socket s = invalidSocket) { closeSocket(value); value = s; }
};
bool option(Socket s, int name)
{
    const int yes = 1;
    return setsockopt(s, SOL_SOCKET, name, reinterpret_cast<const char*>(&yes), sizeof(yes)) == 0;
}
sockaddr_in address(std::uint16_t port, std::uint32_t ip = INADDR_ANY)
{
    sockaddr_in result{};
#ifdef __APPLE__
    result.sin_len = sizeof(result);
#endif
    result.sin_family = AF_INET;
    result.sin_port = htons(port);
    result.sin_addr.s_addr = htonl(ip);
    return result;
}

std::vector<std::string> localAddresses(std::uint32_t& preferredIndex)
{
    preferredIndex=0;
    std::vector<std::string> result;
    std::vector<std::string> secondary;
    auto add = [&](const sockaddr* addr, bool physical, std::uint32_t index) {
        if (!addr || addr->sa_family != AF_INET) return;
        const auto ip = reinterpret_cast<const sockaddr_in*>(addr)->sin_addr;
        const auto first = ntohl(ip.s_addr) >> 24;
        char text[INET_ADDRSTRLEN]{};
        if (first && first != 127 && first < 224 && inet_ntop(AF_INET, &ip, text, sizeof(text))
            && std::find(result.begin(), result.end(), text) == result.end())
        {
            const bool preferred=physical && (ntohl(ip.s_addr)>>16)!=0xa9fe;
            if (preferred && result.empty()) preferredIndex=index;
            (preferred ? result : secondary).emplace_back(text);
        }
    };
#ifdef _WIN32
    ULONG bytes = 15000;
    std::vector<unsigned char> buffer(bytes);
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        auto* adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        const auto status = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST |
            GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, adapters, &bytes);
        if (status == ERROR_BUFFER_OVERFLOW) { buffer.resize(bytes); continue; }
        if (status != NO_ERROR) break;
        for (auto* a = adapters; a; a = a->Next)
        {
            if (a->OperStatus != IfOperStatusUp) continue;
            MIB_IF_ROW2 row{};
            row.InterfaceLuid=a->Luid;
            const bool physical=(a->IfType==IF_TYPE_IEEE80211 || a->IfType==IF_TYPE_ETHERNET_CSMACD)
                && GetIfEntry2(&row)==NO_ERROR && row.InterfaceAndOperStatusFlags.HardwareInterface;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next)
                add(u->Address.lpSockaddr,physical,a->IfIndex);
        }
        break;
    }
#else
    ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) == 0)
    {
        for (auto* i = interfaces; i; i = i->ifa_next)
            if (i->ifa_flags & IFF_UP) add(i->ifa_addr,std::string_view(i->ifa_name).starts_with("en"),0);
        freeifaddrs(interfaces);
    }
#endif
    for (const auto& ip:secondary)
        if (std::find(result.begin(),result.end(),ip)==result.end()) result.push_back(ip);
    return result;
}
void lowLatency(Socket socket)
{
    const int yes = 1;
    setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
}
bool openSocket(SocketOwner& socket, int type)
{
    socket.reset(::socket(AF_INET, type, 0));
    if (socket.value == invalidSocket || !nonblocking(socket.value)) return false;
    if (type == SOCK_STREAM) lowLatency(socket.value);
#ifdef SO_NOSIGPIPE
    option(socket.value, SO_NOSIGPIPE);
#endif
    return true;
}
auto sendBytes(Socket socket, const std::string& text)
{
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    return send(socket, text.data(), static_cast<int>(text.size()), flags);
}
struct Peer
{
    SocketOwner socket;
    int id = 0; // Zero until the protocol handshake succeeds.
    std::string input;
    std::string output;
    std::uint64_t boardRevision = 0; // Last definition queued on this ordered TCP stream.
    std::uint64_t matchRevision = 0;
    std::uint64_t lastAction = 0;
    int claiming = 0;
    std::string challenge;
    bool needsState = true;
    bool mobile = false, supportsRouting = false;
    sockaddr_in standby{}; // Address observed on TCP, port reserved by this client.
    std::uint64_t routeTerm = 0;
    int ioError = 0;
    Clock::time_point lastReceived = Clock::now();
};
bool flush(Peer& peer)
{
    if (peer.output.size() > 4 * LanLobby::maxBoardBytes) return false;
    if (peer.output.empty()) return true;
    const auto sent = sendBytes(peer.socket.value, peer.output);
    if (sent > 0) peer.output.erase(0, static_cast<std::size_t>(sent));
    peer.ioError = sent < 0 ? socketError() : 0;
    return sent > 0 || (sent < 0 && pending(peer.ioError));
}
// Bounded work and buffering keep a stalled or malformed peer off the UI thread.
bool receive(Peer& peer, std::size_t limit = 4096)
{
    char bytes[64 * 1024];
    const auto count = recv(peer.socket.value, bytes, static_cast<int>(std::min(sizeof(bytes), limit)), 0);
    peer.ioError = count < 0 ? socketError() : 0;
    if (count <= 0) return count < 0 && pending(peer.ioError);
    peer.lastReceived = Clock::now();
    peer.input.append(bytes, static_cast<std::size_t>(count));
    return peer.input.size() <= limit;
}
bool takeLine(Peer& peer, std::string& line)
{
    const auto end = peer.input.find('\n');
    if (end == std::string::npos) return false;
    line = peer.input.substr(0, end);
    peer.input.erase(0, end + 1);
    return true;
}
bool validName(const std::string& name)
{
    return !name.empty() && name.size() <= LanLobby::maxNameLength
        && name.find_first_not_of(' ') != std::string::npos
        && std::all_of(name.begin(), name.end(), [](unsigned char c) { return c >= 32 && c <= 126; });
}

std::optional<std::string> seedEnvironment(const char* name = "STARFARERS_SEED")
{
#ifdef _WIN32
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0)
        throw std::runtime_error("Could not read STARFARERS_SEED.");
    const std::unique_ptr<char, decltype(&std::free)> owned(value, &std::free);
    if (value) return std::string(value);
#else
    if (const char* value = std::getenv(name)) return std::string(value);
#endif
    return std::nullopt;
}

bool readRevision(std::istream& packet, std::uint64_t& value)
{
    std::string token;
    if (!(packet >> token)) return false;
    const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
    return error == std::errc{} && end == token.data() + token.size();
}
std::string identityText(const LobbyPlayer& player)
{
    std::ostringstream text;
    text << ' ' << std::quoted(player.name) << ' ' << static_cast<int>(player.color.r)
         << ' ' << static_cast<int>(player.color.g) << ' ' << static_cast<int>(player.color.b);
    return text.str();
}
bool readIdentity(std::istream& packet, LobbyPlayer& player)
{
    int r = 0, g = 0, b = 0;
    if (!(packet >> std::quoted(player.name) >> r >> g >> b) || !validName(player.name)
        || r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) return false;
    player.color = {static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b)};
    return true;
}

void validateBoard(const board::BoardDefinition& definition)
{
    if (definition.hexes.empty()) throw std::runtime_error("The board has no hexagons.");
    for (const auto& issue : board::BoardValidator::validate(definition))
        if (issue.severity == board::Severity::Error) throw std::runtime_error(issue.message);
}

// Hex encoding keeps arbitrary JSON strings/newlines inside one bounded protocol line.
std::string encodeBoard(const std::string& json)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(json.size() * 2);
    for (unsigned char byte : json)
    {
        encoded += digits[byte >> 4];
        encoded += digits[byte & 15];
    }
    return encoded;
}

board::BoardDefinition decodeBoard(const std::string& encoded)
{
    if (encoded.empty() || encoded.size() % 2 || encoded.size() > 2 * LanLobby::maxBoardBytes)
        throw std::runtime_error("Invalid board transfer size.");
    const auto digit = [](char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        throw std::runtime_error("Invalid board encoding.");
    };
    std::string json;
    json.reserve(encoded.size() / 2);
    for (std::size_t i = 0; i < encoded.size(); i += 2)
        json += static_cast<char>((digit(encoded[i]) << 4) | digit(encoded[i + 1]));
    auto definition = board::BoardSerializer::fromJson(json);
    validateBoard(definition);
    return definition;
}
}

struct LanLobby::Impl
{
    explicit Impl(std::uint16_t port, std::filesystem::path path, CatalogReader reader) : discoveryPort(port), catalogPath(std::move(path)), readCatalog(reader)
    {
#ifdef _WIN32
        WSADATA data{};
        networkReady = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#endif
        std::random_device random;
        sessionId = (static_cast<std::uint64_t>(random()) << 32) | random();
        if (port == defaultDiscoveryPort)
        {
            std::istringstream saved(lan::loadTicket());
            std::uint32_t ip = 0;
            std::uint16_t tcp = 0;
            int id = 0;
            std::string key, extra;
            std::uint32_t secondIp = 0;
            std::uint16_t secondPort = 0;
            std::uint64_t match = 0, savedTerm = 0;
            if (saved >> ip >> tcp >> id >> key >> secondIp >> secondPort >> match >> savedTerm && !(saved >> extra)
                && ip && tcp && id >= 1 && id <= maxPlayers && lan::validToken(key))
                ticket = {address(tcp, ip), id, key, address(secondPort,secondIp), match,savedTerm};
        }
        nextMatchRevision = sessionId >> 1; // Session-unique range, with room to increment.
    }
    ~Impl()
    {
        clear();
#ifdef _WIN32
        if (networkReady) WSACleanup();
#endif
    }
    bool networkReady = true;
    const std::uint16_t discoveryPort;
    const std::filesystem::path catalogPath;
    CatalogReader readCatalog;
    std::uint64_t sessionId = 0;
    std::uint64_t nextMatchRevision = 0; // Host lifetime counter; never reset by leave/rejoin.
    State state = State::Idle;
    std::string message = "Join or host a game on your local network.";
    SocketOwner discovery, advertisement, listener;
    Peer server;
    std::vector<Peer> peers;
    unsigned int playerMask = 0; // Frozen seats during play, including absent players.
    unsigned int offline = 0;
    int paused = 0;
    bool waiting = false;
    std::uint64_t epoch = 0; // Invalidate queued inputs even if the board revision did not change.
    std::array<RecoverySeat, maxPlayers> seats{};
    bool mobile = false;
    int hostId = 1, backupId = 0;
    std::uint64_t term = 0;
    sockaddr_in backupAddress{};
    bool promoting = false, closing = false;
    Clock::time_point promoteAfter{};
    std::optional<RecoveryCheckpoint> standbyImage;
    std::optional<ResolvedMatchSetup> standbySetup;
    std::optional<RecoveryGame> proposal;
    struct Replication
    {
        Clock::time_point expires{}, sent{}, nextPulse{};
        std::uint64_t pulse = 0, granted = 0;
        std::uint64_t sequence = 0, stored = 0, revision = 0;
        bool dirty = true, retiring = false;
    } replication;
    static constexpr auto hostLease = 3500ms;
    static constexpr auto takeoverDelay = 5s;
    bool expired() const
    {
        return state==State::Hosting && started && backupId && Clock::now() >= replication.expires;
    }
    struct Ticket
    {
        sockaddr_in endpoint{};
        int id = 0;
        std::string key;
        sockaddr_in fallback{};
        std::uint64_t match = 0, term = 0;
    };
    bool tryFallback = false;
    std::optional<sockaddr_in> recoveryRoute;
    Ticket ticket; // Includes the host's own player seat. Survives cancellation and leave.
    sockaddr_in destination{};
    bool resuming = false, authenticated = false;
    Clock::time_point reconnectAt{};

    bool disconnected(int id) const { return id > 0 && id <= maxPlayers && (offline & (1u << (id-1))); }
    void remember(int id, const std::string& key)
    {
        ticket = {destination, id, key};
        saveTicket();
    }
    void saveTicket()
    {
        if (discoveryPort != defaultDiscoveryPort || !ticket.id) return;
        std::ostringstream value;
        value << ntohl(ticket.endpoint.sin_addr.s_addr) << ' ' << ntohs(ticket.endpoint.sin_port) << ' '
              << ticket.id << ' ' << ticket.key << ' ' << ntohl(ticket.fallback.sin_addr.s_addr) << ' '
              << ntohs(ticket.fallback.sin_port) << ' ' << ticket.match << ' ' << ticket.term;
        if (!lan::saveTicket(value.str()))
            std::cerr << "[LAN] Could not save the rejoin ticket. Rejoin available in memory only.\n";
    }
    int localId = 0;
    bool started = false;
    GameSettings settings;
    std::optional<ResolvedMatchSetup> authoritativeSetup;
    std::uint32_t publicSeed = 0, encounterSeed = 0;
    std::optional<PublicMatchSetup> setup, pendingSetup, pendingView;
    std::uint64_t pendingViewRevision = 0;
    std::uint64_t matchRevision = 0, pendingMatchRevision = 0;
    std::optional<StartingColonyDraft> draft, pendingReady;
    std::optional<MatchTurnController> turn, pendingTurn;
    std::optional<HostResourceReserve> resourceReserve; // Host only; cleared on every match exit.
    std::string pendingDraft, initialDraftPayload, placementError;
    std::uint64_t nextAction = 0, pendingAction = 0, pendingActionRevision = 0;
    std::uint64_t hostLastAction = 0;
    std::string matchPayload, viewPayload, pendingViewPayload, setupError;
    std::optional<board::BoardDefinition> selectedBoard, pendingBoard;
    // Geometry is frozen for the match. Reuse it for every movement and replay.
    std::optional<board::BoardTopology> matchTopology;
    const board::BoardTopology& topology()
    {
        if (!matchTopology) matchTopology.emplace(*selectedBoard);
        return *matchTopology;
    }
    std::uint64_t boardRevision = 0, pendingBoardRevision = 0;
    // Preview queries occur every frame; rebuild topology only when inputs change.
    std::optional<StartingPlacementResult> cachedPlacement;
    std::uint64_t placementBoardRevision = 0;
    GameSettings placementSettings;
    std::string boardPayload, boardError;
    std::array<LobbyPlayer, maxPlayers> identities{};
    LobbyPlayer localIdentity;
    bool identityDirty = false;
    std::uint16_t gamePort = 0;
    std::vector<std::string> addresses;
    std::unique_ptr<lan::Discovery> bonjour;
    bool automatic=false;
    std::optional<std::uint64_t> joiningSession, failedSession;
    Clock::time_point ignoreUntil{};
    std::string publication, discoveryWarning;
    bool direct = false;
#ifdef STARFARERS_IOS
    std::optional<sockaddr_in> retryEndpoint;
    Clock::time_point retryAt{};
#endif
    Clock::time_point deadline{}, nextQuery{}, nextHeartbeat{};

    void resetBackup()
    {
        backupId = 0;
        backupAddress = {};
        replication = {};
        standbyImage.reset();
        standbySetup.reset();
        promoting = false;
        promoteAfter = {};
    }

    // Reserve the advertised port, but never accept connections before promotion.
    void prove(const std::string& mac)
    {
        auto tcp = address(0);
        AddressSize size = sizeof(tcp);
        if (openSocket(listener, SOCK_STREAM)
            && ::bind(listener.value, reinterpret_cast<const sockaddr*>(&tcp), sizeof(tcp)) == 0
            && getsockname(listener.value, reinterpret_cast<sockaddr*>(&tcp), &size) == 0)
            gamePort = ntohs(tcp.sin_port);
        else listener.reset();
        server.output += "CSF25 PROOF " + mac + " " + std::to_string(gamePort)
            + " " + std::to_string(mobile) + "\n";
    }

    void chooseBackup()
    {
        if (!started || replication.retiring) return;
        Peer* best = nullptr;
        Peer* current = nullptr;
        for (auto& p : peers)
        {
            if (!p.id || !p.standby.sin_port) continue;
            if (p.id == backupId) current = &p;
            if (!best || p.mobile < best->mobile || (p.mobile == best->mobile && p.id < best->id))
                best = &p;
        }
        if (!best) return;
        if (backupId)
        {
            // A new successor requires positive release from the old one. Silence
            // can mean a partition, in which case only the old one may succeed.
            if (current && current->mobile && !best->mobile && !proposal)
                retireBackup(*current);
            return;
        }
        backupId = best->id;
        backupAddress = best->standby;
        ++term;
        replication = {};
        replication.expires = Clock::now() + hostLease;
        if (localId)
        {
            ticket = {backupAddress, localId, seats[localId-1].key, {}, matchRevision, term};
            saveTicket();
        }
        broadcastState();
    }

    void retireBackup(Peer& peer)
    {
        if (replication.retiring || peer.routeTerm != term) return;
        replication.retiring = true;
        peer.output += "CSF25 REVOKE " + std::to_string(term) + "\n";
    }

    void yieldBackup(bool leaving)
    {
        if (!authenticated || !gamePort || promoting) return;
        // Irrevocable even if the reply is lost. Never restore the right to
        // promote from a saved player ticket.
        standbyImage.reset();
        standbySetup.reset();
        if (leaving)
        {
            tryFallback = false;
            server.output.clear(); // Never submit queued gameplay on suspension.
        }
        server.output += "CSF25 YIELD " + std::to_string(term) + " " + std::to_string(leaving) + "\n";
        flush(server);
        backupId = 0;
    }

    void replicate(Peer& peer)
    {
        if (!started || !backupId || peer.id != backupId || peer.routeTerm != term
            || peer.matchRevision != matchRevision || expired() || replication.retiring) return;
        auto& r = replication;
        const std::string prefix = std::to_string(matchRevision) + " " + std::to_string(term) + " ";
        if (r.pulse == r.granted && Clock::now() >= r.nextPulse)
        {
            // Date the lease from send, never from receipt of a delayed grant.
            r.sent = Clock::now();
            r.nextPulse = r.sent + 750ms;
            peer.output += "CSF25 PULSE " + prefix + std::to_string(++r.pulse) + "\n";
        }
        if (!r.dirty || r.sequence != r.stored) return;
        RecoveryCheckpoint c{proposal ? *proposal : RecoveryGame{*draft,turn,*resourceReserve,*setup},
            seats,publicSeed,encounterSeed,epoch,offline,paused,waiting};
        if (localId) c.seats[localId-1].lastAction = hostLastAction;
        for (const auto& p : peers) if (p.id) c.seats[p.id-1].lastAction = p.lastAction;
        const auto hiddenPayload = r.sequence ? std::string{} :
            MatchSetupSerializer::toJson(*authoritativeSetup,*selectedBoard);
        const auto& view = c.game.view;
        const auto json = view.discovery == setup->discovery ? viewPayload :
            PublicMatchSetupSerializer::toJson(view,*selectedBoard);
        std::ostringstream body;
        body << prefix << ++r.sequence << ' ' << std::quoted(hiddenPayload) << ' ' << RecoveryCodec::write(c,json);
        const auto payload = body.str();
        peer.output += "CSF25 CHECK " + lan::proof(seats[backupId-1].key,"checkpoint" + payload) + " " + payload + "\n";
        r.dirty = false;
        r.revision = c.game.draft.revision();
    }

    bool acknowledge(Peer& peer, const std::string& kind, std::istream& packet)
    {
        std::uint64_t match = 0, generation = 0, serial = 0;
        std::string extra;
        if (!readRevision(packet,match) || !readRevision(packet,generation) || !readRevision(packet,serial)
            || packet >> extra || !serial) return false;
        if (peer.id != backupId || match != matchRevision || generation != term || expired()) return true;
        auto& r = replication;
        if (kind == "GRANT")
        {
            if (serial != r.pulse || serial <= r.granted) return false;
            r.granted = serial;
            r.expires = r.sent + hostLease;
        }
        else
        {
            if (serial != r.sequence || serial <= r.stored) return false;
            r.stored = serial;
            if (proposal && proposal->draft.revision() == r.revision) confirm();
        }
        return true;
    }

    bool route(std::istream& packet)
    {
        std::uint64_t match = 0, generation = 0;
        int leader = 0, successor = 0;
        std::uint32_t ip = 0;
        std::uint16_t port = 0;
        std::string extra;
        if (!authenticated || !(packet >> match >> generation >> leader >> successor >> ip >> port)
            // ROUTE leader zero is the seatless Party Mode display. A successor
            // is always a seated controller and takes over in standard mode.
            || packet >> extra || leader < 0 || leader > maxPlayers || leader == ticket.id
            || successor < 0 || successor > maxPlayers || (successor && leader == successor)
            || (localId && leader != hostId)
            || (successor && (!ip || !port || !match))
            || (match && match == ticket.match && generation < ticket.term)
            || generation < term || (term && generation == term && (hostId != leader || backupId != successor)))
            return false;
        if (generation != term) resetBackup();
        hostId = leader;
        backupId = successor;
        term = generation;
        backupAddress = address(port,ip);
        if (ticket.match != match || ticket.term != term || ticket.endpoint.sin_addr.s_addr != destination.sin_addr.s_addr
            || ticket.endpoint.sin_port != destination.sin_port)
        {
            ticket.endpoint = destination;
            ticket.fallback = backupId != ticket.id ? backupAddress : sockaddr_in{};
            ticket.match = match;
            ticket.term = term;
            saveTicket();
        }
        tryFallback = ticket.fallback.sin_port != 0;
        return true;
    }

    bool recoverPacket(const std::string& kind, std::istream& packet)
    {
        if (!authenticated || !started || !localId || backupId != localId || !gamePort || !draft || !setup)
            return false;
        std::string mac, payload, extra;
        if (kind == "CHECK")
        {
            if (!(packet >> mac) || packet.get() != ' ' || !std::getline(packet,payload)
                || !lan::matches(lan::proof(ticket.key,"checkpoint" + payload),mac)) return false;
        }
        std::istringstream body(payload);
        std::istream& data = kind == "CHECK" ? body : packet;
        std::uint64_t match = 0, generation = 0, serial = 0;
        if (!(data >> match >> generation >> serial) || match != matchRevision || generation != term) return false;
        if (kind == "PULSE")
        {
            if (serial != replication.pulse+1 || data >> extra) return false;
            replication.pulse = serial;
        }
        else
        {
            std::string full;
            if (serial != replication.sequence+1 || !(data >> std::quoted(full)) || (full.empty() != bool(standbySetup)))
                return false;
            if (!standbySetup) standbySetup = MatchSetupSerializer::fromJson(full,*selectedBoard);
            if (publicMatchSetup(*standbySetup,setup->discovery) != *setup) return false;
            auto image = RecoveryCodec::read(data,*selectedBoard,topology(),*draft,settings,*standbySetup,*setup,viewPayload);
            if (image.seats[localId-1].key != ticket.key || (standbyImage
                && !image.game.draft.extends(standbyImage->game.draft))) return false;
            standbyImage = std::move(image);
            replication.sequence = serial;
        }
        promoteAfter = Clock::now() + takeoverDelay;
        server.output += std::string(kind == "CHECK" ? "CSF25 STORED " : "CSF25 GRANT ")
            + std::to_string(match) + " " + std::to_string(term) + " " + std::to_string(serial) + "\n";
        return true;
    }

    void promote()
    {
        if (Clock::now() < promoteAfter) return;
        if (!standbyImage || !standbySetup || !draft || !selectedBoard || backupId != localId
            || !standbyImage->game.draft.extends(*draft) || listen(listener.value,maxPlayers) != 0)
        {
            message = "Recovery unavailable. Match paused.";
            return;
        }
        auto image = std::move(*standbyImage);
        authoritativeSetup = std::move(standbySetup);
        resetBackup();
        seats = std::move(image.seats);
        hostLastAction = seats[localId-1].lastAction;
        nextAction = std::max(nextAction,hostLastAction);
        publicSeed = image.publicSeed;
        encounterSeed = image.encounterSeed;
        draft = std::move(image.game.draft);
        turn = std::move(image.game.turn);
        resourceReserve = std::move(image.game.reserve);
        setup = std::move(image.game.view);
        boardPayload = encodeBoard(board::BoardSerializer::toJson(*selectedBoard));
        std::ostringstream initial;
        StartingColonyDraft(*selectedBoard,draft->plan(),draft->order(),settings).write(initial);
        initialDraftPayload = initial.str();
        matchPayload = PublicMatchSetupSerializer::toJson(
            publicMatchSetup(*authoritativeSetup, DiscoveryState(*selectedBoard)),*selectedBoard);
        viewPayload = PublicMatchSetupSerializer::toJson(*setup,*selectedBoard);
        pendingReady.reset(); pendingTurn.reset(); pendingView.reset();
        pendingDraft.clear(); placementError.clear();
        pendingAction = 0;
        hostId = localId;
        nextMatchRevision = matchRevision;
        ++term;
        epoch = std::max(epoch,image.epoch)+1;
        offline = playerMask & ~(1u << (localId-1));
        for (int id : draft->order())
            if (!(image.offline & (1u << (id-1)))) seats[id-1].skippedTurn = 0;
        paused = image.paused;
        waiting = image.waiting;
        refreshPause();
        state = State::Hosting;
        nextHeartbeat = Clock::now();
        message = "Host recovered. Waiting for players to rejoin.";
        startDiscovery();
        std::uint32_t index = 0;
        addresses = localAddresses(index);
        advertise();
    }
    void clear()
    {
        clearDraft();
        offline = 0; paused = 0; waiting = false; seats = {}; epoch = 0;
        hostId = 1; term = 0; closing = false; proposal.reset();
        resetBackup();
        resuming = authenticated = false;
        recoveryRoute.reset();
        discovery.reset(); advertisement.reset(); listener.reset();
        bonjour.reset();
        automatic=false;
        joiningSession.reset();
        failedSession.reset();
        publication.clear();
        discoveryWarning.clear();
        direct = false;
#ifdef STARFARERS_IOS
        retryEndpoint.reset();
#endif
        gamePort = 0;
        addresses.clear();
        server = Peer{}; peers.clear();
        playerMask = 0; localId = 0; started = false;
        settings = GameSettings{};
        cachedPlacement.reset();
        setup.reset(); authoritativeSetup.reset(); pendingView.reset(); pendingSetup.reset();
        matchRevision = pendingMatchRevision = 0;
        matchPayload.clear(); viewPayload.clear(); pendingViewPayload.clear(); setupError.clear();
        selectedBoard.reset(); pendingBoard.reset();
        boardRevision = pendingBoardRevision = 0;
        boardPayload.clear(); boardError.clear();
        identities = {};
        identityDirty = false;
    }
    void fail(const std::string& reason)
    {
        std::cerr << "[LAN] " << reason << '\n';
        clear(); state = State::Error; message = reason;
    }
    bool listenTcp()
    {
        auto tcp=address(0);
        AddressSize size=sizeof(tcp);
        if (!networkReady || !openSocket(listener,SOCK_STREAM)
            || ::bind(listener.value,reinterpret_cast<const sockaddr*>(&tcp),sizeof(tcp))!=0
            || listen(listener.value,maxPlayers)!=0
            || getsockname(listener.value,reinterpret_cast<sockaddr*>(&tcp),&size)!=0)
        {
            const auto code=socketError();
            fail("Could not open the TCP lobby listener (socket error "+std::to_string(code)+").");
            return false;
        }
        gamePort=ntohs(tcp.sin_port);
        return true;
    }
    void publish(lan::Role role)
    {
        if (!bonjour) return;
        const auto label = started ? lan::name(lan::Role::Recovery,matchRevision) :
            std::popcount(playerMask)>=maxPlayers ? std::string{} : lan::name(role,sessionId);
        if (publication==label) return;
        publication=label;
        std::cerr << "[LAN] DNS-SD " << (label.empty() ? "withdraw" : label)
                  << " TCP port " << gamePort << '\n';
        bonjour->publish(label,gamePort);
    }
    void startDiscovery()
    {
#if defined(_WIN32) || defined(STARFARERS_IOS)
        // Custom UDP ports isolate desktop simulations from real LAN sessions.
        if (discoveryPort==defaultDiscoveryPort)
        {
            // Windows DNSAPI may resolve a VPN address when asked for all interfaces.
            std::uint32_t index;
            addresses=localAddresses(index);
            bonjour=lan::browse(index);
        }
#endif
    }
    void search()
    {
        clear();
        automatic=true;
        startDiscovery();
#ifndef STARFARERS_IOS
        const auto endpoint=address(0);
        if (!networkReady || !openSocket(discovery,SOCK_DGRAM) || !option(discovery.value,SO_BROADCAST)
            || ::bind(discovery.value,reinterpret_cast<const sockaddr*>(&endpoint),sizeof(endpoint))!=0)
        {
            discovery.reset();
            if (!bonjour) { fail("Could not open LAN discovery. Try again."); return; }
            discoveryWarning="UDP discovery unavailable. Trying Bonjour.";
        }
#endif
        if (bonjour)
        {
            // Publish a real listening port during the election. Do not admit
            // players or advertise via legacy UDP until the election settles.
            if (!listenTcp()) return;
            publish(lan::Role::Candidate);
        }
        state=State::Searching;
        message="Searching for a LAN lobby...";
        deadline=Clock::now()+(bonjour ? 3000ms : 1500ms)+std::chrono::milliseconds(sessionId%500);
        nextQuery=nextHeartbeat=Clock::now();
    }
    void advertise()
    {
#ifndef STARFARERS_IOS
        const auto udp=address(discoveryPort);
        if (!openSocket(advertisement,SOCK_DGRAM) || !option(advertisement.value,SO_REUSEADDR)
            || ::bind(advertisement.value,reinterpret_cast<const sockaddr*>(&udp),sizeof(udp))!=0)
        {
            advertisement.reset();
            if (!bonjour && !started) { fail("Could not host. The LAN port may be in use. Try again."); return; }
            discoveryWarning="UDP advertising unavailable. Use Bonjour or IP.";
        }
#endif
    }
    void host(bool party = false)
    {
        if (!automatic) startDiscovery();
        if (listener.value==invalidSocket && !listenTcp()) return;
        advertise();
        if (state == State::Error) return;
        hostLastAction = 0;
        if (party)
        {
            hostId = 0;
        }
        else
        {
            seats[0].key = lan::randomToken();
            if (seats[0].key.empty()) { fail("Cannot create a private host seat."); return; }
            localId = 1;
            playerMask = 1;
            identities[0] = localIdentity;
            identities[0].id = 1;
        }
        std::uint32_t index;
        if (addresses.empty()) addresses=localAddresses(index);
        nextHeartbeat = Clock::now();
        state = State::Hosting;
        message = "Hosting a LAN lobby. Waiting for players...";
        publish(automatic ? lan::Role::Automatic : lan::Role::Host);
    }
    void retry()
    {
        // The display has no seat to recover. Never use an old player ticket
        // here, even if this machine played in a previous session.
        if (state == State::Hosting && !hostId)
        {
            fail("Shared display disconnected. Continue on the backup device if recovery succeeds.");
            return;
        }
        // Discard unsent intents and partial snapshots. Never fall back to JOIN or an election.
        clear();
        resuming = true;
        state = State::Reconnecting;
        if (ticket.match)
        {
            // A sleeping player can miss several changes of address. Look up
            // this match only. An offer is a hint, never proof of ownership.
            startDiscovery();
#ifndef STARFARERS_IOS
            if (openSocket(discovery,SOCK_DGRAM) && !option(discovery.value,SO_BROADCAST)) discovery.reset();
#endif
            nextQuery = {};
        }
        reconnectAt = Clock::now() + 1500ms;
        message = "Host connection lost. Retrying automatically...";
    }
    void connectionFailed(std::string stage, int error = 0)
    {
        if (standbyImage && backupId == localId && started)
        {
            // Never reconnect as a client while holding the sole right to succeed.
            server = Peer{};
            pendingAction = 0;
            promoting = true;
            message = "Host connection lost. Waiting for authority to expire.";
            return;
        }
        if (resuming || (authenticated && ticket.id))
        {
            retry();
            return;
        }
        if (!direct)
        {
            std::cerr << "[LAN] " << stage << ", socket error=" << error << '\n';
            if (state==State::Connecting)
            {
                // Ignore a stale service while the DNS cache catches up.
                const auto failed=joiningSession;
                search();
                failedSession=failed;
                ignoreUntil=Clock::now()+10s;
            }
            else fail("The host disconnected. Join again when the lobby is available.");
            return;
        }
        if (error) stage += " (socket error " + std::to_string(error) + ")";
#ifdef STARFARERS_IOS
        // TN3179: a first operation may fail before the player answers the alert.
        // Only retry before TCP connects. Never replay JOIN or gameplay messages.
        if (retryEndpoint && server.id==0 &&
            (error==EACCES || error==EPERM || error==EHOSTUNREACH || error==ENETUNREACH || error==ENETDOWN))
        {
            server.socket.reset();
            retryAt=Clock::now()+1500ms;
            message=stage+". Waiting to retry after the Local Network prompt.";
            std::cerr << "[LAN] " << message << " Retry in 1500 ms.\n";
            return;
        }
#endif
        fail(stage+". Check the host, port and Wi-Fi, then retry.");
    }
    void connectTo(sockaddr_in endpoint)
    {
        destination = endpoint;
        authenticated = false;
        clearDraft();
        cachedPlacement.reset();
        advertisement.reset(); listener.reset(); peers.clear();
        discovery.reset();
        bonjour.reset();
        publication.clear();
        discoveryWarning.clear();
        gamePort = 0;
        addresses.clear();
        playerMask = 0; localId = 0;
        identities = {};
        selectedBoard.reset(); pendingBoard.reset();
        boardRevision = pendingBoardRevision = 0;
        boardPayload.clear(); boardError.clear();
        setup.reset(); authoritativeSetup.reset(); pendingView.reset(); pendingSetup.reset(); started = false;
        matchRevision = pendingMatchRevision = 0;
        matchPayload.clear(); viewPayload.clear(); pendingViewPayload.clear(); setupError.clear();
        server = Peer{};
        state = State::Connecting;
        if (!openSocket(server.socket, SOCK_STREAM)) { connectionFailed("TCP socket setup failed",socketError()); return; }
        const int result = ::connect(server.socket.value, reinterpret_cast<sockaddr*>(&endpoint), sizeof(endpoint));
        const int error = result == 0 ? 0 : socketError();
        std::cerr << "[LAN] TCP connect returned " << result << ", error=" << error
                  << ", pending=" << pending(error) << ", timeout=15s\n";
        if (result != 0 && !pending(error)) { connectionFailed("TCP connect failed",error); return; }
        message = direct ? "Connecting to TCP host (15s timeout)..." : "Connecting to the LAN host...";
        deadline = Clock::now() + (resuming ? 4s : 15s);
    }
    void discover()
    {
        const auto now = Clock::now();
        if (bonjour)
        {
            bonjour->poll();
            if (!bonjour->error.empty()) discoveryWarning=bonjour->error;
            if (resuming)
            {
                for (const auto& offer : bonjour->offers)
                    if (offer.role==lan::Role::Recovery && offer.id==ticket.match && offer.port && offer.ipv4)
                        recoveryRoute = address(offer.port,ntohl(offer.ipv4));
            }
            const bool searching=state==State::Searching;
            const auto role=searching ? lan::Role::Candidate :
                automatic && !started && playerMask==1 && peers.empty() ? lan::Role::Automatic : lan::Role::Host;
            if (failedSession && now<ignoreUntil)
                std::erase_if(bonjour->offers,[&](const auto& offer){ return offer.id==failedSession; });
            auto best=lan::winner(bonjour->offers,role,sessionId);
            if (best && (best->role!=lan::Role::Candidate || now>=deadline))
            {
                auto endpoint=address(best->port);
                endpoint.sin_addr.s_addr=best->ipv4;
                std::cerr << "[LAN] DNS-SD connecting to " << best->id << " port " << best->port << '\n';
                joiningSession=best->id;
                connectTo(endpoint);
                return;
            }
        }
        // On iOS discovery and advertisement use only the Bonjour daemon.
        if (discovery.value==invalidSocket && advertisement.value==invalidSocket) return;
        if (discovery.value != invalidSocket && now >= nextQuery && (resuming || state == State::Searching || (state == State::Hosting && playerMask == 1)))
        {
            const std::string query = resuming ? "CSF25 FIND " + std::to_string(ticket.match) : "CSF25 DISCOVER";
            for (auto ip : std::array<std::uint32_t, 2>{INADDR_BROADCAST, INADDR_LOOPBACK})
            {
                const auto target = address(discoveryPort, ip);
                sendto(discovery.value, query.data(), static_cast<int>(query.size()), 0,
                       reinterpret_cast<const sockaddr*>(&target), sizeof(target));
            }
            nextQuery = now + 300ms;
        }
        for (int i = 0; discovery.value != invalidSocket && i < 32; ++i)
        {
            char buffer[128]; sockaddr_in from{}; AddressSize size = sizeof(from);
            const auto count = recvfrom(discovery.value, buffer, sizeof(buffer), 0,
                                        reinterpret_cast<sockaddr*>(&from), &size);
            if (count < 0) break;
            std::istringstream packet(std::string(buffer, static_cast<std::size_t>(count)));
            std::string magic, kind, extra; std::uint64_t id = 0; unsigned int port = 0;
            if (!(packet >> magic >> kind >> id >> port) || packet >> extra
                || magic != "CSF25" || port == 0 || port > 65535) continue;
            if (resuming)
            {
                if (kind == "FOUND" && id == ticket.match)
                {
                    from.sin_port = htons(static_cast<std::uint16_t>(port));
                    recoveryRoute = from;
                }
                continue;
            }
            if (kind != "OFFER" || id == sessionId) continue;
            if (failedSession==id && now<ignoreUntil) continue;
            // Two simultaneous hosts converge while still alone; populated lobbies never migrate.
            if (state == State::Searching || (state == State::Hosting && automatic && !started && playerMask == 1 && peers.empty() && id < sessionId))
            {
                from.sin_port = htons(static_cast<std::uint16_t>(port));
                joiningSession=id;
                connectTo(from); return;
            }
        }
        if (state != State::Hosting || advertisement.value==invalidSocket) return;
        for (int i = 0; i < 32; ++i)
        {
            char buffer[128]; sockaddr_in from{}; AddressSize size = sizeof(from);
            const auto count = recvfrom(advertisement.value, buffer, sizeof(buffer), 0,
                                        reinterpret_cast<sockaddr*>(&from), &size);
            if (count < 0) break;
            const std::string query(buffer,static_cast<std::size_t>(count));
            if (started ? (expired() || query != "CSF25 FIND " + std::to_string(matchRevision)) :
                (query != "CSF25 DISCOVER" || std::popcount(playerMask) >= maxPlayers)) continue;
            const std::string offer = (started ? "CSF25 FOUND " + std::to_string(matchRevision) :
                "CSF25 OFFER " + std::to_string(sessionId)) + " " + std::to_string(gamePort);
            sendto(advertisement.value, offer.data(), static_cast<int>(offer.size()), 0,
                   reinterpret_cast<const sockaddr*>(&from), size);
        }
    }
    void broadcastState()
    {
        for (auto& peer : peers) peer.needsState = true;
    }
    void refreshPause()
    {
        int required = 0;
        if (started && offline && (!turn || !turn->winner(*draft)))
        {
            for (int id : draft->order())
            {
                if (!disconnected(id)) continue;
                const int skipped = seats[id-1].skippedTurn;
                if (!turn || !skipped || turn->requiresPresence(id, *draft, topology(), *setup)
                    || (skipped != turn->turnNumber() && (id == turn->pilot1() || id == turn->pilot2()
                        || turn->pendingDiscards().contains(id) || turn->decisionPlayer() == id
                        || (turn->report().relief.contains(id) && !turn->report().relief.at(id)))))
                {
                    required = id;
                    break;
                }
            }
        }
        if (paused != required)
        {
            paused = required;
            waiting = false;
            ++epoch;
            replication.dirty = true;
            elapsed = 0;
            broadcastState();
        }
    }
    void dropped(const Peer& peer)
    {
        if (!peer.id) return;
        const auto bit = 1u << (peer.id - 1);
        auto& seat = seats[peer.id-1];
        seat.lastAction = peer.lastAction;
        seat.skippedTurn = 0;
        if (started)
        {
            offline |= bit;
            replication.dirty = true;
            refreshPause();
        }
        else
        {
            // A lobby slot is reusable. Its old credential expires on reassignment.
            playerMask &= ~bit;
            setupError.clear();
        }
        broadcastState();
    }
    void clearDraft()
    {
        matchTopology.reset();
        pendingView.reset();
        turn.reset(); pendingTurn.reset();
        draft.reset(); pendingReady.reset(); resourceReserve.reset(); pendingDraft.clear(); initialDraftPayload.clear(); pendingAction = 0;
        pendingActionRevision = 0; placementError.clear();
        // Action counters last for the seat, including reconnects and match resets.
    }
    bool applySetupAction(int sender, std::uint64_t match, std::uint64_t revision,
                        std::uint64_t action, std::uint64_t& lastAction,
                        board::VertexCoord node, SetupAction kind, int value, std::string& error)
    {
        error.clear();
        if (action == 0 || action <= lastAction) error = "Repeated setup request.";
        else
        {
            lastAction = action;
            if (paused || closing || expired()) error = "Match paused.";
            else if (proposal) error = "An action is being confirmed.";
            else if (!started || !draft) error = "Starting draft is not active.";
            else if (match != matchRevision) error = "This request belongs to an old match.";
            else if (revision != draft->revision()) error = "Setup changed; select a node again.";
            else if (sender < 1 || sender > maxPlayers || !(playerMask & (1u << (sender - 1))))
                error = "Player is no longer connected.";
            else
            {
                RecoveryGame candidate{*draft,turn,*resourceReserve,*setup};
                auto& next = candidate.draft;
                bool accepted = false;
                switch (kind)
                {
                case SetupAction::Colony: accepted = next.place(sender, node, error); break;
                case SetupAction::Spaceport: accepted = next.upgradeStartingSpaceport(sender, node, error); break;
                case SetupAction::Ship: accepted = next.deployStartingShip(sender, static_cast<ShipType>(value), node, error); break;
                case SetupAction::Bonus: accepted = next.chooseStartingBonus(sender, static_cast<ShipUpgrade>(value), error); break;
                case SetupAction::Skip: accepted = next.chooseStartingBonus(sender, std::nullopt, error); break;
                }
                if (!accepted) return false;
                if (next.phase() == MatchSetupPhase::DealingStartingResources)
                {
                    if (!next.dealStartingResources(candidate.reserve, error)) return false;
                }
                if (next.phase() == MatchSetupPhase::ReadyForFirstTurn && !turn)
                    candidate.turn.emplace(next, publicSeed, candidate.reserve.supply(), encounterSeed);
                stage(std::move(candidate));
                return true;
            }
        }
        return false;
    }
    Clock::time_point lastTick=Clock::now();
    std::uint64_t timedMatch=0, timedRevision=0;
    std::optional<TurnRequest> scheduled;
    bool afterAutoFinish=false;
    float elapsed=0;
    void advance(float seconds)
    {
        if (!started || !draft || !turn || !resourceReserve || state!=State::Hosting)
        { timedMatch=0; elapsed=0; scheduled.reset(); afterAutoFinish=false; return; }
        if (paused || closing || proposal || expired() || turn->winner(*draft)) return;
        if (offline)
        {
            for (int id : draft->order())
            {
                if (!disconnected(id)) continue;
                auto staged = *resourceReserve;
                if (auto pass = turn->absentAction(id, *draft, staged))
                {
                    std::string error;
                    if (!commitTurn(id, *pass, error, &staged))
                    {
                        paused = id; waiting = true; ++epoch;
                        replication.dirty = true;
                        placementError = "Automatic pass unavailable. Waiting for player.";
                        broadcastState();
                    }
                    return; // Exactly one validated transition per tick.
                }
            }
        }
        if (timedMatch!=matchRevision || timedRevision!=draft->revision())
        {
            timedMatch=matchRevision;
            timedRevision=draft->revision();
            elapsed=0;
            // Cache both a decision and the absence of one. Never use the hidden host setup.
            scheduled=turn->automaticAction(*draft,topology(),*setup);
        }
        const auto& request=scheduled;
        if (!request) return;
        elapsed+=std::max(0.f,seconds);
        // One transaction per tick. Never borrow time from the next decision.
        const float delay=request->encounterChoice ? 3.2f :
            request->action==TurnAction::FinishFlight ? (turn->flight().shakeRevision==timedRevision ? 2.6f : 1.15f) :
            afterAutoFinish && request->action==TurnAction::Roll ? 1.1f : .25f;
        if (elapsed<delay) return;
        elapsed=0;
        std::string error;
        if (!commitTurn(turn->decisionPlayer(),*request,error)) placementError=error;
        else afterAutoFinish=request->action==TurnAction::FinishFlight;
    }
    bool applyTurnAction(int sender, std::uint64_t match, std::uint64_t revision,
        std::uint64_t action, std::uint64_t& lastAction, const TurnRequest& request, std::string& error)
    {
        if (!action || action <= lastAction) { error = "Repeated turn request."; return false; }
        lastAction = action;
        if (paused || closing || expired()) error = "Match paused.";
        else if (proposal) error = "An action is being confirmed.";
        else if (!started || !draft || !turn || !resourceReserve) error = "Turn gameplay is not active.";
        else if (match != matchRevision) error = "This request belongs to an old match.";
        else if (revision != draft->revision()) error = "State changed; review and try again.";
        else if (!draft->players().contains(sender)) error = "Unknown player.";
        else if (request.action==TurnAction::Roll || request.action==TurnAction::ShakeMothership ||
            (request.action==TurnAction::ChooseEncounter && turn->automaticAction(*draft)))
            error="This transition is automatic.";
        else if (request.action == TurnAction::FinalizePlayerTrade && request.playerTrade
            && disconnected(request.playerTrade->responder)) error = "Trading partner disconnected.";
        else return commitTurn(sender,request,error);
        return false;
    }
    bool commitTurn(int sender, const TurnRequest& request, std::string& error, HostResourceReserve* staged = nullptr)
    {
        RecoveryGame candidate{*draft,turn,staged ? *staged : *resourceReserve,*setup};
        if (!candidate.turn->applyDiscovery(request,sender,candidate.draft,candidate.reserve,
            topology(),*authoritativeSetup,candidate.view.discovery,error)) return false;
        if (candidate.view.discovery != setup->discovery)
            candidate.view = publicMatchSetup(*authoritativeSetup,candidate.view.discovery);
        afterAutoFinish=false;
        stage(std::move(candidate));
        return true;
    }
    void stage(RecoveryGame candidate)
    {
        proposal = std::move(candidate);
        replication.dirty = true;
        if (!backupId) confirm();
    }
    void confirm()
    {
        if (!proposal) return;
        if (proposal->view.discovery != setup->discovery)
            viewPayload = PublicMatchSetupSerializer::toJson(proposal->view,*selectedBoard);
        draft = std::move(proposal->draft);
        turn = std::move(proposal->turn);
        resourceReserve = std::move(proposal->reserve);
        setup = std::move(proposal->view);
        proposal.reset();
        refreshPause();
        broadcastState();
    }
    void queueState(Peer& peer)
    {
        if (peer.supportsRouting)
        {
            peer.output += "CSF25 ROUTE " + std::to_string(started ? matchRevision : 0) + " "
                + std::to_string(term) + " " + std::to_string(localId) + " " + std::to_string(backupId) + " "
                + std::to_string(ntohl(backupAddress.sin_addr.s_addr)) + " " + std::to_string(ntohs(backupAddress.sin_port)) + "\n";
            peer.routeTerm = term;
        }
        std::string values;
        for (const auto& spec : gameSettingSpecs)
            values += " " + std::to_string(settings.*(spec.value));
        // Explicit placement fields follow the original nine numeric fields.
        values += " " + std::to_string(static_cast<int>(settings.startingPlacementMode))
            + " " + std::to_string(settings.customStartingPlacementRounds);
        for (int id = 1; id <= maxPlayers; ++id)
            if (playerMask & (1u << (id - 1))) values += identityText(identities[id - 1]);
        // A slow peer finishes its current snapshot before the latest one is queued.
        // Intermediate edits coalesce instead of growing an unbounded output backlog.
        const bool initialMatch = started && peer.matchRevision != matchRevision;
        const auto stateMessage = [&](bool playing, std::uint64_t boardRev) {
            return "CSF25 STATE " + std::to_string(peer.id) + " " + std::to_string(playing ? 1 : 0)
                + " " + std::to_string(playerMask) + " " + std::to_string(boardRev)
                + " " + std::to_string(playing ? matchRevision : 0) + values + "\n";
        };
        // A quick restart may coalesce the lobby heartbeat. Reset before even
        // changing the board, using the revision this connection already knows.
        if (peer.matchRevision != 0 && (initialMatch || !started))
        {
            peer.output += stateMessage(false, peer.boardRevision);
            if (!started) peer.matchRevision = 0;
        }
        if (peer.boardRevision != boardRevision)
        {
            peer.output += "CSF25 BOARD " + std::to_string(boardRevision) + " " + boardPayload + "\n";
            peer.boardRevision = boardRevision;
        }
        if (initialMatch)
        {
            peer.output += "CSF25 MATCH " + std::to_string(boardRevision) + " "
                + std::to_string(matchRevision) + " " + matchPayload + "\n";
            peer.matchRevision = matchRevision;
            peer.output += "CSF25 DRAFT " + std::to_string(matchRevision) + " " + initialDraftPayload + "\n";
        }
        peer.output += stateMessage(started, boardRevision);
        if (started && draft && (!initialMatch || draft->revision() > 0))
        {
            std::ostringstream snapshot;
            snapshot << "CSF25 DRAFT " << matchRevision << ' ';
            draft->write(snapshot);
            peer.output += snapshot.str() + "\n";
        }
        if (started && draft && draft->phase() == MatchSetupPhase::ReadyForFirstTurn)
        {
            peer.output += "CSF25 VIEW " + std::to_string(matchRevision) + " " + std::to_string(draft->revision())
                + " " + viewPayload + "\n";
            std::ostringstream publicTurn;
            publicTurn << "CSF25 TURN " << matchRevision << ' ' << draft->revision() << ' ';
            turn->write(publicTurn);
            peer.output += publicTurn.str() + "\n";
            // The authenticated connection supplies the recipient, never a client payload.
            const auto* hand = draft->privateHand(peer.id);
            if (!hand) throw std::logic_error("Missing authoritative starting hand.");
            std::ostringstream privateMessage;
            privateMessage << "CSF25 HAND " << matchRevision << ' ' << draft->revision()
                << ' ' << peer.id << ' ' << handSize(*hand);
            for (int cards : *hand) privateMessage << ' ' << cards;
            for (int cards : draft->privateReserveDraw(peer.id)) privateMessage << ' ' << cards;
            // An unrelated player's revision cannot acknowledge this peer's request.
            privateMessage << ' ' << peer.lastAction;
            peer.output += privateMessage.str() + "\n";
        }
        peer.output += "CSF25 PRESENCE " + std::to_string(epoch) + " " + std::to_string(offline)
            + " " + std::to_string(paused) + " " + std::to_string(waiting) + "\n";
        peer.needsState = false;
    }
    bool stale(Peer& peer, std::uint64_t action, std::uint64_t expected, std::string& error) const
    {
        if (epoch == expected) return false;
        peer.lastAction = std::max(peer.lastAction, action);
        error = "Connection status changed. Review and try again.";
        return true;
    }
    bool available(int id) const
    {
        if (id == localId || seats[id-1].key.empty()) return false;
        return started ? disconnected(id) : !(playerMask & (1u << (id-1)));
    }
    void endMatch()
    {
        closing = false;
        playerMask &= ~offline;
        offline = 0;
        paused = 0;
        waiting = false;
        started = false;
        setup.reset();
        authoritativeSetup.reset();
        matchPayload.clear();
        viewPayload.clear();
        proposal.reset();
        clearDraft();
        resetBackup();
        ++term;
        broadcastState();
    }
    void updateHost()
    {
        bool changed = std::exchange(identityDirty, false);
        for (int i = 0; i < 16; ++i)
        {
            Socket socket = accept(listener.value, nullptr, nullptr);
            if (socket == invalidSocket) break;
            if (peers.size() >= 16 || !nonblocking(socket)) { closeSocket(socket); continue; }
#ifdef SO_NOSIGPIPE
            option(socket, SO_NOSIGPIPE);
#endif
            lowLatency(socket);
            Peer peer; peer.socket.reset(socket); peers.push_back(std::move(peer));
        }
        for (auto it = peers.begin(); it != peers.end();)
        {
            bool alive = receive(*it) && Clock::now() - it->lastReceived < (it->id == 0 ? 3s : 5s);
            std::string line;
            while (alive && takeLine(*it, line))
            {
                std::istringstream packet(line);
                std::string magic, kind, extra;
                packet >> magic >> kind;
                if (magic != "CSF25") { alive = false; break; }
                if (it->id == 0 && !it->claiming && kind == "JOIN")
                {
                    LobbyPlayer identity;
                    if (!readIdentity(packet, identity) || packet >> extra) { alive = false; break; }
                    if (started || std::popcount(playerMask) >= maxPlayers) { alive = false; break; }
                    // Do not start a match with a seat that never received its key.
                    for (int id = 1; id <= maxPlayers; ++id)
                    {
                        if (playerMask & (1u << (id-1))) continue;
                        if (std::any_of(peers.begin(), peers.end(), [id](const Peer& p) { return p.claiming == id; })) continue;
                        it->claiming = id;
                        break;
                    }
                    if (!it->claiming) { alive = false; break; }
                    auto& seat = seats[it->claiming-1];
                    seat = {lan::randomToken()};
                    if (seat.key.empty()) { alive = false; break; }
                    identity.id = it->claiming;
                    identities[identity.id-1] = identity;
                    it->challenge = "join";
                    it->output = "CSF25 SEAT " + std::to_string(identity.id) + " " + seat.key + "\n";
                }
                else if (!it->id && !it->claiming && kind == "RESUME")
                {
                    int id = 0;
                    std::string nonce;
                    if (!(packet >> id >> nonce) || packet >> extra || id < 1 || id > maxPlayers
                        || !lan::validToken(nonce) || !available(id)) { alive = false; break; }
                    const auto salt = lan::randomToken();
                    if (salt.empty()) { alive = false; break; }
                    it->claiming = id;
                    it->challenge = nonce + salt;
                    it->output = "CSF25 CHALLENGE " + salt + " "
                        + lan::proof(seats[id-1].key, "host" + it->challenge) + "\n";
                }
                else if (!it->id && it->claiming && kind == "PROOF")
                {
                    const int id = it->claiming;
                    auto& seat = seats[id-1];
                    std::string response;
                    if (!(packet >> response) || !available(id)
                        || !lan::matches(lan::proof(seat.key, "client" + it->challenge), response))
                    { alive = false; break; }
                    packet >> std::ws;
                    if (!packet.eof())
                    {
                        AddressSize size = sizeof(it->standby);
                        std::uint16_t port = 0;
                        if (!(packet >> port >> it->mobile) || packet >> extra ||
                            getpeername(it->socket.value,reinterpret_cast<sockaddr*>(&it->standby),&size) != 0)
                        { alive = false; break; }
                        it->supportsRouting = true; // Even devices unable to bind a backup port need ROUTE.
                        it->standby.sin_port = htons(port);
                    }
                    replication.dirty = true;
                    it->id = id;
                    it->lastAction = seat.lastAction;
                    if (it->challenge != "join")
                        it->output += "CSF25 RESUMED " + std::to_string(it->lastAction) + "\n";
                    it->claiming = 0;
                    it->challenge.clear();
                    setupError.clear();
                    playerMask |= 1u << (id-1);
                    offline &= ~(1u << (id-1));
                    seat.skippedTurn = 0;
                    refreshPause();
                    changed = true;
                }
                else if (it->id && (kind == "STORED" || kind == "GRANT"))
                    alive = acknowledge(*it,kind,packet);
                else if (it->id && kind == "YIELD")
                {
                    std::uint64_t generation = 0;
                    bool leaving = false;
                    if (!(packet >> generation >> leaving) || packet >> extra) { alive = false; break; }
                    if (leaving) it->standby.sin_port = 0;
                    if (it->id == backupId && (leaving || generation == term) && !expired())
                    {
                        resetBackup();
                        ++term;
                        broadcastState();
                    }
                }
                else if (it->id != 0 && kind == "IDENTITY")
                {
                    LobbyPlayer identity;
                    if (!readIdentity(packet, identity) || packet >> extra) { alive = false; break; }
                    // Socket ownership determines the slot; clients cannot rename another player.
                    if (!started)
                    {
                        identity.id = it->id;
                        identities[it->id - 1] = identity;
                        changed = true;
                    }
                }
                else if (it->id != 0 && (kind == "PLACE" || kind == "UPGRADE_PORT" || kind == "DEPLOY_SHIP" || kind == "BONUS" || kind == "SKIP_BONUS"))
                {
                    std::uint64_t match = 0, revision = 0, action = 0, expectedEpoch = 0;
                    board::VertexCoord node; int value = 0;
                    const auto actionKind = kind == "PLACE" ? SetupAction::Colony
                        : kind == "UPGRADE_PORT" ? SetupAction::Spaceport
                        : kind == "DEPLOY_SHIP" ? SetupAction::Ship
                        : kind == "BONUS" ? SetupAction::Bonus : SetupAction::Skip;
                    if (!readRevision(packet, match) || !readRevision(packet, revision) || !readRevision(packet, action) || !readRevision(packet, expectedEpoch))
                    { alive = false; break; }
                    if ((actionKind == SetupAction::Colony || actionKind == SetupAction::Spaceport || actionKind == SetupAction::Ship)
                        && !(packet >> node.x >> node.y)) { alive = false; break; }
                    if ((actionKind == SetupAction::Ship || actionKind == SetupAction::Bonus) && !(packet >> value))
                    { alive = false; break; }
                    if (packet >> extra) { alive = false; break; }
                    std::string error;
                    if (stale(*it, action, expectedEpoch, error) || !applySetupAction(it->id, match, revision, action, it->lastAction, node, actionKind, value, error))
                    {
                        std::ostringstream reply;
                        reply << "CSF25 REJECT " << match << ' ' << action << ' ' << std::quoted(error) << '\n';
                        it->output += reply.str();
                    }
                }
                else if (it->id != 0 && kind == "TURN_ACTION")
                {
                    std::uint64_t match = 0, revision = 0, action = 0, expectedEpoch = 0;
                    if (!readRevision(packet, match) || !readRevision(packet, revision) || !readRevision(packet, action) || !readRevision(packet, expectedEpoch))
                    { alive = false; break; }
                    TurnRequest request;
                    try { request = readTurnRequest(packet); }
                    catch (const std::exception&) { alive = false; break; }
                    std::string error;
                    if (stale(*it, action, expectedEpoch, error) || !applyTurnAction(it->id, match, revision, action, it->lastAction,
                        request, error))
                    {
                        std::ostringstream reply;
                        reply << "CSF25 REJECT " << match << ' ' << action << ' ' << std::quoted(error) << '\n';
                        it->output += reply.str();
                    }
                }
                else if (it->id == 0 || line != "CSF25 KEEP") alive = false;
            }
            if (alive) alive = flush(*it);
            if (!alive)
            {
                if (backupId && it->id == backupId)
                {
                    if (replication.sequence) { retry(); return; }
                    resetBackup();
                    ++term;
                }
                if (it->id != 0)
                {
                    dropped(*it);
                    changed = true;
                }
                it = peers.erase(it);
            }
            else ++it;
        }
        if (expired()) { retry(); return; }
        if (closing && !backupId) endMatch();
        if (!closing) chooseBackup();
        if (!backupId && proposal) confirm();
        if (changed || Clock::now() >= nextHeartbeat)
        {
            broadcastState(); nextHeartbeat = Clock::now() + 1s;
        }
        for (auto& peer : peers)
        {
            if (!peer.id) continue;
            if (peer.id == backupId && replication.retiring) continue;
            if (peer.needsState && peer.output.empty()) queueState(peer);
            if (peer.id == backupId)
            {
                if (closing) retireBackup(peer);
                else replicate(peer);
                // Avoid spending an extra frame of the lease waiting for a flush.
                if (!flush(peer)) { retry(); return; }
            }
        }
        message = !setupError.empty() ? setupError : started ? "Match started." : (!selectedBoard ? "Select a valid board before starting."
            : (std::popcount(playerMask) >= minPlayers
            ? "Lobby ready. The host can start the match." : "Waiting for at least one more player..."));
    }
    void updateClient()
    {
#ifdef STARFARERS_IOS
        if (retryEndpoint && server.socket.value==invalidSocket)
        {
            if (Clock::now()>=retryAt)
            {
                const auto endpoint=*retryEndpoint;
                retryEndpoint.reset();
                std::cerr << "[LAN] Retrying TCP connect once\n";
                connectTo(endpoint);
            }
            return;
        }
#endif
        if (state == State::Connecting && server.id == 0)
        {
            fd_set writable, errors; FD_ZERO(&writable); FD_ZERO(&errors);
            FD_SET(server.socket.value, &writable); FD_SET(server.socket.value, &errors);
            timeval timeout{};
            const int ready = select(static_cast<int>(server.socket.value + 1), nullptr, &writable, &errors, &timeout);
            if (ready < 0) { connectionFailed("TCP select failed",socketError()); return; }
            if (ready == 0)
            {
                if (Clock::now() >= deadline) connectionFailed("TCP connect timed out (15s)");
                return;
            }
            int error = 0; AddressSize size = sizeof(error);
            if (getsockopt(server.socket.value, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) != 0)
            { connectionFailed("TCP SO_ERROR lookup failed",socketError()); return; }
            if (error || FD_ISSET(server.socket.value, &errors))
            { connectionFailed("TCP connect failed",error); return; }
            message="TCP connected. Waiting for CSF25 lobby (5s idle timeout).";
            std::cerr << "[LAN] " << message << '\n';
            server.lastReceived = Clock::now();
            if (resuming)
            {
                server.challenge = lan::randomToken();
                if (server.challenge.empty()) { fail("Could not authenticate the connection."); return; }
                server.output = "CSF25 RESUME " + std::to_string(ticket.id) + " " + server.challenge + "\n";
            }
            else server.output = std::string(protocol) + " JOIN" + identityText(localIdentity) + "\n";
            identityDirty = false;
            // id -1 means TCP connected, awaiting the first authoritative snapshot.
            server.id = -1;
        }
        if (!flush(server)) { connectionFailed("TCP send failed",server.ioError); return; }
        if (!receive(server, 4 * maxBoardBytes))
        { connectionFailed(server.ioError ? "TCP receive failed" : "TCP stream ended or exceeded limit",server.ioError); return; }
        if (Clock::now() - server.lastReceived >= 5s)
        { connectionFailed("CSF25 receive timed out (5s idle)"); return; }
        std::string line;
        while (takeLine(server, line))
        {
            std::istringstream packet(line); std::string magic, kind, extra;
            packet >> magic >> kind;
            if (magic == "CSF25" && kind == "SEAT" && !resuming && !authenticated && !localId)
            {
                int id = 0;
                std::string key;
                if (!(packet >> id >> key) || packet >> extra || id < 1 || id > maxPlayers || !lan::validToken(key))
                { fail("Invalid seat assignment."); return; }
                remember(id, key);
                prove(lan::proof(key, "clientjoin"));
                authenticated = true;
                continue;
            }
            if (resuming && !authenticated)
            {
                if (magic == "CSF25" && kind == "CHALLENGE" && !server.challenge.empty())
                {
                    std::string salt, mac;
                    if (!(packet >> salt >> mac) || packet >> extra || !lan::validToken(salt)
                        || !lan::matches(lan::proof(ticket.key, "host" + server.challenge + salt), mac))
                    { connectionFailed("The last host could not be verified."); return; }
                    prove(lan::proof(ticket.key, "client" + server.challenge + salt));
                    server.challenge.clear();
                    continue;
                }
                if (magic != "CSF25" || kind != "RESUMED" || !server.challenge.empty()
                    || !readRevision(packet, nextAction) || packet >> extra)
                { fail("Invalid rejoin response."); return; }
                authenticated = true;
                continue;
            }
            if (magic == "CSF25" && kind == "ROUTE")
            {
                if (!route(packet)) { fail("Invalid or stale host route."); return; }
                continue;
            }
            if (magic == "CSF25" && kind == "REVOKE")
            {
                std::uint64_t generation = 0;
                if (!(packet >> generation) || packet >> extra || generation != term || backupId != localId)
                { fail("Invalid backup release."); return; }
                yieldBackup(false);
                continue;
            }
            if (magic == "CSF25" && (kind == "PULSE" || kind == "CHECK"))
            {
                try
                {
                    if (recoverPacket(kind,packet)) continue;
                }
                catch (const std::exception&) {} // Never log private payloads or parser fragments.
                fail("Invalid recovery checkpoint. Match paused.");
                return;
            }
            if (magic == "CSF25" && kind == "PRESENCE")
            {
                std::uint64_t generation = 0;
                unsigned missing = 0;
                int required = 0, wait = 0;
                if (!localId || pendingReady || pendingSetup || pendingBoard || !readRevision(packet, generation)
                    || !(packet >> missing >> required >> wait) || packet >> extra
                    || (missing & ~playerMask) || (missing & (1u << (localId-1)))
                    || (hostId && (missing & (1u << (hostId-1))))
                    || (!started && missing) || required < 0 || required > maxPlayers
                    || (required && !(missing & (1u << (required-1)))) || (wait != 0 && (wait != 1 || !required)))
                { fail("Invalid connection status."); return; }
                epoch = generation;
                offline = missing;
                paused = required;
                waiting = wait != 0;
                if (resuming)
                {
                    resuming = false;
                    state = State::Joined;
                    localIdentity = identities[localId-1];
                }
                continue;
            }
            if (magic == "CSF25" && kind == "REJECT")
            {
                std::uint64_t match = 0, action = 0; std::string reason;
                if (!readRevision(packet, match) || !readRevision(packet, action)
                    || !(packet >> std::quoted(reason)) || reason.size() > 128 || packet >> extra)
                { fail("Invalid placement response."); return; }
                if (match == matchRevision && action == pendingAction)
                { pendingAction = 0; placementError = reason; }
                continue;
            }
            if (magic == "CSF25" && kind == "VIEW")
            {
                std::uint64_t match = 0, revision = 0;
                if (!readRevision(packet, match) || !readRevision(packet, revision) || !started
                    || match != matchRevision || !pendingReady || revision != pendingReady->revision() || pendingView)
                { fail("Public discovery snapshot has no matching state."); return; }
                std::string payload; std::getline(packet >> std::ws, payload);
                try
                {
                    auto view = payload == viewPayload ? *setup : PublicMatchSetupSerializer::fromJson(payload, *selectedBoard);
                    if (!view.extends(*setup) || (revision == draft->revision() && view != *setup))
                        throw std::runtime_error("Discovery snapshot rewrites public history.");
                    pendingView = std::move(view); pendingViewRevision = revision; pendingViewPayload = std::move(payload);
                }
                catch (const std::exception& e) { fail(e.what()); return; }
                continue;
            }
            if (magic == "CSF25" && kind == "TURN")
            {
                std::uint64_t match = 0, revision = 0;
                if (!readRevision(packet, match) || !readRevision(packet, revision)
                    || !started || match != matchRevision || !pendingReady || pendingReady->revision() != revision
                    || !pendingView || pendingViewRevision != revision || pendingTurn)
                { fail("Turn snapshot has no matching public state."); return; }
                try
                {
                    auto received = MatchTurnController::read(packet, *pendingReady);
                    const auto& view = *pendingView;
                    if (!received.validDiscoverySnapshot(view, *pendingReady, topology(), &*setup, draft->revision()))
                        throw std::runtime_error("Invalid discovery provenance.");
                    if (!received.validFlightSnapshot(*pendingReady, topology(), view))
                        throw std::runtime_error("Flight snapshot disagrees with board geometry or movement history.");
                    if (received.total())
                    {
                        const auto claims = calculateProduction(topology(), view, pendingReady->boardState(), received.total(), received.turnNumber());
                        if ((claims.claims != received.report().claims || claims.friendshipBonuses != received.report().friendshipBonuses)) throw std::runtime_error("Production claims disagree with board geometry.");
                    }
                    if (turn && !received.extends(*turn, *pendingReady, *draft))
                        throw std::runtime_error("Turn snapshot rewrites history or transaction progress.");
                    if (turn && revision == draft->revision())
                    {
                        std::ostringstream oldWire, newWire; turn->write(oldWire); received.write(newWire);
                        if (oldWire.str() != newWire.str()) throw std::runtime_error("Changed turn at same revision.");
                    }
                    pendingTurn = std::move(received);
                }
                catch (const std::exception& e) { fail(e.what()); return; }
                continue;
            }
            if (magic == "CSF25" && kind == "HAND")
            {
                std::uint64_t match = 0, revision = 0; int recipient = 0, expectedSize = -1;
                ResourceHand hand{};
                if (!readRevision(packet, match) || !readRevision(packet, revision)
                    || !(packet >> recipient >> expectedSize)) { fail("Invalid private hand header."); return; }
                for (int& cards : hand)
                    if (!(packet >> cards) || cards < 0 || cards > 28) { fail("Invalid private hand count."); return; }
                ResourceHand draw{};
                for (int& n : draw)
                    if (!(packet >> n) || n < 0 || n > 3) { fail("Invalid private reserve receipt."); return; }
                std::uint64_t processed = 0;
                if (!readRevision(packet, processed) || processed > nextAction
                    || packet >> extra || !started || match != matchRevision || recipient != localId)
                { fail("Private hand has wrong match or recipient."); return; }
                auto& target = pendingReady ? pendingReady : draft;
                const auto& targetTurn = pendingReady ? pendingTurn : turn;
                if (target && targetTurn)
                {
                    const auto& report = targetTurn->report();
                    const int award = report.reserveCards.contains(recipient) ? report.reserveCards.at(recipient) : 0;
                    if (handSize(draw) != award || (turn && draft && report.completedRevision
                        && turn->report().completedRevision == report.completedRevision && draft->privateReserveDraw(localId) != draw))
                    { fail("Reserve receipt disagrees with Production."); return; }
                    if (draft && turn && revision > draft->revision())
                    {
                        const auto* old = draft->privateHand(localId);
                        if (!old || !targetTurn->validTradeHand(*turn, localId, *old, hand, revision - draft->revision()))
                        { fail("Private hand disagrees with player trading."); return; }
                    }
                    // Verify only a payment just promised by this recipient. Later
                    // legal actions can change affordability without closing the offer.
                    if (const auto& offer = targetTurn->pendingTrade(); offer)
                    {
                        const ResourceHand* payment = nullptr;
                        if (localId == offer->active && offer->version == revision) payment = &offer->terms.offeredByActive;
                        if (auto row = offer->responses.find(localId); row != offer->responses.end()
                            && row->second.version == revision && row->second.agreed())
                            payment = &(row->second.counter ? *row->second.counter : offer->terms).requestedFromPartner;
                        if (payment && !PlayerTradeRules::covers(hand, *payment))
                        { fail("Private hand cannot cover submitted trade."); return; }
                    }
                    // A single shipyard action has an exact, public cost. Verify the
                    // recipient's composition too, including an unchanged opponent hand.
                    if (draft && turn && revision == draft->revision() + 1
                        && target->boardState().paidSpaceportCount() > draft->boardState().paidSpaceportCount())
                    {
                        const bool payer = target->boardState().spaceportCount(localId) > draft->boardState().spaceportCount(localId);
                        const auto* old = draft->privateHand(localId);
                        for (int i = 0; i < 5; ++i)
                            if (!old || hand[i] != (*old)[i] - (payer ? spaceportCost[i] : 0))
                            { fail("Private hand disagrees with Spaceport purchase."); return; }
                    }
                    for (int i = 0; i < 5; ++i)
                        if ((revision == report.completedRevision && draw[i] > hand[i]) || hand[i] + targetTurn->supply()[i] > (target->order().size() <= 4 ? 20 : 28))
                        { fail("Private hand and supply exceed physical inventory."); return; }
                }
                if (!target || (pendingReady && !pendingTurn) || target->revision() != revision || !target->players().contains(recipient)
                    || expectedSize != target->players().at(recipient).resourceCount || handSize(hand) != expectedSize
                    || !target->applyPrivateHand(recipient, hand, draw))
                { fail("Private hand does not match public setup."); return; }
                if (pendingReady)
                {
                    draft = std::move(pendingReady); pendingReady.reset();
                    turn = std::move(pendingTurn); pendingTurn.reset();
                    if (pendingView) { setup = std::move(pendingView); pendingView.reset(); viewPayload = std::move(pendingViewPayload); }
                }
                if (pendingAction && processed == pendingAction && draft->revision() > pendingActionRevision) pendingAction = 0;
                continue;
            }
            if (magic == "CSF25" && kind == "DRAFT")
            {
                std::uint64_t match = 0;
                if (!readRevision(packet, match)) { fail("Invalid draft match ID."); return; }
                if (started && match < matchRevision) continue;
                if (match == 0 || match != (pendingSetup ? pendingMatchRevision : matchRevision)
                    || (!started && (!pendingSetup || !pendingDraft.empty())))
                { fail("Draft arrived without its match."); return; }
                std::string payload; std::getline(packet >> std::ws, payload);
                // At most 10,000 board hexes; each serialized node uses fewer than 40 bytes.
                if (payload.size() > 1024 * 1024) { fail("Draft snapshot too large."); return; }
                if (!started) pendingDraft = std::move(payload);
                else
                {
                    try
                    {
                        std::istringstream data(payload);
                        auto received = StartingColonyDraft::read(data, *selectedBoard, draft->plan(), draft->order(), settings, true);
                        if (received.revision() >= draft->revision())
                        {
                            if (!received.extends(*draft)) throw std::runtime_error("Draft rewrites accepted placements.");
                            if (received.revision() == draft->revision())
                            {
                                std::ostringstream oldWire, newWire; draft->write(oldWire); received.write(newWire);
                                if (oldWire.str() != newWire.str()) throw std::runtime_error("Changed public state at the same revision.");
                            }
                            if (pendingReady && !received.extends(*pendingReady))
                                throw std::runtime_error("Snapshot rewrites pending ready state.");
                            if (received.phase() == MatchSetupPhase::ReadyForFirstTurn)
                            {
                                // Keep the last visible phase until the matching owner-only hand arrives.
                                if (const auto* hand = draft->privateHand(localId); hand && received.revision() == draft->revision()
                                    && !received.applyPrivateHand(localId, *hand, draft->privateReserveDraw(localId)))
                                    throw std::runtime_error("Snapshot rewrites private hand size.");
                                pendingTurn.reset(); pendingView.reset();
                                pendingReady = std::move(received);
                            }
                            else
                            {
                                draft = std::move(received);
                                if (pendingAction && draft->revision() > pendingActionRevision) pendingAction = 0;
                            }
                        }
                    }
                    catch (const std::exception& e) { fail(e.what()); return; }
                }
                continue;
            }
            if (magic == "CSF25" && kind == "BOARD")
            {
                std::uint64_t revision = 0;
                std::string payload;
                if (started || pendingBoard || pendingSetup || !readRevision(packet, revision) || !(packet >> payload) || packet >> extra
                    || revision <= boardRevision)
                { fail("Invalid board update from the LAN host."); return; }
                try { pendingBoard = decodeBoard(payload); }
                catch (const std::exception& exception)
                { fail(std::string("Invalid board from the LAN host: ") + exception.what()); return; }
                pendingBoardRevision = revision;
                continue;
            }
            if (magic == "CSF25" && kind == "MATCH")
            {
                std::uint64_t boardRev = 0, matchRev = 0;
                if (started || pendingSetup || !readRevision(packet, boardRev) || !readRevision(packet, matchRev)
                    || boardRev == 0 || boardRev != (pendingBoard ? pendingBoardRevision : boardRevision)
                    || matchRev <= matchRevision)
                { fail("Invalid or stale match update from the LAN host."); return; }
                std::string payload;
                std::getline(packet >> std::ws, payload);
                try
                {
                    const auto& board = pendingBoard ? pendingBoard : selectedBoard;
                    if (!board) throw std::runtime_error("Match arrived before its board.");
                    pendingSetup = PublicMatchSetupSerializer::fromJson(payload, *board);
                    if (!pendingSetup->discovery.records().empty()) throw std::runtime_error("Initial match includes discoveries.");
                    viewPayload = payload; // Cache only already validated public bytes; never a hidden-board checksum.
                    pendingMatchRevision = matchRev;
                }
                catch (const std::exception& e)
                { fail(std::string("Invalid match setup from the LAN host: ") + e.what()); return; }
                continue;
            }
            int id = 0, playing = 0; unsigned int mask = 0;
            std::uint64_t revision = 0;
            std::uint64_t matchRev = 0;
            if (!(packet >> id >> playing >> mask) || !readRevision(packet, revision) || !readRevision(packet, matchRev)
                || magic != "CSF25" || kind != "STATE" || id < 1 || id > maxPlayers
                || (playing != 0 && playing != 1) || mask > 63 || id == hostId || (hostId && !(mask & (1u << (hostId-1))))
                || !(mask & (1u << (id - 1))) || (playing && std::popcount(mask) < minPlayers)
                || (authenticated && id != ticket.id) || (localId != 0 && localId != id))
            { fail("Invalid response from the LAN host. Try again."); return; }
            GameSettings receivedSettings;
            for (const auto& spec : gameSettingSpecs)
            {
                if (!(packet >> receivedSettings.*(spec.value)))
                { fail("Invalid settings from the LAN host. Try again."); return; }
            }
            int placementMode = -1;
            if (!(packet >> placementMode >> receivedSettings.customStartingPlacementRounds)
                || placementMode < 0 || placementMode > 2)
            { fail("Invalid placement settings from the LAN host. Try again."); return; }
            receivedSettings.startingPlacementMode = static_cast<StartingPlacementMode>(placementMode);
            std::array<LobbyPlayer, maxPlayers> receivedIdentities{};
            for (int slot = 1; slot <= maxPlayers; ++slot)
            {
                if (!(mask & (1u << (slot - 1)))) continue;
                auto& identity = receivedIdentities[slot - 1];
                identity.id = slot;
                if (!readIdentity(packet, identity))
                { fail("Invalid player identity from the LAN host. Try again."); return; }
            }
            if (packet >> extra || !validGameSettings(receivedSettings)
                || revision != (pendingBoard ? pendingBoardRevision : boardRevision)
                || (playing && revision == 0)
                || (!playing && (matchRev != 0 || pendingSetup || !pendingDraft.empty()))
                || (playing && (matchRev == 0 || matchRev != (pendingSetup ? pendingMatchRevision : matchRevision)))
                || (playing && !pendingSetup && !setup)
                || (started && playing && revision != boardRevision)
                || (started && playing && receivedIdentities != identities)
                || (started && playing && receivedSettings != settings))
            { fail("Invalid settings from the LAN host. Try again."); return; }
            const auto& startBoard = pendingBoard ? pendingBoard : selectedBoard;
            // The checks above freeze board revision, roster and settings during play.
            if (playing && !startBoard) { fail("Missing starting board."); return; }
            if (playing && !started)
            {
                try
                {
                    if (pendingDraft.empty()) throw std::runtime_error("Missing initial draft snapshot.");
                    std::vector<int> roster;
                    for (const auto& player : receivedIdentities) if (player.id) roster.push_back(player.id);
                    std::istringstream data(pendingDraft);
                    const auto plan = calculateStartingPlacementPlan(*startBoard, receivedSettings, std::popcount(mask));
                    if (!plan.valid) throw std::runtime_error("Invalid starting placement plan from the LAN host.");
                    draft = StartingColonyDraft::read(data, *startBoard, plan, roster, receivedSettings);
                    if (draft->revision() != 0) throw std::runtime_error("Initial draft must be empty.");
                    pendingDraft.clear();
                }
                catch (const std::exception& e) { fail(e.what()); return; }
            }
            // Commit settings and start flag together, after the entire snapshot validates.
            if (pendingSetup)
            {
                setup = std::move(pendingSetup);
                pendingSetup.reset();
                matchRevision = pendingMatchRevision;
                epoch = 0;
            }
            if (!playing) { setup.reset(); authoritativeSetup.reset(); pendingView.reset(); clearDraft(); }
            settings = receivedSettings;
            if (pendingBoard)
            {
                selectedBoard = std::move(pendingBoard);
                pendingBoard.reset();
                boardRevision = revision;
            }
            identities = receivedIdentities;
            localId = id; playerMask = mask; started = playing != 0;
            if (direct && state==State::Connecting) std::cerr << "[LAN] CSF25 lobby joined\n";
            if (!resuming) state = State::Joined;
            message = started ? "Match started." : "Connected. Waiting for the host to start.";
        }
        if (!flush(server)) { connectionFailed("TCP send failed",server.ioError); return; }
        if (state == State::Connecting && Clock::now() >= deadline)
        { connectionFailed("CSF25 join timed out (15s total)"); return; }
        if (state == State::Joined && identityDirty)
        {
            if (!started) server.output += "CSF25 IDENTITY" + identityText(localIdentity) + "\n";
            identityDirty = false;
        }
        if (state == State::Joined && Clock::now() >= nextHeartbeat)
        {
            server.output += "CSF25 KEEP\n"; nextHeartbeat = Clock::now() + 1s;
        }
    }
};

LanLobby::LanLobby(std::uint16_t port, std::filesystem::path catalogPath, CatalogReader reader)
    : impl(std::make_unique<Impl>(port, std::move(catalogPath), reader)) {}
LanLobby::~LanLobby() = default;
void LanLobby::begin() { impl->search(); }
void LanLobby::hostGame()
{
    impl->clear();
    impl->host();
}
void LanLobby::hostParty()
{
    impl->clear();
    impl->host(true);
}
LanLobby::Interface LanLobby::interfaceMode() const
{
    if (impl->hostId) return Interface::Standard;
    return impl->state == State::Hosting ? Interface::Display : Interface::Controller;
}
const std::string& LanLobby::discoveryError() const { return impl->discoveryWarning; }
std::uint16_t LanLobby::listeningPort() const { return impl->state==State::Hosting && !impl->expired() ? impl->gamePort : 0; }
const std::vector<std::string>& LanLobby::hostAddresses() const { return impl->addresses; }

void LanLobby::joinDirect(const std::string& ipv4, const std::string& port)
{
    impl->clear();
    impl->direct = true;
    if (!impl->networkReady) { impl->fail("Network initialization failed."); return; }
    std::uint16_t number = 0;
    const auto [end, error] = std::from_chars(port.data(), port.data()+port.size(), number);
    if (error != std::errc{} || end != port.data()+port.size() || !number || port.size()>5)
    {
        impl->fail("Enter a TCP port from 1 to 65535.");
        return;
    }
    auto endpoint = address(number);
    if (ipv4.find('\0') != std::string::npos || inet_pton(AF_INET, ipv4.c_str(), &endpoint.sin_addr) != 1
        || (ntohl(endpoint.sin_addr.s_addr) >> 24) == 0 || (ntohl(endpoint.sin_addr.s_addr) >> 24) >= 224)
    {
        impl->fail("Enter the host IPv4 address, for example 192.168.1.12.");
        return;
    }
    std::cerr << "[LAN] Direct join " << ipv4 << ':' << number << '\n';
#ifdef STARFARERS_IOS
    // iOS only, after explicit Connect. UDP connect selects a route without
    // sending a packet. Its result is not a permission decision (TN3179).
    SocketOwner probe;
    if (openSocket(probe, SOCK_DGRAM))
    {
        const int result=::connect(probe.value,reinterpret_cast<const sockaddr*>(&endpoint),sizeof(endpoint));
        const int error=result==0 ? 0 : socketError();
        std::cerr << "[LAN] UDP local network probe returned " << result << ", errno=" << error << '\n';
        sockaddr_in source{};
        AddressSize size=sizeof(source);
        char ip[INET_ADDRSTRLEN]{};
        if (getsockname(probe.value,reinterpret_cast<sockaddr*>(&source),&size)==0 &&
            inet_ntop(AF_INET,&source.sin_addr,ip,sizeof(ip)))
            std::cerr << "[LAN] Selected source IPv4 " << ip << '\n';
    }
    else
    {
        const int error=socketError();
        std::cerr << "[LAN] UDP probe setup failed, errno=" << error << '\n';
    }
    impl->retryEndpoint=endpoint;
#endif
    impl->connectTo(endpoint);
}
void LanLobby::setMobileDevice(bool mobile) { impl->mobile = mobile; }
int LanLobby::hostPlayerId() const { return impl->hostId; }
int LanLobby::backupPlayerId() const { return impl->backupId; }
bool LanLobby::migrating() const { return impl->promoting || impl->expired(); }
bool LanLobby::backupReady() const
{
    if (!impl->backupId || migrating()) return false;
    const auto& r = impl->replication;
    if (state() != State::Hosting) return impl->standbyImage.has_value();
    return r.stored && r.stored == r.sequence && !r.dirty && !r.retiring && !impl->proposal;
}
bool LanLobby::canRejoin() const
{
    return impl->ticket.id != 0 && (impl->state == State::Idle || impl->state == State::Error || impl->resuming);
}
bool LanLobby::rejoining() const { return impl->resuming; }
bool LanLobby::rejoinLastLobby()
{
    if (!canRejoin()) return false;
    const auto discovered = impl->recoveryRoute;
    impl->clear();
    impl->resuming = true;
    impl->direct = true;
    const bool fallback = impl->tryFallback && impl->ticket.fallback.sin_port;
    impl->tryFallback = !fallback;
    impl->connectTo(discovered.value_or(fallback ? impl->ticket.fallback : impl->ticket.endpoint));
    return true;
}
void LanLobby::suspend()
{
    if (impl->state == State::Hosting)
    {
        if (impl->started && impl->backupId && impl->replication.sequence)
        {
            impl->retry();
            return;
        }
        impl->resetBackup();
        // Keep the listener, credentials and authoritative state. Discard buffered input.
        for (const auto& peer : impl->peers) impl->dropped(peer);
        impl->peers.clear();
    }
    else if (impl->authenticated || impl->resuming)
    {
        if (impl->promoting) return;
        impl->yieldBackup(true);
        impl->retry();
        impl->reconnectAt = Clock::now();
    }
    else if (impl->state == State::Searching || impl->state == State::Connecting) leave();
}
bool LanLobby::connected(int id) const
{
    return id >= 1 && id <= maxPlayers && (impl->playerMask & (1u << (id-1))) && !impl->disconnected(id);
}
int LanLobby::pausedFor() const { return impl->paused; }
bool LanLobby::waiting() const { return impl->waiting; }
bool LanLobby::waitForPlayer()
{
    if (state() != State::Hosting || !pausedFor() || migrating()) return false;
    impl->replication.dirty = true;
    impl->waiting = true;
    impl->broadcastState();
    return true;
}
bool LanLobby::canSkipPlayer() const
{
    return state() == State::Hosting && !migrating() && !impl->closing && !impl->proposal && pausedFor() && impl->turn
        && !impl->turn->requiresPresence(pausedFor(), *impl->draft, impl->topology(), *impl->setup);
}
bool LanLobby::skipPlayerTurn()
{
    if (!canSkipPlayer()) return false;
    impl->replication.dirty = true;
    impl->seats[pausedFor()-1].skippedTurn = impl->turn->turnNumber();
    impl->refreshPause();
    return true;
}
bool LanLobby::returnToLobby()
{
    if (state() != State::Hosting || !impl->started || (!pausedFor() && !(impl->turn && impl->turn->winner(*impl->draft))))
        return false;
    if (migrating()) return false;
    // Do not reuse seats or start another game until the old standby disarms.
    if (impl->backupId) impl->closing = true;
    else impl->endMatch();
    return true;
}
void LanLobby::leave()
{
    impl->yieldBackup(true);
    impl->tryFallback = false;
    impl->clear(); impl->state = State::Idle;
    impl->message = "Join or host a game on your local network.";
}
void LanLobby::update()
{
    update(std::chrono::duration<float>(Clock::now()-impl->lastTick).count());
}
void LanLobby::update(float elapsedSeconds)
{
    impl->lastTick=Clock::now();
    if (impl->state == State::Idle || impl->state == State::Error) return;
    if (impl->promoting) { impl->promote(); return; }
    if (impl->expired()) { impl->retry(); return; }
    if (impl->state == State::Reconnecting)
    {
        if (impl->ticket.match) impl->discover();
        if (Clock::now() >= impl->reconnectAt) rejoinLastLobby();
        return;
    }
    if (impl->state == State::Searching || impl->state == State::Hosting) impl->discover();
    if (impl->state == State::Searching && Clock::now() >= impl->deadline) impl->host();
    if (impl->state == State::Hosting)
    {
        impl->updateHost();
        if (impl->state != State::Hosting) return;
        impl->publish(impl->automatic && impl->playerMask==1 ? lan::Role::Automatic : lan::Role::Host);
        impl->advance(elapsedSeconds);
        if (!impl->started && impl->setupError.empty())
        {
            const auto plan = startingPlacementPlan();
            if (!plan.valid) impl->message = plan.error;
        }
    }
    else if (impl->state == State::Connecting || impl->state == State::Joined)
        impl->updateClient();
}
bool LanLobby::canStart() const
{
    return impl->state == State::Hosting && !impl->started && startingPlacementPlan().valid;
}
StartingPlacementResult LanLobby::startingPlacementPlan() const
{
    if (impl->selectedBoard)
    {
        const int count = std::popcount(impl->playerMask);
        if (!impl->cachedPlacement || impl->placementBoardRevision != impl->boardRevision
            || impl->placementSettings != impl->settings || impl->cachedPlacement->playerCount != count)
        {
            impl->cachedPlacement = calculateStartingPlacementPlan(*impl->selectedBoard, impl->settings, count);
            impl->placementBoardRevision = impl->boardRevision;
            impl->placementSettings = impl->settings;
        }
        return *impl->cachedPlacement;
    }
    StartingPlacementResult result;
    result.mode = impl->settings.startingPlacementMode;
    result.playerCount = std::popcount(impl->playerMask);
    result.error = "Starting setup unavailable: select a board.";
    return result;
}
bool LanLobby::startMatch(std::optional<std::uint32_t> fixedSeed)
{
    if (impl->state != State::Hosting || impl->started) return false;
    // Revalidate the authoritative inputs even if a preview was already calculated.
    const auto plan = impl->selectedBoard ? calculateStartingPlacementPlan(
        *impl->selectedBoard, impl->settings, std::popcount(impl->playerMask)) : startingPlacementPlan();
    if (!plan.valid)
    {
        impl->setupError = plan.error;
        return false;
    }
    try
    {
        // Only the host touches the local catalog or chooses a seed.
        const auto catalog = impl->readCatalog(impl->catalogPath);
        if (!fixedSeed)
        {
            if (const auto value = seedEnvironment())
            {
                const auto& text = *value;
                std::uint32_t parsed = 0;
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
                if (error != std::errc{} || end != text.data() + text.size())
                    throw std::runtime_error("STARFARERS_SEED must be an integer from 0 to 4294967295.");
                fixedSeed = parsed;
            }
        }
        const auto seed = fixedSeed ? *fixedSeed : static_cast<std::uint32_t>(std::random_device{}());
        auto hiddenSeed = static_cast<std::uint32_t>(std::random_device{}());
        if (const auto value = seedEnvironment("STARFARERS_DISCOVERY_SEED"))
        {
            const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), hiddenSeed);
            if (error != std::errc{} || end != value->data() + value->size())
                throw std::runtime_error("STARFARERS_DISCOVERY_SEED must be an unsigned 32-bit integer.");
        }
        auto full = generateMatchSetup(*impl->selectedBoard, catalog, hiddenSeed);
        MatchSetupSerializer::validate(full, *impl->selectedBoard);
        auto setup = publicMatchSetup(full, DiscoveryState(*impl->selectedBoard));
        auto payload = PublicMatchSetupSerializer::toJson(setup, *impl->selectedBoard);
        StartingColonyDraft draft(*impl->selectedBoard, plan, shuffledDraftOrder(players(), seed), impl->settings);
        HostResourceReserve reserve(plan.playerCount, HostResourceReserve::seedFromEnvironment(), catalog.discs.at(DiscPool::Reserve));
        // Validate configured grants before anyone invests time in the starting draft.
        auto inventoryCheck = reserve;
        ResourceHand configured{impl->settings.startingOre, impl->settings.startingFuel, impl->settings.startingCarbon,
            impl->settings.startingFood, impl->settings.startingGoods};
        for (int& n : configured) n *= plan.playerCount;
        inventoryCheck.takeSupply(configured);
        impl->clearDraft();
        impl->draft = std::move(draft);
        impl->resourceReserve = std::move(reserve);
        std::ostringstream initialDraft;
        impl->draft->write(initialDraft);
        impl->initialDraftPayload = initialDraft.str();
        impl->authoritativeSetup = std::move(full); impl->publicSeed = seed;
        impl->encounterSeed = fixedSeed ? (*fixedSeed ^ 0x454e4354u) : static_cast<std::uint32_t>(std::random_device{}());
        impl->setup = std::move(setup);
        impl->viewPayload = payload;
        impl->matchPayload = std::move(payload);
        impl->matchRevision = ++impl->nextMatchRevision;
        impl->setupError.clear();
        impl->epoch = 0;
        impl->started = true;
        ++impl->term;
        impl->chooseBackup();
        impl->broadcastState();
        std::clog << "Match seed: " << seed << '\n';
        return true;
    }
    catch (const std::exception& e)
    {
        impl->setupError = std::string("Cannot start match: ") + e.what();
        impl->message = impl->setupError;
        std::cerr << impl->setupError << '\n';
        return false;
    }
}
const std::optional<PublicMatchSetup>& LanLobby::matchSetup() const { return impl->setup; }
const std::optional<StartingColonyDraft>& LanLobby::colonyDraft() const { return impl->draft; }
std::uint64_t LanLobby::matchId() const { return impl->matchRevision; }
bool LanLobby::placementPending() const { return impl->pendingAction != 0 || impl->proposal.has_value(); }
const std::string& LanLobby::placementError() const { return impl->placementError; }
bool LanLobby::requestColony(board::VertexCoord node) { return requestSetupAction(SetupAction::Colony, node); }
bool LanLobby::requestStartingSpaceport(board::VertexCoord node) { return requestSetupAction(SetupAction::Spaceport, node); }
bool LanLobby::requestStartingShip(ShipType type, board::VertexCoord node)
{ return requestSetupAction(SetupAction::Ship, node, static_cast<int>(type)); }
bool LanLobby::requestStartingBonus(ShipUpgrade upgrade)
{ return requestSetupAction(SetupAction::Bonus, {}, static_cast<int>(upgrade)); }
bool LanLobby::requestSkipBonus() { return requestSetupAction(SetupAction::Skip); }
const std::optional<MatchTurnController>& LanLobby::turn() const { return impl->turn; }
bool LanLobby::requestTurnAction(TurnAction kind, int target, const ResourceHand& discard)
{ return requestTurnAction(TurnRequest{kind, target, discard}); }
bool LanLobby::requestTurnAction(const TurnRequest& request)
{
    if (!impl->localId) return false;
    if (migrating() || pausedFor() || impl->resuming || placementPending() || !impl->turn || !impl->draft) return false;
    if (request.action==TurnAction::Roll || request.action==TurnAction::ShakeMothership ||
        (request.action==TurnAction::ChooseEncounter && impl->turn->automaticAction(*impl->draft))) return false;
    const auto malformed = turnRequestRejection(request);
    if (!malformed.empty()) { impl->placementError = malformed; return false; }
    const auto action = ++impl->nextAction;
    if (impl->state == State::Hosting)
        return impl->applyTurnAction(impl->localId, impl->matchRevision, impl->draft->revision(), action,
            impl->hostLastAction, request, impl->placementError);
    if (impl->state != State::Joined) return false;
    impl->placementError.clear();
    impl->pendingAction = action; impl->pendingActionRevision = impl->draft->revision();
    std::ostringstream packet;
    packet << "CSF25 TURN_ACTION " << impl->matchRevision << ' ' << impl->draft->revision() << ' '
        << action << ' ' << impl->epoch << ' ';
    writeTurnRequest(packet, request);
    impl->server.output += packet.str() + "\n";
    return true;
}
bool LanLobby::requestSetupAction(SetupAction kind, board::VertexCoord node, int value)
{
    if (!impl->localId) return false;
    if (migrating() || pausedFor() || impl->resuming || placementPending()) return false;
    if (!impl->started || !impl->draft) { impl->placementError = "Starting setup is not active."; return false; }
    const auto& draft = *impl->draft;
    const int id = impl->localId;
    const char* command = "";
    switch (kind)
    {
    case SetupAction::Colony: command = "PLACE"; impl->placementError = draft.rejection(id, node); break;
    case SetupAction::Spaceport: command = "UPGRADE_PORT"; impl->placementError = draft.spaceportRejection(id, node); break;
    case SetupAction::Ship: command = "DEPLOY_SHIP"; impl->placementError = draft.shipRejection(id, static_cast<ShipType>(value), node); break;
    case SetupAction::Bonus: command = "BONUS"; impl->placementError = draft.bonusRejection(id, static_cast<ShipUpgrade>(value)); break;
    case SetupAction::Skip: command = "SKIP_BONUS"; impl->placementError = draft.bonusRejection(id, std::nullopt); break;
    }
    if (!impl->placementError.empty()) return false;
    const auto action = ++impl->nextAction;
    if (impl->state == State::Hosting)
        return impl->applySetupAction(id, impl->matchRevision, draft.revision(),
            action, impl->hostLastAction, node, kind, value, impl->placementError);
    if (impl->state != State::Joined) return false;
    impl->pendingAction = action;
    impl->pendingActionRevision = draft.revision();
    std::ostringstream packet;
    packet << "CSF25 " << command << ' ' << impl->matchRevision << ' ' << draft.revision() << ' ' << action << ' ' << impl->epoch;
    if (kind == SetupAction::Colony || kind == SetupAction::Spaceport || kind == SetupAction::Ship)
        packet << ' ' << node.x << ' ' << node.y;
    if (kind == SetupAction::Ship || kind == SetupAction::Bonus) packet << ' ' << value;
    impl->server.output += packet.str() + "\n";
    return true;
}
const std::string& LanLobby::setupError() const { return impl->setupError; }
bool LanLobby::setSettings(const GameSettings& settings)
{
    if (impl->state != State::Hosting || impl->started || !validGameSettings(settings)) return false;
    if (impl->settings != settings)
    {
        impl->settings = settings;
        impl->setupError.clear();
        impl->broadcastState();
    }
    return true;
}
const GameSettings& LanLobby::settings() const { return impl->settings; }
bool LanLobby::setBoard(const board::BoardDefinition& definition)
{
    if (impl->state != State::Hosting || impl->started) return false;
    try
    {
        validateBoard(definition);
        const auto json = board::BoardSerializer::toJson(definition);
        if (json.size() > maxBoardBytes) throw std::runtime_error("LAN boards must fit within 2 MiB of JSON.");
        // Round-trip before committing so host and clients use the same serializable data.
        auto normalized = board::BoardSerializer::fromJson(json);
        if (impl->selectedBoard != normalized)
        {
            impl->boardPayload = encodeBoard(json);
            impl->selectedBoard = std::move(normalized);
            ++impl->boardRevision;
            impl->broadcastState();
        }
        impl->boardError.clear();
        impl->setupError.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        impl->boardError = exception.what();
        return false;
    }
}
const std::optional<board::BoardDefinition>& LanLobby::selectedBoard() const { return impl->selectedBoard; }
const std::string& LanLobby::boardError() const { return impl->boardError; }
bool LanLobby::setIdentity(const std::string& name, PlayerColor color)
{
    if (impl->started || interfaceMode() == Interface::Display || !validName(name)) return false;
    if (impl->localIdentity.name == name && impl->localIdentity.color == color) return true;
    impl->localIdentity.name = name;
    impl->localIdentity.color = color;
    impl->identityDirty = true;
    if (impl->state == State::Hosting)
    {
        auto& host = impl->identities[impl->localId-1];
        host = impl->localIdentity;
        host.id = impl->localId;
    }
    return true;
}
std::vector<LobbyPlayer> LanLobby::roster() const
{
    std::vector<LobbyPlayer> result;
    for (int id : players()) result.push_back(impl->identities[id - 1]);
    return result;
}
bool LanLobby::matchStarted() const { return impl->started && !impl->resuming; }
LanLobby::State LanLobby::state() const { return impl->state; }
int LanLobby::localPlayerId() const { return impl->localId; }
const std::string& LanLobby::status() const { return impl->message; }
std::vector<int> LanLobby::players() const
{
    std::vector<int> result;
    for (int id = 1; id <= maxPlayers; ++id)
        if (impl->playerMask & (1u << (id - 1))) result.push_back(id);
    return result;
}
