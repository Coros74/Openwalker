#pragma once
#include "pwx/transport/peer_file_journal.hpp"
#include "pwx/walker.hpp"

namespace pwx::transport {
// Shared platform controller: ties the transport's explicit consent and
// receipt protocol to the actual core checkpoint. Platform owns the game,
// clock refresh, exclusive access and verified checkpoint publication.
class WalkerPeerExchange {
public:
    using Save=std::function<bool()>;
    using Refresh=std::function<void()>;
    WalkerPeerExchange(WalkerGame& game,std::string journalDirectory,std::string scope,
                       Save save,Refresh refresh={},PeerExtensions extensions={});
    bool initialize();
    std::unique_ptr<PeerExchange> connect(SecureLink&,PairSide);
    bool replayOnly()const noexcept{return replay_;}
    const std::string& error()const noexcept{return error_;}
private:
    WalkerGame& game_;
    PeerFileJournal journal_;
    std::string scope_,error_;
    Save save_;Refresh refresh_;PeerExtensions extensions_;
    std::optional<std::int64_t> day_;
    std::optional<PeerPacket> offered_;
    bool replay_=false;
    bool sameDay();
    bool met(const PeerId&)const;
    std::optional<PeerPacket> select(const PeerId&);
    bool prepare(const PeerExchangePair&);
    bool settle(const PeerExchangePair&);
};
}
