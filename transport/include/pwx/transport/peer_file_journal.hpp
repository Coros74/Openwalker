#pragma once
#include "pwx/transport/peer_exchange.hpp"

namespace pwx::transport {
struct PeerJournalEntry {
    std::string scope; // SHA-256 of local profile identity, never sent
    PeerPacket local;
    std::optional<PeerExchangePair> approved;
    bool committed=false;
};

// Application-owned append-only records. A frozen per-day local offer is
// saved before transmitting it; consent and receipt are distinct immutable
// files. A crash after the checkpoint is saved but before receipt publication
// is recovered by verifying the exact peer/day in that same checkpoint.
// The platform serializes all writes. Never clear this directory on retry.
class PeerFileJournal {
public:
    explicit PeerFileJournal(std::string directory):directory_(std::move(directory)){}
    std::optional<PeerId> identity(std::string& error) const;
    std::optional<PeerJournalEntry> load(std::int64_t day,const PeerId& peer,std::string& error) const;
    std::optional<PeerPacket> freeze(std::int64_t day,const PeerId& peer,std::string_view scope,
        const PeerPacket& candidate,std::string& error) const;
    bool approve(std::int64_t day,std::string_view scope,const PeerExchangePair&,std::string& error) const;
    bool committed(std::int64_t day,std::string_view scope,const PeerExchangePair&,std::string& error) const;
private:
    std::string directory_;
};
}
