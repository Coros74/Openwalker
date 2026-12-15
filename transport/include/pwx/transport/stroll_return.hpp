#pragma once
#include "pwx/transport/stroll_handoff.hpp"

namespace pwx::transport {
struct ReturnResults {
    std::uint32_t steps=0, watts=0;
    std::vector<unsigned> items,friendGifts,captures;
};
enum class ReturnKind:std::uint8_t { Results=1, Committed=2 };
struct ReturnMessage {
    ReturnKind kind=ReturnKind::Results;
    std::string walkId;
    ReturnResults results;
    HandoffDigest proof{};
};
constexpr std::size_t kReturnFrameSize=112;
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
    std::array<std::uint8_t,kReturnFrameSize> in_{};
    std::size_t used_=0;
    std::uint64_t started_=0, sent_=0;
    bool failed_=false, writing_=false;
};
}
