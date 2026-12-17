#pragma once
#include <cstddef>
#include <cstdint>

namespace pwx::transport {
enum class ConnectStatus { Closed, Connecting, Connected, TimedOut, Error };
enum class IoStatus { Progress, WouldBlock, Closed, Error };
struct IoResult {
    IoStatus status=IoStatus::Error;
    std::size_t count=0;
};

// Ordered, reliable, full-duplex byte stream, already connected before TLS.
// A transport adapter owns discovery, connection establishment and framing.
// Operations are nonblocking; Progress is always 1..requested bytes, with
// partial reads/writes allowed. WouldBlock consumes no bytes. An adapter
// must not report a write as consumed before it can reliably deliver it.
// close() is idempotent; the transport is never reused after TLS closes it.
// No trainer, save or walk data may be sent until SecureLink authenticates.
class ByteStream {
public:
    virtual ~ByteStream()=default;
    virtual ConnectStatus status() const noexcept=0;
    // Optional transport housekeeping (e.g. packet acknowledgements).
    virtual void poll(std::uint64_t) {}
    virtual IoResult read(std::uint8_t* buffer,std::size_t capacity)=0;
    virtual IoResult write(const std::uint8_t* data,std::size_t count)=0;
    virtual void close() noexcept=0;
};
}
