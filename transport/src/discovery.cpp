#include "pwx/transport/discovery.hpp"
#include <algorithm>
#include <utility>

namespace pwx::transport {
namespace {
constexpr std::array<std::uint8_t,4> magic{{'O','W','L','D'}};
constexpr std::uint8_t version=2;
bool validPurpose(ReceivePurpose purpose) {
    return purpose==ReceivePurpose::Walk || purpose==ReceivePurpose::Return ||
           purpose==ReceivePurpose::TrainerExchange || purpose==ReceivePurpose::Diagnostic;
}
bool valid(const Beacon& b) {
    return validPurpose(b.purpose) && b.port!=0 &&
           std::any_of(b.id.begin(),b.id.end(),[](auto x){return x!=0;}) &&
           !b.deviceName.empty() && b.deviceName.size()<=kMaxDeviceName &&
           std::any_of(b.deviceName.begin(),b.deviceName.end(),[](unsigned char c){return c!=' ';}) &&
           std::all_of(b.deviceName.begin(),b.deviceName.end(),[](unsigned char c){return c>=32 && c<=126;});
}
bool validSource(std::uint32_t ip) {
    const auto first=ip>>24;
    return first!=0 && first<224;
}
}

std::optional<BeaconBytes> encodeBeacon(const Beacon& b) {
    if(!valid(b)) return std::nullopt;
    BeaconBytes bytes(magic.begin(),magic.end());
    bytes.push_back(version);
    bytes.push_back(static_cast<std::uint8_t>(b.purpose));
    bytes.push_back(static_cast<std::uint8_t>(b.port>>8));
    bytes.push_back(static_cast<std::uint8_t>(b.port));
    bytes.insert(bytes.end(),b.id.begin(),b.id.end());
    bytes.push_back(static_cast<std::uint8_t>(b.deviceName.size()));
    bytes.insert(bytes.end(),b.deviceName.begin(),b.deviceName.end());
    return bytes;
}

std::optional<Beacon> decodeBeacon(const std::uint8_t* bytes,std::size_t count) {
    if(!bytes || count<26 || count>kMaxBeaconBytes ||
       !std::equal(magic.begin(),magic.end(),bytes) || bytes[4]!=version ||
       bytes[24]!=count-25) return std::nullopt;
    Beacon b;
    b.purpose=static_cast<ReceivePurpose>(bytes[5]);
    b.port=static_cast<std::uint16_t>((bytes[6]<<8)|bytes[7]);
    std::copy_n(bytes+8,b.id.size(),b.id.begin());
    b.deviceName.assign(reinterpret_cast<const char*>(bytes+25),count-25);
    if(!valid(b)) return std::nullopt;
    return b;
}

void ReceiverList::expire(std::uint64_t now) {
    entries_.erase(std::remove_if(entries_.begin(),entries_.end(),[now](const Candidate& c){
        return now<c.seenAtMs || now-c.seenAtMs>=kBeaconExpiryMs;
    }),entries_.end());
}
bool ReceiverList::observe(const std::uint8_t* bytes,std::size_t count,
                           std::uint32_t source,std::uint64_t now) {
    expire(now);
    auto b=decodeBeacon(bytes,count);
    if(!b || b->purpose!=purpose_ || !validSource(source)) return false;
    auto it=std::find_if(entries_.begin(),entries_.end(),[&](const Candidate& c){
        return c.beacon.id==b->id && c.ipv4==source;
    });
    if(it!=entries_.end()) {
        // One receive-screen identity is immutable for its lifetime.
        if(it->beacon.port!=b->port || it->beacon.deviceName!=b->deviceName) return false;
        it->seenAtMs=now;
        return true;
    }
    if(entries_.size()>=kDiscoveryLimit) return false;
    entries_.push_back({std::move(*b),source,now});
    return true;
}
std::vector<Candidate> ReceiverList::available(std::uint64_t now) {
    expire(now);
    auto result=entries_;
    std::sort(result.begin(),result.end(),[](const Candidate& a,const Candidate& b){
        if(a.beacon.deviceName!=b.beacon.deviceName) return a.beacon.deviceName<b.beacon.deviceName;
        if(a.beacon.id!=b.beacon.id) return a.beacon.id<b.beacon.id;
        return a.ipv4<b.ipv4;
    });
    return result;
}
}
