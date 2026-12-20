#pragma once
#include "pwx/transport/secure_link.hpp"
#include "pwx/transport/lan_udp.hpp"
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pwx::transport {
enum class PilotState { Idle=0, ReceiveWaiting=1, Browsing=2, Connecting=3,
    Pairing=4, Confirm=5, WaitingPeer=6, Testing=7, Success=8, Error=9, Paired=10 };

// Foreground LAN discovery and pairing, with optional synthetic diagnostic.
// Platform calls only from its explicit foreground Wi-Fi test screen.
// Addresses and netmasks are host byte order. Time is monotonic ms.
// Select only local directed/limited broadcast destinations. The fallback
// is for a single-interface platform such as 3DS SOC.
std::vector<std::uint32_t> pilotBroadcastTargets(std::uint32_t ip,std::uint32_t mask,
    std::uint32_t reported,bool nativeWifiBroadcastFallback);

inline std::string trainerRosterKey(const Candidate& peer){
    static constexpr char hex[]="0123456789abcdef";
    std::string key=formatIpv4(peer.ipv4)+"/";
    for(const auto byte:peer.beacon.id){key+=hex[byte>>4];key+=hex[byte&15];}
    return key;
}

class ConnectionPilot {
public:
    explicit ConnectionPilot(ReceivePurpose purpose=ReceivePurpose::Diagnostic);
    ~ConnectionPilot();
    ConnectionPilot(const ConnectionPilot&)=delete;
    ConnectionPilot& operator=(const ConnectionPilot&)=delete;
    bool startReceive(std::uint32_t localIpv4,std::uint32_t netmask,
                      std::uint32_t broadcast,std::string_view deviceAlias,std::uint64_t nowMs,
                      bool nativeWifiBroadcastFallback=false);
    bool startBrowse(std::uint32_t localIpv4,std::uint32_t netmask,std::uint64_t nowMs);
    // Trainer-only symmetric discovery. Mutual selection is only a rendezvous
    // hint; identity and authorization still require normal code confirmation.
    bool startTrainerRoster(std::uint32_t ip,std::uint32_t mask,std::uint32_t broadcast,
                            std::string_view alias,std::uint64_t nowMs,bool nativeFallback=false);
    bool selectTrainer(const ReceiveId& id,std::uint32_t ipv4,std::uint64_t nowMs);
    bool waitingForTrainer() const noexcept;
    PairSide side() const noexcept;
    // Transfer ownership of a platform-created, connected reliable stream.
    // No LAN discovery/socket is opened; the exact same TLS/approval flow
    // authenticates its advertised role and purpose before any data access.
    bool startConnected(std::unique_ptr<ByteStream> stream,PairSide side,std::uint64_t nowMs);
    bool connect(Ipv4Endpoint endpoint,std::uint64_t nowMs);
    bool connect(std::string_view directEndpoint,std::uint64_t nowMs);
    PilotState tick(std::uint64_t nowMs);
    PilotState state() const noexcept;
    std::string message() const;
    std::vector<Candidate> candidates(std::uint64_t nowMs);
    std::optional<Ipv4Endpoint> receiverEndpoint() const noexcept;
    std::optional<PairingCode> pairingCode() const;
    // Only call after the human compared every group on the other device.
    bool approve(std::uint64_t nowMs);
    // Borrow until cancel, failure or destruction. Do not retain across tick.
    SecureLink* pairedLink() const noexcept;
    void cancel() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
