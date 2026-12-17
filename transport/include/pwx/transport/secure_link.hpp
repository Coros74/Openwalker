#pragma once
#include "pwx/transport/lan_tcp.hpp"
#include <array>
#include <memory>
#include <optional>
#include <string>

namespace pwx::transport {
// One fresh TLS 1.3 channel per transfer. Compare a six-digit short
// authentication string derived from the channel binding and committed nonces.
// PairingCode retains the full digest internally; only six digits are displayed.
using PairingCode=std::array<std::uint8_t,32>;
std::string formatPairingCode(const PairingCode& code);
enum class PairSide { Sender, Receiver };
enum class PairStatus { Idle, Handshake, AwaitingUser, AwaitingPeer, Paired, Closed, Error, TimedOut };

class SecureLink {
public:
    // The byte stream must outlive this link and be connected already.
    // Only the link may read/write that stream until closed.
    SecureLink(ByteStream& stream,PairSide side,ReceivePurpose purpose);
    ~SecureLink();
    SecureLink(const SecureLink&)=delete;
    SecureLink& operator=(const SecureLink&)=delete;
    bool start(std::uint64_t nowMs);
    PairStatus tick(std::uint64_t nowMs);
    PairStatus status() const noexcept;
    bool pairedFor(PairSide side,ReceivePurpose purpose) const noexcept;
    std::optional<PairingCode> code() const;
    // Call only when the local user has compared/confirmed the entire code
    // on the remote screen. A mismatch closes the socket, fail closed.
    bool approve(const PairingCode& comparedCode,std::uint64_t nowMs);
    void cancel() noexcept;
    // Available ONLY once both users have confirmed and roles match.
    // Queue a bounded copy, then tick until pendingWrite() returns false.
    bool queueWrite(const std::uint8_t* bytes,std::size_t count);
    bool pendingWrite() const noexcept;
    IoResult read(std::uint8_t* bytes,std::size_t capacity);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
