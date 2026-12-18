#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifndef UNICODE
#define UNICODE
#endif
#include <winsock2.h>
#include <windows.h>
#include <windns.h>
#include "LanDiscovery.hpp"
#include <iostream>
#include <map>
#include <mutex>

namespace lan
{
namespace
{
const std::wstring type=std::wstring(serviceType,serviceType+sizeof(serviceType)-1)+L".local";

// DNSAPI calls back on worker threads. Only the game thread consumes offers.
// A numeric token prevents late callbacks from touching a destroyed lobby.
struct Inbox
{
    DWORD interfaceIndex=0;
    std::map<std::wstring,Service> services;
    std::string error;
};
std::mutex inboxLock;
std::map<void*,Inbox> inboxes;
std::uintptr_t nextToken=0;

void report(void* token,const char* stage,DWORD status)
{
    std::lock_guard lock(inboxLock);
    if (!inboxes.contains(token)) return;
    auto& msg=inboxes.at(token).error;
    msg=std::string("DNS-SD ")+stage+" ("+std::to_string(status)+"). UDP and IP join still available.";
    std::cerr << "[LAN] " << msg << '\n';
}

struct Lookup
{
    void* token;
    std::wstring name;
    DNS_SERVICE_RESOLVE_REQUEST request{};
    DNS_SERVICE_CANCEL cancel{};
};
void WINAPI resolved(DWORD status,void* context,PDNS_SERVICE_INSTANCE instance)
{
    std::unique_ptr<Lookup> lookup(static_cast<Lookup*>(context));
    if (!status && instance && instance->ip4Address)
    {
        std::lock_guard lock(inboxLock);
        if (auto box=inboxes.find(lookup->token);box!=inboxes.end())
        {
            auto& services=box->second.services;
            if (auto i=services.find(lookup->name);i!=services.end())
            {
                i->second.ipv4=*instance->ip4Address;
                i->second.port=instance->wPort;
            }
        }
    }
    else std::cerr << "[LAN] DNS-SD resolve failed or no IPv4, status=" << status << '\n';
    if (instance) DnsServiceFreeInstance(instance);
}

void WINAPI found(DWORD status,void* token,PDNS_RECORD records)
{
    if (status && status!=ERROR_CANCELLED) report(token,"browse",status);
    for (auto* r=records;r && !status;r=r->pNext)
    {
        if (r->wType!=DNS_TYPE_PTR || !r->Data.PTR.pNameHost) continue;
        std::wstring full=r->Data.PTR.pNameHost;
        const auto dot=full.find(L'.');
        if (dot==std::wstring::npos || dot>32) continue;
        std::string label;
        for (std::size_t n=0;n<dot && full[n]<128;++n) label+=static_cast<char>(full[n]);
        if (label.size()!=dot) continue;
        const auto parsed=parse(label);
        DWORD index=0;
        if (!parsed) continue;
        {
            std::lock_guard lock(inboxLock);
            if (!inboxes.contains(token)) break;
            index=inboxes.at(token).interfaceIndex;
            auto& services=inboxes.at(token).services;
            if (!r->dwTtl) { services.erase(full); continue; }
            if (services.size()>=64 || !services.emplace(full,*parsed).second) continue;
        }
        auto* lookup=new Lookup{token,full};
        lookup->request={DNS_QUERY_REQUEST_VERSION1,index,lookup->name.data(),resolved,lookup};
        const auto code=DnsServiceResolve(&lookup->request,&lookup->cancel);
        if (code!=DNS_REQUEST_PENDING) resolved(code,lookup,nullptr);
    }
    if (records) DnsRecordListFree(records,DnsFreeRecordList);
}

void WINAPI removed(DWORD,void* context,PDNS_SERVICE_INSTANCE instance)
{
    if (instance) DnsServiceFreeInstance(instance);
    DnsServiceFreeInstance(static_cast<PDNS_SERVICE_INSTANCE>(context));
}

// Keep the registration alive through completion even if the user leaves
// while it is pending. The last owner withdraws a successful registration.
struct Publication
{
    void* token=nullptr;
    DNS_SERVICE_REGISTER_REQUEST request{};
    PDNS_SERVICE_INSTANCE registered=nullptr;
    ~Publication()
    {
        if (request.pServiceInstance) DnsServiceFreeInstance(request.pServiceInstance);
        if (!registered) return;
        DNS_SERVICE_REGISTER_REQUEST stop{DNS_QUERY_REQUEST_VERSION1,request.InterfaceIndex,registered,removed,registered};
        if (DnsServiceDeRegister(&stop,nullptr)!=DNS_REQUEST_PENDING) DnsServiceFreeInstance(registered);
    }
};
using Owner=std::shared_ptr<Publication>;
void WINAPI published(DWORD status,void* context,PDNS_SERVICE_INSTANCE instance)
{
    std::unique_ptr<Owner> owner(static_cast<Owner*>(context));
    if (!status) (*owner)->registered=instance;
    else
    {
        report((*owner)->token,"publish",status);
        if (instance) DnsServiceFreeInstance(instance);
    }
}

class WindowsDiscovery final : public Discovery
{
    void* token;
    DNS_SERVICE_CANCEL cancel{};
    DNS_SERVICE_BROWSE_REQUEST request{};
    bool browsing=false;
    Owner publication;
public:
    explicit WindowsDiscovery(DWORD index)
    {
        {
            std::lock_guard lock(inboxLock);
            token=reinterpret_cast<void*>(++nextToken);
            inboxes[token].interfaceIndex=index;
        }
        request.Version=DNS_QUERY_REQUEST_VERSION1;
        request.InterfaceIndex=index;
        request.QueryName=type.c_str();
        request.pBrowseCallback=found;
        request.pQueryContext=token;
        const auto status=DnsServiceBrowse(&request,&cancel);
        browsing=status==DNS_REQUEST_PENDING;
        if (!browsing) report(token,"browse",status);
    }
    ~WindowsDiscovery() override
    {
        {
            std::lock_guard lock(inboxLock);
            inboxes.erase(token);
        }
        if (browsing) DnsServiceBrowseCancel(&cancel);
    }
    void publish(const std::string& label,std::uint16_t port) override
    {
        publication.reset();
        if (label.empty()) return;
        WCHAR host[256]{};
        DWORD length=256;
        if (!GetComputerNameExW(ComputerNameDnsHostname,host,&length))
        { report(token,"hostname",GetLastError()); return; }
        const auto full=std::wstring(label.begin(),label.end())+L"."+type;
        const auto hostname=std::wstring(host)+L".local";
        auto* service=DnsServiceConstructInstance(full.c_str(),hostname.c_str(),nullptr,nullptr,port,0,0,0,nullptr,nullptr);
        if (!service) { report(token,"instance",GetLastError()); return; }
        publication=std::make_shared<Publication>();
        publication->token=token;
        auto* owner=new Owner(publication);
        publication->request={DNS_QUERY_REQUEST_VERSION1,request.InterfaceIndex,service,published,owner};
        const auto status=DnsServiceRegister(&publication->request,nullptr);
        if (status!=DNS_REQUEST_PENDING) published(status,owner,nullptr);
    }
    void poll() override
    {
        std::lock_guard lock(inboxLock);
        const auto& box=inboxes.at(token);
        error=box.error;
        offers.clear();
        for (const auto& [key,s]:box.services) if (s.ipv4) offers.push_back(s);
    }
};
}
std::unique_ptr<Discovery> browse(std::uint32_t index) { return std::make_unique<WindowsDiscovery>(index); }
}
