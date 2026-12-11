#include "pwx/peer.hpp"
namespace pwx {
bool validPeerId(const PeerId& id) noexcept {
    return std::any_of(id.begin(),id.end(),[](auto x){return x!=0;});
}
bool PeerTrainer::valid() const noexcept {
    return validPeerId(id) && trainer.valid() && !trainer.view().empty() &&
        nickname.valid() && speciesNamespace.valid() && !speciesNamespace.view().empty() &&
        species && daySteps<=99999 && hourSteps<=9999 && hourSteps<=daySteps;
}
bool PeerTrainer::empty() const noexcept {
    return !validPeerId(id) && trainer.valid() && trainer.view().empty() &&
        nickname.valid() && nickname.view().empty() && speciesNamespace.valid() && speciesNamespace.view().empty() &&
        !species && !form && !gender && !shiny && !fixedFacing && !daySteps && !hourSteps;
}
bool PeerExtensions::valid() const noexcept {
    if(count>records.size()) return false;
    std::size_t used=0;
    for(std::size_t i=0;i<records.size();++i) {
        const auto& r=records[i];
        if(!r.type.valid()) return false;
        if(i>=count) {
            if(!r.type.view().empty() || r.version || r.size) return false;
            continue;
        }
        if(r.type.view().empty() || !r.version || !r.size || r.size>payload.size()-used) return false;
        for(std::size_t j=0;j<i;++j)
            if(records[j].type.view()==r.type.view() && records[j].version==r.version) return false;
        used+=r.size;
    }
    return std::all_of(payload.begin()+used,payload.end(),[](auto b){return b==0;});
}
bool PeerExtensions::append(std::string_view type,std::uint16_t version,
                            const std::uint8_t* bytes,std::size_t size) noexcept {
    if(!valid() || count>=records.size() || !bytes || !size || !version || type.empty() ||
       find(type,version)) return false;
    std::size_t used=0;
    for(std::size_t i=0;i<count;++i) used+=records[i].size;
    PeerExtension record;
    if(size>payload.size()-used || !record.type.assign(type)) return false;
    record.version=version;record.size=static_cast<std::uint16_t>(size);
    // Payload may come from another record in this same extension list.
    std::copy_n(bytes,size,payload.begin()+used);
    records[count++]=record;return true;
}
PeerExtensionView PeerExtensions::at(std::size_t i) const noexcept {
    if(i>=count || i>=records.size()) return {};
    std::size_t offset=0;
    for(std::size_t j=0;j<i;++j) {
        if(records[j].size>payload.size()-offset)return {};
        offset+=records[j].size;
    }
    const auto& r=records[i];
    if(!r.size || r.size>payload.size()-offset)return {};
    return {r.type.view(),r.version,payload.data()+offset,r.size};
}
PeerExtensionView PeerExtensions::find(std::string_view type,std::uint16_t version) const noexcept {
    for(std::size_t i=0;i<count && i<records.size();++i)
        if(records[i].type.view()==type && records[i].version==version)return at(i);
    return {};
}
bool PeerRecord::valid() const noexcept { return trainer.valid() && extensions.valid(); }
bool PeerPacket::valid() const noexcept {
    if(version!=kPeerVersion || !record.valid()) return false;
    for(const auto& frame:small) for(auto pixel:frame)
        if(hasArt ? !(pixel==Shade::Transparent || static_cast<std::uint8_t>(pixel)<=3) : pixel!=Shade::Background) return false;
    return true;
}
namespace {
struct WireWriter {
    PeerWire wire;
    void integer(std::uint32_t v,unsigned n) noexcept {
        for(unsigned i=0;i<n;++i) {wire.bytes[wire.size++]=static_cast<std::uint8_t>(v);v>>=8;}
    }
    template<std::size_t N> void label(const PeerLabel<N>& s) noexcept {
        for(unsigned char c:s.bytes)integer(c,1);
    }
};
struct WireReader {
    const std::uint8_t* data;
    std::size_t size,pos=0;
    bool ok=true;
    std::uint32_t integer(unsigned n) noexcept {
        if(!ok || n>size-pos) {ok=false;return 0;}
        std::uint32_t v=0;
        for(unsigned i=0;i<n;++i) v|=static_cast<std::uint32_t>(data[pos++])<<(8*i);
        return v;
    }
    template<std::size_t N> void label(PeerLabel<N>& s) noexcept {
        for(auto& c:s.bytes)c=static_cast<char>(integer(1));
    }
};
}
std::optional<PeerWire> encodePeer(const PeerPacket& packet) noexcept {
    if(!packet.valid())return std::nullopt;
    WireWriter w;
    w.integer(0x50585750u,4); // PWXP
    w.integer(packet.version,2);
    const auto& t=packet.record.trainer;
    for(auto b:t.id)w.integer(b,1);
    w.label(t.trainer);w.label(t.nickname);w.label(t.speciesNamespace);
    w.integer(t.species,2);w.integer(t.form,1);w.integer(t.gender,1);
    w.integer((t.shiny?1:0)|(t.fixedFacing?2:0),1);
    w.integer(t.daySteps,4);w.integer(t.hourSteps,4);
    w.integer(packet.hasArt?1:0,1);
    if(packet.hasArt) for(const auto& frame:packet.small)for(auto pixel:frame)w.integer(static_cast<std::uint8_t>(pixel),1);
    const auto& extensions=packet.record.extensions;
    w.integer(extensions.count,1);
    for(std::size_t i=0;i<extensions.count;++i) {
        const auto e=extensions.at(i);
        w.integer(static_cast<std::uint32_t>(e.type.size()),1);
        for(unsigned char c:e.type)w.integer(c,1);
        w.integer(e.version,2);w.integer(static_cast<std::uint32_t>(e.size),2);
        for(std::size_t j=0;j<e.size;++j)w.integer(e.bytes[j],1);
    }
    return w.wire;
}
std::optional<PeerPacket> decodePeer(const std::uint8_t* bytes,std::size_t size) noexcept {
    if(!bytes || size>kPeerWireLimit)return std::nullopt;
    WireReader r{bytes,size};
    if(r.integer(4)!=0x50585750u || r.integer(2)!=kPeerVersion)return std::nullopt;
    PeerPacket packet;
    auto& t=packet.record.trainer;
    for(auto& b:t.id)b=static_cast<std::uint8_t>(r.integer(1));
    r.label(t.trainer);r.label(t.nickname);r.label(t.speciesNamespace);
    t.species=r.integer(2);t.form=r.integer(1);t.gender=r.integer(1);
    const auto flags=r.integer(1);if(flags>3)return std::nullopt;
    t.shiny=(flags&1)!=0;t.fixedFacing=(flags&2)!=0;
    t.daySteps=r.integer(4);t.hourSteps=r.integer(4);
    const auto hasArt=r.integer(1);if(hasArt>1)return std::nullopt;
    packet.hasArt=hasArt!=0;
    if(packet.hasArt)for(auto& frame:packet.small)for(auto& pixel:frame)pixel=static_cast<Shade>(r.integer(1));
    const auto count=r.integer(1);
    if(!r.ok || count>kPeerRecordLimit)return std::nullopt;
    for(std::uint32_t i=0;i<count;++i) {
        const auto typeLength=r.integer(1);
        if(!r.ok || !typeLength || typeLength>80 || typeLength>r.size-r.pos)return std::nullopt;
        const std::string_view type(reinterpret_cast<const char*>(r.data+r.pos),typeLength);
        r.pos+=typeLength;
        const auto version=r.integer(2),length=r.integer(2);
        if(!r.ok || length>r.size-r.pos ||
           !packet.record.extensions.append(type,static_cast<std::uint16_t>(version),r.data+r.pos,length))
            return std::nullopt;
        r.pos+=length;
    }
    if(!r.ok || r.pos!=r.size || !packet.valid())return std::nullopt;
    return packet;
}
PeerGift choosePeerGift(RouteData route,std::uint32_t ownDay,std::uint32_t ownHour,
                        std::uint32_t peerDay,std::uint32_t peerHour,bool full) noexcept {
    PeerGift gift;
    if(!route.validItems()) return gift;
    gift.score=static_cast<std::uint32_t>(std::min<std::uint64_t>(20000,
        static_cast<std::uint64_t>(ownDay)+peerDay+static_cast<std::uint16_t>((ownHour+peerHour)*10u)));
    gift.notes=gift.score>=20000?5:gift.score>=10000?4:gift.score>=5000?3:gift.score>=2500?2:1;
    gift.tier=static_cast<std::uint8_t>((5-gift.notes)*2+(ownDay<=peerDay?1:0));
    if(full) gift.watts=static_cast<std::uint8_t>(std::clamp<std::uint32_t>(gift.score/200,1u,99u));
    else gift.item=route.items[std::min<std::size_t>(gift.tier,route.itemCount-1)].id;
    return gift;
}
std::size_t PeerState::giftCount() const noexcept {
    return static_cast<std::size_t>(std::find(gifts.begin(),gifts.end(),0)-gifts.begin());
}
bool PeerState::valid() const noexcept {
    if(metCount>met.size()) return false;
    bool gap=false;
    for(auto item:gifts) {if(!item)gap=true;else if(gap)return false;}
    gap=false;
    for(const auto& peer:history) {
        if(peer.trainer.empty() && peer.extensions.valid() && !peer.extensions.count) gap=true;
        else if(gap || !peer.valid() || peer.trainer.id==identity) return false;
    }
    for(std::size_t i=0;i<met.size();++i) {
        if(i>=metCount) {if(validPeerId(met[i]))return false;}
        else if(!validPeerId(met[i]) || met[i]==identity ||
            std::find(met.begin(),met.begin()+i,met[i])!=met.begin()+i) return false;
    }
    return validPeerId(identity) || (!metCount && !giftCount() && history.front().trainer.empty());
}
}
