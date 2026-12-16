#pragma once
#include "pwx/transport/secure_link.hpp"
#include "pwx/session.hpp"
#include <functional>

namespace pwx::transport {
// Explicit departure-only protocol; neither returns nor trainer exchange may
// use these messages. No raw save data is part of the wire representation.
using HandoffDigest=std::array<std::uint8_t,32>;
enum class HandoffKind:std::uint8_t { Offer=1, Prepared=2, Activate=3, Activated=4, Abort=5, Aborted=6 };
struct HandoffMessage {
    HandoffKind kind=HandoffKind::Offer;
    std::string walkId,departureHash;
    HandoffDigest documentHash{},commitment{},cancelCommitment{},receiverToken{},proof{};
    std::string document; // only Offer; existing bounded WalkSession JSON
};
constexpr std::size_t kHandoffHeader=10,kHandoffFixed=256;
constexpr std::size_t kHandoffMaxFrame=kHandoffHeader+kHandoffFixed+kMaxSessionBytes;
std::optional<std::vector<std::uint8_t>> encodeHandoff(const HandoffMessage& message);
std::optional<HandoffMessage> decodeHandoff(const std::uint8_t* bytes,std::size_t size);
bool handoffHostMessage(HandoffKind kind) noexcept;
// Standard PSA SHA-256 for the host to bind its exact staged save image.
std::optional<std::string> handoffSha256(const std::uint8_t* bytes,std::size_t size);
// Random 128-bit opaque walk identity (32 lowercase hex characters).
std::optional<std::string> newHandoffWalkId();

// Nonblocking frame transport on an already mutually approved Walk link.
// One outgoing/incoming message at a time; no implicit pairing or save I/O.
// Caller ticks the SecureLink (and this adapter) while its screen is active.
class HandoffChannel {
public:
    HandoffChannel(SecureLink& link,PairSide side):link_(link),side_(side){}
    bool queue(const HandoffMessage& message,std::uint64_t nowMs);
    bool pending() const noexcept;
    // Invalid frame, wrong direction or stalled partial frame closes link.
    std::optional<HandoffMessage> tick(std::uint64_t nowMs);
    bool failed() const noexcept{return failed_;}
private:
    void fail() noexcept;
    SecureLink& link_;PairSide side_;
    std::vector<std::uint8_t> out_,in_;
    std::size_t sent_=0,expected_=kHandoffHeader;
    std::uint64_t outSince_=0,inSince_=0;
    bool failed_=false;
};

enum class HandoffPhase:std::uint8_t {
    HostOffered=1, HostPrepared=2, HostCommitIntent=3, HostCommitted=4,
    HostDone=5, HostCancelled=6, HostCancelDone=7,
    WalkerPrepared=8, WalkerActive=9, WalkerCancelled=10
};
// Private journal state, never a network frame; contains secrets. Keep the
// record after completion as a replay tombstone. Exactly one active/pending
// walker transaction is permitted; switching walks needs platform policy.
struct HandoffRecord {
    HandoffPhase phase=HandoffPhase::HostOffered;
    HandoffMessage offer;
    HandoffDigest secret{},cancelSecret{},receiverToken{};
    // Optional host-only hash of immutable local transaction context. Never
    // included in an Offer or any control message.
    std::string hostContextHash;
};
constexpr std::size_t kHandoffMaxRecord=165+kHandoffMaxFrame+32;
std::optional<std::vector<std::uint8_t>> encodeHandoffRecord(const HandoffRecord& record);
std::optional<HandoffRecord> decodeHandoffRecord(const std::uint8_t* bytes,std::size_t size);
// Platform must atomically and durably replace the private record, confirm
// success only after readback, and serialize access. Failed/uncertain writes
// must disable this machine and be reconstructed from durable storage.
using HandoffPersist=std::function<bool(const HandoffRecord&)>;
// Only the authenticated host save handler supplies this, scoped to the
// exact existing transaction. Must return true only for verified durable
// commit or verified idempotent prior commit (never on ambiguous failure).
using HandoffCommit=std::function<bool(const std::string& walkId,const std::string& departureHash)>;
class StrollHandoff {
public:
    StrollHandoff(PairSide side,HandoffPersist persist):side_(side),persist_(std::move(persist)){}
    // Only a record decoded from verified private storage may be restored.
    bool restore(const HandoffRecord& record);
    const std::optional<HandoffRecord>& record() const noexcept{return record_;}
    bool storageFailed() const noexcept{return storageFailed_;}
    // Call on every new connection, including after restore. Activation
    // secret cannot be sent until this connection proves the prepared token.
    void resetConnection() noexcept{peerConfirmed_=false;offerSeen_=false;}
    // Host has already staged (but NOT published) its native departure.
    bool startHost(std::string_view selectedSession,std::string_view hostContextHash={});
    std::optional<HandoffMessage> offer();
    // Receiver accepts only a valid matching offer after local consent. A
    // new instance must not be created over an existing live walker record.
    // Allow explicit review of a new offer after terminal cancellation.
    // The persistence layer must retain/reject retired IDs independently.
    bool releaseCancelledForNewOffer(std::string_view offeredId) noexcept;
    std::optional<HandoffMessage> prepareWalker(const HandoffMessage& offer);
    bool acceptPrepared(const HandoffMessage& prepared);
    // User confirmation, then irreversible durable commit intent. No
    // cancellation from this point on, even after disconnection.
    bool authorizeCommit();
    bool commit(const HandoffCommit& nativeCommit);
    bool cancelHost();
    std::optional<HandoffMessage> decision() const;
    std::optional<HandoffMessage> applyDecision(const HandoffMessage& decision);
    bool acceptAcknowledgment(const HandoffMessage& acknowledgment);
    // Only activated walker sessions can enter the core; prepared documents
    // must never be loaded as gameplay or used to generate return results.
    std::unique_ptr<WalkSession> activeSession(std::string& error) const;
private:
    bool put(HandoffRecord next);
    PairSide side_;HandoffPersist persist_;
    std::optional<HandoffRecord> record_;
    bool peerConfirmed_=false,offerSeen_=false,storageFailed_=false;
};
}
