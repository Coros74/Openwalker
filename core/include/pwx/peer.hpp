#pragma once
#include "pwx/framebuffer.hpp"
#include "pwx/route.hpp"
#include "pwx/walk_state.hpp"
#include <array>
#include <algorithm>
#include <string_view>
#include <optional>

namespace pwx {
constexpr std::uint16_t kPeerVersion=1;
constexpr std::size_t kFriendSlots=10, kRecentPeers=10, kDailyPeers=128;
constexpr std::size_t kPeerRecordLimit=8, kPeerPayloadLimit=4096;
using PeerId=std::array<std::uint8_t,16>;

// Bounded owned printable labels, zero-padded; no borrowed transport buffers.
template<std::size_t N> struct PeerLabel {
    std::array<char,N> bytes{};
    bool assign(std::string_view s) noexcept {
        if(s.size()>N) return false;
        for(unsigned char c:s) if(c<32 || c>126) return false;
        std::array<char,N> copy{}; std::copy(s.begin(),s.end(),copy.begin()); bytes=copy; return true;
    }
    std::string_view view() const noexcept {
        return {bytes.data(),static_cast<std::size_t>(std::find(bytes.begin(),bytes.end(),0)-bytes.begin())};
    }
    bool valid() const noexcept {
        bool end=false;
        for(unsigned char c:bytes) {
            if(!c) end=true;
            else if(end || c<32 || c>126) return false;
        }
        return true;
    }
};
bool validPeerId(const PeerId& id) noexcept;
struct PeerTrainer {
    PeerId id{};
    PeerLabel<22> trainer, nickname;
    PeerLabel<80> speciesNamespace;
    std::uint16_t species=0;
    std::uint8_t form=0,gender=0;
    bool shiny=false,fixedFacing=false;
    std::uint32_t daySteps=0,hourSteps=0;
    bool valid() const noexcept;
    bool empty() const noexcept;
};
// Each optional record has its own namespaced type and schema version.
// A consumer understands only the types/versions it chooses to interpret.
struct PeerExtension {
    PeerLabel<80> type;
    std::uint16_t version=0, size=0;
};
struct PeerExtensionView {
    std::string_view type;
    std::uint16_t version=0;
    const std::uint8_t* bytes=nullptr;
    std::size_t size=0;
    explicit operator bool() const noexcept {return bytes!=nullptr;}
};
struct PeerExtensions {
    std::array<PeerExtension,kPeerRecordLimit> records{};
    std::array<std::uint8_t,kPeerPayloadLimit> payload{};
    std::uint8_t count=0;
    bool append(std::string_view type,std::uint16_t version,const std::uint8_t* bytes,std::size_t size) noexcept;
    PeerExtensionView at(std::size_t i) const noexcept;
    PeerExtensionView find(std::string_view type,std::uint16_t version) const noexcept;
    bool valid() const noexcept;
};
struct PeerRecord {
    PeerTrainer trainer;
    PeerExtensions extensions;
    bool valid() const noexcept;
};
struct PeerPacket {
    std::uint16_t version=kPeerVersion;
    PeerRecord record;
    bool hasArt=false;
    std::array<std::array<Shade,32*24>,2> small{};
    bool valid() const noexcept;
};
// Transport-neutral canonical wire encoding. Version is the incompatible
// envelope major; optional extension schema versions do not change it.
constexpr std::size_t kPeerWireLimit=4+2+153+1+2*32*24+1+
    kPeerRecordLimit*(1+80+2+2)+kPeerPayloadLimit;
struct PeerWire {
    std::array<std::uint8_t,kPeerWireLimit> bytes{};
    std::size_t size=0;
};
std::optional<PeerWire> encodePeer(const PeerPacket& packet) noexcept;
std::optional<PeerPacket> decodePeer(const std::uint8_t* bytes,std::size_t size) noexcept;
struct PeerGift {
    ItemId item=0;
    std::uint8_t watts=0,notes=0,tier=0; // tier is zero-based item index in original
    std::uint32_t score=0;
};
enum class PeerStatus { Ready, Invalid, NoIdentity, NoCompanion, NoClock, NoRoute, Self, AlreadyMet, DailyFull, NotConnecting, NoOffer };
PeerGift choosePeerGift(RouteData ownRoute,std::uint32_t ownDay,std::uint32_t ownHour,
                        std::uint32_t peerDay,std::uint32_t peerHour,bool full) noexcept;
struct PeerState {
    PeerId identity{};
    std::array<ItemId,kFriendSlots> gifts{};
    std::array<PeerRecord,kRecentPeers> history{}; // newest first
    std::array<PeerId,kDailyPeers> met{};
    std::uint8_t metCount=0;
    std::size_t giftCount() const noexcept;
    bool valid() const noexcept;
    void nextDay() noexcept { met={};metCount=0; }
};
}
