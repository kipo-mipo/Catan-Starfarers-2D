#include "LanDiscovery.hpp"
#include <dns_sd.h>
#include <arpa/inet.h>
#include <poll.h>
#include <iostream>
#include <map>

namespace lan
{
namespace
{
// Shared daemon connection, pumped by the foreground game loop. No worker
// callbacks survive destruction, and no application multicast sockets.
struct Operation
{
    DNSServiceRef ref=nullptr;
    Operation()=default;
    Operation(const Operation&)=delete;
    ~Operation() { reset(); }
    void reset()
    {
        if (ref) DNSServiceRefDeallocate(ref);
        ref=nullptr;
    }
};

class Bonjour final : public Discovery
{
    struct Lookup
    {
        Bonjour* owner;
        Service service;
        Operation resolve, address;
    };
    Operation connection, browser, registration;
    std::map<std::pair<uint32_t,std::string>,Lookup> lookups;

    void report(const char* stage, int code)
    {
        error=std::string("Bonjour ")+stage+" ("+std::to_string(code)+"). Check Local Network or join by IP.";
        std::cerr << "[LAN] " << error << '\n';
    }

    static void addressFound(DNSServiceRef,DNSServiceFlags flags,uint32_t,DNSServiceErrorType err,
                             const char*,const sockaddr* addr,uint32_t,void* context)
    {
        auto& item=*static_cast<Lookup*>(context);
        if (err) { std::cerr << "[LAN] Bonjour IPv4 lookup " << err << '\n'; return; }
        if (!addr || addr->sa_family!=AF_INET) return;
        const auto ip=reinterpret_cast<const sockaddr_in*>(addr)->sin_addr.s_addr;
        if (flags & kDNSServiceFlagsAdd) item.service.ipv4=ip;
        else if (item.service.ipv4==ip) item.service.ipv4=0;
    }
    static void resolved(DNSServiceRef,DNSServiceFlags,uint32_t index,DNSServiceErrorType err,
                         const char*,const char* host,uint16_t port,uint16_t,const unsigned char*,void* context)
    {
        auto& item=*static_cast<Lookup*>(context);
        if (err) { std::cerr << "[LAN] Bonjour resolve " << err << '\n'; return; }
        item.service.port=ntohs(port);
        item.service.ipv4=0;
        item.address.reset();
        auto ref=item.owner->connection.ref;
        err=DNSServiceGetAddrInfo(&ref,kDNSServiceFlagsShareConnection,index,kDNSServiceProtocol_IPv4,
                                  host,addressFound,&item);
        if (!err) item.address.ref=ref;
        else item.owner->report("address",err);
    }
    static void found(DNSServiceRef,DNSServiceFlags flags,uint32_t index,DNSServiceErrorType err,
                      const char* label,const char* type,const char* domain,void* context)
    {
        auto& self=*static_cast<Bonjour*>(context);
        if (err) { self.report("browse",err); return; }
        const auto parsed=parse(label);
        if (!parsed) return;
        auto key=std::make_pair(index,std::string(label));
        if (!(flags & kDNSServiceFlagsAdd)) { self.lookups.erase(key); return; }
        if (self.lookups.size()>=64 || self.lookups.contains(key)) return;
        auto& item=self.lookups[key];
        item.owner=&self;
        item.service=*parsed;
        auto ref=self.connection.ref;
        err=DNSServiceResolve(&ref,kDNSServiceFlagsShareConnection,index,label,type,domain,resolved,&item);
        if (!err) item.resolve.ref=ref;
        else { self.lookups.erase(key); self.report("resolve",err); }
    }
    static void registered(DNSServiceRef,DNSServiceFlags,DNSServiceErrorType err,const char*,const char*,const char*,void* context)
    {
        if (err) static_cast<Bonjour*>(context)->report("publish",err);
    }
public:
    Bonjour()
    {
        DNSServiceRef ref=nullptr;
        auto err=DNSServiceCreateConnection(&ref);
        if (err) { report("connect",err); return; }
        connection.ref=ref;
        err=DNSServiceBrowse(&ref,kDNSServiceFlagsShareConnection,0,serviceType,"local.",found,this);
        if (!err) browser.ref=ref;
        else report("browse",err);
    }
    void publish(const std::string& label,std::uint16_t port) override
    {
        registration.reset();
        if (label.empty() || !connection.ref) return;
        auto ref=connection.ref;
        const auto err=DNSServiceRegister(&ref,kDNSServiceFlagsShareConnection,0,label.c_str(),
            serviceType,"local.",nullptr,htons(port),0,nullptr,registered,this);
        if (!err) registration.ref=ref;
        else report("publish",err);
    }
    void poll() override
    {
        if (!connection.ref) return;
        pollfd fd{DNSServiceRefSockFD(connection.ref),POLLIN,0};
        for (int n=0;n<16 && ::poll(&fd,1,0)>0;++n)
        {
            const auto err=DNSServiceProcessResult(connection.ref);
            if (err)
            {
                // A broken daemon connection invalidates all subordinate operations.
                report("daemon",err);
                lookups.clear();
                registration.reset();
                browser.reset();
                connection.reset();
                break;
            }
        }
        offers.clear();
        for (const auto& [key,item]:lookups)
            if (item.service.ipv4) offers.push_back(item.service);
    }
};
}
std::unique_ptr<Discovery> browse(std::uint32_t) { return std::make_unique<Bonjour>(); }
}
