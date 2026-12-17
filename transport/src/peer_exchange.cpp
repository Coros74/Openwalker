#include "pwx/transport/peer_exchange.hpp"
#include <psa/crypto.h>
#include <algorithm>
#include <vector>

namespace pwx::transport {
namespace {
using Bytes=std::vector<std::uint8_t>;
constexpr std::array<std::uint8_t,4> magic{{'O','W','P','E'}};
constexpr std::size_t headerSize=8;
constexpr std::uint64_t exchangeTimeout=180000;
enum class Kind:std::uint8_t{Hello=1,Offer=2,Ready=3,Committed=4};
Bytes frame(Kind kind,const std::uint8_t* bytes,std::size_t size){
    Bytes b(magic.begin(),magic.end());b.push_back(1);b.push_back(static_cast<std::uint8_t>(kind));
    b.push_back(static_cast<std::uint8_t>(size>>8));b.push_back(static_cast<std::uint8_t>(size));
    b.insert(b.end(),bytes,bytes+size);return b;
}
}
std::optional<PeerExchangePair> makePeerExchangePair(const PeerPacket& local,const PeerPacket& remote){
    if(local.record.trainer.id==remote.record.trainer.id)return {};
    auto a=encodePeer(local),b=encodePeer(remote);
    if(!a||!b)return {};
    if(remote.record.trainer.id<local.record.trainer.id)std::swap(a,b);
    // Domain separation and explicit lengths keep the canonical pair unique.
    Bytes data{'O','W','-','P','E','E','R','-','V','1'};
    for(const auto* w:{&*a,&*b}){
        data.push_back(std::uint8_t(w->size>>8));data.push_back(std::uint8_t(w->size));
        data.insert(data.end(),w->bytes.begin(),w->bytes.begin()+w->size);
    }
    PeerExchangePair pair{local,remote,{}};std::size_t written=0;
    if(psa_crypto_init()!=PSA_SUCCESS||
        psa_hash_compute(PSA_ALG_SHA_256,data.data(),data.size(),pair.digest.data(),pair.digest.size(),&written)!=PSA_SUCCESS||
        written!=pair.digest.size())return {};
    return pair;
}
std::string peerExchangeId(const PeerExchangeDigest& digest){
    constexpr char hex[]="0123456789abcdef";
    std::string id;id.reserve(64);
    for(auto b:digest){id+=hex[b>>4];id+=hex[b&15];}return id;
}
struct PeerExchange::Impl {
    SecureLink& link;PairSide side;PeerPacket local;
    PeerExchangePersist prepare,settle;PeerOfferSelect select;
    PeerExchangeState state=PeerExchangeState::Exchanging;
    std::optional<PeerExchangePair> pair;
    std::string error;
    bool helloQueued=false,offered=false,localReady=false,readyQueued=false,peerReady=false,
        localCommitted=false,committedQueued=false,peerCommitted=false;
    std::optional<PeerId> remoteId;
    std::optional<std::uint64_t> last;
    std::array<std::uint8_t,headerSize> header{};
    std::size_t headUsed=0,bodyUsed=0;
    Bytes body;
    Impl(SecureLink& s,PairSide a,PeerPacket l,PeerExchangePersist p,PeerExchangePersist c,PeerOfferSelect o):
        link(s),side(a),local(std::move(l)),prepare(std::move(p)),settle(std::move(c)),select(std::move(o)){}
    PeerExchangeState fail(std::string why){
        error=std::move(why);link.cancel();return state=PeerExchangeState::Error;
    }
    bool queue(Kind kind,const std::uint8_t* data,std::size_t count){
        const auto bytes=frame(kind,data,count);
        return link.queueWrite(bytes.data(),bytes.size());
    }
    bool consume(){
        const auto kind=static_cast<Kind>(header[5]);
        if(kind==Kind::Hello){
            if(remoteId||body.size()!=PeerId{}.size())return false;
            PeerId id{};std::copy(body.begin(),body.end(),id.begin());
            if(!validPeerId(id)||id==local.record.trainer.id)return false;
            remoteId=id;return true;
        }
        if(kind==Kind::Offer){
            if(!remoteId||pair||!offered)return false;
            auto remote=decodePeer(body.data(),body.size());
            if(!remote||remote->record.trainer.id!=*remoteId)return false;
            pair=makePeerExchangePair(local,*remote);if(!pair)return false;
            state=PeerExchangeState::Review;return true;
        }
        if(!pair||body.size()!=pair->digest.size()||
            !std::equal(pair->digest.begin(),pair->digest.end(),body.begin()))return false;
        if(kind==Kind::Ready){
            if(peerReady)return false;
            peerReady=true;return true;
        }
        if(kind==Kind::Committed){
            if(!peerReady||peerCommitted)return false;
            peerCommitted=true;return true;
        }
        return false;
    }
    bool readFrame(std::uint64_t now){
        if(headUsed<header.size()){
            const auto r=link.read(header.data()+headUsed,header.size()-headUsed);
            if(r.status==IoStatus::WouldBlock)return true;
            if(r.status!=IoStatus::Progress||!r.count||r.count>header.size()-headUsed)return false;
            headUsed+=r.count;if(headUsed<header.size())return true;
            if(!std::equal(magic.begin(),magic.end(),header.begin())||header[4]!=1)return false;
            const auto kind=static_cast<Kind>(header[5]);const auto length=std::size_t(header[6])*256+header[7];
            if(kind==Kind::Hello){if(length!=PeerId{}.size())return false;}
            else if(kind==Kind::Offer){if(!length||length>kPeerWireLimit)return false;}
            else if((kind!=Kind::Ready&&kind!=Kind::Committed)||length!=32)return false;
            body.resize(length);
        }
        if(bodyUsed<body.size()){
            const auto r=link.read(body.data()+bodyUsed,body.size()-bodyUsed);
            if(r.status==IoStatus::WouldBlock)return true;
            if(r.status!=IoStatus::Progress||!r.count||r.count>body.size()-bodyUsed)return false;
            bodyUsed+=r.count;if(bodyUsed<body.size())return true;
        }
        if(!consume())return false;
        headUsed=bodyUsed=0;body.clear();last=now;return true;
    }
};
PeerExchange::PeerExchange(SecureLink& link,PairSide side,PeerPacket local,
    PeerExchangePersist prepare,PeerExchangePersist settle,PeerOfferSelect select):
    impl_(std::make_unique<Impl>(link,side,std::move(local),std::move(prepare),std::move(settle),std::move(select))){}
PeerExchange::~PeerExchange()=default;
PeerExchangeState PeerExchange::state()const noexcept{return impl_->state;}
const PeerExchangePair* PeerExchange::pair()const noexcept{return impl_->pair?&*impl_->pair:nullptr;}
const std::string& PeerExchange::error()const noexcept{return impl_->error;}
void PeerExchange::cancel()noexcept{
    impl_->link.cancel();impl_->state=PeerExchangeState::Cancelled;
}
bool PeerExchange::approve(std::uint64_t now){
    auto& i=*impl_;
    if(i.state!=PeerExchangeState::Review||!i.pair||!i.prepare||!i.settle||
        !i.link.pairedFor(i.side,ReceivePurpose::TrainerExchange)||i.localReady)return false;
    if(!i.prepare(*i.pair)){i.fail("Trainer encounter was not authorized or could not be saved.");return false;}
    i.localReady=true;i.last=now;i.state=PeerExchangeState::WaitingPeer;return true;
}
PeerExchangeState PeerExchange::tick(std::uint64_t now){
    auto& i=*impl_;
    if(i.state==PeerExchangeState::Complete||i.state==PeerExchangeState::Cancelled||i.state==PeerExchangeState::Error)return i.state;
    if(!i.link.pairedFor(i.side,ReceivePurpose::TrainerExchange))return i.fail("Trainer connection interrupted. Reconnect to resume.");
    if(!i.last)i.last=now;
    if(now<*i.last||now-*i.last>=exchangeTimeout)return i.fail("Trainer connection timed out.");
    if(!i.helloQueued){
        const auto& id=i.local.record.trainer.id;
        if(!validPeerId(id)||!i.queue(Kind::Hello,id.data(),id.size()))return i.fail("Invalid trainer identity.");
        i.helloQueued=true;
    }
    if(i.remoteId&&!i.offered&&!i.link.pendingWrite()){
        if(i.select){
            auto exact=i.select(*i.remoteId);
            if(!exact||exact->record.trainer.id!=i.local.record.trainer.id)return i.fail("Cannot verify a frozen trainer offer.");
            i.local=std::move(*exact);
        }
        const auto offer=encodePeer(i.local);
        if(!offer||!i.queue(Kind::Offer,offer->bytes.data(),offer->size))return i.fail("Invalid trainer packet.");
        i.offered=true;
    }
    // Never read into unbounded buffers; no data is processed before the
    // TLS channel and both six-digit comparisons are verified.
    if(!i.peerCommitted&&(!i.remoteId||i.offered)&&!i.readFrame(now))return i.fail("Invalid or interrupted trainer exchange.");
    if(i.localReady&&!i.readyQueued&&!i.link.pendingWrite()){
        if(!i.queue(Kind::Ready,i.pair->digest.data(),i.pair->digest.size()))return i.fail("Trainer confirmation could not be sent.");
        i.readyQueued=true;
    }
    if(i.readyQueued&&i.peerReady&&!i.localCommitted&&!i.link.pendingWrite()){
        i.state=PeerExchangeState::Settling;
        if(!i.settle(*i.pair))return i.fail("Trainer reward was not verified. Reconnect to recover.");
        i.localCommitted=true;i.last=now;
    }
    if(i.localCommitted&&!i.committedQueued&&!i.link.pendingWrite()){
        if(!i.queue(Kind::Committed,i.pair->digest.data(),i.pair->digest.size()))return i.fail("Trainer receipt could not be sent.");
        i.committedQueued=true;
    }
    if(i.committedQueued&&i.peerCommitted&&!i.link.pendingWrite())return i.state=PeerExchangeState::Complete;
    return i.state;
}
}
