#pragma once
#include "pwx/transport/discovery.hpp"
#include <memory>

namespace pwx::transport {

constexpr std::size_t kMaxDiscoveryDatagram=kMaxBeaconBytes+21;

struct Datagram {
    std::array<std::uint8_t,kMaxDiscoveryDatagram> bytes{};
    std::size_t count=0;
    std::uint32_t sourceIpv4=0;
    std::uint16_t sourcePort=0;
};
enum class PollStatus { Empty, Received, Ignored, Error };

// Desktop/Android BSD or Winsock implementation. Platform adapters decide
// which local interface(s) to use, when to open, and when to stop discovery.
// Never start this merely because the application is running.
class LanUdp {
public:
    LanUdp();
    ~LanUdp();
    LanUdp(const LanUdp&)=delete;
    LanUdp& operator=(const LanUdp&)=delete;

    bool openListener(std::uint16_t port=kDiscoveryPort,std::uint32_t localIpv4=0);
    bool openBroadcaster();
    bool broadcast(const Beacon& beacon,std::uint32_t destination=0xffffffffu,
                   std::uint16_t discoveryPort=kDiscoveryPort);
    bool send(const std::uint8_t* data,std::size_t count,std::uint32_t destination,
              std::uint16_t port);
    PollStatus poll(Datagram& datagram,std::size_t limit=kMaxBeaconBytes);
    std::uint16_t localPort() const noexcept; // useful for tests / diagnostics
    std::string lastError() const; // native socket failure, no payload
    void close() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Lifecycle helpers shared by frontends: call tick from a bounded UI/update
// loop, never leave either role running after its screen is closed.
class ReceiveAdvertiser {
public:
    bool start(const Beacon& beacon,const std::vector<std::uint32_t>& destinations,
               std::uint16_t discoveryPort=kDiscoveryPort);
    bool tick(std::uint64_t nowMs);
    void stop() noexcept;
    bool active() const noexcept { return active_; }
    std::string lastError() const { return udp_.lastError(); }
private:
    LanUdp udp_;
    Beacon beacon_;
    std::vector<std::uint32_t> destinations_;
    std::uint16_t port_=0;
    std::optional<std::uint64_t> lastSent_;
    bool active_=false;
    bool lastSendOk_=false;
};

class SendBrowser {
public:
    bool start(ReceivePurpose purpose,std::uint16_t discoveryPort=kDiscoveryPort);
    bool tick(std::uint64_t nowMs);
    std::vector<Candidate> available(std::uint64_t nowMs);
    bool observe(const std::uint8_t* bytes,std::size_t count,std::uint32_t source,std::uint64_t nowMs);
    // Selection returns only a still-live exact advertised endpoint and closes
    // the browser. The caller must authenticate it, not treat it as trusted.
    std::optional<Candidate> select(const ReceiveId& id,std::uint32_t ipv4,std::uint64_t nowMs);
    void stop() noexcept;
    bool active() const noexcept { return list_.has_value(); }
    std::uint16_t localPort() const noexcept { return udp_.localPort(); }
private:
    LanUdp udp_;
    std::optional<ReceiverList> list_;
};
}
