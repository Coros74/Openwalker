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
bool PeerTeam::valid() const noexcept {
    return size<=bytes.size() && format.valid() && (size!=0)==!format.view().empty() &&
        std::all_of(bytes.begin()+size,bytes.end(),[](auto b){return b==0;});
}
bool PeerRecord::valid() const noexcept { return trainer.valid() && team.valid(); }
bool PeerPacket::valid() const noexcept {
    if(version!=kPeerVersion || !record.valid()) return false;
    for(const auto& frame:small) for(auto pixel:frame)
        if(hasArt ? !(pixel==Shade::Transparent || static_cast<std::uint8_t>(pixel)<=3) : pixel!=Shade::Background) return false;
    return true;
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
        if(peer.trainer.empty() && peer.team.valid() && !peer.team.size) gap=true;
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
