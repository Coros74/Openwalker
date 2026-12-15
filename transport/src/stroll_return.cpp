#include "pwx/transport/stroll_return.hpp"
#include <psa/crypto.h>
#include <algorithm>

namespace pwx::transport {
namespace {
using Bytes=std::vector<std::uint8_t>;
constexpr std::size_t proofOffset=kReturnFrameSize-32;
constexpr std::array<std::uint8_t,4> magic{{'O','W','R','1'}};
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
std::optional<HandoffDigest> mac(const HandoffRecord& r,const ReturnMessage& m){
    if(!nonzero(r.receiverToken)||!nonzero(r.secret)||m.walkId!=r.offer.walkId)return {};
    auto wire=encodeReturn(m);if(!wire)return {};
    wire->resize(proofOffset);
    wire->insert(wire->end(),r.offer.documentHash.begin(),r.offer.documentHash.end());
    wire->insert(wire->end(),r.offer.departureHash.begin(),r.offer.departureHash.end());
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
bool verify(const HandoffRecord& r,const ReturnMessage& m){
    const auto expected=mac(r,m);return expected&&equal(*expected,m.proof);
}
bool timeout(std::uint64_t now,std::uint64_t since){return now<since||now-since>=30000;}
}

std::optional<Bytes> encodeReturn(const ReturnMessage& m){
    const auto& r=m.results;
    if(!token(m.walkId)||(m.kind!=ReturnKind::Results&&m.kind!=ReturnKind::Committed)||
        r.steps>9999999||r.watts>9999||r.items.size()>3||r.friendGifts.size()>10||r.captures.size()>3||
        std::any_of(r.items.begin(),r.items.end(),[](unsigned i){return i>65535;})||
        std::any_of(r.friendGifts.begin(),r.friendGifts.end(),[](unsigned i){return i>65535;})||
        std::any_of(r.captures.begin(),r.captures.end(),[](unsigned i){return i>2;}))return {};
    Bytes b(kReturnFrameSize);
    std::copy(magic.begin(),magic.end(),b.begin());
    b[4]=static_cast<std::uint8_t>(m.kind);
    b[5]=static_cast<std::uint8_t>(r.items.size());b[6]=static_cast<std::uint8_t>(r.friendGifts.size());
    b[7]=static_cast<std::uint8_t>(r.captures.size());
    std::copy(m.walkId.begin(),m.walkId.end(),b.begin()+8);
    put32(b,40,r.steps);put32(b,44,r.watts);
    auto put=[&](std::size_t p,const std::vector<unsigned>& list){
        for(auto v:list){b[p++]=static_cast<std::uint8_t>(v>>8);b[p++]=static_cast<std::uint8_t>(v);}
    };
    put(48,r.items);put(54,r.friendGifts);put(74,r.captures);
    std::copy(m.proof.begin(),m.proof.end(),b.begin()+proofOffset);return b;
}
std::optional<ReturnMessage> decodeReturn(const std::uint8_t* b,std::size_t n){
    if(!b||n!=kReturnFrameSize||!std::equal(magic.begin(),magic.end(),b)||b[5]>3||b[6]>10||b[7]>3)return {};
    ReturnMessage m;
    m.kind=static_cast<ReturnKind>(b[4]);m.walkId.assign(b+8,b+40);
    m.results.steps=get32(b+40);m.results.watts=get32(b+44);
    auto get=[&](std::size_t p,unsigned count,std::vector<unsigned>& list){
        for(unsigned i=0;i<count;++i,p+=2)list.push_back((unsigned(b[p])<<8)|b[p+1]);
    };
    get(48,b[5],m.results.items);get(54,b[6],m.results.friendGifts);get(74,b[7],m.results.captures);
    std::copy_n(b+proofOffset,32,m.proof.begin());
    auto canonical=encodeReturn(m);
    if(!canonical||!nonzero(m.proof)||!std::equal(canonical->begin(),canonical->end(),b))return {};
    return m;
}
std::optional<ReturnMessage> makeReturnOffer(const HandoffRecord& walker,const ReturnResults& r){
    if(walker.phase!=HandoffPhase::WalkerActive)return {};
    ReturnMessage m{ReturnKind::Results,walker.offer.walkId,r,{}};
    const auto proof=mac(walker,m);if(!proof)return {};
    m.proof=*proof;return m;
}
std::optional<ReturnMessage> makeReturnOffer(const HandoffRecord& walker,std::string_view document){
    auto r=parseWalkReturnResult(document);
    if(!r||r->walkId!=walker.offer.walkId||r->departureHash!=walker.offer.departureHash)return {};
    return makeReturnOffer(walker,ReturnResults{r->steps,r->watts,r->items,r->friendGifts,r->captures});
}
bool verifyReturnOffer(const HandoffRecord& host,const ReturnMessage& m){
    return (host.phase==HandoffPhase::HostCommitted||host.phase==HandoffPhase::HostDone)&&
        m.kind==ReturnKind::Results&&verify(host,m);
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
    auto comparable=receipt;comparable.kind=ReturnKind::Results;comparable.proof=offer.proof;
    return encodeReturn(comparable)==encodeReturn(offer);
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
    const auto io=link_.read(in_.data()+used_,in_.size()-used_);
    if(io.status==IoStatus::WouldBlock)return {};
    if(io.status!=IoStatus::Progress||!io.count||io.count>in_.size()-used_){fail();return {};}
    if(!used_)started_=now;
    used_+=io.count;
    if(used_!=in_.size())return {};
    used_=0;
    auto m=decodeReturn(in_.data(),in_.size());
    if(!m||(m->kind==ReturnKind::Results)!=(side_==PairSide::Receiver)){fail();return {};}
    return m;
}
}
