#pragma once
#include "pwx/transport/byte_stream.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace pwx::transport {
constexpr std::size_t kReliablePacketPayload=1024;
constexpr std::size_t kReliablePacketHeader=27;
constexpr std::size_t kReliablePacketMax=kReliablePacketHeader+kReliablePacketPayload;
using DatagramSessionId=std::array<std::uint8_t,16>;

// One connected peer, not discovery or authentication. The radio must
// preserve datagram boundaries; Progress sends/receives exactly one packet.
// Busy is WouldBlock; a packet that may have been dropped is not an error.
class DatagramRadio {
public:
    virtual ~DatagramRadio()=default;
    virtual IoResult send(const std::uint8_t*,std::size_t)=0;
    virtual IoResult receive(std::uint8_t*,std::size_t)=0;
    virtual void close() noexcept=0;
};

// Stop-and-wait stream adapter for message radios such as 3DS UDS. Ordered
// data and acknowledgements with session-specific sequence numbers. TLS
// still performs authentication; a radio header is NOT permission or proof.
class ReliableDatagramStream final : public ByteStream {
public:
    ReliableDatagramStream(std::unique_ptr<DatagramRadio>,DatagramSessionId);
    ~ReliableDatagramStream() override;
    ConnectStatus status() const noexcept override;
    void poll(std::uint64_t now) override;
    IoResult read(std::uint8_t*,std::size_t) override;
    IoResult write(const std::uint8_t*,std::size_t) override;
    void close() noexcept override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
