#include "pwx/host/save_preview.hpp"
#include "wifi_walk_store.hpp"
#include "local_registration.hpp"
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>

namespace ow::wifi {
namespace {
bool hexId(const std::string& id){
    return id.size()==32&&std::all_of(id.begin(),id.end(),[](char c){
        return (c>='0'&&c<='9')||(c>='a'&&c<='f');
    });
}
std::string parent(const std::string& p){return p.substr(0,p.find_last_of('/'));}
bool syncDirectory(const std::string& p){
    int fd=open(p.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return false;
    bool ok=fsync(fd)==0;
    return close(fd)==0&&ok;
}
bool secureDir(const std::string& p){
    if(mkdir(p.c_str(),0700)!=0&&errno!=EEXIST)return false;
    struct stat st{};
    return lstat(p.c_str(),&st)==0&&S_ISDIR(st.st_mode)&&syncDirectory(parent(p));
}
bool exists(const std::string& p){
    struct stat st{};
    // Denied/inaccessible is never treated as an absent record.
    return lstat(p.c_str(),&st)==0||errno!=ENOENT;
}
}
std::mutex& storageMutex(){static std::mutex mutex;return mutex;}
std::string live(const std::string& root){return root+"/wifi-live";}
std::string fallback(const std::string& root){return root+"/wifi-fallback";}
std::string folder(const std::string& root,const std::string& id){
    return hexId(id)?root+"/wifi-walks/"+id:std::string{};
}
bool retired(const std::string& root,const std::string& id){
    return !hexId(id)||(exists(root+"/wifi-retired/"+id)&&
        syncDirectory(root+"/wifi-retired")&&syncDirectory(root));
}
bool setup(const std::string& root){
    return secureDir(root+"/wifi-walks")&&secureDir(root+"/wifi-retired");
}
std::optional<Bytes> read(const std::string& file,std::size_t limit,std::string& error){
    error.clear();
    int fd=open(file.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0){if(errno!=ENOENT)error="Cannot read private wireless state.";return std::nullopt;}
    struct stat st{};
    if(fstat(fd,&st)!=0||!S_ISREG(st.st_mode)||st.st_size<=0||
       static_cast<std::uint64_t>(st.st_size)>limit){
        close(fd);error="Private wireless state is damaged.";return std::nullopt;
    }
    Bytes result(static_cast<std::size_t>(st.st_size));
    std::size_t done=0;
    while(done<result.size()){
        auto n=::read(fd,result.data()+done,result.size()-done);
        if(n<0&&errno==EINTR)continue;
        if(n<=0){close(fd);error="Private wireless state changed during read.";return std::nullopt;}
        done+=static_cast<std::size_t>(n);
    }
    std::uint8_t extra=0;
    ssize_t tail;
    do{tail=::read(fd,&extra,1);}while(tail<0&&errno==EINTR);
    if(close(fd)!=0||tail!=0){error="Private wireless state changed during read.";return std::nullopt;}
    return result;
}
bool writeOnce(const std::string& file,const Bytes& data){
    if(data.empty())return false;
    std::string error;
    const auto existing=read(file,data.size(),error);
    if(!error.empty()||(existing&&*existing!=data))return false;
    if(!existing){
        // A temporary write never freezes a return. Rename is the commit
        // boundary; verify both its exact bytes and parent durability.
        auto temp=file+".tmp";
        int fd=open(temp.c_str(),O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);
        if(fd<0)return false;
        std::size_t done=0;
        while(done<data.size()){
            auto n=::write(fd,data.data()+done,data.size()-done);
            if(n<0&&errno==EINTR)continue;
            if(n<=0){close(fd);return false;}
            done+=static_cast<std::size_t>(n);
        }
        const bool flushed=fsync(fd)==0;
        if(close(fd)!=0||!flushed||rename(temp.c_str(),file.c_str())!=0)return false;
    }
    int fd=open(file.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return false;
    const bool flushed=fsync(fd)==0;
    if(close(fd)!=0||!flushed||!syncDirectory(parent(file)))return false;
    return read(file,data.size(),error)==data;
}
bool persistSession(const std::string& root,const HandoffRecord& record){
    const auto p=folder(root,record.offer.walkId);
    if(p.empty()||exists(root+"/wifi-retired/"+record.offer.walkId)||!setup(root)||!secureDir(p))return false;
    const auto& doc=record.offer.document;
    return writeOnce(p+"/session.json",Bytes(doc.begin(),doc.end()));
}
std::string profileBase(const std::string& root,const HandoffRecord& r,std::uint32_t sequence){
    return folder(root,r.offer.walkId)+(sequence?"/empty-"+std::to_string(sequence):"/walker");
}
std::string returnDirectory(const std::string& root,const HandoffRecord& r){return folder(root,r.offer.walkId)+"/returns";}
namespace {
using pwx::platform::LocalProfile;
using pwx::platform::ProfileStore;
using pwx::platform::LoadProfile;
struct Profile {std::unique_ptr<pwx::WalkSession> session;LocalProfile state;};
std::optional<Profile> openProfile(const std::string& root,const HandoffRecord& r,std::uint32_t sequence,std::string& error){
    Profile out{};const auto base=profileBase(root,r,sequence);ProfileStore store(base);
    if(store.load(out.state)!=LoadProfile::Loaded){error="Missing saved walking checkpoint.";return {};}
    if(sequence)out.session=pwx::platform::prepareSession(out.state,true,base.c_str(),nullptr,false,{},error);
    else out.session=pwx::parseWalkSession(r.offer.document,error);
    if(!out.session||out.state.sessionFingerprint!=out.session->fingerprint()||
       (sequence?out.session->transfer().has_value()||out.session->view().walkingPokemon:!out.session->transfer())){
        error="Saved walking checkpoint differs.";return {};
    }
    return out;
}
bool migrate(const std::string& root,const HandoffRecord& r,std::string& error){
    const auto p=folder(root,r.offer.walkId);
    auto raw=read(p+"/return.offer",kReturnWireLimit,error);
    if(!error.empty())return false;
    auto receipt=read(p+"/return.receipt",kReturnWireLimit,error);
    if(!error.empty())return false;
    if(!raw&&!receipt)return true;
    ReturnFileHistory history(returnDirectory(root,r),PairSide::Receiver);
    auto offer=raw?decodeReturn(raw->data(),raw->size()):std::nullopt;
    if(!offer||offer->emptySequence||offer->kind!=ReturnKind::Results||!history.remember(r,*offer,error)){
        error="Original frozen return is not verified.";return false;
    }
    if(receipt){
        auto msg=decodeReturn(receipt->data(),receipt->size());
        if(!msg||msg->emptySequence||msg->kind!=ReturnKind::Committed||!history.remember(r,*msg,error)){
            error="Original receipt is not verified.";return false;
        }
    }
    return true;
}
bool populateIntervals(const std::string& root,Saved& result){
    const auto& r=*result.record;
    if(!migrate(root,r,result.error))return false;
    ReturnFileHistory history(returnDirectory(root,r),PairSide::Receiver);
    const auto intervals=history.inspect(r,result.error);if(!intervals)return false;
    for(const auto& entry:*intervals){
        result.offer=entry.offer;
        if(!entry.receipt)break;
        result.previous=entry.receipt;++result.sequence;result.offer.reset();
    }
    if(result.sequence){
        const auto seq=result.sequence-1;
        Saved predecessor{};predecessor.record=r;predecessor.sequence=seq;
        if(seq)predecessor.previous=(*intervals)[seq-1].receipt;
        const auto expected=checkpointOffer(root,predecessor,result.error);
        if(!expected||encodeReturn(*expected)!=encodeReturn((*intervals)[seq].offer)){
            result.error="Committed return differs from frozen checkpoint.";return false;
        }
        auto prior=openProfile(root,r,seq,result.error);
        if(!prior||!pwx::platform::retainEmptySuccessor(profileBase(root,r,seq),*prior->session,prior->state,
           profileBase(root,r,result.sequence),result.error))return false;
    }
    if(result.offer){
        const auto expected=checkpointOffer(root,result,result.error);
        if(!expected||encodeReturn(*expected)!=encodeReturn(*result.offer)){
            result.error="Frozen return differs from saved checkpoint.";return false;
        }
    }
    return true;
}
Saved inspectChain(const std::string& root,const std::string& path,bool recoverTail){
    HandoffFileStore store(path,PairSide::Receiver);
    auto status=store.load();
    if(status==HandoffStoreStatus::NeedsRecovery&&recoverTail)status=store.recoverTail();
    if(status==HandoffStoreStatus::Empty)return {};
    if(status==HandoffStoreStatus::NeedsRecovery)return {State::Recovery,{},store.error()};
    if(status!=HandoffStoreStatus::Ready||!store.current())return {State::Error,{},store.error()};
    auto record=store.current();
    if(record->phase==HandoffPhase::WalkerCancelled)return {};
    const auto p=folder(root,record->offer.walkId);
    std::string error;
    auto doc=read(p+"/session.json",pwx::kMaxSessionBytes,error);
    if(p.empty()||!doc||std::string_view(reinterpret_cast<const char*>(doc->data()),doc->size())!=record->offer.document)
        return {State::Error,{},"Wireless session document failed readback."};
    Saved result{};result.record=std::move(record);result.chainPath=path;
    if(result.record->phase==HandoffPhase::WalkerPrepared){result.state=State::Prepared;return result;}
    if(result.record->phase!=HandoffPhase::WalkerActive)return {State::Error,{},"Invalid wireless walker phase."};
    if(!populateIntervals(root,result)){result.state=State::Error;return result;}
    result.state=result.sequence?(result.offer?State::RegisteredFrozen:State::Registered):(result.offer?State::Frozen:State::Active);
    return result;
}
bool moveChain(const std::string& a,const std::string& b){
    return !exists(b)&&rename(a.c_str(),b.c_str())==0&&syncDirectory(parent(a))&&syncDirectory(parent(b));
}
using namespace pwx::host;
HgssReplacementReview replacement(const std::string& root,const Saved& prior,const pwx::WalkSession& next){
    if(prior.state==State::Idle)return {HgssReplacement::Clean,{},{}};
    if(prior.state!=State::Registered||!prior.record)return {HgssReplacement::Blocked,"Finish the previous transfer first.",{}};
    std::string error;auto old=openProfile(root,*prior.record,prior.sequence,error);
    return old?reviewHgssReplacement(*old->session,old->state.walker,old->state.sessionFingerprint,next):
        HgssReplacementReview{HgssReplacement::Blocked,error,{}};
}
std::optional<Bytes> replacementPlan(const std::string& root,const Saved& prior,
    const HgssReplacementReview& review,std::string& error){
    if(review.decision==HgssReplacement::Blocked||!prior.record)return {};
    auto offer=checkpointOffer(root,prior,error);
    auto proof=offer?encodeReturn(*offer):std::nullopt;
    if(!proof)return {};
    Bytes plan{static_cast<std::uint8_t>(review.decision==HgssReplacement::Carry?'C':'D')};
    plan.insert(plan.end(),proof->begin(),proof->end());
    return plan;
}
struct LocalPrior {
    HgssReplacementReview review;
    std::optional<std::string> frozen;
};
LocalPrior localPrior(const std::string& root,const pwx::WalkSession& next){
    std::string error;
    auto r=ow::local::read(root,error);
    if(!r)return {{error.empty()?HgssReplacement::Clean:HgssReplacement::Blocked,error,{}},{}};
    auto frozen=ow::local::replaceableResult(root,error);
    auto old=ow::local::load(root,*r,error);
    if(!old||!frozen)return {{HgssReplacement::Blocked,"Return the previous local walk first.",{}},{}};
    return {reviewHgssReplacement(*old->session,old->profile.walker,old->profile.sessionFingerprint,next),std::move(frozen)};
}
std::optional<Bytes> localPlan(const LocalPrior& old){
    if(!old.frozen)return {};
    const auto& frozen=*old.frozen;
    auto digest=handoffSha256(reinterpret_cast<const std::uint8_t*>(frozen.data()),frozen.size());
    if(!digest)return {};
    Bytes plan{static_cast<std::uint8_t>(old.review.decision==HgssReplacement::Carry?'C':'D'),'L'};
    plan.insert(plan.end(),digest->begin(),digest->end());return plan;
}
bool verifyReplacement(const std::string& root,const HandoffRecord& next,const HgssReplacementReview& review,
    const std::optional<Bytes>& plan,std::string& error){
    const auto p=folder(root,next.offer.walkId);
    const auto saved=read(p+"/replacement",kReturnWireLimit+1,error);
    if(!plan||saved!=plan){error="The previous reward decision differs. Original files preserved.";return false;}
    if(review.carry){
        auto canonical=encodeHgssCarrySupplement({{},*review.carry});
        if(!canonical||read(p+"/carried-rewards",8192,error)!=canonical){
            error="The previous walk rewards could not be verified.";return false;
        }
    }
    return true;
}
bool finishReplacement(const std::string& root,const HandoffRecord& next,std::string& error){
    const bool remote=exists(fallback(root)),local=exists(ow::local::marker(root));
    if(!remote&&!local)return true;
    if(remote&&local){error="Conflicting retained registrations; files preserved.";return false;}
    auto session=pwx::parseWalkSession(next.offer.document,error);
    if(!session)return false;
    if(local){
        const auto old=localPrior(root,*session);
        if(old.review.decision==HgssReplacement::Blocked){error=old.review.message;return false;}
        if(old.review.decision==HgssReplacement::Clean)return ow::local::retire(root,error);
        const auto exact=localPlan(old);
        return verifyReplacement(root,next,old.review,exact,error)&&
            ow::local::retire(root,error,&*old.frozen);
    }
    const auto prior=inspectChain(root,fallback(root),true);
    if(!prior.record)return false;
    const auto review=replacement(root,prior,*session);
    if(review.decision==HgssReplacement::Blocked){error=review.message;return false;}
    if(review.decision!=HgssReplacement::Clean&&
       !verifyReplacement(root,next,review,replacementPlan(root,prior,review,error),error))return false;
    return setup(root)&&moveChain(fallback(root),root+"/wifi-retired/"+prior.record->offer.walkId);
}
}
pwx::host::HgssReplacementReview reviewIncoming(const std::string& root,const pwx::WalkSession& next){
    if(exists(fallback(root)))return replacement(root,inspectChain(root,fallback(root),true),next);
    return localPrior(root,next).review;
}
bool approveIncoming(const std::string& root,const pwx::WalkSession& next,bool discard,std::string& error){
    if(!next.transfer())return false;
    const auto prior=inspectChain(root,fallback(root),true);
    const auto old=prior.state==State::Idle?localPrior(root,next):LocalPrior{replacement(root,prior,next),{}};
    const auto& review=old.review;
    if(review.decision==HgssReplacement::Blocked||
       (review.decision==HgssReplacement::Discard)!=discard){error=review.message;return false;}
    if(review.decision==HgssReplacement::Clean)return true;
    auto plan=prior.state==State::Idle?localPlan(old):replacementPlan(root,prior,review,error);
    const auto p=folder(root,next.transfer()->walkId);
    if(!plan||p.empty()||!setup(root)||!secureDir(p)||!writeOnce(p+"/replacement",*plan))return false;
    if(review.carry){
        auto payload=encodeHgssCarrySupplement({{},*review.carry});
        if(!payload||!writeOnce(p+"/carried-rewards",*payload))return false;
    }
    return true;
}
LocalTargetReview reviewLocalTarget(const std::string& root,const pwx::WalkSession& next){
    const auto prior=inspect(root,true);
    const auto review=replacement(root,prior,next);
    if(review.decision==HgssReplacement::Blocked||review.decision==HgssReplacement::Clean)
        return {review.decision,review.message,{}};
    std::string error;
    auto plan=replacementPlan(root,prior,review,error);
    auto digest=plan?handoffSha256(plan->data(),plan->size()):std::nullopt;
    if(!digest)return {HgssReplacement::Blocked,"Could not verify the available rewards.",{}};
    return {review.decision,review.message,*digest};
}
bool approveLocalTarget(const std::string& root,const pwx::WalkSession& next,std::string_view token,
    Bytes& carried,std::string& error){
    const auto shown=reviewLocalTarget(root,next);
    if(shown.decision==HgssReplacement::Blocked||shown.token!=token){
        error="The previous rewards changed. Review the departure again.";return false;
    }
    if(!suspendRegistration(root,error,true)||!approveIncoming(root,next,shown.decision==HgssReplacement::Discard,error))
        return false;
    if(shown.decision==HgssReplacement::Carry){
        const auto p=folder(root,next.transfer()->walkId);
        auto saved=read(p+"/carried-rewards",8192,error);
        if(!saved)return false;
        carried=std::move(*saved);
    }
    return true;
}
bool finishLocalTarget(const std::string& root,const pwx::WalkSession& next,std::string& error){
    if(!next.transfer()||exists(ow::local::marker(root))){
        error="Conflicting registrations; no prior rewards retired.";return false;
    }
    HandoffRecord ref;
    ref.offer.walkId=next.transfer()->walkId;
    ref.offer.document=std::string(next.document());
    return finishReplacement(root,ref,error);
}
std::optional<ReturnMessage> checkpointOffer(const std::string& root,const Saved& saved,std::string& error){
    if(!saved.record)return {};
    auto profile=openProfile(root,*saved.record,saved.sequence,error);if(!profile)return {};
    auto supplement=pwx::host::encodeHgssTrainerCards(pwx::host::pendingHgssTrainerCards(profile->state.walker.peer));
    if(!saved.sequence){
        auto doc=pwx::makeWalkReturnResult(*profile->session,profile->state.walker,profile->state.sessionFingerprint,error);
        const auto data=doc?pwx::parseWalkReturnResult(*doc):std::nullopt;
        if(!data)return {};
        const auto base=folder(root,saved.record->offer.walkId);
        auto parcel=read(base+"/carried-rewards",8192,error);
        if(!error.empty())return {};
        auto plan=read(base+"/replacement",kReturnWireLimit+1,error);
        if(!error.empty())return {};
        if(bool(parcel)!=(plan&&plan->front()=='C')){
            error="The carried rewards are missing or incomplete.";return {};
        }
        if(parcel){
            auto carry=pwx::host::decodeHgssCarrySupplement(*parcel);
            if(!carry||!carry->occupiedCards.empty()||!profile->session->saveTag()||
               profile->session->saveTag()->identity!=carry->parcel.previous.identity){
                error="Carried walk rewards could not be verified.";return {};
            }
            carry->occupiedCards=pwx::host::pendingHgssTrainerCards(profile->state.walker.peer);
            auto complete=pwx::host::encodeHgssCarrySupplement(*carry);
            if(!complete){error="Carried rewards exceed the return limit.";return {};}
            supplement=std::move(*complete);
        }
        return makeReturnOffer(*saved.record,ReturnResults{
            data->steps,data->watts,data->items,data->friendGifts,data->captures,false,std::move(supplement)});
    }
    if(!saved.previous){error="Missing committed predecessor.";return {};}
    auto data=pwx::emptyWalkReturnData(*profile->session,profile->state.walker,profile->state.sessionFingerprint,error);
    if(!data)return {};
    return makeEmptyReturnOffer(*saved.record,*saved.previous,ReturnResults{
        data->steps,data->watts,data->items,data->friendGifts,data->captures,data->joined,std::move(supplement)});
}
Saved inspect(const std::string& root,bool recoverTail){
    auto saved=inspectChain(root,live(root),recoverTail);
    if(saved.state!=State::Idle){
        if(saved.record&&saved.record->phase==HandoffPhase::WalkerActive&&
           saved.state!=State::Error&&saved.state!=State::Recovery&&
           !finishReplacement(root,*saved.record,saved.error))saved.state=State::Error;
        return saved;
    }
    if(exists(fallback(root))){
        auto prior=inspectChain(root,fallback(root),recoverTail);
        if(prior.state!=State::Registered&&prior.state!=State::RegisteredFrozen)
            return {State::Error,{},"Retained registration is invalid."};
        return prior;
    }
    if(exists(root+"/wifi-retired")&&(!syncDirectory(root+"/wifi-retired")||!syncDirectory(root)))
        return {State::Error,{},"Cannot verify private wireless retirement."};
    return saved;
}
bool completeReturn(const std::string& root,const Saved& saved,const ReturnMessage& receipt,std::string& error){
    if(!saved.record||!saved.offer)return false;
    ReturnFileHistory history(returnDirectory(root,*saved.record),PairSide::Receiver);
    if(!history.remember(*saved.record,receipt,error))return false;
    const auto next=inspect(root,true);
    if(next.state!=State::Registered||next.sequence!=saved.sequence+1){
        error=next.error.empty()?"Successor could not be verified.":next.error;return false;
    }
    return true;
}
bool suspendRegistration(const std::string& root,std::string& error,bool reviewPending){
    const auto saved=inspect(root,true);
    if(saved.state==State::Idle)return true;
    if(saved.state!=State::Registered||!saved.record){error="Return the current walk first.";return false;}
    auto previous=openProfile(root,*saved.record,saved.sequence,error);
    if(!previous||previous->state.walker.walkingPokemon||previous->state.walker.companion.generated||
       (!reviewPending&&(!pwx::platform::cleanEmptyInterval(*previous->session,previous->state)||
        !pwx::host::pendingHgssTrainerCards(previous->state.walker.peer).empty()))){
        error="Return new empty-walk rewards before receiving another Pokemon.";return false;
    }
    if(saved.chainPath==fallback(root))return true;
    return moveChain(live(root),fallback(root));
}
bool retireFallback(const std::string& root,std::string& error){
    if(!exists(fallback(root)))return true;
    const auto prior=inspectChain(root,fallback(root),true);
    if(prior.state!=State::Registered||!prior.record){error="Prior registration is not clean.";return false;}
    auto profile=openProfile(root,*prior.record,prior.sequence,error);
    if(!profile||!pwx::platform::cleanEmptyInterval(*profile->session,profile->state)||
       !pwx::host::pendingHgssTrainerCards(profile->state.walker.peer).empty())return false;
    return setup(root)&&moveChain(fallback(root),root+"/wifi-retired/"+prior.record->offer.walkId);
}
bool prepareActivation(const std::string& root,const HandoffRecord& r,std::string& error){
    const auto base=profileBase(root,r);const auto incoming=folder(root,r.offer.walkId)+"/session.json";
    ProfileStore store(base);LocalProfile profile{};const auto status=store.load(profile);
    if(status==LoadProfile::Invalid)return false;
    if(status==LoadProfile::Missing){
        profile.walker.rng=static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        if(exists(fallback(root))){
            auto prior=inspectChain(root,fallback(root),true);
            auto old=prior.record?openProfile(root,*prior.record,prior.sequence,error):std::nullopt;
            if(!old||old->state.walker.walkingPokemon||old->state.walker.companion.generated)return false;
            profile.walker.settings=old->state.walker.settings;profile.walker.rng=old->state.walker.rng;
            profile.systemSteps=old->state.systemSteps;
        }
    }
    auto session=pwx::platform::prepareSession(profile,status==LoadProfile::Loaded,base.c_str(),incoming.c_str(),false,{},error);
    return session&&session->transfer()&&session->transfer()->walkId==r.offer.walkId&&
        store.save(profile);
}
bool retire(const std::string& root,const std::string& id){
    if(!hexId(id)||!setup(root))return false;
    return moveChain(live(root),root+"/wifi-retired/"+id);
}
}
