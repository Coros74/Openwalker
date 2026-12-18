#include "pwx/transport/stroll_return.hpp"
#include <psa/crypto.h>
#include <algorithm>

namespace pwx::transport {
namespace {
using Bytes=std::vector<std::uint8_t>;
constexpr std::size_t proofOffset=kReturnFrameSize-32;
constexpr std::array<std::uint8_t,4> magic{{'O','W','R','1'}},emptyMagic{{'O','W','R','2'}},extendedMagic{{'O','W','R','3'}}, carryMagic{{'O','W','R','4'}};
constexpr std::array<std::uint8_t,4> carrySupplement{{'H','G','C','1'}};
bool carries(const Bytes& b){return b.size()>=4&&std::equal(carrySupplement.begin(),carrySupplement.end(),b.begin());}
bool hasSupplement(const std::uint8_t* b){
    return std::equal(extendedMagic.begin(),extendedMagic.end(),b)||std::equal(carryMagic.begin(),carryMagic.end(),b);
}
bool token(std::string_view s){
    return s.size()==32&&s.find_first_not_of("0123456789abcdef")==std::string_view::npos&&
        s.find_first_not_of('0')!=std::string_view::npos;
}
void put32(Bytes& out,std::size_t p,std::uint32_t v){
    for(unsigned i=0;i<4;++i)out[p+i]=static_cast<std::uint8_t>(v>>(24-8*i));
}
std::uint32_t get32(const std::uint8_t* b){
    std::uint32_t v=0;for(unsigned i=0;i<4;++i)v=(v<<8)|b[i];return v;
}
bool nonzero(const HandoffDigest& v){return std::any_of(v.begin(),v.end(),[](auto x){return x!=0;});}
bool equal(const HandoffDigest& a,const HandoffDigest& b){
    unsigned mismatch=0;for(std::size_t i=0;i<a.size();++i)mismatch|=a[i]^b[i];return mismatch==0;
}
std::optional<HandoffDigest> mac(const HandoffRecord& r,const ReturnMessage& m,const ReturnMessage* previous=nullptr){
    if(!nonzero(r.receiverToken)||!nonzero(r.secret)||m.walkId!=r.offer.walkId||
        bool(m.emptySequence)!=bool(previous))return {};
    auto wire=encodeReturn(m);if(!wire)return {};
    wire->erase(wire->begin()+proofOffset,wire->begin()+kReturnFrameSize);
    wire->insert(wire->end(),r.offer.documentHash.begin(),r.offer.documentHash.end());
    wire->insert(wire->end(),r.offer.departureHash.begin(),r.offer.departureHash.end());
    if(previous)wire->insert(wire->end(),previous->proof.begin(),previous->proof.end());
    // The distinct magic is authenticated, as is any OWR3 extension.
    // Registered intervals also bind the preceding committed receipt.
    // Domain-separated keyed hash via standard HMAC(SHA256). The departure
    // token is scoped to the pair; requiring activation secret also excludes
    // a receiver that only prepared but never received the activation.
    const auto key=PSA_ALG_HMAC(PSA_ALG_SHA_256);
    auto attrs=psa_key_attributes_init();
    psa_set_key_type(&attrs,PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&attrs,PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attrs,key);
    std::array<std::uint8_t,64> material{};
    std::copy(r.receiverToken.begin(),r.receiverToken.end(),material.begin());
    std::copy(r.secret.begin(),r.secret.end(),material.begin()+32);
    mbedtls_svc_key_id_t id{};
    const bool imported=psa_crypto_init()==PSA_SUCCESS&&
        psa_import_key(&attrs,material.data(),material.size(),&id)==PSA_SUCCESS;
    volatile std::uint8_t* wipe=material.data();
    for(std::size_t i=0;i<material.size();++i)wipe[i]=0;
    if(!imported)return {};
    HandoffDigest result{};std::size_t size=0;
    const auto status=psa_mac_compute(id,key,wire->data(),wire->size(),result.data(),result.size(),&size);
    const auto destroyed=psa_destroy_key(id);
    if(status!=PSA_SUCCESS||destroyed!=PSA_SUCCESS||size!=result.size())return {};
    return result;
}
bool verify(const HandoffRecord& r,const ReturnMessage& m,const ReturnMessage* previous=nullptr){
    const auto expected=mac(r,m,previous);return expected&&equal(*expected,m.proof);
}
bool predecessor(const HandoffRecord& root,const ReturnMessage& previous){
    // The first receipt is independently verifiable; later ones rely on
    // the platform's protected, verified receipt chain. No current peer
    // message is authority to manufacture a predecessor.
    return previous.kind==ReturnKind::Committed&&previous.walkId==root.offer.walkId&&
        previous.emptySequence!=UINT32_MAX&&nonzero(previous.proof)&&encodeReturn(previous)&&
        (previous.emptySequence||verify(root,previous));
}
bool exactReceipt(const ReturnMessage& offer,const ReturnMessage& receipt){
    auto comparable=receipt;comparable.kind=ReturnKind::Results;comparable.proof=offer.proof;
    return encodeReturn(comparable)==encodeReturn(offer);
}
bool timeout(std::uint64_t now,std::uint64_t since){return now<since||now-since>=30000;}
}

std::optional<Bytes> encodeReturn(const ReturnMessage& m){
    const auto& r=m.results;
    if(!token(m.walkId)||(m.kind!=ReturnKind::Results&&m.kind!=ReturnKind::Committed)||
        r.steps>9999999||r.watts>9999||r.items.size()>3||r.friendGifts.size()>10||r.captures.size()>3||r.supplement.size()>(carries(r.supplement)?kReturnSupplementLimit:4096)||
        (!m.emptySequence&&r.joined)||(m.emptySequence&&((!r.joined&&!r.captures.empty())||carries(r.supplement)))||
        std::any_of(r.items.begin(),r.items.end(),[](unsigned i){return i>65535;})||
        std::any_of(r.friendGifts.begin(),r.friendGifts.end(),[](unsigned i){return i>65535;})||
        std::any_of(r.captures.begin(),r.captures.end(),[](unsigned i){return i>2;}))return {};
    Bytes b(kReturnFrameSize);
    const auto& version=!r.supplement.empty()?(carries(r.supplement)?carryMagic:extendedMagic):m.emptySequence?emptyMagic:magic;
    std::copy(version.begin(),version.end(),b.begin());
    b[4]=static_cast<std::uint8_t>(m.kind);
    b[5]=static_cast<std::uint8_t>(r.items.size());b[6]=static_cast<std::uint8_t>(r.friendGifts.size());
    b[7]=static_cast<std::uint8_t>(r.captures.size()|(r.joined?0x80:0));
    std::copy(m.walkId.begin(),m.walkId.end(),b.begin()+8);
    put32(b,40,r.steps);put32(b,44,r.watts);
    auto put=[&](std::size_t p,const std::vector<unsigned>& list){
        for(auto v:list){b[p++]=static_cast<std::uint8_t>(v>>8);b[p++]=static_cast<std::uint8_t>(v);}
    };
    put(48,r.items);put(54,r.friendGifts);
    if(m.emptySequence||!r.supplement.empty()){
        // Pack three 2-bit encounter indices into byte 74. This leaves
        // room for the full 32-bit interval counter, without changing
        // ReturnChannel's frame length or any existing OWR1 bytes.
        for(std::size_t i=0;i<r.captures.size();++i)b[74]|=static_cast<std::uint8_t>(r.captures[i]<<(2*i));
        put32(b,75,m.emptySequence);
    }else put(74,r.captures);
    std::copy(m.proof.begin(),m.proof.end(),b.begin()+proofOffset);
    if(!r.supplement.empty()){
        b.push_back(static_cast<std::uint8_t>(r.supplement.size()>>8));
        b.push_back(static_cast<std::uint8_t>(r.supplement.size()));
        b.insert(b.end(),r.supplement.begin(),r.supplement.end());
    }
    return b;
}
std::optional<ReturnMessage> decodeReturn(const std::uint8_t* b,std::size_t n){
    if(!b||n<kReturnFrameSize||n>kReturnWireLimit||b[5]>3||b[6]>10)return {};
    const bool extended=hasSupplement(b);
    const bool empty=std::equal(emptyMagic.begin(),emptyMagic.end(),b);
    if(!(extended||empty||std::equal(magic.begin(),magic.end(),b))||(b[7]&0x7f)>3)return {};
    ReturnMessage m;
    if(extended){
        if(n<=kReturnFrameSize+2||
            ((std::size_t(b[kReturnFrameSize])<<8)|b[kReturnFrameSize+1])!=n-kReturnFrameSize-2)return {};
        m.results.supplement.assign(b+kReturnFrameSize+2,b+n);
    }else if(n!=kReturnFrameSize)return {};
    if(empty||extended)m.emptySequence=get32(b+75);
    if(empty&&!m.emptySequence)return {};
    m.results.joined=(b[7]&0x80)!=0;
    if(!m.emptySequence&&m.results.joined)return {};
    m.kind=static_cast<ReturnKind>(b[4]);m.walkId.assign(b+8,b+40);
    m.results.steps=get32(b+40);m.results.watts=get32(b+44);
    auto get=[&](std::size_t p,unsigned count,std::vector<unsigned>& list){
        for(unsigned i=0;i<count;++i,p+=2)list.push_back((unsigned(b[p])<<8)|b[p+1]);
    };
    get(48,b[5],m.results.items);get(54,b[6],m.results.friendGifts);
    if(empty||extended){for(unsigned i=0;i<(b[7]&0x7f);++i)m.results.captures.push_back((b[74]>>(i*2))&3u);}
    else get(74,b[7],m.results.captures);
    std::copy_n(b+proofOffset,32,m.proof.begin());
    auto canonical=encodeReturn(m);
    if(!canonical||canonical->size()!=n||!nonzero(m.proof)||!std::equal(canonical->begin(),canonical->end(),b))return {};
    return m;
}
std::optional<ReturnMessage> makeReturnOffer(const HandoffRecord& walker,const ReturnResults& r){
    if(walker.phase!=HandoffPhase::WalkerActive||r.joined)return {};
    ReturnMessage m{ReturnKind::Results,walker.offer.walkId,r,{}};
    const auto proof=mac(walker,m);if(!proof)return {};
    m.proof=*proof;return m;
}
std::optional<ReturnMessage> makeReturnOffer(const HandoffRecord& walker,std::string_view document){
    auto r=parseWalkReturnResult(document);
    if(!r||r->walkId!=walker.offer.walkId||r->departureHash!=walker.offer.departureHash)return {};
    return makeReturnOffer(walker,ReturnResults{r->steps,r->watts,r->items,r->friendGifts,r->captures,false,{}});
}
bool verifyReturnOffer(const HandoffRecord& host,const ReturnMessage& m){
    return (host.phase==HandoffPhase::HostCommitted||host.phase==HandoffPhase::HostDone)&&
        !m.emptySequence&&m.kind==ReturnKind::Results&&verify(host,m);
}
std::optional<ReturnMessage> makeReturnReceipt(const HandoffRecord& host,const ReturnMessage& offer,const ReturnCommit& commit){
    if(!verifyReturnOffer(host,offer)||!commit)return {};
    auto response=offer;response.kind=ReturnKind::Committed;
    const auto proof=mac(host,response);
    if(!proof||!commit(offer))return {};
    response.proof=*proof;return response;
}
bool verifyReturnReceipt(const HandoffRecord& walker,const ReturnMessage& offer,const ReturnMessage& receipt){
    if(walker.phase!=HandoffPhase::WalkerActive||offer.kind!=ReturnKind::Results||
       receipt.kind!=ReturnKind::Committed||!verify(walker,offer)||!verify(walker,receipt))return false;
    return exactReceipt(offer,receipt);
}
std::optional<ReturnMessage> makeEmptyReturnOffer(const HandoffRecord& walker,
    const ReturnMessage& previous,const ReturnResults& results){
    if(walker.phase!=HandoffPhase::WalkerActive||!predecessor(walker,previous))return {};
    ReturnMessage offer{ReturnKind::Results,walker.offer.walkId,results,{},previous.emptySequence+1};
    const auto proof=mac(walker,offer,&previous);if(!proof)return {};
    offer.proof=*proof;return offer;
}
bool verifyEmptyReturnOffer(const HandoffRecord& host,const ReturnMessage& previous,
    const ReturnMessage& offer){
    return (host.phase==HandoffPhase::HostCommitted||host.phase==HandoffPhase::HostDone)&&
        predecessor(host,previous)&&offer.kind==ReturnKind::Results&&
        offer.emptySequence==previous.emptySequence+1&&verify(host,offer,&previous);
}
std::optional<ReturnMessage> makeEmptyReturnReceipt(const HandoffRecord& host,const ReturnMessage& previous,
    const ReturnMessage& offer,const ReturnCommit& commit){
    if(!verifyEmptyReturnOffer(host,previous,offer)||!commit)return {};
    auto response=offer;response.kind=ReturnKind::Committed;
    const auto proof=mac(host,response,&previous);
    if(!proof||!commit(offer))return {};
    response.proof=*proof;return response;
}
bool verifyEmptyReturnReceipt(const HandoffRecord& walker,const ReturnMessage& previous,
    const ReturnMessage& offer,const ReturnMessage& receipt){
    return walker.phase==HandoffPhase::WalkerActive&&predecessor(walker,previous)&&
        offer.kind==ReturnKind::Results&&receipt.kind==ReturnKind::Committed&&
        offer.emptySequence==previous.emptySequence+1&&verify(walker,offer,&previous)&&
        verify(walker,receipt,&previous)&&exactReceipt(offer,receipt);
}
std::optional<std::string> returnTransactionId(std::string_view id,std::uint32_t sequence){
    if(!token(id))return {};
    std::string domain=sequence?"OpenWalker/EmptyReturn/v1/":"OpenWalker/Return/v1/";
    domain+=id;
    if(sequence){domain+='/';domain+=std::to_string(sequence);}
    return handoffSha256(reinterpret_cast<const std::uint8_t*>(domain.data()),domain.size());
}
void ReturnChannel::fail() noexcept{failed_=true;link_.cancel();}
bool ReturnChannel::queue(const ReturnMessage& m,std::uint64_t now){
    if(failed_||pending()||!link_.pairedFor(side_,ReceivePurpose::Return)||
        (m.kind==ReturnKind::Results)!=(side_==PairSide::Sender)||!nonzero(m.proof))return false;
    auto wire=encodeReturn(m);if(!wire||!link_.queueWrite(wire->data(),wire->size()))return false;
    sent_=now;writing_=true;return true;
}
bool ReturnChannel::pending() const noexcept{return link_.pendingWrite();}
std::optional<ReturnMessage> ReturnChannel::tick(std::uint64_t now){
    if(failed_)return {};
    if(!link_.pairedFor(side_,ReceivePurpose::Return)){fail();return {};}
    if(writing_&&!pending())writing_=false;
    if((writing_&&timeout(now,sent_))||(used_&&timeout(now,started_))){fail();return {};}
    const auto io=link_.read(in_.data()+used_,expected_-used_);
    if(io.status==IoStatus::WouldBlock)return {};
    if(io.status!=IoStatus::Progress||!io.count||io.count>expected_-used_){fail();return {};}
    if(!used_)started_=now;
    used_+=io.count;
    if(used_!=expected_)return {};
    if(expected_==kReturnFrameSize&&hasSupplement(in_.data())){
        expected_+=2;return {};
    }
    if(expected_==kReturnFrameSize+2){
        auto extra=(unsigned(in_[kReturnFrameSize])<<8)|in_[kReturnFrameSize+1];
        if(!extra||extra>kReturnSupplementLimit){fail();return {};}
        expected_+=extra;return {};
    }
    auto m=decodeReturn(in_.data(),used_);
    used_=0;expected_=kReturnFrameSize;
    if(!m||(m->kind==ReturnKind::Results)!=(side_==PairSide::Receiver)){fail();return {};}
    return m;
}
}
