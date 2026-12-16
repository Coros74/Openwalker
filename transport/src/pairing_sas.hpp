#pragma once
#include "pwx/transport/secure_link.hpp"

namespace pwx::transport::detail {
using SasFrame=std::array<std::uint8_t,39>;
enum class SasKind : std::uint8_t { Commitment=1, Reveal=2 };
PairSide opposite(PairSide side);
SasFrame sasFrame(SasKind kind,ReceivePurpose purpose,PairSide side,const PairingCode& value);
bool sasValue(const SasFrame&,SasKind,ReceivePurpose,PairSide,PairingCode&);
bool commitment(const PairingCode& binding,ReceivePurpose purpose,PairSide side,
                const PairingCode& nonce,PairingCode& out);
bool verifyReveal(const SasFrame&,const PairingCode& binding,ReceivePurpose,PairSide,
                  const PairingCode& peerCommit,PairingCode& peerNonce);
bool comparison(const PairingCode& binding,ReceivePurpose purpose,const PairingCode& sender,
                const PairingCode& receiver,PairingCode& out);
}
