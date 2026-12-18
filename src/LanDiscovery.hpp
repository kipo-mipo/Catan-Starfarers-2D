#pragma once

#include <charconv>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lan
{
inline constexpr char serviceType[] = "_starfarers._tcp";
enum class Role : char { Candidate='C', Automatic='A', Host='H', Recovery='R' };

struct Service
{
    Role role;
    std::uint64_t id;
    std::uint32_t ipv4; // network byte order
    std::uint16_t port; // host byte order
};

// DNS-SD names are independent of the player's identity and private match state.
inline std::string name(Role role, std::uint64_t id)
{
    return std::string("CSF25-")+char(role)+"-"+std::to_string(id);
}

inline std::optional<Service> parse(std::string_view label)
{
    if (!label.starts_with("CSF25-") || label.size()<9 || label[7]!='-') return {};
    const auto role=Role(label[6]);
    if (role!=Role::Candidate && role!=Role::Automatic && role!=Role::Host && role!=Role::Recovery) return {};
    std::uint64_t id;
    const auto end=label.data()+label.size();
    auto result=std::from_chars(label.data()+8,end,id);
    if (result.ec!=std::errc{} || result.ptr!=end) return {};
    return Service{role,id,0,0};
}

// Established lobbies win over candidates. Break ties by session ID, never
// move a host that has already accepted another player.
inline std::optional<Service> winner(const std::vector<Service>& offers, Role self, std::uint64_t id)
{
    if (self==Role::Host) return {};
    std::optional<Service> best;
    auto rank=[](Role r){ return r==Role::Host ? 0 : r==Role::Automatic ? 1 : 2; };
    for (const auto& s:offers)
    {
        if (s.role==Role::Recovery || s.id==id || !s.port || !s.ipv4) continue;
        if (rank(s.role)>rank(self) || (s.role==self && s.id>=id)) continue;
        if (!best || rank(s.role)<rank(best->role) || (s.role==best->role && s.id<best->id)) best=s;
    }
    return best;
}

struct Discovery
{
    virtual ~Discovery()=default;
    // Empty name withdraws the publication. Only the lobby thread calls these.
    virtual void publish(const std::string& label, std::uint16_t port)=0;
    virtual void poll()=0;
    std::vector<Service> offers;
    std::string error;
};
std::unique_ptr<Discovery> browse(std::uint32_t interfaceIndex=0);
}
