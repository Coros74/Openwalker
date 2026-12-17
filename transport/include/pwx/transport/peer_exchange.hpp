#pragma once
#include "pwx/peer.hpp"
#include "pwx/transport/secure_link.hpp"
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace pwx::transport {
using PeerExchangeDigest=std::array<std::uint8_t,32>;

// Exact packet pair. Ordered by identity for the digest, not by temporary
// radio sender/receiver role, so an authorized retry can switch transports.
struct PeerExchangePair {
    PeerPacket local,remote;
    PeerExchangeDigest digest{};
};
std::optional<PeerExchangePair> makePeerExchangePair(const PeerPacket&,const PeerPacket&);
std::string peerExchangeId(const PeerExchangeDigest&);

// prepare must durably remember these exact frozen packets and local consent;
// settle must durably publish the reward OR verify its identical prior
// publication. No callback may credit the same peer/day twice. A platform
// must retain prepared state to resolve an interrupted asymmetric commit.
// Select and durably freeze the local packet per peer before sending it.
using PeerOfferSelect=std::function<std::optional<PeerPacket>(const PeerId&)>;
using PeerExchangePersist=std::function<bool(const PeerExchangePair&)>;
enum class PeerExchangeState { Exchanging, Review, WaitingPeer, Settling, Complete, Error, Cancelled };

class PeerExchange {
public:
    PeerExchange(SecureLink&,PairSide,PeerPacket local,
                 PeerExchangePersist prepare,PeerExchangePersist settle,PeerOfferSelect select={});
    ~PeerExchange();
    PeerExchange(const PeerExchange&)=delete;
    PeerExchange& operator=(const PeerExchange&)=delete;
    PeerExchangeState tick(std::uint64_t nowMs);
    PeerExchangeState state() const noexcept;
    const PeerExchangePair* pair() const noexcept;
    const std::string& error() const noexcept;
    // Call after the user explicitly reviews the remote trainer. On recovery
    // only the exact locally pre-approved pair may be resumed.
    bool approve(std::uint64_t nowMs);
    void cancel() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
