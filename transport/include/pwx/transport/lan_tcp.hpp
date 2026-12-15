#pragma once
#include "pwx/transport/discovery.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace pwx::transport {
constexpr std::uint16_t kStreamPort=45873;
constexpr std::uint64_t kConnectTimeoutMs=10000;
constexpr std::size_t kStreamChunkLimit=16384;

struct Ipv4Endpoint {
    std::uint32_t ipv4=0; // host byte order
    std::uint16_t port=0;
    bool operator==(const Ipv4Endpoint& rhs) const noexcept {
        return ipv4==rhs.ipv4 && port==rhs.port;
    }
};
// Numeric dotted decimal, optionally followed by :port. No DNS, ambiguous
// octal, URI, wildcard, broadcast or multicast addresses.
std::optional<Ipv4Endpoint> parseEndpoint(std::string_view value,
                                          std::uint16_t defaultPort=kStreamPort);
std::string formatIpv4(std::uint32_t ipv4);
std::string formatEndpoint(Ipv4Endpoint endpoint);
bool validUnicast(Ipv4Endpoint endpoint) noexcept;
std::optional<Ipv4Endpoint> endpointFor(const Candidate& candidate) noexcept;

enum class ConnectStatus { Closed, Connecting, Connected, TimedOut, Error };
enum class IoStatus { Progress, WouldBlock, Closed, Error };
struct IoResult {
    IoStatus status=IoStatus::Error;
    std::size_t count=0;
};
enum class AcceptStatus { Empty, Accepted, Error };

// Raw nonblocking stream for a future TLS adapter, not a Pokémon transfer
// API. NEVER send trainer, walk, or save data over this unauthenticated class.
// No worker thread or blocking I/O; platform supplies monotonic time.
// Lifetime is bounded by the enclosing Connect/Receive screen.
class LanTcp {
public:
    LanTcp();
    ~LanTcp();
    LanTcp(const LanTcp&)=delete;
    LanTcp& operator=(const LanTcp&)=delete;
    ConnectStatus connectTo(Ipv4Endpoint remote,std::uint64_t nowMs,
                            std::uint32_t localIpv4=0,
                            std::uint64_t timeoutMs=kConnectTimeoutMs);
    ConnectStatus pollConnect(std::uint64_t nowMs);
    ConnectStatus status() const noexcept;
    // Last connection failure stage and native socket error, preserved until
    // the next connection attempt or explicit close. No application data.
    std::string connectError() const;
    IoResult read(std::uint8_t* buffer,std::size_t capacity);
    IoResult write(const std::uint8_t* data,std::size_t count);
    void close() noexcept;
    std::optional<Ipv4Endpoint> peer() const noexcept;
private:
    friend class LanTcpListener;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class LanTcpListener {
public:
    LanTcpListener();
    ~LanTcpListener();
    LanTcpListener(const LanTcpListener&)=delete;
    LanTcpListener& operator=(const LanTcpListener&)=delete;
    // Bind to the selected local Wi-Fi address in an actual Receive screen.
    // Port zero asks the OS for an available port (tests/alternate port).
    bool open(std::uint32_t localIpv4,std::uint16_t port=kStreamPort);
    std::optional<Ipv4Endpoint> localEndpoint() const noexcept;
    AcceptStatus accept(LanTcp& stream);
    void close() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
