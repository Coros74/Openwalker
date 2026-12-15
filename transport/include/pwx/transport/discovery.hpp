#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pwx::transport {

// Discovery is intentionally separate from gameplay and from authenticated
// transfer. A beacon only offers a candidate connection, never a session.
constexpr std::uint16_t kDiscoveryPort=45872;
constexpr std::uint64_t kBeaconIntervalMs=1000;
constexpr std::uint64_t kBeaconExpiryMs=5000;
constexpr std::size_t kDiscoveryLimit=32;
constexpr std::size_t kMaxDeviceName=32;
constexpr std::size_t kMaxBeaconBytes=25+kMaxDeviceName;
using ReceiveId=std::array<std::uint8_t,16>;

enum class ReceivePurpose:std::uint8_t {
    Walk=1, Return=2, TrainerExchange=3, Diagnostic=4
};

struct Beacon {
    ReceiveId id{}; // random and unique to this Receive screen, not a hardware ID
    ReceivePurpose purpose=ReceivePurpose::Walk;
    std::uint16_t port=0; // listening stream port, not the UDP source port
    std::string deviceName; // short display alias, no trainer/save details
};

using BeaconBytes=std::vector<std::uint8_t>;
std::optional<BeaconBytes> encodeBeacon(const Beacon& beacon);
std::optional<Beacon> decodeBeacon(const std::uint8_t* bytes,std::size_t count);

struct Candidate {
    Beacon beacon;
    std::uint32_t ipv4=0; // host byte order; observed datagram source, never advertised
    std::uint64_t seenAtMs=0;
};

class ReceiverList {
public:
    explicit ReceiverList(ReceivePurpose purpose):purpose_(purpose){}
    // Time is supplied by the platform's monotonic clock.
    bool observe(const std::uint8_t* bytes,std::size_t count,
                 std::uint32_t sourceIpv4,std::uint64_t nowMs);
    std::vector<Candidate> available(std::uint64_t nowMs);
    void clear() noexcept { entries_.clear(); }
private:
    void expire(std::uint64_t nowMs);
    ReceivePurpose purpose_;
    std::vector<Candidate> entries_;
};
}
