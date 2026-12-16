#include "pwx/transport/stroll_handoff.hpp"
#include <psa/crypto.h>
#include <algorithm>

namespace pwx::transport {
namespace {
using Bytes=std::vector<std::uint8_t>;
constexpr std::array<std::uint8_t,4> magic{{'O','W','D','1'}};
constexpr std::uint64_t frameTimeout=30000;
bool nonzero(const HandoffDigest& x){return std::any_of(x.begin(),x.end(),[](auto c){return c!=0;});}
bool token(const std::string& x,std::size_t size){
    return x.size()==size&&std::any_of(x.begin(),x.end(),[](char c){return c!='0';})&&
        std::all_of(x.begin(),x.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
std::optional<HandoffDigest> hash(const std::uint8_t* bytes,std::size_t n){
    HandoffDigest out{};std::size_t written=0;
    if(psa_crypto_init()!=PSA_SUCCESS||psa_hash_compute(PSA_ALG_SHA_256,bytes,n,out.data(),out.size(),&written)!=PSA_SUCCESS||written!=out.size())return std::nullopt;
    return out;
}
std::optional<HandoffDigest> hash(std::string_view s){return hash(reinterpret_cast<const std::uint8_t*>(s.data()),s.size());}
std::optional<HandoffDigest> randomToken(){
    HandoffDigest out{};
    if(psa_crypto_init()!=PSA_SUCCESS||psa_generate_random(out.data(),out.size())!=PSA_SUCCESS||!nonzero(out))return std::nullopt;
    return out;
}
bool proves(const HandoffDigest& secret,const HandoffDigest& commitment){
    return nonzero(secret)&&hash(secret.data(),secret.size())==commitment;
}
bool validKind(HandoffKind k){return k>=HandoffKind::Offer&&k<=HandoffKind::Aborted;}
bool common(const HandoffMessage& a,const HandoffMessage& b){
    return a.walkId==b.walkId&&a.departureHash==b.departureHash&&a.documentHash==b.documentHash&&a.commitment==b.commitment&&a.cancelCommitment==b.cancelCommitment;
}
bool validOffer(const HandoffMessage& m){
    if(m.document.empty()||m.document.size()>kMaxSessionBytes||hash(m.document)!=m.documentHash)return false;
    std::string error;
    auto session=parseWalkSession(m.document,error);
    return session&&session->transfer()&&session->transfer()->walkId==m.walkId&&session->transfer()->departureHash==m.departureHash;
}
bool validMessage(const HandoffMessage& m){
    if(!validKind(m.kind)||!token(m.walkId,32)||!token(m.departureHash,64)||
       !nonzero(m.documentHash)||!nonzero(m.commitment)||!nonzero(m.cancelCommitment)||m.commitment==m.cancelCommitment)return false;
    if(m.kind==HandoffKind::Offer)
        return !nonzero(m.receiverToken)&&!nonzero(m.proof)&&validOffer(m);
    if(!m.document.empty()||!nonzero(m.receiverToken))return false;
    if(m.kind==HandoffKind::Prepared)return !nonzero(m.proof);
    return proves(m.proof,(m.kind==HandoffKind::Abort||m.kind==HandoffKind::Aborted)?m.cancelCommitment:m.commitment);
}
void putU32(Bytes& bytes,std::uint32_t x){for(int i=3;i>=0;--i)bytes.push_back(static_cast<std::uint8_t>(x>>(8*i)));}
std::uint32_t getU32(const std::uint8_t* bytes){std::uint32_t n=0;for(unsigned i=0;i<4;++i)n=(n<<8)|bytes[i];return n;}
std::optional<std::size_t> frameSize(const std::uint8_t* header,std::size_t n){
    if(n<kHandoffHeader||!std::equal(magic.begin(),magic.end(),header)||header[4]!=1)return std::nullopt;
    const auto kind=static_cast<HandoffKind>(header[5]);
    const auto size=getU32(header+6);
    if(!validKind(kind)||size<kHandoffFixed||size>kHandoffFixed+kMaxSessionBytes||
       (kind==HandoffKind::Offer?size==kHandoffFixed:size!=kHandoffFixed))return std::nullopt;
    return kHandoffHeader+size;
}
HandoffMessage control(const HandoffRecord& record,HandoffKind kind){
    HandoffMessage m=record.offer;m.kind=kind;m.document.clear();m.receiverToken=record.receiverToken;
    if(kind!=HandoffKind::Prepared)m.proof=(kind==HandoffKind::Abort||kind==HandoffKind::Aborted)?record.cancelSecret:record.secret;
    return m;
}
bool hostPhase(HandoffPhase p){return p>=HandoffPhase::HostOffered&&p<=HandoffPhase::HostCancelDone;}
bool walkerPhase(HandoffPhase p){return p>=HandoffPhase::WalkerPrepared&&p<=HandoffPhase::WalkerCancelled;}
bool validRecord(const HandoffRecord& r){
    if(r.offer.kind!=HandoffKind::Offer||!validMessage(r.offer))return false;
    if(hostPhase(r.phase)){
        if(!r.hostContextHash.empty()&&!token(r.hostContextHash,64))return false;
        if(!proves(r.secret,r.offer.commitment)||!proves(r.cancelSecret,r.offer.cancelCommitment))return false;
        if(r.phase==HandoffPhase::HostOffered)return !nonzero(r.receiverToken);
        if(r.phase==HandoffPhase::HostCancelled)return true;
        return nonzero(r.receiverToken);
    }
    if(!walkerPhase(r.phase)||!nonzero(r.receiverToken)||!r.hostContextHash.empty())return false;
    if(r.phase==HandoffPhase::WalkerPrepared)return !nonzero(r.secret)&&!nonzero(r.cancelSecret);
    if(r.phase==HandoffPhase::WalkerActive)return proves(r.secret,r.offer.commitment)&&!nonzero(r.cancelSecret);
    return proves(r.cancelSecret,r.offer.cancelCommitment)&&!nonzero(r.secret);
}
bool timedOut(std::uint64_t now,std::uint64_t started){return now<started||now-started>=frameTimeout;}
}
std::optional<std::string> handoffSha256(const std::uint8_t* data,std::size_t size){
    if(!data||!size)return std::nullopt;
    const auto digest=hash(data,size);if(!digest)return std::nullopt;
    constexpr char hex[]="0123456789abcdef";
    std::string result;result.reserve(64);
    for(auto byte:*digest){result+=hex[byte>>4];result+=hex[byte&15];}
    return result;
}
std::optional<std::string> newHandoffWalkId(){
    auto random=randomToken();if(!random)return std::nullopt;
    constexpr char hex[]="0123456789abcdef";
    std::string result;result.reserve(32);
    for(unsigned i=0;i<16;++i){auto byte=(*random)[i];result+=hex[byte>>4];result+=hex[byte&15];}
    return token(result,32)?std::optional<std::string>(std::move(result)):std::nullopt;
}
bool handoffHostMessage(HandoffKind kind) noexcept{
    return kind==HandoffKind::Offer||kind==HandoffKind::Activate||kind==HandoffKind::Abort;
}
std::optional<Bytes> encodeHandoff(const HandoffMessage& m){
    if(!validMessage(m))return std::nullopt;
    Bytes out;out.reserve(kHandoffHeader+kHandoffFixed+m.document.size());
    out.insert(out.end(),magic.begin(),magic.end());out.push_back(1);out.push_back(static_cast<std::uint8_t>(m.kind));
    putU32(out,static_cast<std::uint32_t>(kHandoffFixed+m.document.size()));
    out.insert(out.end(),m.walkId.begin(),m.walkId.end());out.insert(out.end(),m.departureHash.begin(),m.departureHash.end());
    for(const auto* field:{&m.documentHash,&m.commitment,&m.cancelCommitment,&m.receiverToken,&m.proof})out.insert(out.end(),field->begin(),field->end());
    out.insert(out.end(),m.document.begin(),m.document.end());return out;
}
std::optional<HandoffMessage> decodeHandoff(const std::uint8_t* data,std::size_t size){
    if(!data)return std::nullopt;
    const auto expected=frameSize(data,size);
    if(!expected||*expected!=size)return std::nullopt;
    HandoffMessage m;m.kind=static_cast<HandoffKind>(data[5]);data+=kHandoffHeader;
    m.walkId.assign(reinterpret_cast<const char*>(data),32);data+=32;
    m.departureHash.assign(reinterpret_cast<const char*>(data),64);data+=64;
    for(auto* field:{&m.documentHash,&m.commitment,&m.cancelCommitment,&m.receiverToken,&m.proof}){
        std::copy_n(data,field->size(),field->begin());data+=field->size();
    }
    m.document.assign(reinterpret_cast<const char*>(data),size-kHandoffHeader-kHandoffFixed);
    if(!validMessage(m))return std::nullopt;
    return m;
}
void HandoffChannel::fail() noexcept{failed_=true;out_.clear();in_.clear();link_.cancel();}
bool HandoffChannel::queue(const HandoffMessage& m,std::uint64_t now){
    if(failed_||pending()||!link_.pairedFor(side_,ReceivePurpose::Walk)||
       handoffHostMessage(m.kind)!=(side_==PairSide::Sender))return false;
    auto encoded=encodeHandoff(m);if(!encoded)return false;
    out_=std::move(*encoded);sent_=0;outSince_=now;return true;
}
bool HandoffChannel::pending() const noexcept{return !out_.empty();}
std::optional<HandoffMessage> HandoffChannel::tick(std::uint64_t now){
    if(failed_)return std::nullopt;
    if(!link_.pairedFor(side_,ReceivePurpose::Walk)){
        if(link_.status()==PairStatus::Paired||link_.status()==PairStatus::Closed||
           link_.status()==PairStatus::Error||link_.status()==PairStatus::TimedOut)fail();
        return std::nullopt;
    }
    if(!out_.empty()){
        if(timedOut(now,outSince_)){fail();return std::nullopt;}
        if(!link_.pendingWrite()){
            if(sent_==out_.size()){out_.clear();sent_=0;return std::nullopt;}
            else{
                const auto n=std::min(kStreamChunkLimit,out_.size()-sent_);
                if(!link_.queueWrite(out_.data()+sent_,n)){fail();return std::nullopt;}
                sent_+=n;
            }
        }
    }
    if(link_.pendingWrite())return std::nullopt;
    if(!in_.empty()&&timedOut(now,inSince_)){fail();return std::nullopt;}
    std::array<std::uint8_t,4096> buf{};
    const auto r=link_.read(buf.data(),std::min(buf.size(),expected_-in_.size()));
    if(r.status==IoStatus::WouldBlock)return std::nullopt;
    if(r.status!=IoStatus::Progress||!r.count||r.count>expected_-in_.size()){fail();return std::nullopt;}
    if(in_.empty())inSince_=now;
    in_.insert(in_.end(),buf.begin(),buf.begin()+r.count);
    if(in_.size()==kHandoffHeader&&expected_==kHandoffHeader){
        const auto full=frameSize(in_.data(),in_.size());
        if(!full){fail();return std::nullopt;}
        expected_=*full;in_.reserve(expected_);
    }
    if(in_.size()!=expected_)return std::nullopt;
    auto decoded=decodeHandoff(in_.data(),in_.size());in_.clear();expected_=kHandoffHeader;
    if(!decoded||handoffHostMessage(decoded->kind)!=(side_==PairSide::Receiver)){fail();return std::nullopt;}
    return decoded;
}
std::optional<Bytes> encodeHandoffRecord(const HandoffRecord& r){
    if(!validRecord(r))return std::nullopt;
    auto offer=encodeHandoff(r.offer);if(!offer)return std::nullopt;
    Bytes bytes{'O','W','J',static_cast<std::uint8_t>(r.hostContextHash.empty()?'1':'2'),static_cast<std::uint8_t>(r.phase)};
    bytes.insert(bytes.end(),r.secret.begin(),r.secret.end());bytes.insert(bytes.end(),r.cancelSecret.begin(),r.cancelSecret.end());bytes.insert(bytes.end(),r.receiverToken.begin(),r.receiverToken.end());
    bytes.insert(bytes.end(),r.hostContextHash.begin(),r.hostContextHash.end());
    bytes.insert(bytes.end(),offer->begin(),offer->end());
    // Detect torn/corrupted private phase records (not local adversary auth).
    const auto checksum=hash(bytes.data(),bytes.size());if(!checksum)return std::nullopt;
    bytes.insert(bytes.end(),checksum->begin(),checksum->end());return bytes;
}
std::optional<HandoffRecord> decodeHandoffRecord(const std::uint8_t* bytes,std::size_t n){
    if(!bytes||n<101+kHandoffHeader+kHandoffFixed+32||n>kHandoffMaxRecord||
       bytes[0]!='O'||bytes[1]!='W'||bytes[2]!='J'||(bytes[3]!='1'&&bytes[3]!='2'))return std::nullopt;
    const std::size_t prefix=bytes[3]=='2'?165:101;
    if(n<prefix+kHandoffHeader+kHandoffFixed+32||n>prefix+kHandoffMaxFrame+32)return std::nullopt;
    const auto checksum=hash(bytes,n-32);
    if(!checksum||!std::equal(checksum->begin(),checksum->end(),bytes+n-32))return std::nullopt;
    HandoffRecord r;r.phase=static_cast<HandoffPhase>(bytes[4]);
    std::copy_n(bytes+5,32,r.secret.begin());std::copy_n(bytes+37,32,r.cancelSecret.begin());std::copy_n(bytes+69,32,r.receiverToken.begin());
    if(prefix==165){
        r.hostContextHash.assign(reinterpret_cast<const char*>(bytes+101),64);
        if(!token(r.hostContextHash,64))return std::nullopt;
    }
    auto offer=decodeHandoff(bytes+prefix,n-prefix-32);if(!offer)return std::nullopt;r.offer=std::move(*offer);
    if(!validRecord(r))return std::nullopt;
    return r;
}
bool StrollHandoff::put(HandoffRecord next){
    if(storageFailed_||!validRecord(next)||!persist_)return false;
    // False includes uncertain durable writes. Freeze until the platform
    // reloads the actual record; continuing could overwrite a later phase.
    if(!persist_(next)){storageFailed_=true;resetConnection();return false;}
    record_=std::move(next);return true;
}
bool StrollHandoff::restore(const HandoffRecord& r){
    if(record_||storageFailed_||!validRecord(r)||
       (side_==PairSide::Sender?!hostPhase(r.phase):!walkerPhase(r.phase)))return false;
    record_=r;resetConnection();return true;
}
bool StrollHandoff::startHost(std::string_view document,std::string_view hostContextHash){
    if(side_!=PairSide::Sender||record_||storageFailed_||document.size()>kMaxSessionBytes||
       (!hostContextHash.empty()&&(hostContextHash.size()!=64||!token(std::string(hostContextHash),64))))return false;
    std::string error;auto session=parseWalkSession(document,error);
    if(!session||!session->transfer())return false;
    const auto secret=randomToken(),cancelSecret=randomToken(),docHash=hash(document);
    if(!secret||!cancelSecret||!docHash||*secret==*cancelSecret)return false;
    auto commitment=hash(secret->data(),secret->size()),cancelCommitment=hash(cancelSecret->data(),cancelSecret->size());if(!commitment||!cancelCommitment)return false;
    HandoffRecord r;r.secret=*secret;r.cancelSecret=*cancelSecret;r.hostContextHash=std::string(hostContextHash);r.offer.walkId=session->transfer()->walkId;r.offer.departureHash=session->transfer()->departureHash;
    r.offer.documentHash=*docHash;r.offer.commitment=*commitment;r.offer.cancelCommitment=*cancelCommitment;r.offer.document=std::string(document);
    return put(std::move(r));
}
std::optional<HandoffMessage> StrollHandoff::offer(){
    if(storageFailed_||side_!=PairSide::Sender||!record_||!hostPhase(record_->phase))return std::nullopt;
    offerSeen_=true;return record_->offer;
}
bool StrollHandoff::releaseCancelledForNewOffer(std::string_view offeredId) noexcept{
    if(storageFailed_||side_!=PairSide::Receiver||!record_||
       record_->phase!=HandoffPhase::WalkerCancelled||record_->offer.walkId==offeredId)return false;
    record_.reset();
    resetConnection();
    return true;
}
std::optional<HandoffMessage> StrollHandoff::prepareWalker(const HandoffMessage& m){
    if(storageFailed_||side_!=PairSide::Receiver||m.kind!=HandoffKind::Offer||!validMessage(m))return std::nullopt;
    if(record_){
        if(!common(record_->offer,m)||record_->offer.document!=m.document)return std::nullopt;
    }else{
        auto nonce=randomToken();if(!nonce)return std::nullopt;
        HandoffRecord r;r.phase=HandoffPhase::WalkerPrepared;r.offer=m;r.receiverToken=*nonce;
        if(!put(std::move(r)))return std::nullopt;
    }
    offerSeen_=true;return control(*record_,HandoffKind::Prepared);
}
bool StrollHandoff::acceptPrepared(const HandoffMessage& m){
    peerConfirmed_=false;
    if(storageFailed_||side_!=PairSide::Sender||!record_||!offerSeen_||m.kind!=HandoffKind::Prepared||
       !validMessage(m)||!common(record_->offer,m))return false;
    if(nonzero(record_->receiverToken)){
        if(record_->receiverToken!=m.receiverToken)return false;
    }else{
        auto r=*record_;r.receiverToken=m.receiverToken;
        if(r.phase==HandoffPhase::HostOffered)r.phase=HandoffPhase::HostPrepared;
        if(!put(std::move(r)))return false;
    }
    peerConfirmed_=true;return true;
}
bool StrollHandoff::authorizeCommit(){
    if(storageFailed_||side_!=PairSide::Sender||!record_||!peerConfirmed_||record_->phase!=HandoffPhase::HostPrepared)return false;
    auto r=*record_;r.phase=HandoffPhase::HostCommitIntent;return put(std::move(r));
}
bool StrollHandoff::commit(const HandoffCommit& nativeCommit){
    if(storageFailed_||side_!=PairSide::Sender||!record_||record_->phase!=HandoffPhase::HostCommitIntent||!nativeCommit)return false;
    // Once intent is durable, finish locally even if the link was lost.
    // The native callback must be exact-ID/hash bound and idempotent.
    if(!nativeCommit(record_->offer.walkId,record_->offer.departureHash))return false;
    auto r=*record_;r.phase=HandoffPhase::HostCommitted;return put(std::move(r));
}
bool StrollHandoff::cancelHost(){
    if(storageFailed_||side_!=PairSide::Sender||!record_||
       (record_->phase!=HandoffPhase::HostOffered&&record_->phase!=HandoffPhase::HostPrepared))return false;
    auto r=*record_;r.phase=HandoffPhase::HostCancelled;return put(std::move(r));
}
std::optional<HandoffMessage> StrollHandoff::decision() const{
    if(storageFailed_||side_!=PairSide::Sender||!peerConfirmed_||!record_)return std::nullopt;
    if(record_->phase==HandoffPhase::HostCommitted||record_->phase==HandoffPhase::HostDone)return control(*record_,HandoffKind::Activate);
    if(record_->phase==HandoffPhase::HostCancelled||record_->phase==HandoffPhase::HostCancelDone)return control(*record_,HandoffKind::Abort);
    return std::nullopt;
}
std::optional<HandoffMessage> StrollHandoff::applyDecision(const HandoffMessage& m){
    if(storageFailed_||side_!=PairSide::Receiver||!record_||!offerSeen_||
       (m.kind!=HandoffKind::Activate&&m.kind!=HandoffKind::Abort)||!validMessage(m)||
       !common(record_->offer,m)||m.receiverToken!=record_->receiverToken)return std::nullopt;
    const auto target=m.kind==HandoffKind::Activate?HandoffPhase::WalkerActive:HandoffPhase::WalkerCancelled;
    if(record_->phase!=target){
        if(record_->phase!=HandoffPhase::WalkerPrepared)return std::nullopt;
        auto r=*record_;r.phase=target;
        if(target==HandoffPhase::WalkerActive)r.secret=m.proof;else r.cancelSecret=m.proof;
        if(!put(std::move(r)))return std::nullopt;
    }else if((target==HandoffPhase::WalkerActive?record_->secret:record_->cancelSecret)!=m.proof)return std::nullopt;
    return control(*record_,m.kind==HandoffKind::Activate?HandoffKind::Activated:HandoffKind::Aborted);
}
bool StrollHandoff::acceptAcknowledgment(const HandoffMessage& m){
    if(storageFailed_||side_!=PairSide::Sender||!record_||!peerConfirmed_||
       !validMessage(m)||!common(record_->offer,m)||m.receiverToken!=record_->receiverToken)return false;
    HandoffPhase target{};
    if(m.kind==HandoffKind::Activated&&m.proof==record_->secret&&(record_->phase==HandoffPhase::HostCommitted||record_->phase==HandoffPhase::HostDone))target=HandoffPhase::HostDone;
    else if(m.kind==HandoffKind::Aborted&&m.proof==record_->cancelSecret&&(record_->phase==HandoffPhase::HostCancelled||record_->phase==HandoffPhase::HostCancelDone))target=HandoffPhase::HostCancelDone;
    else return false;
    if(record_->phase==target)return true;
    auto r=*record_;r.phase=target;return put(std::move(r));
}
std::unique_ptr<WalkSession> StrollHandoff::activeSession(std::string& error) const{
    if(storageFailed_||side_!=PairSide::Receiver||!record_||record_->phase!=HandoffPhase::WalkerActive){error="No durably activated remote walk.";return nullptr;}
    return parseWalkSession(record_->offer.document,error);
}
}
