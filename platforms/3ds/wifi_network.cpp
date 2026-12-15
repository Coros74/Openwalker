#include "wifi_network.hpp"
#include "pwx/transport/lan_tcp.hpp"
#include <3ds.h>
#include <arpa/inet.h>
#include <cstdlib>
#include <malloc.h>
namespace pwx::platform {
ThreeDSWifi::~ThreeDSWifi(){close();}
bool ThreeDSWifi::open(){
    if(ready_)return true;
    // SOC uses a page-aligned shared context, unavailable to the process
    // until socExit. One MiB matches devkitPro's socket example.
    constexpr std::size_t contextSize=1024*1024;
    if(buffer_)return false; // do not reuse a context after uncertain exit
    buffer_=memalign(0x1000,contextSize);
    if(!buffer_)return false;
    if(R_FAILED(socInit(static_cast<u32*>(buffer_),contextSize))){
        std::free(buffer_);buffer_=nullptr;return false;
    }
    ready_=true;return true;
}
std::optional<ThreeDSWifiAddress> ThreeDSWifi::address() const noexcept {
    if(!ready_)return std::nullopt;
    in_addr ip{},mask{},broadcast{};
    if(SOCU_GetIPInfo(&ip,&mask,&broadcast)!=0)return std::nullopt;
    ThreeDSWifiAddress out{ntohl(ip.s_addr),ntohl(mask.s_addr),ntohl(broadcast.s_addr)};
    if(!pwx::transport::validUnicast({out.ipv4,1}) || !out.netmask ||
       (out.ipv4>>24)==127 || !out.broadcast)return std::nullopt;
    return out;
}
void ThreeDSWifi::close() noexcept{
    if(!ready_)return;
    ready_=false;
    // Release only if the service returned the context to this process.
    if(R_SUCCEEDED(socExit())){
        std::free(buffer_);buffer_=nullptr;
    }
}
}
