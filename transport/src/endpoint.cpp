#include "pwx/transport/lan_tcp.hpp"
#include <charconv>

namespace pwx::transport {
namespace {
std::optional<unsigned> decimal(std::string_view s,unsigned max){
    if(s.empty() || s.size()>5 || (s.size()>1 && s[0]=='0'))return std::nullopt;
    unsigned n=0;
    const auto result=std::from_chars(s.data(),s.data()+s.size(),n);
    if(result.ec!=std::errc{} || result.ptr!=s.data()+s.size() || n>max) return std::nullopt;
    return n;
}
}
bool validUnicast(Ipv4Endpoint e) noexcept {
    const auto first=e.ipv4>>24;
    return first!=0 && first<224 && e.port!=0;
}
std::optional<Ipv4Endpoint> parseEndpoint(std::string_view value,std::uint16_t defaultPort){
    // Ignore incidental leading/trailing spaces from an input field only.
    while(!value.empty() && value.front()==' ')value.remove_prefix(1);
    while(!value.empty() && value.back()==' ')value.remove_suffix(1);
    if(value.empty() || value.size()>21)return std::nullopt;
    auto port=defaultPort;
    const auto colon=value.find(':');
    if(colon!=std::string_view::npos){
        const auto parsed=decimal(value.substr(colon+1),65535);
        if(!parsed || !*parsed)return std::nullopt;
        port=static_cast<std::uint16_t>(*parsed);value=value.substr(0,colon);
    }
    std::uint32_t ip=0;
    for(unsigned part=0;part<4;++part){
        const auto dot=value.find('.');
        if((part<3)==(dot==std::string_view::npos))return std::nullopt;
        const auto parsed=decimal(value.substr(0,dot),255);
        if(!parsed)return std::nullopt;
        ip=(ip<<8)|*parsed;
        if(part<3)value.remove_prefix(dot+1);
    }
    Ipv4Endpoint out{ip,port};
    return validUnicast(out)?std::optional<Ipv4Endpoint>(out):std::nullopt;
}
std::string formatIpv4(std::uint32_t ip){
    return std::to_string(ip>>24)+"."+std::to_string((ip>>16)&255)+"."+
           std::to_string((ip>>8)&255)+"."+std::to_string(ip&255);
}
std::string formatEndpoint(Ipv4Endpoint e){
    return formatIpv4(e.ipv4)+":"+std::to_string(e.port);
}
std::optional<Ipv4Endpoint> endpointFor(const Candidate& c) noexcept{
    Ipv4Endpoint e{c.ipv4,c.beacon.port};
    return validUnicast(e)?std::optional<Ipv4Endpoint>(e):std::nullopt;
}
}
