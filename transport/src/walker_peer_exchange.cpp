#include "pwx/transport/walker_peer_exchange.hpp"
namespace pwx::transport {
WalkerPeerExchange::WalkerPeerExchange(WalkerGame& game,std::string journalDirectory,std::string scope,
    Save save,Refresh refresh,PeerExtensions extensions):
    game_(game),journal_(std::move(journalDirectory)),scope_(std::move(scope)),
    save_(std::move(save)),refresh_(std::move(refresh)),extensions_(std::move(extensions)){}
bool WalkerPeerExchange::sameDay(){
    if(refresh_)refresh_();
    if(!day_||game_.walkState().lastActivityDay!=day_){
        error_="Activity day changed. Start a new trainer encounter.";return false;
    }
    return true;
}
bool WalkerPeerExchange::met(const PeerId& id)const{
    const auto& peers=game_.peers();
    return std::find(peers.met.begin(),peers.met.begin()+peers.metCount,id)!=peers.met.begin()+peers.metCount;
}
bool WalkerPeerExchange::initialize(){
    error_.clear();replay_=false;
    if(refresh_)refresh_();
    day_=game_.walkState().lastActivityDay;
    if(!day_||!game_.peerRequested()||!game_.walkingPokemon()||!save_){
        error_="A walking Pokemon and a valid clock are required.";return false;
    }
    auto id=journal_.identity(error_);
    if(!id||!game_.setPeerIdentity(*id)||!save_()){
        if(error_.empty())error_="Could not save the private walker identity.";return false;
    }
    offered_=game_.outgoingPeer(extensions_);
    if(!offered_){error_="Trainer information is unavailable.";return false;}
    return true;
}
std::unique_ptr<PeerExchange> WalkerPeerExchange::connect(SecureLink& link,PairSide side){
    if(!offered_||!sameDay()||!link.pairedFor(side,ReceivePurpose::TrainerExchange))return {};
    error_.clear();replay_=false;
    return std::make_unique<PeerExchange>(link,side,*offered_,
        [this](const auto& p){return prepare(p);},[this](const auto& p){return settle(p);},
        [this](const auto& peer){return select(peer);});
}
std::optional<PeerPacket> WalkerPeerExchange::select(const PeerId& peer){
    if(!sameDay()||!offered_)return {};
    auto exact=journal_.freeze(*day_,peer,scope_,*offered_,error_);
    if(!exact)return {};
    auto entry=journal_.load(*day_,peer,error_);
    if(!entry){if(error_.empty())error_="Frozen trainer offer is missing.";return {};}
    replay_=entry->committed;
    if(entry->committed){
        // A previously completed encounter may answer a retry on a newer
        // walk, but must never change its inventory or credit again.
        if(entry->scope==scope_&&!met(peer)){
            error_="The committed trainer receipt is missing from this checkpoint.";return {};
        }
    }else if(!game_.useFrozenPeerOffer(*exact)){
        error_="This frozen trainer offer does not match the current walk.";return {};
    }
    return exact;
}
bool WalkerPeerExchange::prepare(const PeerExchangePair& pair){
    if(!sameDay())return false;
    const auto& peer=pair.remote.record.trainer.id;
    auto entry=journal_.load(*day_,peer,error_);
    if(!entry)return false;
    if(!entry->committed){
        const auto status=game_.canAcceptPeer(pair.remote);
        // A lost receipt after saving the core checkpoint is authorized only
        // by an existing exact durable consent for this same profile/day.
        const bool recovered=status==PeerStatus::AlreadyMet&&entry->scope==scope_&&entry->approved&&
            entry->approved->digest==pair.digest;
        if(status!=PeerStatus::Ready&&!recovered){
            error_=status==PeerStatus::AlreadyMet?"Already met this trainer today.":"This trainer encounter is not available.";
            return false;
        }
    }
    replay_=entry->committed||met(peer);
    return journal_.approve(*day_,scope_,pair,error_);
}
bool WalkerPeerExchange::settle(const PeerExchangePair& pair){
    if(!sameDay())return false;
    const auto& peer=pair.remote.record.trainer.id;
    auto entry=journal_.load(*day_,peer,error_);
    if(!entry||!entry->approved||entry->approved->digest!=pair.digest){
        if(error_.empty())error_="Trainer consent is not verified.";return false;
    }
    if(entry->committed)return true;
    if(entry->scope!=scope_){error_="Trainer encounter belongs to a different walk.";return false;}
    if(!met(peer)){
        if(game_.completePeer(pair.remote)!=PeerStatus::Ready){
            error_="The trainer reward could not be applied.";return false;
        }
    }
    if(!save_()){error_="Cannot verify the trainer reward checkpoint. Reconnect to recover.";return false;}
    return journal_.committed(*day_,scope_,pair,error_);
}
}
