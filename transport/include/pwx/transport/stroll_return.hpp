#pragma once
#include "pwx/transport/stroll_handoff.hpp"

namespace pwx::transport {
struct ReturnResults {
    std::uint32_t steps=0, watts=0;
    std::vector<unsigned> items,friendGifts,captures;
    bool joined=false; // only a registered empty interval; separate Group C companion
    std::vector<std::uint8_t> supplement={}; // bounded, opaque and authenticated
};
enum class ReturnKind:std::uint8_t { Results=1, Committed=2 };
struct ReturnMessage {
    ReturnKind kind=ReturnKind::Results;
    std::string walkId;
    ReturnResults results;
    HandoffDigest proof{};
    std::uint32_t emptySequence=0; // 0: original occupied return; 1+: registered successors
};
constexpr std::size_t kReturnFrameSize=112; // legacy frames and fixed prefix
constexpr std::size_t kReturnSupplementLimit=8192;
constexpr std::size_t kReturnWireLimit=kReturnFrameSize+2+kReturnSupplementLimit;
std::optional<std::vector<std::uint8_t>> encodeReturn(const ReturnMessage&);
std::optional<ReturnMessage> decodeReturn(const std::uint8_t*,std::size_t);
// The walker must freeze gameplay and durably keep the exact offer before
// sending. Resend it unchanged until a matching verified receipt is stored.
std::optional<ReturnMessage> makeReturnOffer(const HandoffRecord& walker,const ReturnResults&);
std::optional<ReturnMessage> makeReturnOffer(const HandoffRecord& walker,std::string_view resultDocument);
bool verifyReturnOffer(const HandoffRecord& host,const ReturnMessage&);
using ReturnCommit=std::function<bool(const ReturnMessage&)>;
// Callback must verify durable publication (including on retries) of the
// exact offered results. Do not call before user confirmation.
std::optional<ReturnMessage> makeReturnReceipt(const HandoffRecord& host,const ReturnMessage&,const ReturnCommit&);
bool verifyReturnReceipt(const HandoffRecord& walker,const ReturnMessage& frozenOffer,const ReturnMessage& receipt);

// The root pairing remains the host's registration identity. The sequence
// distinguishes each new empty interval from that original return. The
// exact previous COMMITTED receipt must come from durable, trusted local
// storage, never from the incoming peer. For sequence 1 it is the normal
// occupied return receipt; later intervals chain the last empty receipt.
std::optional<ReturnMessage> makeEmptyReturnOffer(const HandoffRecord& walker,
    const ReturnMessage& previous,const ReturnResults&);
bool verifyEmptyReturnOffer(const HandoffRecord& host,const ReturnMessage& previous,
    const ReturnMessage& offer);
std::optional<ReturnMessage> makeEmptyReturnReceipt(const HandoffRecord& host,
    const ReturnMessage& previous,const ReturnMessage& offer,const ReturnCommit&);
bool verifyEmptyReturnReceipt(const HandoffRecord& walker,const ReturnMessage& previous,
    const ReturnMessage& frozenOffer,const ReturnMessage& receipt);
// Stable transaction identity is independent of the result/proof; changing
// rewards for an already committed interval must collide, never mint another.
std::optional<std::string> returnTransactionId(std::string_view rootId,std::uint32_t emptySequence=0);

class ReturnChannel {
public:
    ReturnChannel(SecureLink& link,PairSide side):link_(link),side_(side){}
    bool queue(const ReturnMessage&,std::uint64_t nowMs);
    bool pending() const noexcept;
    std::optional<ReturnMessage> tick(std::uint64_t nowMs);
    bool failed() const noexcept{return failed_;}
private:
    void fail() noexcept;
    SecureLink& link_; PairSide side_;
    std::array<std::uint8_t,kReturnWireLimit> in_{};
    std::size_t used_=0, expected_=kReturnFrameSize;
    std::uint64_t started_=0, sent_=0;
    bool failed_=false, writing_=false;
};
}
