#include "lan_interfaces.hpp"
#include <algorithm>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#endif

namespace pwx::desktop {
namespace {
void add(std::vector<LanInterface>& out,std::string name,std::uint32_t ip,std::uint32_t mask){
    if(out.size()>=32||!ip||(ip>>24)==127||(ip>>24)>=224||!mask)return;
    const auto inverse=~mask;
    if((inverse&(inverse+1))||!inverse||inverse==1||
       (ip&inverse)==0||(ip&inverse)==inverse)return;
    if(std::any_of(out.begin(),out.end(),[&](const auto& a){return a.address==ip&&a.mask==mask;}))return;
    out.push_back({std::move(name),ip,mask,ip|inverse});
}
}
std::vector<LanInterface> localLanInterfaces(){
    std::vector<LanInterface> result;
#if defined(_WIN32)
    constexpr auto flags=GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER;
    ULONG bytes=16384;
    for(int attempt=0;attempt<3&&bytes<=1024u*1024u;++attempt){
        // Default global allocation is suitably aligned for these structs.
        std::vector<std::uint8_t> buffer(bytes);
        auto* data=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        const auto status=GetAdaptersAddresses(AF_INET,flags,nullptr,data,&bytes);
        if(status==ERROR_BUFFER_OVERFLOW)continue;
        if(status!=NO_ERROR)break;
        for(auto* a=data;a;a=a->Next){
            if(a->OperStatus!=IfOperStatusUp||a->IfType==IF_TYPE_SOFTWARE_LOOPBACK)continue;
            std::string label="Network adapter";
            if(a->FriendlyName){
                char name[128]{};
                if(WideCharToMultiByte(CP_UTF8,0,a->FriendlyName,-1,name,sizeof(name),nullptr,nullptr)>0)
                    label=name;
            }
            for(auto* u=a->FirstUnicastAddress;u;u=u->Next){
                if(!u->Address.lpSockaddr||u->Address.lpSockaddr->sa_family!=AF_INET||
                   u->Address.iSockaddrLength<int(sizeof(sockaddr_in))||!u->OnLinkPrefixLength||u->OnLinkPrefixLength>30)continue;
                auto* addr=reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
                add(result,label,ntohl(addr->sin_addr.s_addr),0xffffffffu<<(32-u->OnLinkPrefixLength));
            }
        }
        break;
    }
#else
    ifaddrs* list=nullptr;
    if(getifaddrs(&list)!=0)return {};
    for(auto* a=list;a;a=a->ifa_next){
        if(!a->ifa_addr||!a->ifa_netmask||!a->ifa_name||a->ifa_addr->sa_family!=AF_INET||
           !(a->ifa_flags&IFF_UP)||(a->ifa_flags&IFF_LOOPBACK))continue;
        const auto* addr=reinterpret_cast<const sockaddr_in*>(a->ifa_addr);
        const auto* mask=reinterpret_cast<const sockaddr_in*>(a->ifa_netmask);
        add(result,a->ifa_name,ntohl(addr->sin_addr.s_addr),ntohl(mask->sin_addr.s_addr));
    }
    freeifaddrs(list);
#endif
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.address<b.address;});
    return result;
}
}
